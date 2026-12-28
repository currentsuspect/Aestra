// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AudioDeviceManager.h"

#include "AestraLog.h"

#include <algorithm>
#include <chrono>
#include <iostream>
#include <thread>
#include <tuple>
#include <utility>

// Synchronization policy for this file (#391):
//   m_mutex guards all non-atomic manager state. Public methods lock and delegate
//   to *Locked() helpers (which assume the lock is held and compose without
//   re-locking). The health-monitor thread is only started/stopped (joined) at the
//   public boundary, never under the lock. The driver-mode-change callback is
//   captured under the lock and fired only after it is released. See the header
//   for the full policy and the invariants it maintains.

namespace Aestra {
namespace Audio {

AudioDeviceManager::AudioDeviceManager()
    : m_currentCallback(nullptr), m_currentUserData(nullptr), m_initialized(false), m_wasRunning(false) {}

AudioDeviceManager::~AudioDeviceManager() {
    shutdown();
}

void AudioDeviceManager::addDriver(std::unique_ptr<IAudioDriver> driver) {
    if (driver) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_drivers.push_back(std::move(driver));
    }
}

bool AudioDeviceManager::initialize(bool registerPlatformDrivers) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_initialized) {
            return true;
        }
    }

    AESTRA_LOG_INFO("AestraAudio multi-tier driver system initializing...");

    try {
        // Register platform-specific drivers (Dependency Injection Point).
        // NOT under m_mutex: RegisterPlatformDrivers calls back into addDriver(),
        // which locks per push. Startup is single-threaded, so no other thread is
        // racing this; we then lock briefly to publish the initialized state.
        // Tests pass registerPlatformDrivers=false to run against only the drivers
        // they injected via addDriver() (no real hardware).
        if (registerPlatformDrivers) {
            {
                // A new registration attempt starts with a clean slate: a cause (and the fallback reason built
                // from it) left by an earlier initialize()/shutdown() must not be reported for this one. Cleared
                // briefly under the lock; registration itself runs unlocked because it calls back into addDriver().
                std::lock_guard<std::mutex> lock(m_mutex);
                m_driverRegistrationFailure.clear();
                m_fallbackReason.clear();
            }
            AESTRA_LOG_DEBUG("RegisterPlatformDrivers about to be called");
            RegisterPlatformDrivers(*this);
        }

        std::lock_guard<std::mutex> lock(m_mutex);
        AESTRA_LOG_DEBUG("RegisterPlatformDrivers returned, drivers count: " + std::to_string(m_drivers.size()));

        if (m_drivers.empty()) {
            AESTRA_LOG_WARNING("No audio drivers available");
        } else {
            for (const auto& driver : m_drivers) {
                AESTRA_LOG_DEBUG(std::string(driver->isAvailable() ? "✓ " : "✗ ") + driver->getDisplayName() +
                                 (driver->isAvailable() ? " available" : " unavailable"));
            }
        }

        m_initialized = true;
        AESTRA_LOG_INFO("Audio system initialized and ready");
        return true;

    } catch (const std::exception& e) {
        AESTRA_LOG_ERROR(std::string("AudioDeviceManager::initialize exception: ") + e.what());
        return false;
    }
}

void AudioDeviceManager::shutdown() {
    // Join the health monitor before taking the lock: the monitor thread acquires
    // m_mutex in checkDriverHealth, so joining it under the lock would deadlock
    // (#391 constraint 5). After this returns the monitor is not running.
    stopHealthMonitor();

    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_initialized) {
        return;
    }
    closeStreamLocked();
    m_drivers.clear();
    m_activeDriver = nullptr;
    m_idDriver = nullptr;
    m_initialized = false;
    AESTRA_LOG_DEBUG("Audio system shutdown complete");
}

// ---------------------------------------------------------------------------
// Device enumeration
// ---------------------------------------------------------------------------

bool AudioDeviceManager::onSafetyDriverLocked() const {
    return m_activeDriver && m_activeDriver->getDriverType() == AudioDriverType::DUMMY;
}

void AudioDeviceManager::captureSoundIsBackLocked(PendingModeChange& outPending) {
    if (!isStreamRunningLocked() || onSafetyDriverLocked()) {
        return;
    }
    m_fallbackReason.clear();
    outPending.valid = static_cast<bool>(m_driverModeChangeCallback);
    outPending.preferred = m_preferredDriverType;
    outPending.actual = m_activeDriver->getDriverType();
    outPending.reason = "Audio device chosen";
}

std::vector<IAudioDriver*> AudioDeviceManager::driversInOrderLocked() const {
    std::vector<IAudioDriver*> order;
    for (const auto& driver : m_drivers) {
        if (driver) order.push_back(driver.get());
    }
    if (m_driverChosen) {
        const auto turn = [this](const IAudioDriver* driver) {
            if (driver->getDriverType() == m_preferredDriverType) return 0;
            // Exclusive was refused: the same device shared is nearer to it than ASIO.
            const bool shared = driver->getDriverType() == AudioDriverType::WASAPI_SHARED;
            return shared && m_preferredDriverType == AudioDriverType::WASAPI_EXCLUSIVE ? 1 : 2;
        };
        std::stable_sort(order.begin(), order.end(),
                         [&turn](const IAudioDriver* a, const IAudioDriver* b) { return turn(a) < turn(b); });
    }
    return order;
}

std::vector<AudioDeviceInfo> AudioDeviceManager::getDevicesLocked() const {
    if (!m_initialized) {
        return {};
    }
    // Prefer the active driver; otherwise the first available one, matching the
    // historical priority (active -> exclusive -> shared -> rtaudio by reg order).
    if (m_activeDriver && !onSafetyDriverLocked()) {
        return m_activeDriver->getDevices();
    }
    const auto playable = [](const std::vector<AudioDeviceInfo>& devices) {
        return std::any_of(devices.begin(), devices.end(), [](const AudioDeviceInfo& d) { return d.maxOutputChannels > 0; });
    };
    // Between closing a stream and opening it again: the driver the device number came from, or the number would be
    // looked up in another driver's list.
    if (m_idDriver && m_idDriver->isAvailable()) {
        if (auto devices = m_idDriver->getDevices(); playable(devices)) {
            return devices;
        }
    }
    // Nothing is open yet, or only the silent safety driver, whose one made-up output is no use to anybody: list what
    // could be heard. The first driver is not enough: on Windows that is ASIO, which says it is available on every PC
    // and has no devices on one without an ASIO driver, so Aestra started with no sound there (beta report, 27 Dec 2026).
    for (IAudioDriver* driver : driversInOrderLocked()) {
        if (driver->getDriverType() == AudioDriverType::DUMMY || !driver->isAvailable()) {
            continue;
        }
        auto devices = driver->getDevices();
        if (playable(devices)) {
            return devices;
        }
    }
    if (m_activeDriver) {
        return m_activeDriver->getDevices();
    }
    for (const auto& driver : m_drivers) {
        if (driver && driver->isAvailable()) {
            return driver->getDevices();
        }
    }
    return {};
}

