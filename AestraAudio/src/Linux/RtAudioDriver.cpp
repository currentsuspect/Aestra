// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "RtAudioDriver.h"

#include "Core/AudioTelemetry.h"
#include "Drivers/PulseClientConfig.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <iostream>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef __linux__
#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>
#endif

namespace Aestra {
namespace Audio {

#ifdef __linux__
namespace {
uintptr_t pthreadToToken(pthread_t threadId) {
    if constexpr (std::is_pointer_v<pthread_t>) {
        return reinterpret_cast<uintptr_t>(threadId);
    } else {
        return static_cast<uintptr_t>(threadId);
    }
}

pthread_t tokenToPthread(uintptr_t threadToken) {
    if constexpr (std::is_pointer_v<pthread_t>) {
        return reinterpret_cast<pthread_t>(threadToken);
    } else {
        return static_cast<pthread_t>(threadToken);
    }
}
} // namespace
#endif

RtAudioDriver::RtAudioDriver() {
#ifdef __LINUX_PULSE__
    limitPulseClientMemory(); // before the first PulseAudio connection: 4 MB pool, not 64 MB per connection
#endif
    std::vector<RtAudio::Api> candidates;
#ifdef __LINUX_PULSE__
    candidates.push_back(RtAudio::LINUX_PULSE);
#endif
#ifdef __LINUX_ALSA__
    candidates.push_back(RtAudio::LINUX_ALSA);
#endif
#ifdef __UNIX_JACK__
    candidates.push_back(RtAudio::UNIX_JACK);
#endif
    candidates.push_back(RtAudio::UNSPECIFIED);

    if (!tryInitializeBackend(candidates)) {
        m_lastError = "No Linux RtAudio backend could be initialized";
    }
}

RtAudioDriver::~RtAudioDriver() {
    closeStream();
}

std::string RtAudioDriver::getDisplayName() const {
    const char* api = apiName(m_rtAudio ? m_rtAudio->getCurrentApi() : RtAudio::UNSPECIFIED);
    return std::string("RtAudio (") + api + ")";
}

AudioDriverType RtAudioDriver::getDriverType() const {
    return m_driverType;
}

bool RtAudioDriver::isAvailable() const {
    return m_rtAudio != nullptr;
}

std::vector<AudioDeviceInfo> RtAudioDriver::getDevices() {
    std::vector<AudioDeviceInfo> devices;
    if (!m_rtAudio) {
        return devices;
    }

    try {
        for (unsigned int id : m_rtAudio->getDeviceIds()) {
            RtAudio::DeviceInfo rtInfo = m_rtAudio->getDeviceInfo(id);
            if (rtInfo.outputChannels == 0 && rtInfo.inputChannels == 0) {
                continue;
            }

            AudioDeviceInfo info{};
            info.id = id;
            info.name = rtInfo.name;
            info.maxInputChannels = rtInfo.inputChannels;
            info.maxOutputChannels = rtInfo.outputChannels;
            info.supportedSampleRates = rtInfo.sampleRates;
            info.preferredSampleRate = rtInfo.preferredSampleRate;
            // Pulse reports the sink's running rate and JACK the server's: the rate every other app on it hears (#1618).
            const RtAudio::Api api = m_rtAudio->getCurrentApi();
            if (api == RtAudio::LINUX_PULSE || api == RtAudio::UNIX_JACK) info.systemRate = rtInfo.preferredSampleRate;
            info.isDefaultInput = rtInfo.isDefaultInput;
            info.isDefaultOutput = rtInfo.isDefaultOutput;
            devices.push_back(std::move(info));
        }
    } catch (const std::exception& e) {
        m_lastError = e.what();
    }

    return devices;
}

bool RtAudioDriver::openStream(const AudioStreamConfig& config, AudioCallback callback, void* userData) {
    if (!m_rtAudio) {
        m_lastError = "RtAudio backend unavailable";
        return false;
    }

    closeStream();

    RtAudio::StreamParameters outputParams{};
    outputParams.deviceId = config.deviceId;
    outputParams.nChannels = config.numOutputChannels;
    outputParams.firstChannel = 0;

    RtAudio::StreamParameters inputParamsData{};
    RtAudio::StreamParameters* inputParams = nullptr;
    if (config.numInputChannels > 0) {
        inputParamsData.deviceId = (config.inputDeviceId != 0) ? config.inputDeviceId : config.deviceId;
        inputParamsData.nChannels = config.numInputChannels;
        inputParamsData.firstChannel = 0;
        inputParams = &inputParamsData;
    }

    RtAudio::StreamOptions options{};
    options.flags = RTAUDIO_MINIMIZE_LATENCY | RTAUDIO_SCHEDULE_REALTIME;
    options.numberOfBuffers = 2;
    options.priority = sched_get_priority_max(SCHED_FIFO);

    unsigned int sampleRate = config.sampleRate;
    unsigned int bufferFrames = config.bufferSize;

    m_userCallback.store(callback, std::memory_order_relaxed);
    m_userData.store(userData, std::memory_order_relaxed);
    m_telemetry = config.telemetry;
    m_lastError.clear();

    m_streamContext = std::make_unique<StreamContext>();
    m_streamContext->driver = this;
    m_streamContext->outputChannels = config.numOutputChannels;

    RtAudioErrorType error =
        m_rtAudio->openStream(&outputParams, inputParams, RTAUDIO_FLOAT32, sampleRate, &bufferFrames,
                              &RtAudioDriver::rtAudioCallback, m_streamContext.get(), &options);
    if (error != RTAUDIO_NO_ERROR) {
        m_lastError = "RtAudio failed to open stream";
        m_userCallback.store(nullptr, std::memory_order_relaxed);
        m_userData.store(nullptr, std::memory_order_relaxed);
        return false;
    }

    const uint32_t actualSampleRate =
        (m_rtAudio && m_rtAudio->isStreamOpen()) ? static_cast<uint32_t>(m_rtAudio->getStreamSampleRate()) : sampleRate;
    m_sampleRate.store(actualSampleRate, std::memory_order_relaxed);
    m_bufferSize.store(bufferFrames, std::memory_order_relaxed);
    return true;
}

void RtAudioDriver::closeStream() {
    if (!m_rtAudio) {
        return;
    }

#ifdef __linux__
    stopRealtimePriorityWorker();
    if (m_memLockWorker.joinable()) {
        m_memLockWorker.join();
    }
#endif
    if (m_rtAudio->isStreamRunning()) {
        stopStream();
    }
    if (m_rtAudio->isStreamOpen()) {
        m_rtAudio->closeStream();
    }

    m_userCallback.store(nullptr, std::memory_order_relaxed);
    m_userData.store(nullptr, std::memory_order_relaxed);
    m_sampleRate.store(0, std::memory_order_relaxed);
    m_bufferSize.store(0, std::memory_order_relaxed);
#ifdef __linux__
    m_audioThreadToken.store(0, std::memory_order_relaxed);
#endif
}

bool RtAudioDriver::startStream() {
    if (!m_rtAudio || !m_rtAudio->isStreamOpen()) {
        m_lastError = "RtAudio stream is not open";
        return false;
    }
    if (m_rtAudio->isStreamRunning()) {
        return true;
    }

#ifdef __linux__
    stopRealtimePriorityWorker();
    m_callbackRtPriorityAttempted.store(false, std::memory_order_release);
    m_audioThreadToken.store(0, std::memory_order_release);
    if (m_telemetry) {
        m_telemetry->clearThreadPriorityStatus();
    }
    // mlockall(MCL_CURRENT | MCL_FUTURE) locks every resident page and pre-faults
    // future ones; on a large process (plugins, GL, UI) it costs 0.3-4s and was
    // blocking the UI thread that starts the stream, freezing startup. The audio
    // device itself starts in microseconds, so lock memory asynchronously: the
    // stream goes live immediately and the lock lands shortly after (the RT
    // callback only risks a few page-fault glitches in that brief window). The
    // worker is joined in closeStream(), so it never outlives the driver.
    if (m_memLockWorker.joinable()) {
        m_memLockWorker.join();
    }
    m_memLockWorker = std::thread([this]() {
        if (mlockall(MCL_CURRENT | MCL_FUTURE) == 0) {
            if (m_telemetry) {
                m_telemetry->setThreadPriorityBit(0x02); // mlockall success
            }
        } else if (m_telemetry) {
            m_telemetry->updateLinuxRtPriorityErrno(errno);
        }
    });
#endif

    RtAudioErrorType error = m_rtAudio->startStream();
    if (error != RTAUDIO_NO_ERROR) {
        m_lastError = "RtAudio failed to start stream";
        return false;
    }

#ifdef __linux__
    startRealtimePriorityWorker();
#endif

    return true;
}

void RtAudioDriver::stopStream() {
#ifdef __linux__
    stopRealtimePriorityWorker();
#endif
    if (m_rtAudio && m_rtAudio->isStreamRunning()) {
        m_rtAudio->stopStream();
    }
    // Quiescence: when this returns, no client callback is running. Callers
    // rely on that (an offline render pumps the same engine next). The wait is
    // bounded — one callback is a few milliseconds — so a callback that never
    // returns cannot hang the caller; that case is the stalled-stream path.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
    while (m_callbacksInFlight.load(std::memory_order_acquire) > 0 && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void RtAudioDriver::abandonStream() {
    if (!m_rtAudio || !m_rtAudio->isStreamOpen()) {
        closeStream();
        return;
    }
    // From here the old stream reaches nothing: its callback sees live == false.
    if (m_streamContext) {
        m_streamContext->live.store(false, std::memory_order_release);
    }
#ifdef __linux__
    stopRealtimePriorityWorker();
    if (m_memLockWorker.joinable()) {
        m_memLockWorker.join();
    }
#endif
    // The reaper owns the wedged instance and its context. stopStream() blocks
    // until the backend lets go (it may never, if the device stays gone); the
    // thread is detached so nothing waits on it, and the process can exit.
    std::thread([rt = std::move(m_rtAudio), context = std::move(m_streamContext)]() mutable {
        try {
            if (rt->isStreamRunning()) rt->stopStream();
            if (rt->isStreamOpen()) rt->closeStream();
        } catch (...) {
        }
        rt.reset();
        context.reset();
    }).detach();

    m_userCallback.store(nullptr, std::memory_order_relaxed);
    m_userData.store(nullptr, std::memory_order_relaxed);
    m_sampleRate.store(0, std::memory_order_relaxed);
    m_bufferSize.store(0, std::memory_order_relaxed);
#ifdef __linux__
    m_audioThreadToken.store(0, std::memory_order_relaxed);
#endif
    // A fresh instance so the driver can open a stream again: the API that was
    // serving it, then auto-detection. If no API sees a device this instant the
    // instance is kept anyway, so the driver stays available and re-enumerates
    // when the hardware comes back instead of stranding the user until restart.
    if (!tryInitializeBackend(restartCandidates(m_api), /*keepWithoutDevices=*/true)) {
        m_lastError = "RtAudio backend could not be restarted after abandoning a stalled stream";
    }
}

bool RtAudioDriver::isStreamRunning() const {
    return m_rtAudio && m_rtAudio->isStreamRunning();
}

double RtAudioDriver::getStreamLatency() const {
    return (m_rtAudio && m_rtAudio->isStreamOpen()) ? m_rtAudio->getStreamLatency() : 0.0;
}

uint32_t RtAudioDriver::getStreamSampleRate() const {
    return (m_rtAudio && m_rtAudio->isStreamOpen()) ? m_sampleRate.load(std::memory_order_relaxed) : 0;
}

uint32_t RtAudioDriver::getStreamBufferSize() const {
    return (m_rtAudio && m_rtAudio->isStreamOpen()) ? m_bufferSize.load(std::memory_order_relaxed) : 0;
}

int RtAudioDriver::rtAudioCallback(void* outputBuffer, void* inputBuffer, unsigned int numFrames, double streamTime,
                                   RtAudioStreamStatus status, void* userData) {
    auto* context = static_cast<StreamContext*>(userData);
    if (!context->live.load(std::memory_order_acquire)) {
        // An abandoned stream whose backend has let go: play silence until the
        // reaper stops it. It must not touch the driver, which now serves
        // another stream, or pump the engine alongside that stream.
        if (outputBuffer && context->outputChannels > 0) {
            std::fill_n(static_cast<float*>(outputBuffer),
                        static_cast<size_t>(numFrames) * context->outputChannels, 0.0f);
        }
        return 0;
    }
    auto* driver = context->driver;
#ifdef __linux__
    bool expected = false;
    if (driver &&
        driver->m_callbackRtPriorityAttempted.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        driver->m_audioThreadToken.store(pthreadToToken(pthread_self()), std::memory_order_release);
    }
#endif

    if (status != 0) {
        driver->m_stats.underrunCount++;
        if (driver->m_telemetry) {
            driver->m_telemetry->incrementXruns();
            driver->m_telemetry->incrementUnderruns();
        }
    }

    AudioCallback callback = driver->m_userCallback.load(std::memory_order_relaxed);
    void* callbackUserData = driver->m_userData.load(std::memory_order_relaxed);
    if (!callback) {
        return 0;
    }

    driver->m_stats.callbackCount++;
    driver->m_callbacksInFlight.fetch_add(1, std::memory_order_acq_rel);
    int result = callback(static_cast<float*>(outputBuffer), static_cast<const float*>(inputBuffer), numFrames,
                          streamTime, callbackUserData);
    driver->m_callbacksInFlight.fetch_sub(1, std::memory_order_acq_rel);

    // Update telemetry (lock-free, RT-safe)
    if (driver->m_telemetry) {
        driver->m_telemetry->updateLastBufferFrames(numFrames);
        uint32_t sr = driver->m_sampleRate.load(std::memory_order_relaxed);
        if (sr > 0) {
            driver->m_telemetry->updateLastSampleRate(sr);
        }
    }

    return result;
}

#ifdef __linux__
void RtAudioDriver::startRealtimePriorityWorker() {
    stopRealtimePriorityWorker();
    m_rtPriorityWorkerStop.store(false, std::memory_order_release);
    m_rtPriorityWorker = std::thread([this]() {
        for (int attempt = 0; attempt < 100 && !m_rtPriorityWorkerStop.load(std::memory_order_acquire); ++attempt) {
            const uintptr_t audioThreadToken = m_audioThreadToken.load(std::memory_order_acquire);
            if (audioThreadToken != 0) {
                applyLinuxRealtimePriority(tokenToPthread(audioThreadToken));
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });
}

void RtAudioDriver::stopRealtimePriorityWorker() {
    m_rtPriorityWorkerStop.store(true, std::memory_order_release);
    if (m_rtPriorityWorker.joinable()) {
        m_rtPriorityWorker.join();
    }
}

void RtAudioDriver::applyLinuxRealtimePriority(pthread_t audioThreadId) {
    struct sched_param param;
    param.sched_priority = sched_get_priority_max(SCHED_FIFO);
    param.sched_priority = (param.sched_priority + sched_get_priority_min(SCHED_FIFO)) / 2;
    const int rtResult = pthread_setschedparam(audioThreadId, SCHED_FIFO, &param);
    if (m_telemetry) {
        if (rtResult == 0) {
            m_telemetry->setThreadPriorityBit(0x01);
            m_telemetry->updateLinuxRtPriorityErrno(0);
        } else {
            m_telemetry->updateLinuxRtPriorityErrno(rtResult);
        }
    }
}
#endif

bool RtAudioDriver::tryInitializeBackend(const std::vector<RtAudio::Api>& candidates, bool keepWithoutDevices) {
    std::unique_ptr<RtAudio> deviceLess;
    for (RtAudio::Api api : candidates) {
        try {
            auto candidate =
                (api == RtAudio::UNSPECIFIED) ? std::make_unique<RtAudio>() : std::make_unique<RtAudio>(api);
            candidate->setErrorCallback([](RtAudioErrorType type, const std::string& errorText) {
                if (type != RTAUDIO_NO_ERROR && type != RTAUDIO_WARNING) {
                    std::cerr << "RtAudio Linux error: " << errorText << std::endl;
                }
            });

            auto deviceIds = candidate->getDeviceIds();
            if (deviceIds.empty()) {
                // Remember the first instance that at least constructed, so a caller
                // that can live without devices still gets a backend.
                if (keepWithoutDevices && !deviceLess)
                    deviceLess = std::move(candidate);
                continue;
            }
            m_driverType = apiToDriverType(candidate->getCurrentApi());
            m_api = candidate->getCurrentApi(); // what abandonStream() restarts
            m_rtAudio = std::move(candidate);
            m_lastError.clear();
            return true;
        } catch (const std::exception&) {}
    }

    if (deviceLess) {
        // No API reports a device right now. Keep the instance anyway: RtAudio
        // re-enumerates on every getDeviceIds() call, so the driver reports empty
        // device lists while the hardware is gone and picks it up again when it
        // returns. Dropping the instance instead would make isAvailable() false
        // forever and strand the driver until the process restarted.
        m_driverType = apiToDriverType(deviceLess->getCurrentApi());
        m_api = deviceLess->getCurrentApi();
        m_rtAudio = std::move(deviceLess);
        return true;
    }

    return false;
}

std::vector<RtAudio::Api> RtAudioDriver::restartCandidates(RtAudio::Api savedApi) {
    // The API that was serving the stream until a moment ago first, then
    // auto-detection: when the device disappeared from that API, another one may
    // still see it (a USB interface moving from Pulse to raw ALSA, say).
    std::vector<RtAudio::Api> candidates{savedApi};
    if (savedApi != RtAudio::UNSPECIFIED)
        candidates.push_back(RtAudio::UNSPECIFIED);
    return candidates;
}

AudioDriverType RtAudioDriver::apiToDriverType(RtAudio::Api api) {
    switch (api) {
    case RtAudio::LINUX_ALSA:
        return AudioDriverType::ALSA;
    case RtAudio::LINUX_PULSE:
        return AudioDriverType::PULSEAUDIO;
    case RtAudio::UNIX_JACK:
        return AudioDriverType::JACK;
    default:
        return AudioDriverType::RTAUDIO;
    }
}

const char* RtAudioDriver::apiName(RtAudio::Api api) {
    switch (api) {
    case RtAudio::LINUX_ALSA:
        return "ALSA";
    case RtAudio::LINUX_PULSE:
        return "PulseAudio";
    case RtAudio::UNIX_JACK:
        return "JACK";
    default:
        return "Auto";
    }
}

} // namespace Audio
} // namespace Aestra
