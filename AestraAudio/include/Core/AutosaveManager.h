// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <string>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <thread>
#include <mutex>
#include <vector>
#include <memory>
#include <condition_variable>

namespace Aestra {
namespace Audio {

/**
 * @brief Manages automatic project saving and crash recovery (v1.0)
 * 
 * Design principles:
 * - Non-destructive: Autosave never overwrites the canonical project file
 * - Dirty-tracking: Only saves when project has actually changed
 * - Thread-safe: Background autosave doesn't block the main thread
 * - Recovery: Detects and offers recovery from crashes
 * - Rotation: Maintains timestamped backups for safety
 * 
 * Usage:
 *   // In application layer (where ProjectSerializer is available):
 *   autosaveManager.initialize(projectPath, trackManager, {
 *       .serializer = [](std::string& outData) -> bool {
 *           auto result = ProjectSerializer::serialize(trackManager, tempo, position, 0);
 *           if (result.ok) { outData = result.contents; return true; }
 *           return false;
 *       }
 *   });
 */
class AutosaveManager {
public:
    // =============================================================================
    // Types
    // =============================================================================
    
    /**
     * @brief Serialization callback used to capture project data.
     *
     * Called on the background thread by default, or by
     * captureSnapshotIfDue() when owner-thread capture is enabled.
     * @param outData Output string to fill with serialized project data
     * @return true if serialization succeeded
     */
    using SerializerFunc = std::function<bool(std::string& outData)>;
    
    struct Config {
        // Autosave interval (default: 30 seconds)
        std::chrono::seconds autosaveInterval{30};

        // Minimum time between dirty mark and autosave (debounce)
        std::chrono::seconds minDirtyDelay{5};

        // Maximum number of rotated backups to keep
        size_t maxBackupFiles{5};

        // Enable/disable autosave entirely
        bool enabled{true};

        // Serialization callback (REQUIRED)
        SerializerFunc serializer;

        // Optional synchronous serializer for forceAutosave(). The periodic
        // serializer may hop to the model thread and wait, which deadlocks
        // when forceAutosave() is itself called on that thread (close/open
        // prompts, signal-exit recovery). Falls back to serializer when unset.
        SerializerFunc syncSerializer;

        // When true, the owner must call captureSnapshotIfDue() from the thread
        // that owns the serialized model. The background thread then performs
        // only backup rotation and file I/O on the immutable captured string.
        bool captureSnapshotOnCallingThread{false};

        // Optional explicit autosave path. When set, overrides the derived
        // path from getAutosavePathForProject(). Used when the application
        // layer manages its own autosave location (e.g., global app-data
        // autosave independent of project path).
        std::string autosavePathOverride;

        // Optional callback invoked after an autosave has been committed.
        std::function<void(const std::string& autosavePath)> onAutosaveCommitted;
    };
    
    struct RecoveryInfo {
        std::string autosavePath;
        std::string originalPath;
        std::chrono::system_clock::time_point timestamp;
        bool valid{false};
        
        std::string getAgeString() const;
    };
    
    // =============================================================================
    // Lifecycle
    // =============================================================================
    
    AutosaveManager();
    ~AutosaveManager();
    
    AutosaveManager(const AutosaveManager&) = delete;
    AutosaveManager& operator=(const AutosaveManager&) = delete;
    
    // =============================================================================
    // Setup
    // =============================================================================
    
    /**
     * @brief Initialize the autosave manager
     * @param projectPath The canonical project file path (e.g., "~/Projects/song.aes")
     * @param config Configuration including required serializer callback
     */
    void initialize(const std::string& projectPath, Config config);
    
    /**
     * @brief Shutdown the autosave manager (stops background thread)
     */
    void shutdown();
    
    // =============================================================================
    // Dirty Tracking
    // =============================================================================
    
    /**
     * @brief Mark the project as "dirty" (modified)
     * Call this after any user edit that should trigger an autosave.
     * Thread-safe, can be called from any thread.
     */
    void markDirty();
    
    /**
     * @brief Mark the project as "clean" (saved)
     * Call this after successful manual save.
     */
    void markClean();
    
    bool isDirty() const { return m_isDirty.load(std::memory_order_acquire); }
    
    // =============================================================================
    // Autosave Control
    // =============================================================================
    