std::vector<AudioDeviceInfo> AudioDeviceManager::getDevices() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return getDevicesLocked();
}

AudioDeviceInfo AudioDeviceManager::getDefaultOutputDevice() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto devices = getDevicesLocked();
    for (const auto& device : devices) {
        if (device.maxOutputChannels > 0 && device.isDefaultOutput) {
            return device;
        }
    }
    for (const auto& device : devices) {
        if (device.maxOutputChannels > 0) {
            return device;
        }
    }
    return {};
}

AudioDeviceInfo AudioDeviceManager::getDefaultInputDevice() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto devices = getDevicesLocked();
    for (const auto& device : devices) {
        if (device.maxInputChannels > 0 && device.isDefaultInput) {
            return device;
        }
    }
    for (const auto& device : devices) {
        if (device.maxInputChannels > 0) {
            return device;
        }
    }
    return {};
}

// ---------------------------------------------------------------------------
// Stream open/close/start/stop
// ---------------------------------------------------------------------------

bool AudioDeviceManager::tryDriver(IAudioDriver* driver, const AudioStreamConfig& config, AudioCallback callback,
                                   void* userData) {
    if (!driver || !driver->isAvailable()) {
        return false;
    }

    AESTRA_LOG_DEBUG("Trying " + driver->getDisplayName() + "...");

    if (driver->openStream(config, callback, userData)) {
        AESTRA_LOG_DEBUG(driver->getDisplayName() + " opened successfully");
        double lat = driver->getStreamLatency();
        AESTRA_LOG_DEBUG("  Latency: " + std::to_string(lat * 1000.0) + "ms");
        m_activeDriver = driver;
        return true;
    }

    Aestra::Log::warning(driver->getDisplayName() + " failed: " + driver->getErrorMessage());
    return false;
}

namespace {
/// The number of the output called @p name in @p devices, @p id when that is still the one; the default output when it is
/// not listed.
uint32_t outputNumber(const std::vector<AudioDeviceInfo>& devices, uint32_t id, const std::string& name) {
    const auto plain = [](std::string text) { // the exclusive driver's names say so
        const std::string suffix = " (Exclusive)";
        if (text.size() > suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0)
            text.resize(text.size() - suffix.size());
        return text;
    };
    const AudioDeviceInfo* same = nullptr;
    const AudioDeviceInfo* standard = nullptr;
    for (const auto& device : devices) {
        if (device.maxOutputChannels == 0) continue;
        const bool named = plain(device.name) == plain(name);
        if (named && device.id == id) return id; // two devices can have one name
        if (named && !same) same = &device;
        if (device.isDefaultOutput && !standard) standard = &device;
    }
    return same ? same->id : standard ? standard->id : id;
}

std::string outputName(const std::vector<AudioDeviceInfo>& devices, uint32_t id) {
    for (const auto& device : devices) {
        if (device.id == id) return device.name;
    }
    return {};
}

constexpr uint32_t kMostInputs = 32; ///< as many as Aestra opens at the start

/// Gives @p config an input from @p devices, one driver's list: the one called @p name when it has it under the same
/// number, else one with that name, else its default input, else none. @p wanted is how many channels were asked for at first.
void fitInput(const std::vector<AudioDeviceInfo>& devices, const std::string& name, uint32_t wanted, AudioStreamConfig& config) {
    wanted = std::max(wanted, config.numInputChannels);
    if (wanted == 0) return;
    const uint32_t current = config.inputDeviceId != 0 ? config.inputDeviceId : config.deviceId;
    const AudioDeviceInfo* input = nullptr;
    for (const auto& device : devices) {
        if (device.maxInputChannels == 0) continue;
        if (config.numInputChannels > 0 && device.id == current && device.name == name) {
            config.numInputChannels = std::min(wanted, device.maxInputChannels); // the same input
            return;
        }
        const auto fit = [&name](const AudioDeviceInfo& d) { return d.name == name ? 2 : d.isDefaultInput ? 1 : 0; };
        if (!input || fit(device) > fit(*input)) input = &device;
    }
    config.numInputChannels = input ? std::min(wanted, input->maxInputChannels) : 0;
    if (input) config.inputDeviceId = input->id;
}
} // namespace

uint32_t AudioDeviceManager::currentNumberLocked(const AudioStreamConfig& config) const {
    return config.outputName.empty() ? config.deviceId : outputNumber(getDevicesLocked(), config.deviceId, config.outputName);
}

bool AudioDeviceManager::openStreamLocked(const AudioStreamConfig& requested, AudioCallback callback, void* userData) {
    AudioStreamConfig config = requested; // a copy: it is usually m_currentConfig, which is written below
    config.deviceId = currentNumberLocked(requested);
    AESTRA_LOG_DEBUG("[AudioDeviceManager] openStream called. Rate: " + std::to_string(config.sampleRate) +
                     "Hz, Output Device: " + std::to_string(config.deviceId) +
                     ", Input Device: " + std::to_string(config.inputDeviceId));

    if (!m_initialized) {
        Aestra::Log::error("[AudioDeviceManager] openStream failed: Not initialized");
        return false;
    }

    if (!validateStreamConfigLocked(config)) {
        Aestra::Log::error("[AudioDeviceManager] openStream failed: Invalid stream configuration");
        return false;
    }

    // The user (or the app on their behalf) is opening a stream: that is a choice, and it
    // outranks any pending automatic return to the device that was lost (#650).
    m_restorePending = false;
    m_restoreSightings = 0;

    // A device id is one driver's; the others know the device by its name.
    const auto known = getDevicesLocked();
    if (config.outputName.empty()) config.outputName = outputName(known, config.deviceId);
    const std::string inputName = outputName(known, config.inputDeviceId != 0 ? config.inputDeviceId : config.deviceId);
    m_currentConfig = config;
    m_currentCallback = callback;
    m_currentUserData = userData;

    std::string firstFailureReason;
    bool firstAttempt = true;

    // The driver the user picked goes first. The order they were registered in starts with ASIO, so without this a PC with an
    // ASIO driver always played through it, whatever was picked (beta report, 28 Dec 2026).
    for (IAudioDriver* driver : driversInOrderLocked()) {
        AudioStreamConfig own = config;
        // The silent driver keeps the ids: they are how the real device is found again.
        if (driver->getDriverType() != AudioDriverType::DUMMY && driver->isAvailable()) {
            const auto devices = driver->getDevices();
            fitInput(devices, inputName, m_inputsWanted, own); // before the output's number changes: input 0 means "the output's"
            own.deviceId = outputNumber(devices, config.deviceId, config.outputName);
        }
        if (tryDriver(driver, own, callback, userData)) {
            m_currentConfig.deviceId = own.deviceId;
            m_currentConfig.inputDeviceId = own.inputDeviceId;
            m_currentConfig.numInputChannels = own.numInputChannels;
            if (!onSafetyDriverLocked()) m_idDriver = m_activeDriver;
            // Remember which device is really in use, so a later notice can name it (#650).
            if (m_activeDriver && m_activeDriver->getDriverType() != AudioDriverType::DUMMY) {
                const auto devices = m_activeDriver->getDevices();
                m_activeDeviceName = outputName(devices, own.deviceId);
                if (!m_activeDeviceName.empty()) m_currentConfig.outputName = m_activeDeviceName;
                m_activeInputName = own.numInputChannels == 0 ? std::string()
                                                              : outputName(devices, own.inputDeviceId != 0 ? own.inputDeviceId : own.deviceId);
            }
            if (m_activeDriver && m_activeDriver->getDriverType() != m_preferredDriverType) {
                if (m_fallbackReason.empty()) {
                    m_fallbackReason = "Preferred driver (" + std::string(DriverTypeToString(m_preferredDriverType)) +
                                       ") was unavailable, fell back to " + m_activeDriver->getDisplayName();
                    if (!m_driverRegistrationFailure.empty()) {
                        m_fallbackReason += ": " + m_driverRegistrationFailure;
                    }
                }
            }
            return true;
        }
        if (firstAttempt) {
            firstFailureReason = driver->getErrorMessage();
            firstAttempt = false;
        }
    }

    if (!firstAttempt && !firstFailureReason.empty()) {
        m_fallbackReason = "All drivers failed. Preferred (" + std::string(DriverTypeToString(m_preferredDriverType)) +
                           ") error: " + firstFailureReason;
    }

    Aestra::Log::error("[AudioDeviceManager] All drivers failed to open stream!");
    return false;
}

