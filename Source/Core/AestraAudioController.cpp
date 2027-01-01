// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraAudioController.h"
#include "AestraContent.h"
#include "RealtimeThreadGuard.h"
#include "AudioRT.h"
#include "AudioTelemetry.h"
#include "MidiInputService.h"
#include "Plugin/PluginManager.h"
#include "PreviewEngine.h"
#include "TrackManager.h"
#include "AestraPlatform.h"
#include "AudioDeviceChoice.h"
#include "AudioSettingsStore.h"
#include "../AestraCore/include/AestraLog.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <filesystem>
#include <thread>
#include <chrono>

using namespace Aestra;
using namespace Aestra::Audio;

namespace {
std::filesystem::path getAudioSettingsConfigPath() {
    if (auto* utils = Aestra::Platform::getUtils()) {
        std::error_code ec;
        std::filesystem::path appDataDir(utils->getAppDataPath("Aestra"));
        if (!appDataDir.empty()) {
            std::filesystem::create_directories(appDataDir, ec);
            if (!ec) {
                return appDataDir / "audio_settings.conf";
            }
        }
    }
    return std::filesystem::current_path() / "audio_settings.conf";
}

uint64_t estimateCycleHz() {
#if defined(__i386__) || defined(__x86_64__) || defined(_M_IX86) || defined(_M_X64)
    const auto t0 = std::chrono::steady_clock::now();
    const uint64_t c0 = Aestra::Audio::RT::readCycleCounter();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const auto t1 = std::chrono::steady_clock::now();
    const uint64_t c1 = Aestra::Audio::RT::readCycleCounter();
    const double sec = std::chrono::duration_cast<std::chrono::duration<double>>(t1 - t0).count();
    if (sec <= 0.0 || c1 <= c0) return 0;
    return static_cast<uint64_t>(static_cast<double>(c1 - c0) / sec);
#else
    return 0;
#endif
}

const AudioDeviceInfo* findDeviceById(const std::vector<AudioDeviceInfo>& devices, int id) {
    if (id < 0) {
        return nullptr;
    }

    auto it = std::find_if(devices.begin(), devices.end(), [id](const AudioDeviceInfo& device) {
        return static_cast<int>(device.id) == id;
    });
    return it != devices.end() ? &(*it) : nullptr;
}

bool looksLikeMonitorInput(const std::string& name) {
    std::string lowered = name;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return lowered.find("monitor") != std::string::npos ||
           lowered.find("loopback") != std::string::npos ||
           lowered.find("what u hear") != std::string::npos ||
           lowered.find("stereo mix") != std::string::npos ||
           lowered.find("wasapi") != std::string::npos;
}

const AudioDeviceInfo* choosePreferredInputDevice(const std::vector<AudioDeviceInfo>& devices, int savedId) {
    if (const auto* saved = findDeviceById(devices, savedId); saved && saved->maxInputChannels > 0) {
        return saved;
    }

    for (const auto& device : devices) {
        if (device.maxInputChannels > 0 && device.isDefaultInput && !looksLikeMonitorInput(device.name)) {
            return &device;
        }
    }
    for (const auto& device : devices) {
        if (device.maxInputChannels > 0 && !looksLikeMonitorInput(device.name)) {
            return &device;
        }
    }
    for (const auto& device : devices) {
        if (device.maxInputChannels > 0 && device.isDefaultInput) {
            return &device;
        }
    }
    for (const auto& device : devices) {
        if (device.maxInputChannels > 0) {
            return &device;
        }
    }

    return nullptr;
}

/// A plugin added or loaded from now on is set up for the rate and block size the engine runs at.
void setNewPluginsUpFor(const AudioEngine& engine) {
    auto& plugins = PluginManager::getInstance();
    plugins.setDefaultSampleRate(static_cast<double>(engine.getSampleRate()));
    plugins.setDefaultBlockSize(engine.getMaxBufferFrames());
}
}

