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
        double loopEndBeat{0.0};
    };

    /// The notes of a take that has just ended (possibly none), or nothing.
    std::optional<std::vector<MidiNote>> update(LiveNoteStamps& stamps, const Transport& now) {
        StampedMidiEvent ev;
        const bool running = now.armed && now.rolling;
        if (m_discarding) {
            if (!stamps.settled()) return std::nullopt; // one last note of the forgotten take is still on its way in
            drop(stamps);
            m_discarding = false;
        }
        if (!m_take && !running) {
            // Listen as soon as Record is armed: a note on the first beat comes before the next frame does.
            // It is only kept once the song rolls; a take shorter than a frame has nothing worth keeping.
            stamps.setRecording(now.armed);
            if (!now.armed) drop(stamps);
            return std::nullopt;
        }
        if (!m_take) {
            stamps.setRecording(true);
            m_take.emplace(now.loopEndBeat, stamps.place().pass);
        }
        if (!running && !m_ending) {
            stamps.setRecording(false);
            m_ending = true;
            m_end = stamps.place();
        }
        // The last note may still be on its way in; it belongs to this take, so finish on a later frame.
        const bool complete = m_ending && stamps.settled();
        // At most a queue-full a frame. Once recording is off nothing is added, so that is all of it.
        for (uint32_t n = 0; n < LiveNoteStamps::kCapacity && stamps.pop(ev); ++n) {
            m_take->add(ev);
            if (m_ending && (ev.pass > m_end.pass || (ev.pass == m_end.pass && ev.beat > m_end.beat))) m_end = {ev.beat, ev.pass};
        }
        if (!complete) return std::nullopt;
        auto notes = m_take->finish(m_end.beat, m_end.pass);
        m_take.reset();
        m_ending = false;
        return notes;
    }

    /// Forget the take: the song it was played over is gone. Nothing is recorded again until its last note is out.
    void discard(LiveNoteStamps& stamps) {
        stamps.setRecording(false);
        m_take.reset();
        m_ending = false;
        m_discarding = true;
    }

    bool running() const { return m_take.has_value(); }

private:
    static void drop(LiveNoteStamps& stamps) {
        StampedMidiEvent ev;
        for (uint32_t n = 0; n < LiveNoteStamps::kCapacity && stamps.pop(ev); ++n) {}
    }

    std::optional<LiveNoteTake> m_take;
    LiveNoteStamps::Place m_end; ///< where the take ended, while its last note comes in
    bool m_ending{false}, m_discarding{false};
};

} // namespace Aestra::Audio