bool AudioDeviceManager::openStream(const AudioStreamConfig& config, AudioCallback callback, void* userData) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_inputsWanted = config.numInputChannels;
    return openStreamLocked(config, callback, userData);
}

bool AudioDeviceManager::isActiveStreamStalledLocked() const {
    if (!m_activeDriver || !m_healthTrackingInitialized || m_activeDriver->getDriverType() == AudioDriverType::DUMMY ||
        !m_activeDriver->isStreamRunning()) {
        return false;
    }
    if (m_activeDriver->getStatistics().callbackCount != m_healthLastCallbackCount) {
        return false;
    }
    const auto quiet = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() -
                                                                             m_healthLastUpdateTime)
                           .count();
    return quiet > kStallMs;
}

bool AudioDeviceManager::isActiveStreamStalled() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return isActiveStreamStalledLocked();
}

void AudioDeviceManager::closeStreamLocked() {
    if (m_activeDriver) {
        // A wedged backend can hold the lock its own stop needs (PulseAudio
        // blocked in pa_simple_write after its device vanished): stopping it
        // here would hold m_mutex forever, and every caller — the Settings
        // page included — would freeze behind it. Abandon it instead.
        if (isActiveStreamStalledLocked()) {
            AESTRA_LOG_WARNING("[AudioDeviceManager] Active stream is stalled; abandoning it instead of stopping");
            m_activeDriver->abandonStream();
        } else {
            m_activeDriver->closeStream();
        }
        m_activeDriver = nullptr;
    }
    // Deliberately preserve m_currentCallback/m_currentUserData for reopening.
}

void AudioDeviceManager::closeStream() {
    stopHealthMonitor(); // lock-free join before locking (#391 constraint 5)
    std::lock_guard<std::mutex> lock(m_mutex);
    closeStreamLocked();
}

bool AudioDeviceManager::startStreamLocked() {
    if (!m_activeDriver) {
        return false;
    }
    bool ok = m_activeDriver->startStream();
    if (ok) {
        // Liveness is judged per stream: a new stream starts with no history,
        // so the previous stream's last callback count cannot mark it stalled.
        m_healthTrackingInitialized = false;
        uint32_t actualRate = m_activeDriver->getStreamSampleRate();
        AESTRA_LOG_DEBUG(std::string("Active driver stream started: requested ") +
                         std::to_string(m_currentConfig.sampleRate) + " Hz, actual " +
                         std::to_string(actualRate) + " Hz, buffer " +
                         std::to_string(m_currentConfig.bufferSize) + " frames");
    }
    return ok;
}

bool AudioDeviceManager::startStream() {
    bool ok;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        ok = startStreamLocked();
    }
    // Start the monitor outside the lock — it spawns a thread that will acquire
    // m_mutex in checkDriverHealth; keeping the start off the lock avoids any
    // ordering surprise and matches how it must be stopped (#391).
    if (ok) {
        startHealthMonitorIfStopped();
    }
    return ok;
}

void AudioDeviceManager::stopStreamLocked() {
    if (m_activeDriver) {
        if (isActiveStreamStalledLocked()) {
            // See closeStreamLocked(). The stream is gone afterwards, which is
            // what a stop of a wedged stream can honestly deliver.
            AESTRA_LOG_WARNING("[AudioDeviceManager] Active stream is stalled; abandoning it instead of stopping");
            m_activeDriver->abandonStream();
        } else {
            m_activeDriver->stopStream();
        }
    }
}

void AudioDeviceManager::stopStream() {
    stopHealthMonitor(); // lock-free join before locking (#391 constraint 5)
    std::lock_guard<std::mutex> lock(m_mutex);
    stopStreamLocked();
}

bool AudioDeviceManager::isStreamRunningLocked() const {
    return m_activeDriver ? m_activeDriver->isStreamRunning() : false;
}

bool AudioDeviceManager::isStreamRunning() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return isStreamRunningLocked();
}

double AudioDeviceManager::getStreamLatency() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_activeDriver ? m_activeDriver->getStreamLatency() : 0.0;
}

uint32_t AudioDeviceManager::getStreamSampleRate() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_activeDriver ? m_activeDriver->getStreamSampleRate() : 0;
}

uint32_t AudioDeviceManager::getStreamBufferSize() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_activeDriver ? m_activeDriver->getStreamBufferSize() : 0;
}

void AudioDeviceManager::getLatencyCompensationValues(double& inputLatencyMs, double& outputLatencyMs) const {
    std::lock_guard<std::mutex> lock(m_mutex);

    const double baseLatencyMs = (m_activeDriver ? m_activeDriver->getStreamLatency() : 0.0) * 1000.0;

    // For recording we compensate for input latency (mic->buffer) and output
    // latency (buffer->monitoring). Assume symmetric when an input is present.
    if (m_currentConfig.numInputChannels > 0) {
        inputLatencyMs = baseLatencyMs;
        outputLatencyMs = baseLatencyMs;
    } else {
        inputLatencyMs = 0.0;
        outputLatencyMs = baseLatencyMs;
    }
    // Intentionally does NOT write back into m_currentConfig: a logically const
    // getter must not mutate shared state (the previous const_cast was removed,
    // #391). The values are returned purely through the out-parameters.
}

AudioStreamConfig AudioDeviceManager::getCurrentConfig() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_currentConfig; // value snapshot (#391 invariant 1)
}

