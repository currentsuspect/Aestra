// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Plugin/HostTransport.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief Two slots used in turn between one writing and one reading thread. Neither ever waits.
 *
 * With one slot, a writer that came while the reader was copying it out had nowhere to go. The second part of a callback
 * split at a loop point comes at that very moment, and when the system had paused the reader there, the part was lost: a gap
 * in the plugin's sound. The reader empties the slots in order, so once it has started on the newest one the other is free.
 */
class PluginHandOff {
public:
    enum State : uint8_t { Free, Writing, Posted, Reading };

    struct Slot {
        std::vector<float> audio; ///< interleaved
        std::vector<uint8_t> midi;
        size_t midiBytes = 0;
        HostTransport transport; ///< the block's tempo and playhead
        /// Where it starts on the input timeline, carried to the helper and back so its result plays exactly one chunk later (#1229).
        uint64_t start = 0;
        uint32_t frames = 0;
        uint64_t serial = 0; ///< which chunk this is, or whose result: counts up for as long as the plugin lives
        std::atomic<uint8_t> state{Free}; ///< everything above belongs to the thread that took it out of Free or Posted

        bool take(State from, State to) {
            uint8_t expected = from;
            return state.compare_exchange_strong(expected, to, std::memory_order_acq_rel);
        }
        void post() { state.store(Posted, std::memory_order_release); }
        void release() { state.store(Free, std::memory_order_release); }
    };

    /// Neither thread runs.
    void reset(size_t samples, size_t midiBytes) {
        for (Slot& slot : m_slots) {
            slot.audio.assign(samples, 0.0f);
            slot.midi.assign(midiBytes, 0);
            slot.midiBytes = 0;
            slot.frames = 0;
            slot.release();
        }
        m_write = m_read = 0;
    }

    // --- Writer ---
    /// The newest slot, to add to it, when the reader has not started on it. post() it again afterwards.
    Slot* reopenNewest() {
        Slot& newest = m_slots[m_write ^ 1u];
        return newest.take(Posted, Writing) ? &newest : nullptr;
    }
    /// The next slot to fill and post(), or null when the reader is two behind.
    Slot* claimFree() {
        Slot& next = m_slots[m_write];
        if (!next.take(Free, Writing)) return nullptr;
        m_write ^= 1u;
        return &next;
    }

    // --- Reader ---
    /// The oldest posted slot, or null. release() it when it is copied out.
    Slot* claimPosted() {
        Slot& oldest = m_slots[m_read];
        if (!oldest.take(Posted, Reading)) return nullptr;
        m_read ^= 1u;
        return &oldest;
    }

    bool empty() const {
        return m_slots[0].state.load(std::memory_order_acquire) == Free && m_slots[1].state.load(std::memory_order_acquire) == Free;
    }

private:
    std::array<Slot, 2> m_slots;
    uint32_t m_write = 0; ///< writer only
    uint32_t m_read = 0;  ///< reader only
};

} // namespace Audio
} // namespace Aestra
