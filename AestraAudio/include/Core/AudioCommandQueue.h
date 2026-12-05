// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraThreading.h"
#include "RealtimeThreadGuard.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

namespace Aestra {
namespace Audio {

/**
 * @brief Command types exchanged between UI/engine and the audio thread.
 *
 * These are intentionally minimal POD types to keep the RT path allocation-free.
 * Extend cautiously; prefer fixed-size payloads and preallocated pools.
 */
enum class AudioQueueCommandType : uint8_t {
    None = 0,
    SetTransportState, // value1: 1.0 = play, 0.0 = stop; samplePos used for seek
    SetTrackVolume,    // channelId (preferred) or trackIndex, value1
    SetTrackPan,       // channelId (preferred) or trackIndex, value1 (-1..1)
    SetTrackMute,      // channelId (preferred) or trackIndex, value1 (0/1)
    SetTrackSolo,      // channelId (preferred) or trackIndex, value1 (0/1)
    LoadProjectState,
    UpdateClipState,
    StartPreview,
    StopPreview,
    SetMetronomeEnabled,
    MetronomeCountInStart, // value1 = beats to count
    MetronomeCountInStop,
    AuditionUnit, // trackIndex = unitId, value1 = note (< 0: stop this unit's auditions), value2 = velocity 0..1,
                  // samplePos = note length in frames (0: an eighth of a second, the piano roll's click)
    // Playback context (PlaybackContextController, PR 3): value1 = pattern mode (0/1),
    // value2 = pattern loop length in beats, trackIndex = audition mode (0/1),
    // samplePos = context generation. Applied in the same drain as SetTransportState,
    // so a block can never render one transition's transport with another's context.
    SetPlaybackContext,
    // Tempo change that keeps the playhead on its beat: value1 = new BPM, value2 = old BPM.
    // The audio thread rescales the playhead by old/new in the same block it switches tempo.
    SetTempoKeepingBeat,
    // Recording session active (TrackManager capture start/end): value1 = 1.0 recording, 0.0 not.
    // While recording, the transport playhead does not wrap at the loop end: a take isn't itself looping,
    // so a wrapped playhead is misleading. Scheduling is untouched.
    SetRecording,
};

/**
 * @brief Sentinel samplePos for a SetTransportState stop that must preserve the
 *        audio thread's current playhead rather than seek.
 *
 * A pause has to stop transport without moving position. The UI-cached position
 * lags the audio thread by up to a few buffers, so committing it would rewind the
 * transport under rapid pause/play toggling (#590). Pause therefore sends this
 * sentinel; the audio thread resolves it to its own authoritative m_globalSamplePos
 * and the UI-side echo leaves the cached position for the next engine sync. No real
 * seek ever targets UINT64_MAX (~12 million years at 48 kHz), so it is unambiguous.
 */
inline constexpr uint64_t kTransportPreservePosition = UINT64_MAX;

// Ensure cache-friendly alignment for RT path
struct alignas(32) AudioQueueCommand {
    AudioQueueCommandType type{AudioQueueCommandType::None};
    uint32_t trackIndex{0};   // For track-scoped commands
    float value1{0.0f};       // Generic value (gain/pan/mute flag/etc.)
    float value2{0.0f};       // Optional secondary value
    uint64_t samplePos{0};    // For seeks / absolute positions
    uint32_t channelId{0};    // Stable mixer channel ID; translated through ChannelSlotMap
    uint32_t payloadIndex{0}; // Optional external payload reference
};

/**
 * @brief Single-producer/single-consumer command queue for UI → Audio.
 *
 * Uses the existing lock-free ring buffer from AestraCore. Capacity is fixed to
 * avoid allocations and keep RT guarantees.
 */
class AudioCommandQueue {
public:
    static constexpr size_t kQueueCapacity = 1024;

    // Edge commands carry transitions the audio thread cannot reconstruct from
    // persistent state (play/stop/seek, count-in start/stop). They must not
    // disappear silently; state commands (volume/pan/mute/solo) may drop, with
    // the engine converging on the next update. See #913.
    static constexpr bool isEdgeCommand(AudioQueueCommandType type) noexcept {
        return type == AudioQueueCommandType::SetTransportState ||
               type == AudioQueueCommandType::SetPlaybackContext ||
               type == AudioQueueCommandType::MetronomeCountInStart ||
               type == AudioQueueCommandType::MetronomeCountInStop;
    }

    bool push(const AudioQueueCommand& cmd) {
        const bool ok = m_queue.push(cmd);
        if (!ok) {
            // Drop-newest policy: keep audio thread deterministic; UI can observe drops via telemetry.
            m_dropped.fetch_add(1, std::memory_order_relaxed);
            return false;
        }

        const uint32_t depth = static_cast<uint32_t>(m_queue.size());
        uint32_t prev = m_maxDepth.load(std::memory_order_relaxed);
        while (depth > prev &&
               !m_maxDepth.compare_exchange_weak(prev, depth, std::memory_order_relaxed, std::memory_order_relaxed)) {}
        return true;
    }

    // Bounded reliable delivery for edge commands. Non-RT producers only: spins
    // up to timeoutMs waiting for space, so a transient flood delays the edge
    // instead of losing it. True means accepted into the FIFO (ordered drain
    // still applies); false means dropped after the deadline and counted in
    // both droppedCount() and edgeDroppedCount() — callers must fail loudly.
    // The 200 ms default covers draining a fully flooded queue at 16 cmds per
    // ~10 ms block; it only ever engages when the queue is pathologically
    // full, never on the hot path. Never call from the audio thread: misuse
    // degrades to a single non-blocking attempt.
    bool pushReliable(const AudioQueueCommand& cmd, uint32_t timeoutMs = 200) {
        if (reportRealtimeMisuse("AudioCommandQueue::pushReliable")) {
            if (m_queue.push(cmd)) {
                return true;
            }
            m_dropped.fetch_add(1, std::memory_order_relaxed);
            m_edgeDropped.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        for (;;) {
            if (push(cmd)) {
                return true;
            }
            // push() already counted this attempt in m_dropped; rewind it so a
            // retried edge is counted exactly once, on final failure below.
            m_dropped.fetch_sub(1, std::memory_order_relaxed);
            if (std::chrono::steady_clock::now() >= deadline) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        m_dropped.fetch_add(1, std::memory_order_relaxed);
        m_edgeDropped.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    bool pop(AudioQueueCommand& outCmd) { return m_queue.pop(outCmd); }

    bool empty() const { return m_queue.isEmpty(); }

    uint32_t approxDepth() const noexcept { return static_cast<uint32_t>(m_queue.size()); }

    uint32_t maxDepth() const noexcept { return m_maxDepth.load(std::memory_order_relaxed); }

    uint64_t droppedCount() const noexcept { return m_dropped.load(std::memory_order_relaxed); }

    uint64_t edgeDroppedCount() const noexcept { return m_edgeDropped.load(std::memory_order_relaxed); }

    static constexpr uint32_t capacity() noexcept {
        return static_cast<uint32_t>(Aestra::LockFreeRingBuffer<AudioQueueCommand, kQueueCapacity>::capacity());
    }

private:
    Aestra::LockFreeRingBuffer<AudioQueueCommand, kQueueCapacity> m_queue;
    std::atomic<uint64_t> m_dropped{0};
    std::atomic<uint64_t> m_edgeDropped{0};
    std::atomic<uint32_t> m_maxDepth{0};
};

} // namespace Audio
} // namespace Aestra