// ---------------------------------------------------------------------------
// Reconfiguration transactions
//
// Each of these is a single locked transaction: capture running state, stop and
// close, apply the new config, and — on failure — roll back to the previous
// working configuration before returning. The health monitor is joined up front
// (outside the lock) and restarted afterward if a stream ends up running, so a
// transition is never observable half-complete and never deadlocks on the join.
// ---------------------------------------------------------------------------

bool AudioDeviceManager::switchDevice(uint32_t deviceId) {
    stopHealthMonitor();
    bool result;
    PendingModeChange pending;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const bool wasSilent = onSafetyDriverLocked();
        const std::string name = outputName(getDevicesLocked(), deviceId);
        if (!m_initialized) {
            result = false;
        } else if (m_currentConfig.deviceId == deviceId && m_currentConfig.outputName == name && !wasSilent) {
            result = true;
        } else if (!validateDeviceConfigLocked(deviceId, m_currentConfig.sampleRate)) {
            result = false;
        } else {
            const auto playedOn = std::make_pair(m_currentConfig, m_idDriver);
            m_wasRunning = isStreamRunningLocked();
            if (m_wasRunning) {
                stopStreamLocked();
            }
            closeStreamLocked();

            m_currentConfig.deviceId = deviceId;
            m_currentConfig.outputName = name;
            const auto picked = std::make_tuple(m_preferredDriverType, m_driverChosen, m_fallbackReason);
            const bool endsNoSound = m_preferredDriverType == AudioDriverType::DUMMY;
            if (endsNoSound) { // picking an output ends "No sound", on the driver that listed it
                m_driverChosen = m_idDriver != nullptr;
                if (m_idDriver) m_preferredDriverType = m_idDriver->getDriverType();
                m_fallbackReason.clear();
            }
            if (!openStreamLocked(m_currentConfig, m_currentCallback, m_currentUserData)) {
                // Roll back to the previous device so we do not leave a dead stream.
                std::tie(m_currentConfig, m_idDriver) = playedOn;
                std::tie(m_preferredDriverType, m_driverChosen, m_fallbackReason) = picked;
                if (openStreamLocked(m_currentConfig, m_currentCallback, m_currentUserData) && m_wasRunning) {
                    startStreamLocked();
                }
                result = false;
            } else if (!firePreRestartConfigCallbackLocked()) {
                // Callback rejected the configuration; roll back.
                closeStreamLocked();
                std::tie(m_currentConfig, m_idDriver) = playedOn;
                std::tie(m_preferredDriverType, m_driverChosen, m_fallbackReason) = picked;
                if (openStreamLocked(m_currentConfig, m_currentCallback, m_currentUserData) && m_wasRunning) {
                    startStreamLocked();
                }
                result = false;
            } else {
                if (endsNoSound && !m_driverChosen) { // no driver to go back to: the one that opened is the pick
                    m_preferredDriverType = m_activeDriver->getDriverType();
                    m_fallbackReason.clear();
                }
                result = (!m_wasRunning) || startStreamLocked();
            }
        }
        if (wasSilent) {
            captureSoundIsBackLocked(pending);
        }
    }
    fireModeChange(pending);
    if (isStreamRunning()) {
        startHealthMonitorIfStopped();
    }
    return result;
}

bool AudioDeviceManager::switchInputDevice(uint32_t deviceId) {
    stopHealthMonitor();
    bool result;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_initialized) {
            result = false;
        } else if (m_currentConfig.inputDeviceId == deviceId) {
            result = true;
        } else {
            const auto devices = getDevicesLocked();
            const auto it = std::find_if(devices.begin(), devices.end(), [deviceId](const AudioDeviceInfo& device) {
                return device.id == deviceId;
            });
            if (it == devices.end() || it->maxInputChannels == 0) {
                result = false;
            } else {
                const auto playedOn = std::make_pair(m_currentConfig, m_idDriver);
                m_wasRunning = isStreamRunningLocked();
                if (m_wasRunning) {
                    stopStreamLocked();
                }
                closeStreamLocked();

                m_currentConfig.inputDeviceId = deviceId;
                if (m_currentConfig.numInputChannels > it->maxInputChannels) {
                    m_currentConfig.numInputChannels = it->maxInputChannels;
                }

                if (!openStreamLocked(m_currentConfig, m_currentCallback, m_currentUserData)) {
                    std::tie(m_currentConfig, m_idDriver) = playedOn;
                    if (openStreamLocked(m_currentConfig, m_currentCallback, m_currentUserData) && m_wasRunning) {
                        startStreamLocked();
                    }
                    result = false;
                } else if (!firePreRestartConfigCallbackLocked()) {
                    // Callback rejected the configuration; roll back.
                    closeStreamLocked();
                    std::tie(m_currentConfig, m_idDriver) = playedOn;
                    if (openStreamLocked(m_currentConfig, m_currentCallback, m_currentUserData) && m_wasRunning) {
                        startStreamLocked();
                    }
                    result = false;
                } else {
                    result = (!m_wasRunning) || startStreamLocked();
                }
            }
        }
    }
    if (isStreamRunning()) {
        startHealthMonitorIfStopped();
    }
    return result;
}

bool AudioDeviceManager::setSampleRate(uint32_t sampleRate) {
    AESTRA_LOG_DEBUG("Request to set sample rate to: " + std::to_string(sampleRate));
    stopHealthMonitor();
    bool result;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_initialized) {
            AESTRA_LOG_ERROR("setSampleRate failed: Not initialized");
            result = false;
        } else if (m_currentConfig.sampleRate == sampleRate) {
            AESTRA_LOG_DEBUG("Sample rate unchanged (" + std::to_string(sampleRate) + " Hz), skipping reopen");
            result = true;
        } else if (sampleRate != 44100 && sampleRate != 48000 && sampleRate != 88200 && sampleRate != 96000 &&
                   sampleRate != 176400 && sampleRate != 192000) {
            Aestra::Log::error("[AudioDeviceManager] setSampleRate failed: Invalid rate " + std::to_string(sampleRate));
            result = false;
        } else if (!validateDeviceConfigLocked(currentNumberLocked(m_currentConfig), sampleRate)) {
            result = false;
        } else {
            const uint32_t previousSampleRate = m_currentConfig.sampleRate;
            const auto playedOn = std::make_pair(m_currentConfig, m_idDriver);
            m_wasRunning = isStreamRunningLocked();
            if (m_wasRunning) {
                stopStreamLocked();
            }
            closeStreamLocked();

            // Give the device time to fully release (avoids AUDCLNT_E_DEVICE_IN_USE).
            std::this_thread::sleep_for(std::chrono::milliseconds(100));

                m_currentConfig.sampleRate = sampleRate;
            if (!openStreamLocked(m_currentConfig, m_currentCallback, m_currentUserData)) {
                Aestra::Log::error("[AudioDeviceManager] Failed to reopen stream with sample rate " +
                                   std::to_string(sampleRate) + ", rolling back to " +
                                   std::to_string(previousSampleRate));
                std::tie(m_currentConfig, m_idDriver) = playedOn;
                if (!openStreamLocked(m_currentConfig, m_currentCallback, m_currentUserData)) {
                    Aestra::Log::error("[AudioDeviceManager] CRITICAL: Failed to restore previous sample rate!");
                } else if (m_wasRunning) {
                    startStreamLocked();
                }
                result = false;
            } else if (!firePreRestartConfigCallbackLocked()) {
                // Callback rejected the configuration; roll back.
                Aestra::Log::error("[AudioDeviceManager] Pre-restart callback rejected sample rate " +
                                   std::to_string(sampleRate) + ", rolling back to " +
                                   std::to_string(previousSampleRate));
                closeStreamLocked();
                std::tie(m_currentConfig, m_idDriver) = playedOn;
                if (!openStreamLocked(m_currentConfig, m_currentCallback, m_currentUserData)) {
                    Aestra::Log::error("[AudioDeviceManager] CRITICAL: Failed to restore previous sample rate!");
                } else if (m_wasRunning) {
                    startStreamLocked();
                }
                result = false;
            } else {
                result = (!m_wasRunning) || startStreamLocked();
            }
        }
    }
    if (isStreamRunning()) {
        startHealthMonitorIfStopped();
    }
    return result;
}