AestraAudioController::AestraAudioController() {
    m_audioManager = std::make_unique<AudioDeviceManager>();
    m_audioEngine = std::make_unique<AudioEngine>();
    m_midiInput = std::make_unique<MidiInputService>();

    // Register the pre-restart config hook (#731): any manager-side reopen
    // (device switch, sample rate, buffer size, driver type) applies the
    // ACTUAL granted config to the engine inside the manager's locked
    // transaction, while the stream callback is stopped. This replaces the
    // old pattern of reconfiguring the engine after setBufferSize() returned
    // — which raced the already-restarted callback. The hook runs on the
    // calling thread and must not call back into the manager. Return false
    // to reject the configuration and trigger a rollback.
    m_audioManager->setPreRestartConfigCallback([this](const Aestra::Audio::AudioStreamConfig& actualConfig) -> bool {
        // Apply the granted sample rate BEFORE setBufferConfig(): buffer
        // configuration prepares channel/effect buffers sized from the
        // engine's current rate, so a rate reopen must see the new rate
        // first (#731). Roll the rate back on rejection or exception.
        struct RateRollback {
            AudioEngine* engine;
            uint32_t previousRate;
            bool committed{false};
            ~RateRollback() {
                if (!committed) {
                    engine->setSampleRate(previousRate);
                }
            }
            void commit() { committed = true; }
        };
        const uint32_t previousRate = m_audioEngine->getSampleRate();
        m_audioEngine->setSampleRate(actualConfig.sampleRate);
        RateRollback rateRollback{m_audioEngine.get(), previousRate};
        if (!m_audioEngine->setBufferConfig(actualConfig.bufferSize, actualConfig.numOutputChannels)) {
            AESTRA_LOG_ERROR("[AestraAudioController] Engine rejected buffer config; aborting stream reconfiguration");
            return false;
        }
        // Another driver can have another number of inputs. Now, while no callback reads them.
        if (auto content = m_content.lock()) {
            auto tm = content->getTrackManager();
            const int inputs = static_cast<int>(actualConfig.numInputChannels);
            if (tm && tm->getInputChannelCount() != inputs) tm->setInputChannelCountOfStream(inputs);
        }
        m_streamConfig = actualConfig;
        m_liveRate.store(actualConfig.sampleRate, std::memory_order_release);
        rateRollback.commit();
        setNewPluginsUpFor(*m_audioEngine);
        return true;
    });

    // #650: when the audio interface comes back after a fallback the manager switches to it by itself,
    // but never in the middle of a take. Runs on the manager's health-monitor thread, so it only reads
    // the atomically published content and TrackManager's atomic recording flag.
    m_audioManager->setRestoreGuard([this]() {
        const auto content = m_rtContent.load(std::memory_order_acquire);
        const auto trackManager = content ? content->getTrackManager() : nullptr;
        return !(trackManager && trackManager->isRecording());
    });
}

AestraAudioController::~AestraAudioController() {
    shutdown();
}

bool AestraAudioController::initialize() {
    if (!m_audioManager->initialize()) {
        Log::error("Failed to initialize audio engine");
        m_initialized = false;
        return false;
    }
    Log::info("Audio engine initialized");

    // Hardware MIDI input: the RtMidi callback thread is the single producer
    // of the engine's hardware SPSC queue. The raw engine pointer is safe: the
    // engine is created in our constructor and destroyed only in shutdown(),
    // after the service has been stopped. Zero ports (or the core-mode stub)
    // is a normal, silent outcome — play/edit must work without a controller.
    if (m_midiInput && m_audioEngine) {
        AudioEngine* engine = m_audioEngine.get();
        const size_t midiPorts =
            m_midiInput->start([engine](uint64_t unitId, uint8_t status, uint8_t data1, uint8_t data2) {
                engine->postHardwareMidiEvent(unitId, status, data1, data2);
            });
        Log::info("Hardware MIDI input ports opened: " + std::to_string(midiPorts));
    }
    return true;
}

