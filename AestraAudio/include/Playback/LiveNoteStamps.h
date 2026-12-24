// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "LiveMidiQueue.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace Aestra::Audio {

/// One live MIDI event, stamped with the song position it sounded at.
struct StampedMidiEvent {
    uint64_t unitId{0};
    uint64_t frame{0};
    uint8_t status{0}, data1{0}, data2{0};
};

/**
 * What was played live while the song rolled, on its way from the audio thread to the recorder (FD-114, record MIDI).
 * One producer (the audio thread, stamp()) and one consumer (the control thread, pop()). No locks, no allocation.
 */
class LiveNoteStamps {
public:
    /// Control thread. The recorder pops what is left from an earlier take before it starts the next.
    void setRecording(bool on) noexcept { m_on.store(on, std::memory_order_release); }

    /// Audio thread: keep `ev`, sounding at song position `frame`, if a take is running and the song rolls.
    void stamp(const LiveMidiQueue::Event& ev, bool rolling, uint64_t frame) noexcept {
        if (!rolling || !m_on.load(std::memory_order_acquire)) return;
        const uint32_t head = m_head.load(std::memory_order_relaxed), next = (head + 1) & (kCapacity - 1);
        if (next == m_tail.load(std::memory_order_acquire)) {
            m_lost.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        m_events[head] = {ev.unitId, frame, ev.status, ev.data1, ev.data2};
        m_head.store(next, std::memory_order_release);
    }

    /// Control thread. False when there is nothing waiting.
    bool pop(StampedMidiEvent& out) noexcept {
        const uint32_t tail = m_tail.load(std::memory_order_relaxed);
        if (tail == m_head.load(std::memory_order_acquire)) return false;
        out = m_events[tail];
        m_tail.store((tail + 1) & (kCapacity - 1), std::memory_order_release);
        return true;
    }

    /// Events dropped because nobody popped in time, since the last call.
    uint32_t takeLost() noexcept { return m_lost.exchange(0, std::memory_order_relaxed); }

private:
    static constexpr uint32_t kCapacity = 4096; // popped every UI frame; this covers a UI stalled for seconds
    std::array<StampedMidiEvent, kCapacity> m_events{};
    std::atomic<uint32_t> m_head{0}, m_tail{0}, m_lost{0};
    std::atomic<bool> m_on{false};
};

} // namespace Aestra::Audio
