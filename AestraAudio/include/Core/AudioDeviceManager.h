// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../Drivers/AudioDriverTypes.h"
#include "../Drivers/IAudioDriver.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief Manages audio devices and streams
 *
 * Provides high-level interface for audio I/O:
 * - Device enumeration and selection
 * - Stream configuration
 * - Callback management
 */
class AudioDeviceManager {
public:
    /** @brief Construct the audio device manager. */
    AudioDeviceManager();
    /** @brief Shut down drivers and release active stream resources. */
    ~AudioDeviceManager();

    /**
     * @brief Initialize audio system
     * @param registerPlatformDrivers When true (default), registers the platform
     *        audio backends. Pass false to initialize using only drivers already
     *        added via addDriver() — used by dependency-injection tests that must
     *        run against a controlled driver set with no real hardware.
     * @return True when at least one driver backend was initialized successfully.
     */
    bool initialize(bool registerPlatformDrivers = true);

    /**
     * @brief Shutdown audio system
     */
    void shutdown();

    /**
     * @brief Get available audio devices
     * @return Enumerated audio devices for the active backend.
     */
    std::vector<AudioDeviceInfo> getDevices() const;

    /**
     * @brief Get default output device
     * @return Default output device descriptor.
     */
    AudioDeviceInfo getDefaultOutputDevice() const;

    /**
     * @brief Get default input device
     * @return Default input device descriptor.
     */
    AudioDeviceInfo getDefaultInputDevice() const;

    /**
     * @brief Open audio stream with configuration
     * @param config Requested stream configuration.
     * @param callback Audio callback invoked by the backend.
     * @param userData User data forwarded to the callback.
     * @return True when the stream opened successfully.
     */
    bool openStream(const AudioStreamConfig& config, AudioCallback callback, void* userData);

    /**
     * @brief Close current audio stream
     */
    void closeStream();

    /**
     * @brief Start audio processing
     * @return True when the stream started successfully.
     */
    bool startStream();

    /**
     * @brief Stop audio processing
     */
    void stopStream();

    /**
     * @brief The stream is running but its callback has stopped advancing
     *        (kStallMs): the backend has wedged, and stopping it would block.
     *        Stop, close and device switches abandon such a stream instead.
     */
    bool isActiveStreamStalled() const;
    /**
     * @brief Check if stream is active
     * @return True while the backend stream is running.
     */
    bool isStreamRunning() const;

    /**
     * @brief Get current stream latency
     * @return Stream latency in seconds.
     */
    double getStreamLatency() const;

    /**
     * @brief Get the actual stream sample rate (post-backend)
     *
     * Returns 0 if no active stream.
     */
    uint32_t getStreamSampleRate() const;

    /**
     * @brief Get the actual stream buffer size (post-backend)
     *
     * Returns 0 if no active stream.
     */
    uint32_t getStreamBufferSize() const;

    /**
     * @brief Get latency compensation values for recording
     * @param[out] inputLatencyMs Input latency in milliseconds
     * @param[out] outputLatencyMs Output latency in milliseconds
     *
     * Call this after opening a stream to get latency compensation values.
     * These should be passed to Track::setLatencyCompensation() for recording.
     */
    void getLatencyCompensationValues(double& inputLatencyMs, double& outputLatencyMs) const;

    /**
     * @brief Get current configuration
     * @return A value snapshot of the current stream configuration. Never a
     *         reference into mutable shared state — the returned copy stays
     *         coherent even as another thread reconfigures the stream (#391).
     */
    AudioStreamConfig getCurrentConfig() const;

    /**
     * @brief Switch to a different audio device
     * @param deviceId New device ID to switch to
     * @return true if device switch was successful
     *
     * This will stop the current stream, reconfigure with the new device,
     * and restart the stream if it was running.
     */
    bool switchDevice(uint32_t deviceId);

    /**
     * @brief Switch to a different input device while preserving the current output device.
     */
    bool switchInputDevice(uint32_t deviceId);