    void setEnabled(bool enabled);
    bool isEnabled() const { return m_enabled.load(std::memory_order_acquire); }
    /// True from the moment shutdown() (or a re-initialize) asks the worker to
    /// stop until the next initialize(). A serializer that waits on another
    /// thread polls this to give up, so a shutdown on that thread cannot stall.
    bool isStopRequested() const { return m_shouldStop.load(std::memory_order_acquire); }
    
    /**
     * @brief Force an immediate autosave (even if not dirty)
     * @return true if successful
     */
    bool forceAutosave();

    /**
     * @brief Run one autosave decision synchronously: save only if the project is
     * dirty and the debounce (minDirtyDelay) has elapsed. Applies the same
     * dirty/debounce gate the background thread uses, so an explicit caller (or a
     * deterministic test) can drive an autosave-if-needed without waiting on the
     * scheduler. Like forceAutosave(), it is independent of the background
     * `enabled` flag — that flag governs only the automatic timer.
     * @return true if an autosave was performed.
     */
    bool autosaveIfDue();

    /**
     * @brief Capture one due snapshot on the calling/model-owner thread.
     *
     * Valid only when Config::captureSnapshotOnCallingThread is true. The
     * serialized string is queued for background commit, so this call performs
     * no file I/O. A concurrent markDirty() remains pending for the next capture.
     * @return true if a snapshot was captured and queued.
     */
    bool captureSnapshotIfDue();
    
    std::string getAutosavePath() const;
    std::string getBackupDirectory() const;
    
    // =============================================================================
    // Recovery (Static)
    // =============================================================================
    
    static RecoveryInfo checkForRecovery(const std::string& projectPath);
    static std::vector<std::string> listBackups(const std::string& projectPath);
    static std::vector<std::string> listBackupsForAutosavePath(const std::string& autosavePath);
    static std::vector<std::string> listAutosaveFiles(const std::string& rootPath);
    static void cleanupAutosaves(const std::string& projectPath);
    static bool recoverTo(const RecoveryInfo& recoveryInfo, const std::string& targetPath);
    
    // =============================================================================
    // Status & Callbacks
    // =============================================================================
    
    using StatusCallback = std::function<void(const std::string& message)>;
    using ErrorCallback = std::function<void(const std::string& error)>;
    
    void setStatusCallback(StatusCallback cb) { m_onStatus = cb; }
    void setErrorCallback(ErrorCallback cb) { m_onError = cb; }
    
    std::chrono::seconds getTimeSinceLastAutosave() const;
    bool isAutosaving() const { return m_isAutosaving.load(std::memory_order_acquire); }
    
private:
    void autosaveThreadFunc();
    bool performAutosave(const SerializerFunc& serializerOverride = {});
    bool performAutosaveWithData(std::string data, uint64_t generation);
    bool writeAutosaveData(const std::string& data, uint64_t generation);
    bool claimDirtyIfDue();
    void rotateBackups();
    void notifyStatus(const std::string& msg);
    void notifyError(const std::string& err);
    
    static std::string getAutosavePathForProject(const std::string& projectPath);
    static std::string getBackupDirForProject(const std::string& projectPath);
    
    Config m_config;
    std::string m_projectPath;
    
    std::atomic<bool> m_isDirty{false};
    std::atomic<bool> m_isAutosaving{false};
    std::atomic<bool> m_shouldStop{false};
    std::atomic<bool> m_initialized{false};
    std::atomic<bool> m_enabled{false};
    std::atomic<uint64_t> m_nextSnapshotGeneration{1};
    
    // steady_clock milliseconds since epoch. Atomic so markDirty() (callable from
    // any thread) and the autosave gate can write/read it without the mutex.
    std::atomic<int64_t> m_lastDirtyTimeMs{0};
    std::chrono::steady_clock::time_point m_lastAutosaveTime;
    
    std::unique_ptr<std::thread> m_autosaveThread;
    mutable std::mutex m_mutex;
    std::mutex m_commitMutex;
    std::condition_variable m_cv;
    std::string m_pendingSnapshot;
    uint64_t m_pendingSnapshotGeneration{0};
    uint64_t m_lastCommittedGeneration{0}; // guarded by m_commitMutex
    bool m_hasPendingSnapshot{false};
    
    StatusCallback m_onStatus;
    ErrorCallback m_onError;
};

} // namespace Audio
} // namespace Aestra