bool AudioDeviceManager::setBufferSize(uint32_t bufferSize) {
    stopHealthMonitor();
    bool result;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_initialized) {
            result = false;
        } else if (m_currentConfig.bufferSize == bufferSize) {
            AESTRA_LOG_DEBUG("Buffer size unchanged (" + std::to_string(bufferSize) + "), skipping reopen");
            result = true;
        } else if (bufferSize < 64 || bufferSize > 8192) {
            result = false;
        } else {
            const uint32_t previousBufferSize = m_currentConfig.bufferSize;
            const auto playedOn = std::make_pair(m_currentConfig, m_idDriver);
            m_wasRunning = isStreamRunningLocked();
            if (m_wasRunning) {
                stopStreamLocked();
            }
            closeStreamLocked();

            m_currentConfig.bufferSize = bufferSize;
            if (!openStreamLocked(m_currentConfig, m_currentCallback, m_currentUserData)) {
                AESTRA_LOG_ERROR("[AudioDeviceManager] Failed to reopen stream with buffer size " +
                                 std::to_string(bufferSize) + ", rolling back to " +
                                 std::to_string(previousBufferSize));
                std::tie(m_currentConfig, m_idDriver) = playedOn;
                if (!openStreamLocked(m_currentConfig, m_currentCallback, m_currentUserData)) {
                    AESTRA_LOG_ERROR("[AudioDeviceManager] CRITICAL: Failed to restore previous buffer size!");
                } else if (m_wasRunning) {
                    startStreamLocked();
                }
                result = false;
            } else if (!firePreRestartConfigCallbackLocked()) {
                // Callback rejected the configuration; roll back.
                AESTRA_LOG_ERROR("[AudioDeviceManager] Pre-restart callback rejected buffer size " +
                                 std::to_string(bufferSize) + ", rolling back to " +
                                 std::to_string(previousBufferSize));
                closeStreamLocked();
                std::tie(m_currentConfig, m_idDriver) = playedOn;
                if (!openStreamLocked(m_currentConfig, m_currentCallback, m_currentUserData)) {
                    AESTRA_LOG_ERROR("[AudioDeviceManager] CRITICAL: Failed to restore previous buffer size!");
                } else if (m_wasRunning) {
                    startStreamLocked();
                }
                result = false;
            } else {
                result = (!m_wasRunning) || startStreamLocked();
            }
        }
    }
    if (isStreamRunning()) {
        startHealthMonitorIfStopped();
    }
    return result;
}

void AudioDeviceManager::setPreRestartConfigCallback(std::function<bool(const AudioStreamConfig&)> callback) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_preRestartConfigCallback = std::move(callback);
}

bool AudioDeviceManager::firePreRestartConfigCallbackLocked() {
    if (!m_preRestartConfigCallback || !m_activeDriver) {
        return true; // No callback registered: accept by default
    }
    // Apply the ACTUAL granted config (post-backend), not the request: drivers
    // may deliver different sizes than asked for. Fall back to the request when
    // a driver reports no value. Caller holds m_mutex; the callback must not
    // re-enter the manager (documented on setPreRestartConfigCallback).
    AudioStreamConfig actual = m_currentConfig;
    const uint32_t actualBuffer = m_activeDriver->getStreamBufferSize();
    const uint32_t actualRate = m_activeDriver->getStreamSampleRate();
    if (actualBuffer != 0) {
        actual.bufferSize = actualBuffer;
    }
    if (actualRate != 0) {
        actual.sampleRate = actualRate;
    }
    try {
        return m_preRestartConfigCallback(actual);
    } catch (const std::exception& e) {
        AESTRA_LOG_ERROR(std::string("[AudioDeviceManager] Pre-restart config callback threw: ") + e.what());
        return false; // Reject on exception
    } catch (...) {
        AESTRA_LOG_ERROR("[AudioDeviceManager] Pre-restart config callback threw unknown exception");
        return false;
    }
}

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

bool AudioDeviceManager::validateDeviceConfigLocked(uint32_t deviceId, uint32_t sampleRate) const {
    if (!m_initialized) {
        Aestra::Log::error("[AudioDeviceManager] validateDeviceConfig failed: Not initialized");
        return false;
    }

    const auto devices = getDevicesLocked();
    for (const auto& device : devices) {
        if (device.id == deviceId) {
            if (device.maxOutputChannels == 0) {
                Aestra::Log::error("[AudioDeviceManager] validateDeviceConfig failed: Device has 0 output channels");
                return false;
            }
            for (uint32_t supportedRate : device.supportedSampleRates) {
                if (supportedRate == sampleRate) {
                    return true;
                }
            }
            // Some drivers report empty/incorrect supported lists during enumeration
            // but work when actually opened. Warn but allow; openStream is final judge.
            Aestra::Log::warning("[AudioDeviceManager] Sample rate " + std::to_string(sampleRate) +
                                 " not in supported list (Driver Issue?), attempting anyway...");
            return true;
        }
    }

    Aestra::Log::error("[AudioDeviceManager] validateDeviceConfig failed: Device ID " + std::to_string(deviceId) +
                       " not found");
    return false;
}

bool AudioDeviceManager::validateDeviceConfig(uint32_t deviceId, uint32_t sampleRate) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return validateDeviceConfigLocked(deviceId, sampleRate);
}

bool AudioDeviceManager::validateStreamConfigLocked(const AudioStreamConfig& config) const {
    if (!validateDeviceConfigLocked(config.deviceId, config.sampleRate)) {
        return false;
    }

    if (config.numInputChannels == 0) {
        return true;
    }

    const auto devices = getDevicesLocked();
    const uint32_t inputDeviceId = (config.inputDeviceId != 0) ? config.inputDeviceId : config.deviceId;
    for (const auto& device : devices) {
        if (device.id != inputDeviceId) {
            continue;
        }
        if (device.maxInputChannels == 0) {
            Aestra::Log::error("[AudioDeviceManager] validateStreamConfig failed: Input device has 0 input channels");
            return false;
        }
        if (config.numInputChannels > device.maxInputChannels) {
            Aestra::Log::error(
                "[AudioDeviceManager] validateStreamConfig failed: Requested input channels exceed device capacity");
            return false;
        }
        return true;
    }

    Aestra::Log::error("[AudioDeviceManager] validateStreamConfig failed: Input device ID " +
                       std::to_string(inputDeviceId) + " not found");
    return false;
}