    /**
     * @brief Update sample rate
     * @param sampleRate New sample rate in Hz
     * @return true if sample rate was updated successfully
     *
     * This will restart the stream with the new sample rate.
     */
    bool setSampleRate(uint32_t sampleRate);

    /**
     * @brief Update buffer size
     * @param bufferSize New buffer size in frames
     * @return true if buffer size was updated successfully
     *
     * This will restart the stream with the new buffer size.
     */
    bool setBufferSize(uint32_t bufferSize);

    /**
     * @brief Register a callback applied with the actual granted stream config
     *        after a reopen inside a reconfiguration transaction and before the
     *        stream restarts (#731).
     * @param callback Function to call with the actual granted config, or empty
     *        to unregister. The callback must return true to accept the
     *        configuration or false to reject it (triggering a rollback).
     *
     * Fires after openStream succeeds and before startStream for device
     * switches, input-device switches, sample-rate and buffer-size changes, and
     * driver-type changes. The callback runs on the calling thread while the
     * stream callback is stopped, so hosts can safely reconfigure their engine
     * (buffer size, sample rate, channel counts) against the real granted
     * values instead of the requested ones. The callback must not call back
     * into AudioDeviceManager — the reconfiguration lock is held while it runs.
     * It is not invoked on failed reopens, nor on a rollback to the same driver;
     * it is when another driver had to open instead, or when the silent driver
     * runs again after a restore that was accepted but did not start. When the callback
     * returns false or throws, the stream is rolled back to its previous
     * configuration instead of restarting with the new settings.
     */
    void setPreRestartConfigCallback(std::function<bool(const AudioStreamConfig&)> callback);

    /**
     * @brief Validate if a device supports the given configuration
     * @param deviceId Device ID to validate
     * @param sampleRate Desired sample rate
     * @return true if the device supports the configuration
     */
    bool validateDeviceConfig(uint32_t deviceId, uint32_t sampleRate) const;

    /**
     * @brief Get active driver type
     * @return Driver type currently servicing the stream.
     */
    AudioDriverType getActiveDriverType() const;
    /// What the active driver calls itself ("WASAPI Shared", "RtAudio (PulseAudio)"); empty when there is none.
    std::string getActiveDriverName() const;
    /// The input the stream was last opened with, by name; empty when it opened without one. Asks no driver.
    std::string getActiveInputName() const;

    /**
     * @brief Set preferred driver type
     * @param type Preferred driver type (WASAPI_EXCLUSIVE or WASAPI_SHARED)
     * @return true if driver type was set successfully
     *
     * This will attempt to reopen the stream with the specified driver.
     * Falls back to next best driver if the preferred one fails.
     */
    bool setPreferredDriverType(AudioDriverType type);

    /**
     * @brief Check if a specific driver type is currently available
     * @param type Driver type to check
     * @return true if the driver can be opened (not blocked by another app)
     *
     * This performs a quick test-open to check availability without changing
     * the active stream. Useful for UI to grey out unavailable options.
     */
    bool isDriverTypeAvailable(AudioDriverType type) const;

    /**
     * @brief Get list of available driver types
     * @return Driver types available on the current platform.
     */
    std::vector<AudioDriverType> getAvailableDriverTypes() const;

    /**
     * @brief Check if we're using a fallback driver (not the preferred one)
     * @return true if active driver differs from preferred driver
     *
     * This is useful for showing warnings in the UI when Exclusive mode
     * was requested but Shared mode is active (e.g., due to conflicts).
     */
    bool isUsingFallbackDriver() const;

    /**
     * @brief Callback type for driver mode change notifications
     * @param preferredType The driver type that was requested
     * @param actualType The driver type that was actually used
     * @param reason Human-readable explanation of why fallback occurred
     */
    using DriverModeChangeCallback =
        std::function<void(AudioDriverType preferredType, AudioDriverType actualType, const std::string& reason)>;

    /**
     * @brief Set callback for driver mode changes (fallback notifications)
     * @param callback Function to call when driver mode changes
     *
     * This callback is invoked when:
     * - Exclusive mode was requested but Shared mode is used (conflict)
     * - Any automatic driver fallback occurs
     *
     * Use this to show info bars or notifications in the UI.
     */
    void setDriverModeChangeCallback(DriverModeChangeCallback callback);

