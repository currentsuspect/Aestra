// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Plays a short phrase on the Arsenal's sounds while the transport stands still: Muse's ideas, heard before they are
// kept. In time to the sample, and it never moves the playhead or touches the song.
#pragma once

#include "Playback/PatternPlaybackEngine.h"
#include "Plugin/PluginHost.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace Aestra {
namespace Audio {

struct PhraseNote {
    UnitID unit = 0;
    uint32_t start = 0;  ///< frames from the start of the phrase
    uint32_t length = 0; ///< frames
    uint8_t pitch = 60;
    uint8_t velocity = 100;
};

/// play() and stop() belong to one control thread, render() to the audio thread. Lock-free, no allocation in render().
class PhrasePlayer {
public:
    static constexpr size_t kMaxNotes = 1000;

    /// Replaces whatever plays. False when there is nothing to play, or the audio thread is not running to take it.
    bool play(const std::vector<PhraseNote>& notes) {
        const uint32_t take = m_wanted.load(std::memory_order_relaxed) + 1;
        m_wanted.store(take, std::memory_order_release); // from here on the audio thread lets go of the old one
        std::vector<Event> events;
        const size_t count = std::min(notes.size(), kMaxNotes);
        events.reserve(count * 2);
        uint32_t end = 0;
        for (size_t i = 0; i < count; ++i) {
            const PhraseNote& n = notes[i];
            if (n.length == 0 || n.velocity == 0) continue;
            events.push_back({n.unit, take, n.start, n.pitch, n.velocity});
            events.push_back({n.unit, take, n.start + n.length, n.pitch, 0});
            end = std::max(end, n.start + n.length);
        }
        // A note that ends where the next one on the same key begins ends first.
        std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) {
            return a.frame != b.frame ? a.frame < b.frame : (a.velocity == 0) > (b.velocity == 0);
        });
        for (const Event& e : events)
            if (!m_queue->push(e)) { stop(); return false; }
        m_end.store(end, std::memory_order_relaxed);
        m_frame.store(0, std::memory_order_relaxed);
        m_ready.store(take, std::memory_order_release);
        return end > 0;
    }

    void stop() {
        const uint32_t take = m_wanted.load(std::memory_order_relaxed) + 1;
        m_end.store(0, std::memory_order_relaxed);
        m_wanted.store(take, std::memory_order_release);
        m_ready.store(take, std::memory_order_release);
    }

    /// Any thread.
    bool isPlaying() const { return m_finished.load(std::memory_order_acquire) != m_wanted.load(std::memory_order_acquire); }
    uint32_t position() const { return m_frame.load(std::memory_order_relaxed); } ///< frames played so far

    /// Audio thread. @p transportPlaying: the song has started, and the phrase makes way for it.
    void render(const PatternPlaybackEngine::UnitMidiRoute* routes, size_t routeCount, uint32_t frames, bool transportPlaying) noexcept {
        const uint32_t wanted = m_wanted.load(std::memory_order_acquire);
        if (wanted != m_take || (transportPlaying && m_heldCount > 0)) {
            for (size_t i = 0; i < m_heldCount; ++i)
                if (MidiBuffer* to = bufferOf(routes, routeCount, m_held[i].unit)) to->addNoteOff(1, m_held[i].pitch, 0, 0);
            m_heldCount = 0;
        }
        if (wanted != m_take) {
            m_take = wanted;
            m_clock = 0;
        }
        Event e;
        while (m_queue->peek(e) && static_cast<int32_t>(m_take - e.take) > 0) m_queue->pop(); // what the last one left
        if (m_finished.load(std::memory_order_relaxed) == m_take || m_ready.load(std::memory_order_acquire) != m_take) return;
        const uint32_t end = transportPlaying ? 0 : m_end.load(std::memory_order_relaxed);
        const uint64_t until = static_cast<uint64_t>(m_clock) + frames;
        while (m_queue->peek(e)) {
            if (e.take != m_take) break; // of a phrase that starts with the next block
            if (!transportPlaying && e.frame >= until) break;
            m_queue->pop();
            if (!transportPlaying) send(routes, routeCount, e, std::min(frames - 1, e.frame - std::min(e.frame, m_clock)));
        }
        m_clock = static_cast<uint32_t>(std::min<uint64_t>(until, UINT32_MAX));
        m_frame.store(m_clock, std::memory_order_relaxed);
        if (m_clock > end) m_finished.store(m_take, std::memory_order_release);
    }

private:
    struct Event {
        UnitID unit = 0;
        uint32_t take = 0;
        uint32_t frame = 0;
        uint8_t pitch = 0;
        uint8_t velocity = 0; ///< 0 = the note ends
    };
    struct Held { UnitID unit = 0; uint8_t pitch = 0; };

    static MidiBuffer* bufferOf(const PatternPlaybackEngine::UnitMidiRoute* routes, size_t count, UnitID unit) noexcept {
        for (size_t i = 0; i < count; ++i)
            if (routes[i].unitId == unit) return routes[i].midiBuffer;
        return nullptr;
    }

    void send(const PatternPlaybackEngine::UnitMidiRoute* routes, size_t count, const Event& e, uint32_t offset) noexcept {
        MidiBuffer* to = bufferOf(routes, count, e.unit);
        if (!to) return;
        size_t at = 0;
        while (at < m_heldCount && (m_held[at].unit != e.unit || m_held[at].pitch != e.pitch)) ++at;
        if (e.velocity == 0) {
            if (at == m_heldCount) return;
            to->addNoteOff(1, e.pitch, 0, offset);
            m_held[at] = m_held[--m_heldCount];
        } else if (at < m_heldCount) { // the same key again before it was let go
            to->addNoteOff(1, e.pitch, 0, offset);
            to->addNoteOn(1, e.pitch, e.velocity, offset);
        } else if (m_heldCount < m_held.size()) { // with no room to remember it, a note could hang: leave it out
            to->addNoteOn(1, e.pitch, e.velocity, offset);
            m_held[m_heldCount++] = {e.unit, e.pitch};
        }
    }

    /// Room for a whole phrase behind one that was cut short. On the heap: it is 96 KB, and an engine on the stack has
    /// to fit in the 1 MB Windows gives a thread. Made once with the player, never by render().
    using Queue = LockFreeSPSCQueue<Event, kMaxNotes * 4 + 8>;
    const std::unique_ptr<Queue> m_queue = std::make_unique<Queue>();
    std::atomic<uint32_t> m_wanted{0}, m_ready{0}, m_finished{0}, m_end{0}, m_frame{0};
    // Audio thread only.
    std::array<Held, 64> m_held{};
    size_t m_heldCount = 0;
    uint32_t m_take = 0, m_clock = 0;
};

static_assert(sizeof(PhrasePlayer) < 4096, "PhrasePlayer sits inside AudioEngine: keep its queue off the stack");

} // namespace Audio
} // namespace Aestra
