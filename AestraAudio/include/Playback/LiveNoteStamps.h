// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "LiveMidiQueue.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

namespace Aestra::Audio {

/// One live MIDI event, stamped with where in the song it sounded. In beats: a tempo change moves every frame.
struct StampedMidiEvent {
    uint64_t unitId{0};
    double beat{0.0};
    uint32_t pass{0}; ///< how many times the loop had gone round by then
    uint8_t status{0}, data1{0}, data2{0};
};

/**
 * What was played live while the song rolled, on its way from the audio thread to the recorder (FD-114, record MIDI).
 * One producer (the audio thread, stamp()) and one consumer (the control thread, pop()). No locks, no allocation.
 */
class LiveNoteStamps {
public:
    static constexpr uint32_t kCapacity = 4096; // popped every UI frame; this covers a UI stalled for seconds

    /// Control thread. The recorder pops what is left from an earlier take before it starts the next.
    void setRecording(bool on) noexcept { m_on.store(on, std::memory_order_seq_cst); }

    /// Control thread, after setRecording(false): false while the audio thread is still putting one last event in.
    bool settled() const noexcept { return !m_stamping.load(std::memory_order_seq_cst); }

    /// Where the song is: the beat, and how many times the loop had gone round by then. Always from one moment.
    struct Place {
        double beat{0.0};
        uint32_t pass{0};
    };
    /// Audio thread: the playhead went from the loop end to its start.
    void loopWrapped() noexcept { m_pass = (m_pass + 1) & kPassMask; }
    /// Audio thread, while the song rolls: it is at `beat` now.
    void rolledTo(double beat) noexcept {
        const auto steps = static_cast<uint64_t>(std::max(0.0, beat) * kStepsPerBeat + 0.5);
        m_place.store((steps << kPassBits) | m_pass, std::memory_order_release);
    }
    /// Control thread: the last place the song was at while it rolled. Stop moving the playhead does not change it.
    Place place() const noexcept {
        const uint64_t both = m_place.load(std::memory_order_acquire);
        return {static_cast<double>(both >> kPassBits) / kStepsPerBeat, static_cast<uint32_t>(both & kPassMask)};
    }

    /// Audio thread: keep `ev`, sounding at song position `beat`, if a take is running and the song rolls.
    void stamp(const LiveMidiQueue::Event& ev, bool rolling, double beat) noexcept {
        stamp(ev, rolling, beat, [] {});
    }
    /// `accepted` runs once the event is let in and before it is there to pop: a test puts the control thread's work there.
    template <typename Accepted>
    void stamp(const LiveMidiQueue::Event& ev, bool rolling, double beat, Accepted&& accepted) noexcept {
        if (!rolling) return;
        // Raised before m_on is read (both seq_cst), so a take that switched it off either stops this event or sees it coming.
        m_stamping.store(true, std::memory_order_seq_cst);
        if (m_on.load(std::memory_order_seq_cst)) {
            accepted();
            push(ev, beat);
        }
        m_stamping.store(false, std::memory_order_seq_cst);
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
    void push(const LiveMidiQueue::Event& ev, double beat) noexcept {
        const uint32_t head = m_head.load(std::memory_order_relaxed), next = (head + 1) & (kCapacity - 1);
        if (next == m_tail.load(std::memory_order_acquire)) {
            m_lost.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        m_events[head] = {ev.unitId, beat, m_pass, ev.status, ev.data1, ev.data2};
        m_head.store(next, std::memory_order_release);
    }

    std::array<StampedMidiEvent, kCapacity> m_events{};
    std::atomic<uint32_t> m_head{0}, m_tail{0}, m_lost{0};
    // One word, so the two are never from different moments: 44 bits of beat in steps of a millionth, 20 of pass.
    static constexpr uint32_t kPassBits = 20, kPassMask = (1u << kPassBits) - 1;
    static constexpr double kStepsPerBeat = 1 << 20;
    std::atomic<uint64_t> m_place{0};
    uint32_t m_pass{0}; // audio thread
    std::atomic<bool> m_on{false}, m_stamping{false};
};

} // namespace Aestra::Audio
