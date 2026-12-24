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
        uint64_t frame{0};   ///< the song position now
        double framesPerBeat{1.0};
        uint64_t loopEndFrame{0};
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
            m_take.emplace(now.framesPerBeat, now.loopEndFrame);
            m_last = now.frame;
        }
        if (!running) stamps.setRecording(false);
        while (stamps.pop(ev)) {
            m_take->add(ev);
            m_last = ev.frame;
        }
        if (running) {
            m_last = now.frame;
            return std::nullopt;
        }
        // Stop may already have moved the playhead back, so the take ends where it was last seen rolling.
        auto notes = m_take->finish(m_last);
        m_take.reset();
        return notes;
    }

    bool running() const { return m_take.has_value(); }

private:
    std::optional<LiveNoteTake> m_take;
    uint64_t m_last{0};
};

} // namespace Aestra::Audio
