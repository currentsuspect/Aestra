// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// A sub-millisecond nap for the sandbox's reply wait on Windows (#1597).
//
// Every Windows sleep, sleep_for(1 ms) included, lasts until the next tick of the system timer, 15.6 ms at the default
// resolution, longer than a 256-frame block (5.8 ms): a reply that came 4 ms into the wait was read 15.6 ms in, the next
// callback had nothing and played the block dry. A high-resolution waitable timer fires on time without changing the
// timer resolution for the whole system.
#pragma once

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <chrono>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002 // Windows 10 1803; older SDK headers lack the name
#endif

namespace Aestra {
namespace Audio {

class ShortNap {
public:
    ShortNap() noexcept
        : m_timer(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {}
    ~ShortNap() {
        if (m_timer)
            CloseHandle(m_timer);
    }
    ShortNap(const ShortNap&) = delete;
    ShortNap& operator=(const ShortNap&) = delete;

    /// False when there is no high-resolution timer (Windows before 10 1803): the caller naps the old way.
    bool sleep(std::chrono::microseconds duration) noexcept {
        if (!m_timer) {
            return false;
        }
        LARGE_INTEGER due{};
        due.QuadPart = -static_cast<LONGLONG>(duration.count()) * 10; // relative, in 100 ns units
        if (!SetWaitableTimer(m_timer, &due, 0, nullptr, nullptr, FALSE)) {
            return false;
        }
        return WaitForSingleObject(m_timer, 50) == WAIT_OBJECT_0; // bounded, in case the timer never fires
    }

private:
    HANDLE m_timer = nullptr;
};

/// Naps for @p duration on this thread's own timer (one per thread that waits for replies: the sandbox worker and the
/// thread sending commands; closed when that thread ends). False if it couldn't, and the caller should nap the old way.
inline bool napBriefly(std::chrono::microseconds duration) noexcept {
    static thread_local ShortNap nap;
    return nap.sleep(duration);
}

} // namespace Audio
} // namespace Aestra

#endif // _WIN32