void AestraAudioController::shutdown() {
    // Detach the content's raw observer pointer before the service goes away:
    // the content can outlive this shutdown (we hold a shared_ptr to it), and
    // a late unit-selection callback must not touch a freed MidiInputService.
    if (auto content = m_content.lock()) {
        content->setMidiInput(nullptr);
    }
    // Stop hardware MIDI first: cancels RtMidi callbacks so no producer can
    // touch the engine's queue once teardown proceeds.
    if (m_midiInput) {
        m_midiInput->stop();
    }
    waitForDeferredOpen(); // an open still in flight finishes before the device manager is torn down
    if (m_initialized && m_audioManager) {
        stopStream();
        closeStream();
    }
    // Join the cycle-Hz calibration worker before tearing down the engine it
    // writes telemetry into.
    if (m_cycleHzWorker.joinable()) {
        m_cycleHzWorker.join();
    }
    if (m_audioEngine) {
        m_audioEngine->drainDeferredResourcesForShutdown();
    }
    m_midiInput.reset();
    m_audioEngine.reset();
    // T-6: drop the record-latency provider before the device manager dies.
    // A late take commit after this point falls back to zero compensation
    // instead of calling into freed memory.
    if (auto content = m_content.lock()) {
        if (auto tm = content->getTrackManager()) {
            tm->setRecordLatencyProvider(nullptr);
        }
    }
    m_audioManager.reset();
    m_initialized = false;
}

void AestraAudioController::setContent(std::shared_ptr<AestraContent> content) {
    m_content = content;
    Aestra::Audio::TrackManager* trackManager = content ? content->getTrackManager().get() : nullptr;
    Aestra::Audio::PreviewEngine* previewEngine = content ? content->getPreviewEngine() : nullptr;
    m_rtTrackManager.store(trackManager, std::memory_order_release);
    m_rtPreviewEngine.store(previewEngine, std::memory_order_release);
    m_rtContent.store(std::move(content), std::memory_order_release);
}

bool AestraAudioController::openDefaultStream(void* userData) {
    waitForDeferredOpen();
    return prepareDefaultStream(userData) && openPreparedStream();
}

void AestraAudioController::beginDeferredOpen(void* userData) {
    waitForDeferredOpen();
    m_deferredResult = -1;
    if (!prepareDefaultStream(userData)) {
        m_deferredResult = 0;
        return;
    }
#if defined(__linux__)
    m_deferredOpen = std::async(std::launch::async, [this]() {
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = openPreparedStream();
        Log::info("[Startup] Audio stream open (off the UI thread): " +
                  std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(
                                     std::chrono::steady_clock::now() - t0).count()) + " ms");
        return ok;
    });
#else
    m_deferredResult = openPreparedStream() ? 1 : 0;
#endif
}

bool AestraAudioController::pollDeferredOpen(bool& opened) {
    if (m_deferredResult >= 0) {
        opened = m_deferredResult == 1;
        m_deferredResult = -1;
        return true;
    }
    if (m_deferredOpen.valid() &&
        m_deferredOpen.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        opened = m_deferredOpen.get();
        return true;
    }
    return false;
}

bool AestraAudioController::openPreparedStream() {
    try {
        // Open audio stream
        if (m_audioManager->openStream(m_streamConfig, audioCallback, m_preparedUserData)) {
            Log::info("Audio stream opened");
            // A driver can have fewer inputs than were asked for. The project reads the input buffer by this count.
            m_streamConfig.numInputChannels = m_audioManager->getCurrentConfig().numInputChannels;
            m_initialized = true;
            return true;
        }
        Log::warning("Failed to open audio stream");
        return false;
    } catch (const std::exception& e) {
        Log::error("Exception while opening audio stream: " + std::string(e.what()));
        return false;
    }
}

