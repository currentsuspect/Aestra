// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <atomic>
#include <cstdint>

namespace Aestra {
namespace Audio {

/** @brief What happens at the edges of playback: how a play starts and what a stop does to sound. */
struct TransportStartState {
    std::atomic<bool> holdForSchedule{false}; ///< live app: park a play start until its notes are queued
    std::atomic<bool> stopCutsSound{false};   ///< preference: stop = hard stop (cut), not release
    std::atomic<bool> releaseRequested{false}; ///< audio thread: send note releases to instrument units
    std::atomic<bool> commandsOnly{false};     ///< manual render: a block applies queued commands, then stops
    std::atomic<bool> commandsOnlyRestarted{false}; ///< manual render: one of those blocks applied a restart
    uint32_t holdFramesLeft{0};                ///< audio thread: hold budget left for the current start
    float requestedBpm{0.0f}; ///< control thread: the tempo last sent to the audio thread while playing

    /// Manual render: command-only blocks on or off. Turning them on forgets an earlier restart.
    void setCommandsOnly(bool on) {
        if (on)
            commandsOnlyRestarted.store(false, std::memory_order_relaxed);
        commandsOnly.store(on, std::memory_order_relaxed);
    }
    bool restartedCommandsOnly() const { return commandsOnlyRestarted.load(std::memory_order_relaxed); }
};

} // namespace Audio
} // namespace Aestra