    /**
     * @brief Get reason for current fallback (if any)
     * @return Human-readable reason, or empty string if using preferred driver
     */
    std::string getFallbackReason() const;

    /**
     * @brief Record why the platform's real driver could not be registered at startup.
     *
     * Called by RegisterPlatformDrivers when the real backend throws or reports itself unavailable. The
     * manager then still has the silent Dummy driver to fall back to, and without this note the user would
     * be running with no sound and no explanation. The reason is added to getFallbackReason() when that
     * fallback happens, and the app reads it to tell the user.
     */
    void setDriverRegistrationFailure(const std::string& reason);

    /** @return The recorded registration failure, or empty if the real driver registered normally. */
    std::string getDriverRegistrationFailure() const;

    /**
     * @brief Name of the last real (non-safety) output device that was opened.
     * @return The device name, or empty if unknown. Survives a fallback to the
     *         safety driver, so a "your interface is back" notice can name it.
     */
    std::string getPreferredDeviceName() const;

    /**
     * @brief While on the safety driver, check whether the user's real device is
     *        back and, if so, reopen it (#650 stage 2, FD-64).
     * @return true if the real device was restored by this call.
     *
     * Called by the health-monitor thread every tick; cheap when there is
     * nothing to do. Probes at the restore interval (default 2 s, backing off
     * after a failed reopen), requires the device to be seen on two consecutive
     * probes before it acts, and never acts if the user opened a stream or chose
     * another device since the fallback (user intent wins), or if the restore
     * guard says it is not a safe moment (e.g. a take is being recorded). On
     * success it reopens the device with the settings in force at the moment of
     * loss, applies the pre-restart hook, and fires the mode-change callback
     * (actual != DUMMY) outside the lock. On failure it stays on the safety
     * driver. Public so tests can drive it without waiting on the monitor.
     */
    bool tryRestorePreferredDriver();

    /**
     * @brief How often the real device is probed while on the safety driver.
     * @param interval Probe period; zero probes on every call (tests). A failed
     *        reopen doubles it each time, capped at 30 s.
     */
    void setRestoreProbeInterval(std::chrono::milliseconds interval);

    /**
     * @brief Veto automatic restoration for as long as the callback returns false.
     *
     * The app returns false while a take is recording: swapping the stream under
     * a recording is a hazard even when the device is back. Runs on the monitor
     * thread under the manager lock; it must be quick, lock-free and must not
     * call back into the manager.
     */
    void setRestoreGuard(std::function<bool()> canRestoreNow);

    /**
     * @brief Add a driver to the manager (Dependency Injection)
     * @param driver Unique pointer to the driver instance
     */
    void addDriver(std::unique_ptr<IAudioDriver> driver);

    /**
     * @brief Get active driver statistics
     * @return Driver telemetry snapshot.
     */
    DriverStatistics getDriverStatistics() const;

    /**
     * @brief Enable/disable auto-buffer scaling on underruns
     * @param enable True to enable auto-scaling, false to disable
     * @param underrunsPerMinuteThreshold Number of underruns/min before scaling (default: 10)
     */
    void setAutoBufferScaling(bool enable, uint32_t underrunsPerMinuteThreshold = 10);

    /**
     * @brief Check underrun rate and auto-scale buffer if needed
     * Call this periodically (e.g., every second) to monitor performance
     */
    /**
     * @brief Check underrun rate and auto-scale buffer if needed
     * Call this periodically (e.g., every second) to monitor performance
     */
    void checkAndAutoScaleBuffer();

    /**
     * @brief Monitor active driver health and perform safety fallback if stalled.
     */
    void checkDriverHealth();

    /**
     * @brief Start the automatic driver health monitoring thread.
     * Called after a stream is opened successfully.
     */
    void startHealthMonitor();

    /**
     * @brief Stop the automatic driver health monitoring thread.
     * Called when the stream is closed or the manager is shut down.
     */
    void stopHealthMonitor();