bool AestraAudioController::prepareDefaultStream(void* userData) {
    // The callback reaches the controller through its userData: 'this' unless the caller passes its own.
    void* callbackUserData = (userData) ? userData : this;
    m_preparedUserData = callbackUserData;

    try {
        // One parser for audio_settings.conf (#649). The previous local reader
        // understood only `device`/`input_device`, which is why the user's saved
        // sample rate and buffer size reached nothing.
        const Aestra::AudioSettings saved = Aestra::loadAudioSettings();

        // The saved driver first: the device list below is its list. "No sound" is not a choice to start with: it is also
        // what is saved when the real device was lost, and Aestra would stay silent from then on.
        const auto savedDriver = static_cast<AudioDriverType>(saved.driver);
        if (saved.driver == static_cast<int>(savedDriver) && savedDriver != AudioDriverType::DUMMY &&
            m_audioManager->isDriverTypeAvailable(savedDriver)) {
            m_audioManager->setPreferredDriverType(savedDriver);
        }

        std::vector<AudioDeviceInfo> devices;
        int retryCount = 0;
        const int maxRetries = 3;

        while (devices.empty() && retryCount < maxRetries) {
            if (retryCount > 0) {
                Log::info("Retry " + std::to_string(retryCount) + "/" + std::to_string(maxRetries) + " - waiting for WASAPI...");
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            devices = m_audioManager->getDevices();
            retryCount++;
        }

        if (devices.empty()) {
            Log::warning("No audio devices found. Please check your audio drivers.");
            return false;
        }

        Log::info("Audio devices found");
        for (const auto& device : devices) {
            Log::info("[Audio] Device " + std::to_string(device.id) + ": " + device.name +
                      " | in=" + std::to_string(device.maxInputChannels) +
                      " out=" + std::to_string(device.maxOutputChannels) +
                      " | defaultIn=" + std::string(device.isDefaultInput ? "yes" : "no") +
                      " defaultOut=" + std::string(device.isDefaultOutput ? "yes" : "no"));
        }

        // A saved selection means the device it was saved as, found by name: ids are list positions and shift when
        // devices come and go (see AudioDeviceChoice.h).
        std::vector<Aestra::DeviceChoiceCandidate> candidates;
        for (const auto& d : devices)
            candidates.push_back({static_cast<int>(d.id), d.name, static_cast<int>(d.maxInputChannels), static_cast<int>(d.maxOutputChannels)});
        const int savedOutputId = Aestra::resolveSavedDeviceId(candidates, saved.deviceName, saved.deviceId, false);
        const int savedInputId = Aestra::resolveSavedDeviceId(candidates, saved.inputDeviceName, saved.inputDeviceId, true);

        const AudioDeviceInfo* outputDevice = findDeviceById(devices, savedOutputId);
        if (!outputDevice || outputDevice->maxOutputChannels == 0) {
            AudioDeviceInfo defaultOutput = m_audioManager->getDefaultOutputDevice();
            outputDevice = findDeviceById(devices, static_cast<int>(defaultOutput.id));
            if (!outputDevice || outputDevice->name != defaultOutput.name) { // a device came or went since the list was made
                const auto same = std::find_if(devices.begin(), devices.end(), [&](const auto& d) {
                    return d.maxOutputChannels > 0 && d.name == defaultOutput.name;
                });
                outputDevice = same != devices.end() ? &*same : nullptr;
            }
        }
        if (!outputDevice) {
            for (const auto& device : devices) {
                if (device.maxOutputChannels > 0) {
                    outputDevice = &device;
                    break;
                }
            }
        }

        if (!outputDevice) {
            Log::warning("No output audio device found");
            return false;
        }

        Log::info("Using audio device: " + outputDevice->name);

        const AudioDeviceInfo* inputDevice = choosePreferredInputDevice(devices, savedInputId);
        if (inputDevice) {
            Log::info("Using input device: " + inputDevice->name + " (" +
                      std::to_string(inputDevice->maxInputChannels) + " channels)");
        } else {
            Log::warning("No dedicated input device found; recording inputs disabled.");
        }

        // Configure audio stream
        AudioStreamConfig config;
        config.deviceId = outputDevice->id;
        config.outputName = outputDevice->name;
        config.inputDeviceId = inputDevice ? inputDevice->id : outputDevice->id;
        // Apply the persisted rate/buffer if present. Absent means "no stored
        // intent", NOT "apply the default" — the two are indistinguishable
        // downstream, and conflating them is what pinned every install to 512
        // regardless of what the user chose (#649).
        // Presence is not sanity: kUnset rules out only -1, so a corrupted
        // `buffersize=0` would otherwise reach the driver as a divisor and an
        // allocation size. An implausible value carries no user intent, so it
        // falls back to the default with a diagnostic rather than silently.
        // #1618: where the system shares the device with other apps, asking for any other rate re-clocks it for all of them.
        // From the device list: no driver is active yet, so the active driver's type would say nothing here.
        const bool sharesDevice = outputDevice->systemRate > 0;
        config.sampleRate = Aestra::chooseStreamRate(saved, sharesDevice, outputDevice->systemRate);
        if (Aestra::isSet(saved.sampleRate) && !Aestra::isPlausibleSampleRate(saved.sampleRate))
            Log::warning("[Audio] samplerate " + std::to_string(saved.sampleRate) + " is out of range; using " +
                         std::to_string(config.sampleRate));
        if (sharesDevice && config.sampleRate == outputDevice->systemRate)
            Log::info("[Audio] Following the device's rate: " + std::to_string(config.sampleRate));

        config.bufferSize = 512u;
        if (Aestra::isSet(saved.bufferSize)) {
            if (Aestra::isPlausibleBufferSize(saved.bufferSize)) {
                config.bufferSize = static_cast<uint32_t>(saved.bufferSize);
            } else {
                Log::warning("[Audio] buffersize " + std::to_string(saved.bufferSize) +
                             " is out of range; using " + std::to_string(config.bufferSize));
            }
        }

        config.numInputChannels = inputDevice ? std::min<uint32_t>(inputDevice->maxInputChannels, 32u) : 0u;
        config.numOutputChannels = std::min<uint32_t>(2, std::max<uint32_t>(1, outputDevice->maxOutputChannels));
        Log::info("AestraAudioController: Initial stream config - Output Device: " + std::to_string(config.deviceId) +
                  ", Input Device: " + std::to_string(config.inputDeviceId) +
                  ", Inputs: " + std::to_string(config.numInputChannels) +
                  ", Outputs: " + std::to_string(config.numOutputChannels));

        if (m_audioEngine) {
            m_audioEngine->setSampleRate(config.sampleRate);
            m_audioEngine->setBufferConfig(config.bufferSize, config.numOutputChannels);
            setNewPluginsUpFor(*m_audioEngine);
            config.telemetry = &m_audioEngine->telemetry();
        }

        m_streamConfig = config;
        return true;
    } catch (const std::exception& e) {
        Log::error("Exception while initializing audio: " + std::string(e.what()));
        return false;
    }
}

void AestraAudioController::tellProjectTheRate() {
    m_projectRate = m_streamConfig.sampleRate;
    m_liveRate.store(m_projectRate, std::memory_order_release);
    if (auto content = m_content.lock()) {
        if (auto tm = content->getTrackManager()) {
            tm->setOutputSampleRate(static_cast<double>(m_streamConfig.sampleRate));
            tm->setInputSampleRate(static_cast<double>(m_streamConfig.sampleRate));
            tm->setInputChannelCount(m_streamConfig.numInputChannels);
            // T-6: take placement pulls device latency live at commit through
            // this provider, so buffer/device/rate reconfigures from any path
            // (including settings-page direct manager calls that bypass this
            // function) are always reflected. Pushing values here instead went
            // stale on exactly those paths.
            tm->setRecordLatencyProvider([manager = m_audioManager.get()](double& inMs, double& outMs) {
                if (manager) {
                    manager->getLatencyCompensationValues(inMs, outMs);
                }
            });
            tm->publishInputMonitoringSnapshot();
            Log::info("AestraAudioController: Updated TrackManager Sample Rate to " + std::to_string(m_streamConfig.sampleRate));
        }
        if (auto pe = content->getPreviewEngine()) {
            pe->setOutputSampleRate(static_cast<double>(m_streamConfig.sampleRate));
        }
    }
}

void AestraAudioController::followLiveRate() {
    if (m_projectRate == 0 || m_liveRate.load(std::memory_order_acquire) == m_projectRate) return; // 0: startStream() is yet to
    tellProjectTheRate();
    auto content = m_content.lock();
    auto tm = content ? content->getTrackManager() : nullptr;
    if (!tm || !m_audioEngine) return;
    // Here and not in the reopen hook: that one can run on the device monitor's thread, and the project's plugins belong
    // to this one. No callback may be playing them while they are set up again.
    const bool wasRunning = content->pauseStreamForRender();
    m_audioEngine->preparePluginsOf(*tm);
    content->resumeStreamAfterRender(wasRunning);
    // Where every clip starts and ends was worked out in samples of the old rate.
    tm->requestAudioGraphRebuild();
}

bool AestraAudioController::startStream() {
    if (!m_initialized || !m_audioManager) return false;
    if (m_isAudioRunning) return true;
    if (auto content = m_content.lock()) {
        m_rtTrackManager.store(content->getTrackManager().get(), std::memory_order_release);
        m_rtPreviewEngine.store(content->getPreviewEngine(), std::memory_order_release);
        m_rtContent.store(std::move(content), std::memory_order_release);
    }

    // 1. Get Actual Rate/Buffer from Driver (if any) BEFORE starting thread
    double actualRate = static_cast<double>(m_audioManager->getStreamSampleRate());
    if (actualRate <= 0.0) {
        actualRate = static_cast<double>(m_streamConfig.sampleRate);
    }
    
    uint32_t actualBuffer = m_audioManager->getStreamBufferSize();
    if (actualBuffer == 0) actualBuffer = m_streamConfig.bufferSize;

    // Update config locally
    m_streamConfig.sampleRate = static_cast<uint32_t>(actualRate);
    m_streamConfig.bufferSize = actualBuffer;

    Log::info("AestraAudioController: Stream Config Target - Rate: " + std::to_string(actualRate) + 
              ", Buffer: " + std::to_string(actualBuffer));

    if (m_audioEngine) {
        m_audioEngine->setSampleRate(m_streamConfig.sampleRate);
        m_audioEngine->setBufferConfig(m_streamConfig.bufferSize, m_streamConfig.numOutputChannels);
        setNewPluginsUpFor(*m_audioEngine);
        // A song opened at launch loaded its plugins before the stream was there to ask.
        if (auto content = m_content.lock())
            if (auto tm = content->getTrackManager()) m_audioEngine->preparePluginsOf(*tm);

        // Live playback parks a play start until its notes are queued (sample-accurate starts).
        m_audioEngine->setHoldStartForSchedule(true);
        // Register input callback wrapper
        m_audioEngine->setInputCallback([](const float* input, uint32_t n, void* user) {
            auto* controller = static_cast<AestraAudioController*>(user);
            if (controller) {
                auto* trackManager = controller->m_rtTrackManager.load(std::memory_order_acquire);
                if (trackManager) {
                    trackManager->updateInputDiagnostics(input, n);
                    // T-6: hand the engine's authoritative frame to capture
                    // placement; the UI-cached position lags by buffers.
                    const uint64_t frame = controller->m_audioEngine
                                               ? controller->m_audioEngine->getGlobalSamplePos()
                                               : Aestra::Audio::TrackManager::kUnknownTransportFrame;
                    trackManager->processInput(input, n, &controller->m_audioEngine->telemetry(), frame);
                }
            }
        }, this);

        // Setup Telemetry. estimateCycleHz() sleeps 50ms to calibrate the TSC
        // frequency, and it only feeds diagnostics — so compute it off this
        // (UI) thread that starts the stream. shutdown() joins the worker before
        // m_audioEngine is destroyed, so the telemetry target stays valid.
        if (m_cycleHzWorker.joinable()) {
            m_cycleHzWorker.join();
        }
        m_cycleHzWorker = std::thread([this]() {
            const uint64_t hz = estimateCycleHz();
            if (hz > 0 && m_audioEngine) {
                m_audioEngine->telemetry().cycleHz.store(hz, std::memory_order_relaxed);
            }
        });

        m_audioEngine->loadMetronomeClicks(
            "AestraAudio/assets/Aestra_metronome.wav",
            "AestraAudio/assets/Aestra_metronome_up.wav"
        );
        if (m_audioEngine->getBPM() <= 0.0f) m_audioEngine->setBPM(120.0f); // keep a loaded project's tempo (stream opens after a launch-time load)
    }

    tellProjectTheRate();

    m_audioManager->setAutoBufferScaling(true, 5);

    // 2. Start the stream (Thread starts here)
    if (m_audioManager->startStream()) {
        Log::info("Audio stream started successfully");
        m_isAudioRunning = true;
        return true;
    }

    Log::error("Failed to start audio stream");
    return false;
}

void AestraAudioController::stopStream() {
    if (m_audioManager) m_audioManager->stopStream();
    // stopStream() joins the health-monitor thread but not necessarily the
    // device callback thread; a callback can still be mid-block here. The
    // engine's bounded depth wait handles that: it reclaims retired
    // compensation rings only once it has PROVEN no renderGraph is in flight.
    // Their ack counters cannot advance without a live callback.
    if (m_audioEngine) {
        m_audioEngine->reclaimRetiredCompensationWhenStopped();
    }
    m_isAudioRunning = false;
    m_rtTrackManager.store(nullptr, std::memory_order_release);
    m_rtPreviewEngine.store(nullptr, std::memory_order_release);
    m_rtContent.store(nullptr, std::memory_order_release);
}

void AestraAudioController::closeStream() {
    waitForDeferredOpen(); // never close under an open still in flight
    if (m_audioManager) m_audioManager->closeStream();
    m_isAudioRunning = false; // or the next startStream() does nothing: "Test sound" ended in silence
    m_rtTrackManager.store(nullptr, std::memory_order_release);
    m_rtPreviewEngine.store(nullptr, std::memory_order_release);
    m_rtContent.store(nullptr, std::memory_order_release);
}

bool AestraAudioController::setBufferSize(uint32_t bufferSize) {
    if (!m_initialized || !m_audioManager) {
        return false;
    }

    if (bufferSize == m_streamConfig.bufferSize) {
        return true;
    }

    // Update device (this will reopen the stream). The manager's pre-restart
    // config hook (#731) applies the actual granted config to the engine and
    // updates m_streamConfig inside the reopen transaction, while the callback
    // is stopped — so no engine reconfiguration happens here anymore.
    if (!m_audioManager->setBufferSize(bufferSize)) {
        return false;
    }

    return true;
}

int AestraAudioController::audioCallback(float* outputBuffer, const float* inputBuffer,
                         uint32_t nFrames, double streamTime, void* userData) {
    // B-005: Mark this as audio thread for constraint checking.
    // Uses the canonical RT flag (RealtimeThreadGuard.h); nests cleanly with the
    // inner ScopedRealtimeAudioThread inside AudioEngine::processBlock.
    Aestra::Audio::ScopedRealtimeAudioThread audioThreadGuard;

    AestraAudioController* controller = static_cast<AestraAudioController*>(userData);
    if (!controller || !outputBuffer) return 1;

    Aestra::Audio::RT::initAudioThread();
    const uint64_t cbStartCycles = Aestra::Audio::RT::readCycleCounter();

    double actualRate = static_cast<double>(controller->m_streamConfig.sampleRate);
    if (actualRate <= 0.0) actualRate = 48000.0;

    if (controller->m_audioEngine) {
        controller->m_audioEngine->processBlock(outputBuffer, inputBuffer, nFrames, streamTime);
    } else {
        const uint32_t outCh = std::max<uint32_t>(1, controller->m_streamConfig.numOutputChannels);
        std::fill(outputBuffer, outputBuffer + static_cast<size_t>(nFrames) * outCh, 0.0f);
    }

    auto* trackManager = controller->m_rtTrackManager.load(std::memory_order_acquire);
    if (inputBuffer && trackManager) {
        trackManager->mixInputMonitoring(inputBuffer, outputBuffer, nFrames, controller->m_streamConfig.numOutputChannels);
    }

    auto* previewEngine = controller->m_rtPreviewEngine.load(std::memory_order_acquire);
    if (previewEngine) {
        previewEngine->processRealtime(outputBuffer, nFrames, controller->m_streamConfig.numOutputChannels);
    }

    if (controller->m_audioEngine) {
        controller->m_audioEngine->captureWaveformHistory(outputBuffer, nFrames);
    }

    const uint64_t cbEndCycles = Aestra::Audio::RT::readCycleCounter();
    if (controller->m_audioEngine && cbEndCycles > cbStartCycles) {
        auto& tel = controller->m_audioEngine->telemetry();
        const uint64_t hz = tel.cycleHz.load(std::memory_order_relaxed);
        if (hz > 0) {
            const uint64_t deltaCycles = cbEndCycles - cbStartCycles;
            const uint64_t ns = (deltaCycles * 1000000000ull) / hz;
            // Consolidated deadline accounting: last/max/avg duration, budget
            // context, and over-budget counting (AudioTelemetry).
            tel.recordCallbackDuration(ns, nFrames, static_cast<uint32_t>(actualRate));
        } else {
            tel.lastBufferFrames.store(nFrames, std::memory_order_relaxed);
            tel.lastSampleRate.store(static_cast<uint32_t>(actualRate), std::memory_order_relaxed);
        }
    }

    return 0;
}