// ---------------------------------------------------------------------------
// Driver type / statistics
// ---------------------------------------------------------------------------

AudioDriverType AudioDeviceManager::getActiveDriverType() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_activeDriver ? m_activeDriver->getDriverType() : AudioDriverType::UNKNOWN;
}

std::string AudioDeviceManager::getActiveInputName() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_activeInputName;
}

std::string AudioDeviceManager::getActiveDriverName() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_activeDriver ? m_activeDriver->getDisplayName() : std::string();
}

DriverStatistics AudioDeviceManager::getDriverStatistics() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_activeDriver ? m_activeDriver->getStatistics() : DriverStatistics();
}

bool AudioDeviceManager::setPreferredDriverType(AudioDriverType type) {
    stopHealthMonitor();
    bool result;
    PendingModeChange pending;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        const bool wasSilent = onSafetyDriverLocked();
        if (!m_initialized) {
            AESTRA_LOG_ERROR("Cannot set driver type: not initialized");
            result = false;
        } else if (m_driverChosen && m_preferredDriverType == type &&
                   (!m_activeDriver || m_activeDriver->getDriverType() == type)) {
            result = true; // no-op; avoids redundant reopen during UI population
        } else {
            AESTRA_LOG_DEBUG("Changing driver type");
            m_preferredDriverType = type;
            m_driverChosen = true;
            m_inputsWanted = kMostInputs; // the driver before this one may have had none
            m_fallbackReason.clear(); // it was about the driver before this one

            if (m_activeDriver && m_currentCallback) {
                const bool wasRunning = isStreamRunningLocked();
                auto savedCallback = m_currentCallback;
                auto savedUserData = m_currentUserData;
                auto savedConfig = m_currentConfig;

                if (wasRunning) {
                    stopStreamLocked();
                }
                closeStreamLocked();
                // Give the device time to fully release: two drivers can want the same one.
                std::this_thread::sleep_for(std::chrono::milliseconds(100));

                if (!openStreamLocked(savedConfig, savedCallback, savedUserData)) {
                    AESTRA_LOG_ERROR("Failed to reopen stream with any driver");
                    result = false;
                } else if (!firePreRestartConfigCallbackLocked()) {
                    // Callback rejected the configuration; close the stream.
                    // No rollback here: changing driver type has no previous driver to restore.
                    AESTRA_LOG_ERROR("Pre-restart callback rejected driver type change");
                    closeStreamLocked();
                    result = false;
                } else {
                    if (wasRunning && !startStreamLocked()) {
                        AESTRA_LOG_ERROR("Failed to restart stream");
                        result = false;
                    } else {
                        result = true;
                    }
                }
            } else {
                result = true;
            }
        }
        if (wasSilent) {
            captureSoundIsBackLocked(pending);
        }
    }
    fireModeChange(pending);
    if (isStreamRunning()) {
        startHealthMonitorIfStopped();
    }
    return result;
}

bool AudioDeviceManager::isDriverTypeAvailable(AudioDriverType type) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_initialized) {
        return false;
    }
    for (const auto& driver : m_drivers) {
        if (driver->getDriverType() == type) {
            return driver->isAvailable();
        }
    }
    return false;
}

std::vector<AudioDriverType> AudioDeviceManager::getAvailableDriverTypes() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<AudioDriverType> types;
    for (const auto& driver : m_drivers) {
        if (driver && driver->isAvailable()) {
            types.push_back(driver->getDriverType());
        }
    }
    return types;
}

bool AudioDeviceManager::isUsingFallbackDriver() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_activeDriver) {
        return false;
    }
    return m_activeDriver->getDriverType() != m_preferredDriverType;
}

// ---------------------------------------------------------------------------
// Auto-buffer scaling + driver health
// ---------------------------------------------------------------------------

void AudioDeviceManager::setAutoBufferScaling(bool enable, uint32_t underrunsPerMinuteThreshold) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_autoBufferScalingEnabled = enable;
    m_underrunThreshold = underrunsPerMinuteThreshold;
    m_lastUnderrunCheck = std::chrono::steady_clock::now();
    m_lastUnderrunCount = 0;

    if (enable) {
        AESTRA_LOG_DEBUG("Auto-buffer scaling enabled, threshold: " + std::to_string(underrunsPerMinuteThreshold) +
                         " underruns/minute");
    }
}

void AudioDeviceManager::checkAndAutoScaleBuffer() {
    // Reconfigures the stream when underruns spike, so — like the other
    // transactions — it must not run while the health monitor might be joining or
    // reconfiguring. Callers must invoke this from the app/main loop, never from
    // the health-monitor thread. Join the monitor up front, work under the lock,
    // then fire any captured callback and restart the monitor outside the lock.
    stopHealthMonitor();

    PendingModeChange pending;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        checkDriverHealthLocked(pending);

        if (m_autoBufferScalingEnabled && m_activeDriver && isStreamRunningLocked()) {
            const auto now = std::chrono::steady_clock::now();
            const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - m_lastUnderrunCheck);
            if (elapsed.count() >= 60) {
                const DriverStatistics stats = m_activeDriver->getStatistics();
                const uint64_t newUnderruns = stats.underrunCount - m_lastUnderrunCount;

                if (newUnderruns >= m_underrunThreshold) {
                    const uint32_t currentBuffer = m_currentConfig.bufferSize;
                    uint32_t newBuffer = currentBuffer;
                    if (currentBuffer < 128) {
                        newBuffer = 128;
                    } else if (currentBuffer < 256) {
                        newBuffer = 256;
                    } else if (currentBuffer < 512) {
                        newBuffer = 512;
                    } else if (currentBuffer < 1024) {
                        newBuffer = 1024;
                    }

                    if (newBuffer != currentBuffer) {
                        const bool wasRunning = isStreamRunningLocked();
                        if (wasRunning) {
                            stopStreamLocked();
                        }
                        closeStreamLocked();
                        // Roll back like setBufferSize: on reopen failure, restore the
                        // previous size so m_currentConfig never advertises a buffer
                        // with no live stream behind it (CR review, #391 coherence).
                        const uint32_t previousBuffer = m_currentConfig.bufferSize;
                        m_currentConfig.bufferSize = newBuffer;
                        if (openStreamLocked(m_currentConfig, m_currentCallback, m_currentUserData)) {
                            if (wasRunning) {
                                startStreamLocked();
                            }
                        } else {
                            m_currentConfig.bufferSize = previousBuffer;
                            if (openStreamLocked(m_currentConfig, m_currentCallback, m_currentUserData) &&
                                wasRunning) {
                                startStreamLocked();
                            }
                        }
                    }
                }

                m_lastUnderrunCheck = now;
                m_lastUnderrunCount = stats.underrunCount;
            }
        }
    }
    fireModeChange(pending);
    if (isStreamRunning()) {
        startHealthMonitorIfStopped();
    }
}

