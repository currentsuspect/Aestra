// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "LiveNoteTake.h"

#include <optional>
#include <vector>

namespace Aestra::Audio {

/**
 * Follows the transport and hands back each finished MIDI take (FD-114, record MIDI). Control thread; call update() every
 * UI frame. A take runs while Record is armed and the song rolls, and ends when either stops.
 */
class NotesRecorder {
public:
    struct Transport {
        bool armed{false};   ///< Record is on, and notes can be recorded here
        bool rolling{false};
        double beat{0.0};    ///< the song position now
        double loopEndBeat{0.0};
    };

    /// The notes of a take that has just ended (possibly none), or nothing.
    std::optional<std::vector<MidiNote>> update(LiveNoteStamps& stamps, const Transport& now) {
        StampedMidiEvent ev;
        const bool running = now.armed && now.rolling;
        if (!m_take && !running) {
            // Listen as soon as Record is armed: a note on the first beat comes before the next frame does.
            // It is only kept once the song rolls; a take shorter than a frame has nothing worth keeping.
            stamps.setRecording(now.armed);
            if (!now.armed) while (stamps.pop(ev)) {}
            return std::nullopt;
        }
        if (!m_take) {
            stamps.setRecording(true);
            m_take.emplace(now.loopEndBeat, stamps.pass());
            m_last = {now.beat, stamps.pass()};
        }
        if (!running && !m_ending) {
            stamps.setRecording(false);
            m_ending = true;
            // Stop may already have moved the playhead back, so that take ends where it was last seen rolling.
            if (now.rolling) m_last = {now.beat, stamps.pass()};
        }
        // The last note may still be on its way in; it belongs to this take, so finish on a later frame.
        const bool complete = m_ending && stamps.settled();
        // At most a queue-full a frame. Once recording is off nothing is added, so that is all of it.
        for (uint32_t n = 0; n < LiveNoteStamps::kCapacity && stamps.pop(ev); ++n) {
            m_take->add(ev);
            if (ev.pass > m_last.pass || (ev.pass == m_last.pass && ev.beat > m_last.beat)) m_last = {ev.beat, ev.pass};
        }
        if (!m_ending) m_last = {now.beat, stamps.pass()};
        if (!complete) return std::nullopt;
        auto notes = m_take->finish(m_last.beat, m_last.pass);
        m_take.reset();
        m_ending = false;
        return notes;
    }

    /// Forget the take: the song it was played over is gone.
    void discard(LiveNoteStamps& stamps) {
        stamps.setRecording(false);
        for (StampedMidiEvent ev; stamps.pop(ev);) {}
        m_take.reset();
        m_ending = false;
    }

    bool running() const { return m_take.has_value(); }

private:
    std::optional<LiveNoteTake> m_take;
    struct Place { double beat{0.0}; uint32_t pass{0}; };
    Place m_last;
    bool m_ending{false};
};

} // namespace Aestra::Audio