    /**
     * @brief Force switch to the internal dummy driver (e.g. after a crash/disconnect).
     */
    bool switchToSafetyDriver();

    /**
     * @brief Enable/Disable dithering for active driver
     * @param enabled True to enable driver-side dithering.
     */
    void setDitheringEnabled(bool enabled);

    /**
     * @brief Check if dithering is enabled (preference)
     */
    bool isDitheringEnabled() const;

private:
    // -------------------------------------------------------------------------
    // Synchronization policy (#391)
    //
    // m_mutex guards ALL non-atomic manager state below (drivers, active driver,
    // current config/callback, preferences, fallback reason, driver-mode callback,
    // auto-scale bookkeeping, health-monitor bookkeeping). Public methods acquire
    // it and delegate to *Locked() helpers that assume it is held; the helpers
    // compose without re-locking. Rules that keep this deadlock-free:
    //   - The health-monitor thread is only ever started/stopped (joined) at the
    //     public boundary, never while m_mutex is held. checkDriverHealthLocked
    //     runs under the lock but never joins itself.
    //   - m_driverModeChangeCallback is captured under the lock and invoked only
    //     after the lock is released (it may re-enter a manager getter).
    //   - The realtime audio callback never touches this manager, so m_mutex is
    //     never acquired from the audio thread.
    //   - m_activeDriver is a borrowed pointer into m_drivers; m_drivers is only
    //     cleared under the lock (shutdown), so the pointer is valid for the whole
    //     of any locked section and is never used outside one.
    // -------------------------------------------------------------------------
    mutable std::mutex m_mutex;

    // Driver management
    std::vector<std::unique_ptr<IAudioDriver>> m_drivers;
    IAudioDriver* m_activeDriver = nullptr;
    /// The real driver that opened last: m_currentConfig.deviceId is a number in its list, also after the stream closes.
    IAudioDriver* m_idDriver = nullptr;
    AudioDriverType m_preferredDriverType =
        AudioDriverType::WASAPI_EXCLUSIVE; // Prefer Exclusive, auto-fallback to Shared if blocked
    bool m_driverChosen = false;           ///< setPreferredDriverType was called: that driver is tried first
    uint32_t m_inputsWanted = 0;           ///< input channels first asked for; a driver without inputs opens with none

    // Preferences
    bool m_ditherEnabled = false;

    AudioStreamConfig m_currentConfig;
    AudioCallback m_currentCallback;
    void* m_currentUserData;
    bool m_initialized;
    bool m_wasRunning;

    // Pre-restart config hook (#731): applied with the actual granted config
    // after a successful reopen, while the stream callback is stopped. Invoked
    // only under m_mutex; must never be re-entered by the callback. Returns
    // true to accept the configuration, false to reject and trigger rollback.
    std::function<bool(const AudioStreamConfig&)> m_preRestartConfigCallback;

    // Driver mode change notification
    DriverModeChangeCallback m_driverModeChangeCallback;
    std::string m_fallbackReason;
    std::string m_driverRegistrationFailure; // why the real driver is missing, if it is (guarded by m_mutex)
    // Automatic restore of the real device after a safety fallback (#650 stage 2). All guarded by m_mutex.
    bool m_restorePending = false;   // fell back and the user has not chosen anything since
    int m_restoreSightings = 0;      // consecutive probes that saw the device
    int m_restoreFailures = 0;       // failed reopens since the fallback (drives backoff)
    int m_restoreFlaps = 0;          // fallbacks that came within a minute of a restore (drives backoff)
    std::chrono::steady_clock::time_point m_lastRestoreAt{};
    std::chrono::milliseconds m_restoreInterval{2000};
    std::chrono::steady_clock::time_point m_restoreNextProbe{};
    std::function<bool()> m_restoreGuard;
    std::string m_activeDeviceName; // last real device opened; kept across a safety fallback (#650)
    std::string m_activeInputName;  // the input opened with it; empty when it opened without one

    // Auto-buffer scaling
    bool m_autoBufferScalingEnabled = false;
    uint32_t m_underrunThreshold = 10; // Underruns per minute
    uint64_t m_lastUnderrunCount = 0;
    std::chrono::steady_clock::time_point m_lastUnderrunCheck;