bool AudioDeviceManager::switchToSafetyDriverLocked(PendingModeChange& outPending) {
    AESTRA_LOG_WARNING("Attempting emergency fallback to Dummy driver");

    IAudioDriver* dummy = nullptr;
    for (auto& driver : m_drivers) {
        if (driver->getDriverType() == AudioDriverType::DUMMY) {
            dummy = driver.get();
            break;
        }
    }
    if (!dummy) {
        AESTRA_LOG_ERROR("[AudioDeviceManager] Critical failure: no dummy driver available for fallback");
        return false;
    }

    if (m_activeDriver) {
        try {
            // Reached from the health monitor when the stream has stalled:
            // never wait on the wedged backend while holding m_mutex.
            if (isActiveStreamStalledLocked()) {
                m_activeDriver->abandonStream();
            } else {
                m_activeDriver->stopStream();
                m_activeDriver->closeStream();
            }
        } catch (const std::exception& e) {
            AESTRA_LOG_WARNING("Error closing audio driver: " + std::string(e.what()));
        }
        m_activeDriver = nullptr;
    }

    if (dummy->openStream(m_currentConfig, m_currentCallback, m_currentUserData)) {
        if (dummy->startStream()) {
            m_activeDriver = dummy;
            AESTRA_LOG_WARNING("Safety fallback ACTIVE — audio engine still running");
            // Capture the notification; the caller fires it after unlocking so the
            // callback can safely re-enter a manager getter (#391 constraint 6).
            outPending.valid = static_cast<bool>(m_driverModeChangeCallback);
            outPending.preferred = m_preferredDriverType;
            outPending.actual = AudioDriverType::DUMMY;
            outPending.reason = "Hardware stall/disconnect: fallback to safety driver";
            // Queryable afterwards too (status line, Muse), not just at the moment of the callback (#650).
            m_fallbackReason = outPending.reason;
            // Arm the automatic return (#650 stage 2). Anything the user opens or picks from here on disarms it.
            // A device that drops again soon after a restore is flapping: each repeat doubles the wait
            // before the next attempt, so it cannot churn the stream every few seconds.
            const auto armedAt = std::chrono::steady_clock::now();
            const bool justRestored = m_lastRestoreAt != std::chrono::steady_clock::time_point{} &&
                                      armedAt - m_lastRestoreAt < std::chrono::seconds(60);
            m_restoreFlaps = justRestored ? m_restoreFlaps + 1 : 0;
            m_restorePending = true;
            m_restoreSightings = 0;
            m_restoreFailures = 0;
            m_restoreNextProbe = armedAt + m_restoreInterval;
            return true;
        }
        // Opened but could not start: close it and leave no active driver rather
        // than a half-live dummy (CR review, #391 coherence). m_activeDriver stays
        // null (cleared above), so no silent driver change is reported.
        dummy->closeStream();
    }
    m_activeDriver = nullptr;
    return false;
}

// Automatic return to the user's real device after a safety fallback (#650 stage 2, FD-64).
//
// Runs on the health-monitor thread under m_mutex, like switchToSafetyDriverLocked. That is
// acceptable here because the only stream torn down is the dummy driver's (it cannot wedge);
// the real device is only opened, never stopped. If anything fails the dummy is reopened, so
// the engine always keeps a driver. The notification is captured and fired by the caller
// after the lock is released (#391 constraint 6).
bool AudioDeviceManager::tryRestoreLocked(PendingModeChange& outPending) {
    // Only while the safety driver is what is running, and nothing the user did since.
    if (!m_initialized || !m_restorePending || !m_activeDriver ||
        m_activeDriver->getDriverType() != AudioDriverType::DUMMY || !m_activeDriver->isStreamRunning()) {
        m_restoreSightings = 0;
        return false;
    }

    const auto now = std::chrono::steady_clock::now();
    if (m_restoreInterval.count() > 0 && now < m_restoreNextProbe) {
        return false; // gentle cadence; backs off after failed reopens
    }
    // Next probe: the interval, doubled for each failed reopen so far, capped at 30 s.
    constexpr auto kMaxBackoff = std::chrono::milliseconds(30000);
    auto wait = m_restoreInterval;
    for (int i = 0; i < m_restoreFailures + m_restoreFlaps && wait < kMaxBackoff; ++i) {
        wait *= 2;
    }
    m_restoreNextProbe = now + std::min(wait, kMaxBackoff);

    if (m_restoreGuard && !m_restoreGuard()) {
        m_restoreSightings = 0;
        return false; // e.g. a take is recording: not a safe moment to swap the stream
    }

    // Is the user's device listed again? Re-enumeration alone proves little, so the reopen below
    // is the real test; this only decides whether trying is worthwhile. Ids can shift when a
    // device is replugged, so a remembered name is matched when the id no longer fits.
    std::vector<std::pair<IAudioDriver*, uint32_t>> candidates; // every driver that lists it: the first can refuse to open
    for (IAudioDriver* driver : driversInOrderLocked()) {
        if (driver->getDriverType() == AudioDriverType::DUMMY || !driver->isAvailable()) {
            continue;
        }
        bool found = false;
        uint32_t id = 0;
        for (const auto& device : driver->getDevices()) {
            if (device.maxOutputChannels == 0) {
                continue;
            }
            const bool nameKnown = !m_activeDeviceName.empty();
            if (device.id == m_currentConfig.deviceId && (!nameKnown || device.name == m_activeDeviceName)) {
                found = true;
                id = device.id;
                break;
            }
            if (nameKnown && device.name == m_activeDeviceName && !found) {
                found = true;
                id = device.id; // same name, new id: keep looking for an exact match
            }
        }
        if (found) candidates.emplace_back(driver, id);
    }
    if (candidates.empty()) {
        m_restoreSightings = 0;
        return false;
    }
    if (++m_restoreSightings < 2) {
        return false; // seen once; wait for a second consecutive probe so a flapping device does not churn the stream
    }

    const AudioStreamConfig previousConfig = m_currentConfig;
    IAudioDriver* const previousIdDriver = m_idDriver;
    IAudioDriver* dummy = m_activeDriver;
    dummy->stopStream();
    dummy->closeStream();
    m_activeDriver = nullptr;

    bool ok = false;
    for (const auto& [target, deviceId] : candidates) {
        AESTRA_LOG_INFO("[AudioDeviceManager] Preferred audio device is back; reopening " + target->getDisplayName());
        AudioStreamConfig config = previousConfig;
        try {
            fitInput(target->getDevices(), m_activeInputName, m_inputsWanted, config); // the target may number its inputs another way
            config.deviceId = deviceId;
            config.outputName = m_activeDeviceName;
            if (target->openStream(config, m_currentCallback, m_currentUserData)) {
                m_activeDriver = target;
                m_currentConfig = config;
                m_idDriver = target;
                // Let the engine take the granted rate/buffer before audio flows, as every reopen does.
                // A rejection or a start failure goes on to the next driver, and to the safety driver after the last.
                if (firePreRestartConfigCallbackLocked() && startStreamLocked()) {
                    ok = true;
                    break;
                }
                target->closeStream();
            }
        } catch (const std::exception& e) {
            AESTRA_LOG_WARNING(std::string("[AudioDeviceManager] Restore of preferred device threw: ") + e.what());
            try {
                target->closeStream();
            } catch (...) {
            }
        }
        m_activeDriver = nullptr;
    }

    if (!ok) {
        ++m_restoreFailures;
        m_restoreSightings = 0;
        m_idDriver = previousIdDriver;
        m_currentConfig = previousConfig; // the callback may have seen the new id; the dummy runs on the old one
        AESTRA_LOG_WARNING("[AudioDeviceManager] Could not reopen the preferred device; staying on the safety driver");
        if (dummy->openStream(m_currentConfig, m_currentCallback, m_currentUserData) && dummy->startStream()) {
            m_activeDriver = dummy;
        } else {
            AESTRA_LOG_ERROR("[AudioDeviceManager] CRITICAL: could not bring the safety driver back after a failed restore");
        }
        return false;
    }

    m_restorePending = false;
    m_restoreSightings = 0;
    m_restoreFailures = 0;
    m_lastRestoreAt = now;
    m_fallbackReason.clear();
    AESTRA_LOG_INFO("[AudioDeviceManager] Audio device restored; left the safety driver");
    outPending.valid = static_cast<bool>(m_driverModeChangeCallback);
    outPending.preferred = m_preferredDriverType;
    outPending.actual = m_activeDriver->getDriverType();
    outPending.reason = "Audio device restored";
    return true;
}

