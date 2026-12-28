// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>

namespace Aestra {
namespace Audio {

/**
 * @brief Keeps the note lookahead filled while the app's main loop is parked in a blocking call.
 *
 * The Arsenal's hits (and every pattern clip's) are queued a quarter second ahead by the main loop
 * (AudioEngine::performNonRealtimeMaintenance). The main loop also presents each frame, and a
 * present can block far longer than that: a window on a hidden desktop workspace gets no frame
 * callbacks, so a synced swap waits on the compositor's fallback timer (about a second under
 * XWayland). The playhead then overtook the queue, and switching workspaces mid-playback
 * dropped hits and played the rest out of shape.
 *
 * The main loop brackets the part of a frame that touches no project state (the present and the
 * frame sleep) with park() / unpark(). While it is parked, a keeper thread runs @p refill whenever
 * the last refill is older than staleAfter. unpark() waits for a refill in flight, so the keeper
 * never runs alongside the main thread: from the project model's point of view the refill still
 * happens on the main thread, just while it would otherwise be blocked. A normal frame refills
 * on its own long before staleAfter, so the keeper only acts during a stall.
 */
class NoteScheduleKeeper {
public:
    using Clock = std::chrono::steady_clock;

    struct Options {
        /** Refill when the last one is at least this old (the main loop refills every frame). */
        std::chrono::milliseconds staleAfter{50};
        /** How often the keeper thread looks while running. */
        std::chrono::milliseconds pollInterval{10};
    };

    /** @param refill The lookahead refill (AudioEngine::refillNoteSchedule in the app). */
    explicit NoteScheduleKeeper(std::function<void()> refill);
    NoteScheduleKeeper(std::function<void()> refill, Options options);
    ~NoteScheduleKeeper();

    NoteScheduleKeeper(const NoteScheduleKeeper&) = delete;
    NoteScheduleKeeper& operator=(const NoteScheduleKeeper&) = delete;

    /** @brief Start the keeper thread (main thread). Idempotent. */
    void start();
    /** @brief Stop and join the keeper thread (main thread). Idempotent; the destructor calls it. */
    void stop();
    bool running() const { return m_thread.joinable(); }

    /** @brief The main loop just refilled (main thread, not parked). */
    void noteRefilled(Clock::time_point now = Clock::now());

    /** @brief The main loop enters a span that touches no project state (main thread). */
    void park();
    /** @brief The main loop leaves that span; waits for a keeper refill in flight (main thread). */
    void unpark();
    bool parked() const;

    /**
     * @brief One look by the keeper: refill if the main loop is parked and the last refill is stale.
     * The keeper thread calls this every pollInterval; tests call it directly with their own clock.
     * @return True when it refilled.
     */
    bool service(Clock::time_point now);

    /** @brief Refills the keeper made (diagnostics, tests). */
    uint64_t keeperRefills() const { return m_keeperRefills.load(std::memory_order_relaxed); }

    /** @brief RAII bracket for park()/unpark(); does nothing when @p keeper is null or not running. */
    class Parked {
    public:
        explicit Parked(NoteScheduleKeeper* keeper) : m_keeper(keeper && keeper->running() ? keeper : nullptr) {
            if (m_keeper)
                m_keeper->park();
        }
        ~Parked() {
            if (m_keeper)
                m_keeper->unpark();
        }
        Parked(const Parked&) = delete;
        Parked& operator=(const Parked&) = delete;

    private:
        NoteScheduleKeeper* m_keeper;
    };

private:
    void threadMain();

    std::function<void()> m_refill;
    Options m_options;

    mutable std::mutex m_mutex; // guards m_parked and m_lastRefill; held for a keeper refill
    bool m_parked{false};
    Clock::time_point m_lastRefill{};

    std::mutex m_wakeMutex;
    std::condition_variable m_wake;
    bool m_stopRequested{false};

    std::atomic<uint64_t> m_keeperRefills{0};
    std::thread m_thread;
};

} // namespace Audio
} // namespace Aestra
