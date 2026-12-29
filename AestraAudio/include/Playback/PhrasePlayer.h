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
            const uint16_t which = static_cast<uint16_t>(i);
            events.push_back({n.unit, take, n.start, n.pitch, n.velocity, which});
            events.push_back({n.unit, take, n.start + n.length, n.pitch, 0, which});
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
        const bool endAll = wanted != m_take || transportPlaying;
        for (size_t i = 0; i < m_heldCount;) {
            m_held[i].ending = m_held[i].ending || endAll;
            if (m_held[i].ending && endNote(routes, routeCount, m_held[i], 0)) m_held[i] = m_held[--m_heldCount];
            else ++i;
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
        uint16_t note = 0;    ///< which note of the phrase
    };
    struct Held {
        UnitID unit = 0;
        uint8_t pitch = 0;
        uint16_t note = 0;
        bool ending = false; ///< over, but its sound has not been told: muted, or no room in the block
    };

    static const PatternPlaybackEngine::UnitMidiRoute* routeOf(const PatternPlaybackEngine::UnitMidiRoute* routes, size_t count, UnitID unit) noexcept {
        for (size_t i = 0; i < count; ++i)
            if (routes[i].unitId == unit) return routes[i].midiBuffer ? &routes[i] : nullptr;
        return nullptr;
    }

    /// True once there is nothing left to tell the sound. A muted one is not run, so it would never read its note-off. The
    /// end also waits for a sound that is gone: it comes back with undo, and would ring on.
    static bool endNote(const PatternPlaybackEngine::UnitMidiRoute* routes, size_t count, const Held& held, uint32_t offset) noexcept {
        const auto* to = routeOf(routes, count, held.unit);
        return to && to->heard && to->midiBuffer->addNoteOff(1, held.pitch, 0, offset);
    }

    void send(const PatternPlaybackEngine::UnitMidiRoute* routes, size_t count, const Event& e, uint32_t offset) noexcept {
        const auto* to = routeOf(routes, count, e.unit);
        size_t at = 0;
        while (at < m_heldCount && (m_held[at].unit != e.unit || m_held[at].pitch != e.pitch)) ++at;
        if (e.velocity == 0) {
            if (at == m_heldCount || m_held[at].note != e.note) return; // the same key has been struck again since
            if (endNote(routes, count, m_held[at], offset)) m_held[at] = m_held[--m_heldCount];
            else m_held[at].ending = true;
            return;
        }
        if (!to || !to->heard) return;
        if (at < m_heldCount) { // the same key again before it was let go
            if (!endNote(routes, count, m_held[at], offset)) return;
            m_held[at] = m_held[--m_heldCount];
        }
        for (size_t i = 0; m_heldCount == m_held.size() && i < m_heldCount; ++i) // full: what waits for a sound that is gone makes room
            if (m_held[i].ending && !routeOf(routes, count, m_held[i].unit)) m_held[i] = m_held[--m_heldCount];
        // With no room to remember it, a note could hang: leave it out.
        if (m_heldCount < m_held.size() && to->midiBuffer->addNoteOn(1, e.pitch, e.velocity, offset))
            m_held[m_heldCount++] = {e.unit, e.pitch, e.note, false};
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
