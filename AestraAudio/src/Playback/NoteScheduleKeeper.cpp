// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Playback/NoteScheduleKeeper.h"

#include <utility>

namespace Aestra {
namespace Audio {

NoteScheduleKeeper::NoteScheduleKeeper(std::function<void()> refill)
    : NoteScheduleKeeper(std::move(refill), Options{}) {}

NoteScheduleKeeper::NoteScheduleKeeper(std::function<void()> refill, Options options)
    : m_refill(std::move(refill)), m_options(options), m_lastRefill(Clock::now()) {}

NoteScheduleKeeper::~NoteScheduleKeeper() {
    stop();
}

void NoteScheduleKeeper::start() {
    if (m_thread.joinable()) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_wakeMutex);
        m_stopRequested = false;
    }
    m_thread = std::thread([this] { threadMain(); });
}

void NoteScheduleKeeper::stop() {
    if (!m_thread.joinable()) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_wakeMutex);
        m_stopRequested = true;
    }
    m_wake.notify_all();
    m_thread.join();
}

void NoteScheduleKeeper::noteRefilled(Clock::time_point now) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_lastRefill = now;
}

void NoteScheduleKeeper::park() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_parked = true;
}

void NoteScheduleKeeper::unpark() {
    // Taking the lock waits out a refill in flight: once this returns, the keeper has finished
    // with the project model and will not touch it again until the next park().
    std::lock_guard<std::mutex> lock(m_mutex);
    m_parked = false;
}

bool NoteScheduleKeeper::parked() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_parked;
}

bool NoteScheduleKeeper::service(Clock::time_point now) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_parked || !m_refill || now - m_lastRefill < m_options.staleAfter) {
        return false;
    }
    m_refill(); // under the lock: unpark() cannot return while this runs
    m_lastRefill = now;
    m_keeperRefills.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void NoteScheduleKeeper::threadMain() {
    std::unique_lock<std::mutex> wakeLock(m_wakeMutex);
    while (!m_stopRequested) {
        m_wake.wait_for(wakeLock, m_options.pollInterval, [this] { return m_stopRequested; });
        if (m_stopRequested) {
            break;
        }
        wakeLock.unlock();
        service(Clock::now());
        wakeLock.lock();
    }
}

} // namespace Audio
} // namespace Aestra
