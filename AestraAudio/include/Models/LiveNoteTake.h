// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "PatternSource.h"
#include "Playback/LiveNoteStamps.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace Aestra::Audio {

/**
 * Turns what was played during a take into notes (FD-114, record MIDI). Control thread only; the audio thread just stamps.
 *
 * - A pattern has no pedal, so a held sustain pedal lengthens the notes it was holding.
 * - The same key struck again while it still rings ends the earlier note there.
 * - Under Loop record the position jumps back; a note held across the jump ends at the loop end.
 * - Notes still down at finish() end there.
 */
class LiveNoteTake {
public:
    LiveNoteTake(double framesPerBeat, uint64_t loopEndFrame)
        : m_framesPerBeat(std::max(1.0, framesPerBeat)), m_loopEnd(loopEndFrame) {}

    void add(const StampedMidiEvent& ev) {
        wrapIfJumpedBack(ev.frame);
        const uint8_t kind = ev.status & 0xF0, channel = ev.status & 0x0F;
        if (kind == 0x90 && ev.data2 > 0) {
            endWhere(ev.frame, [&](const Held& h) { return h.is(ev.unitId, channel) && h.pitch == ev.data1; });
            m_held.push_back({ev.unitId, ev.frame, channel, ev.data1, ev.data2, true});
        } else if (kind == 0x80 || kind == 0x90) {
            for (auto& h : m_held)
                if (h.is(ev.unitId, channel) && h.pitch == ev.data1) h.keyDown = false;
            endReleased(ev.unitId, channel, ev.frame);
        } else if (kind == 0xB0 && ev.data1 == 64) {
            const Pedal pedal{ev.unitId, channel};
            const auto at = std::find(m_pedals.begin(), m_pedals.end(), pedal);
            if (ev.data2 >= 64 && at == m_pedals.end()) m_pedals.push_back(pedal);
            if (ev.data2 < 64 && at != m_pedals.end()) m_pedals.erase(at);
            endReleased(ev.unitId, channel, ev.frame);
        }
    }

    /// Everything played, by start then pitch, in song beats. `frame` is where the take stopped.
    std::vector<MidiNote> finish(uint64_t frame) {
        wrapIfJumpedBack(frame);
        endWhere(frame, [](const Held&) { return true; });
        std::sort(m_notes.begin(), m_notes.end(), [](const MidiNote& a, const MidiNote& b) {
            return a.startBeat != b.startBeat ? a.startBeat < b.startBeat : a.pitch < b.pitch;
        });
        return std::move(m_notes);
    }

private:
    struct Held {
        uint64_t unitId, from;
        uint8_t channel, pitch, velocity;
        bool keyDown;
        bool is(uint64_t unit, uint8_t ch) const { return unitId == unit && channel == ch; }
    };
    struct Pedal {
        uint64_t unitId;
        uint8_t channel;
        bool operator==(const Pedal& o) const { return unitId == o.unitId && channel == o.channel; }
    };

    void wrapIfJumpedBack(uint64_t frame) {
        if (frame < m_last) endWhere(std::max(m_last, m_loopEnd), [](const Held&) { return true; });
        m_last = frame;
    }

    void endReleased(uint64_t unit, uint8_t channel, uint64_t frame) {
        if (std::find(m_pedals.begin(), m_pedals.end(), Pedal{unit, channel}) != m_pedals.end()) return;
        endWhere(frame, [&](const Held& h) { return h.is(unit, channel) && !h.keyDown; });
    }

    template <typename Which> void endWhere(uint64_t frame, Which which) {
        for (const auto& h : m_held) {
            if (!which(h)) continue;
            MidiNote note;
            note.pitch = h.pitch;
            note.startBeat = static_cast<double>(h.from) / m_framesPerBeat;
            // Both ends of a very short tap can fall in one audio block; it is still a note.
            note.durationBeats = std::max(kShortestBeats, static_cast<double>(frame - std::min(frame, h.from)) / m_framesPerBeat);
            note.velocity = static_cast<float>(h.velocity) / 127.0f;
            note.unitId = h.unitId;
            m_notes.push_back(note);
        }
        m_held.erase(std::remove_if(m_held.begin(), m_held.end(), which), m_held.end());
    }

    static constexpr double kShortestBeats = 1.0 / 32.0;

    double m_framesPerBeat;
    uint64_t m_loopEnd;
    uint64_t m_last{0};
    std::vector<Held> m_held;
    std::vector<Pedal> m_pedals;
    std::vector<MidiNote> m_notes;
};

} // namespace Aestra::Audio