bool AudioDeviceManager::tryRestorePreferredDriver() {
    PendingModeChange pending;
    bool restored;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        restored = tryRestoreLocked(pending);
    }
    fireModeChange(pending);
    return restored;
}

void AudioDeviceManager::setRestoreProbeInterval(std::chrono::milliseconds interval) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_restoreInterval = interval;
}

void AudioDeviceManager::setRestoreGuard(std::function<bool()> canRestoreNow) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_restoreGuard = std::move(canRestoreNow);
}

bool AudioDeviceManager::switchToSafetyDriver() {
    PendingModeChange pending;
    bool ok;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        ok = switchToSafetyDriverLocked(pending);
    }
    fireModeChange(pending);
    return ok;
}

void AudioDeviceManager::checkDriverHealthLocked(PendingModeChange& outPending) {
    if (!m_activeDriver || !isStreamRunningLocked() || m_activeDriver->getDriverType() == AudioDriverType::DUMMY) {
        return;
    }

    const DriverStatistics stats = m_activeDriver->getStatistics();
    const auto now = std::chrono::steady_clock::now();

    if (!m_healthTrackingInitialized || stats.callbackCount != m_healthLastCallbackCount) {
        m_healthLastCallbackCount = stats.callbackCount;
        m_healthLastUpdateTime = now;
        m_healthTrackingInitialized = true;
        return;
    }

    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_healthLastUpdateTime).count();
    if (elapsed > 2000) {
        Aestra::Log::error("[AudioDeviceManager] DRIVER STALL DETECTED (" + m_activeDriver->getDisplayName() +
                           "), switching to safety driver");
        switchToSafetyDriverLocked(outPending);
        m_healthLastUpdateTime = now;
    }
}

void AudioDeviceManager::checkDriverHealth() {
    PendingModeChange pending;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        checkDriverHealthLocked(pending);
    }
    fireModeChange(pending); // outside the lock (#391 constraint 6)
}

void AudioDeviceManager::fireModeChange(const PendingModeChange& pending) const {
    if (!pending.valid) {
        return;
    }
    // m_driverModeChangeCallback is read under the lock in the capturing path;
    // here we only fire what was captured. A concurrent setDriverModeChangeCallback
    // cannot tear this call because we invoke the local target snapshot.
    DriverModeChangeCallback cb;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        cb = m_driverModeChangeCallback;
    }
    if (cb) {
        cb(pending.preferred, pending.actual, pending.reason);
    }
}

void AudioDeviceManager::healthMonitorLoop() {
    while (m_healthMonitorRunning.load(std::memory_order_acquire)) {
        checkDriverHealth(); // locks internally; fires callback outside the lock
        tryRestorePreferredDriver(); // no-op unless we are on the safety driver; same lock/notify discipline
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
}

void AudioDeviceManager::startHealthMonitorIfStopped() {
    // Guarded by m_healthMonitorMutex (the monitor lifecycle lock), NOT m_mutex:
    // this serializes concurrent start/stop from different transaction threads and
    // protects the thread handle. The spawned loop acquires m_mutex itself.
    std::lock_guard<std::mutex> lock(m_healthMonitorMutex);
    if (m_healthMonitorRunning.load(std::memory_order_acquire)) {
        return;
    }
    if (m_healthMonitorThread.joinable()) {
        m_healthMonitorThread.join(); // reap a previously-stopped run
    }
    m_healthMonitorRunning.store(true, std::memory_order_release);
    m_healthMonitorThread = std::thread(&AudioDeviceManager::healthMonitorLoop, this);
}

void AudioDeviceManager::startHealthMonitor() {
    startHealthMonitorIfStopped();
}

void AudioDeviceManager::stopHealthMonitor() {
    // Lock-free w.r.t. m_mutex by contract (#391 constraint 5): never called while
    // m_mutex is held. Uses only the lifecycle lock, so joining here cannot
    // deadlock against the monitor thread (which only wants m_mutex).
    std::lock_guard<std::mutex> lock(m_healthMonitorMutex);
    m_healthMonitorRunning.store(false, std::memory_order_release);
    if (m_healthMonitorThread.joinable()) {
        m_healthMonitorThread.join();
    }
}

void AudioDeviceManager::setDitheringEnabled(bool enabled) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_ditherEnabled = enabled;
    if (m_activeDriver) {
        m_activeDriver->setDitheringEnabled(enabled);
    }
}

bool AudioDeviceManager::isDitheringEnabled() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_ditherEnabled;
}

std::string AudioDeviceManager::getFallbackReason() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_fallbackReason;
}

void AudioDeviceManager::setDriverRegistrationFailure(const std::string& reason) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_driverRegistrationFailure = reason;
}

std::string AudioDeviceManager::getDriverRegistrationFailure() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_driverRegistrationFailure;
}

std::string AudioDeviceManager::getPreferredDeviceName() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_activeDeviceName;
}

void AudioDeviceManager::setDriverModeChangeCallback(DriverModeChangeCallback callback) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_driverModeChangeCallback = std::move(callback);
}

const char* getVersion() {
    return "1.0.0";
}

const char* getBackendName() {
    return "RtAudio WASAPI";
}

} // namespace Audio
} // namespace Aestra
