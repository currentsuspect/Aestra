#pragma once

#include "AestraJSON.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace Aestra::Audio {

// SPEC-033: coalesced state-journal writer. A worker thread serializes on
// the tick (via the app's serializer callback, which captures off the UI
// thread), diffs against the last journaled tree, and appends one frame.
// Shutdown never deletes the journal — retention is the caller's explicit
// clearJournal() on clean save/quit, so a crash leaves it for recovery.
class JournalManager {
public:
    using SerializerFunc = std::function<bool(std::string& outData)>;
    using CommittedCallback = std::function<void(const std::string& journalPath)>;

    struct Config {
        SerializerFunc serializer;
        std::string journalPath;
        CommittedCallback onCommitted;
        std::chrono::milliseconds tickInterval{2000};
        std::chrono::milliseconds debounce{1000};
        size_t maxJournalBytes{16 * 1024 * 1024};
        size_t maxProjectBytes{8 * 1024 * 1024};
        bool enabled{true};
    };

    JournalManager();
    ~JournalManager();

    JournalManager(const JournalManager&) = delete;
    JournalManager& operator=(const JournalManager&) = delete;

    void initialize(Config config);
    void shutdown();
    void markDirty();
    void flushNow();
    void clearJournal();

    bool isEnabled() const { return m_enabled.load(std::memory_order_acquire); }
    /// True from the moment shutdown() (or a re-initialize) asks the worker to
    /// stop until the next initialize(). A serializer that waits on another
    /// thread polls this to give up, so a shutdown on that thread cannot stall.
    bool isStopRequested() const { return m_shouldStop.load(std::memory_order_acquire); }
    std::string journalPath() const;

private:
    void threadFunc();
    bool captureAndAppend();

    Config m_config;
    std::atomic<bool> m_isDirty{false};
    std::atomic<bool> m_enabled{false};
    std::atomic<bool> m_shouldStop{false};
    std::atomic<bool> m_initialized{false};
    std::atomic<bool> m_forceCapture{false};
    std::atomic<int64_t> m_lastDirtyMs{0};

    std::unique_ptr<std::thread> m_thread;
    mutable std::mutex m_mutex;
    std::condition_variable m_cv;

    // Journal state, guarded by m_mutex.
    bool m_haveBase{false};
    uint64_t m_lastHash{0};
    uint64_t m_nextSeq{1};
    uint64_t m_generation{0};
    bool m_sizeWarned{false};
    bool m_failed{false};
    std::chrono::steady_clock::time_point m_lastFrameTime{};
    JSON m_lastRoot;
};

} // namespace Aestra::Audio
