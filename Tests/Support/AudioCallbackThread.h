// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// A test thread that stands in for a sound card's callback gets the scheduling a sound card's callback gets.
//
// A test that plays blocks against a deadline paces itself with sleep_until. On the macOS nightly runner (Apple M1,
// virtual, 3 cores) an ordinary thread's sleep wakes 5-6 ms late half the time and up to 50 ms late, so the "audio"
// arrived in bursts and the sandbox played half its blocks dry with nothing else going on (Dec 31: 57 of 115 came back,
// no window open). The real callback is CoreAudio's own thread, which runs under a time constraint; given the same
// policy, the same test thread woke 0.03 ms late and 119 of 119 blocks came back. So the test measures the hand-off,
// not the runner's timer coalescing.
//
// Linux and Windows are left as they are: their test threads keep time well enough (the same checks pass there), and
// real-time priority on Linux needs a limit CI does not grant.

#pragma once

#include <cmath>

#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_policy.h>
#include <pthread.h>
#endif

namespace AestraTest {

/// Call first thing on the thread that plays the blocks. periodMs is one callback (256 frames at 48 kHz: 5.333 ms).
/// Returns false where the platform has no such policy or refused it; the test then runs as before.
inline bool runLikeAnAudioCallback(double periodMs) {
#ifdef __APPLE__
    mach_timebase_info_data_t timebase{};
    if (mach_timebase_info(&timebase) != KERN_SUCCESS || timebase.numer == 0)
        return false;
    const auto ticks = [&](double ms) {
        return static_cast<uint32_t>(std::llround(ms * 1e6 * timebase.denom / timebase.numer));
    };
    // As CoreAudio asks for its IO thread: woken each period, a fraction of it to work in, done within the period.
    thread_time_constraint_policy_data_t policy{ticks(periodMs), ticks(periodMs / 5.0), ticks(periodMs), 1};
    return thread_policy_set(pthread_mach_thread_np(pthread_self()), THREAD_TIME_CONSTRAINT_POLICY,
                             reinterpret_cast<thread_policy_t>(&policy),
                             THREAD_TIME_CONSTRAINT_POLICY_COUNT) == KERN_SUCCESS;
#else
    (void)periodMs;
    return false;
#endif
}

} // namespace AestraTest