    // Driver-health stall detection state (was function-local statics — now
    // per-instance and guarded by m_mutex like the rest of the manager state).
    uint64_t m_healthLastCallbackCount = 0;
    std::chrono::steady_clock::time_point m_healthLastUpdateTime;
    bool m_healthTrackingInitialized = false;
    // A running stream whose callback count has not moved for this long is
    // treated as wedged: it is abandoned, never stopped under m_mutex.
    static constexpr long long kStallMs = 1000;

    // K-002: Driver health monitoring thread.
    // m_healthMonitorMutex serializes the monitor's lifecycle (thread handle +
    // running flag) independently of m_mutex. It is a leaf lock — never acquired
    // while m_mutex is held — so joining under it cannot deadlock (the monitor
    // thread only ever wants m_mutex, never this one).
    std::mutex m_healthMonitorMutex;
    std::atomic<bool> m_healthMonitorRunning{false};
    std::thread m_healthMonitorThread;
    void healthMonitorLoop();
    void startHealthMonitorIfStopped();

    // A pending driver-mode-change notification captured while holding m_mutex,
    // to be fired by the caller after the lock is released (#391 constraint 6).
    struct PendingModeChange {
        bool valid = false;
        AudioDriverType preferred{};
        AudioDriverType actual{};
        std::string reason;
    };
    void fireModeChange(const PendingModeChange& pending) const;

    // Locked helpers: caller must hold m_mutex. These do NOT touch the health
    // monitor thread and do NOT fire callbacks (see synchronization policy).
    std::vector<AudioDeviceInfo> getDevicesLocked() const;
    std::vector<IAudioDriver*> driversInOrderLocked() const; ///< the one the user picked first, then as registered
    bool onSafetyDriverLocked() const; // the silent driver is what is running
    // The user picked a device while on the silent driver: report the return of sound, as an automatic restore does.
    void captureSoundIsBackLocked(PendingModeChange& outPending);
    bool isStreamRunningLocked() const;
    /// What plays before a change, to go back to when the change is refused.
    struct Playing {
        AudioStreamConfig config, granted; ///< asked for, and what the driver gave: the engine has the second
        IAudioDriver* idDriver;
        IAudioDriver* driver;
        bool running;
        AudioDriverType preferred;
        bool chosen;
        std::string fallbackReason, deviceName, inputName;
        bool restorePending;
    };
    Playing playingLocked() const;
    void goBackLocked(const Playing& before, PendingModeChange& outPending);
    /// m_currentConfig as the open driver really runs it: its rate and buffer, and no input on the silent driver.
    AudioStreamConfig grantedLocked() const;
    IAudioDriver* m_goBackTo = nullptr; ///< tried first while going back
    bool openStreamLocked(const AudioStreamConfig& config, AudioCallback callback, void* userData);
    /// @p config's output by its number in the list as it is now (see AudioStreamConfig::outputName).
    uint32_t currentNumberLocked(const AudioStreamConfig& config) const;
    void closeStreamLocked();
    bool startStreamLocked();
    void stopStreamLocked();
    /// The active stream is running but its callback has not advanced for kStallMs.
    bool isActiveStreamStalledLocked() const;
    bool firePreRestartConfigCallbackLocked();
    bool validateDeviceConfigLocked(uint32_t deviceId, uint32_t sampleRate) const;
    bool validateStreamConfigLocked(const AudioStreamConfig& config) const;
    bool tryDriver(IAudioDriver* driver, const AudioStreamConfig& config, AudioCallback callback, void* userData);
    void checkDriverHealthLocked(PendingModeChange& outPending);
    bool switchToSafetyDriverLocked(PendingModeChange& outPending);
    bool tryRestoreLocked(PendingModeChange& outPending);
};

// =============================================================================
// Registry Interface (Implemented by Platform Backend)
// =============================================================================
void RegisterPlatformDrivers(AudioDeviceManager& manager);

} // namespace Audio
} // namespace Aestra
