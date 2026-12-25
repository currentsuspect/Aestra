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
 * - When the loop goes round, a note held across it ends at the loop end.
 * - Notes still down at finish() end there.
 */
class LiveNoteTake {
public:
    /// `pass` is LiveNoteStamps::pass() when the take starts.
    explicit LiveNoteTake(double loopEndBeat, uint32_t pass = 0) : m_loopEnd(loopEndBeat), m_pass(pass) {}

    void add(const StampedMidiEvent& ev) {
        followTo(ev.beat, ev.pass);
        const uint8_t kind = ev.status & 0xF0, channel = ev.status & 0x0F;
        if (kind == 0x90 && ev.data2 > 0) {
            endWhere(ev.beat, [&](const Held& h) { return h.is(ev.unitId, channel) && h.pitch == ev.data1; });
            m_held.push_back({ev.unitId, ev.beat, channel, ev.data1, ev.data2, true});
        } else if (kind == 0x80 || kind == 0x90) {
            for (auto& h : m_held)
                if (h.is(ev.unitId, channel) && h.pitch == ev.data1) h.keyDown = false;
            endReleased(ev.unitId, channel, ev.beat);
        } else if (kind == 0xB0 && ev.data1 == 64) {
            const Pedal pedal{ev.unitId, channel};
            const auto at = std::find(m_pedals.begin(), m_pedals.end(), pedal);
            if (ev.data2 >= 64 && at == m_pedals.end()) m_pedals.push_back(pedal);
            if (ev.data2 < 64 && at != m_pedals.end()) m_pedals.erase(at);
            endReleased(ev.unitId, channel, ev.beat);
        }
    }

    /// Everything played, by start then pitch, in song beats. The take stopped at `beat`, on loop pass `pass`.
    std::vector<MidiNote> finish(double beat, uint32_t pass = 0) {
        followTo(beat, pass);
        endWhere(beat, [](const Held&) { return true; });
        std::sort(m_notes.begin(), m_notes.end(), [](const MidiNote& a, const MidiNote& b) {
            return a.startBeat != b.startBeat ? a.startBeat < b.startBeat : a.pitch < b.pitch;
        });
        return std::move(m_notes);
    }

private:
    struct Held {
        uint64_t unitId;
        double from;
        uint8_t channel, pitch, velocity;
        bool keyDown;
        bool is(uint64_t unit, uint8_t ch) const { return unitId == unit && channel == ch; }
    };
    struct Pedal {
        uint64_t unitId;
        uint8_t channel;
        bool operator==(const Pedal& o) const { return unitId == o.unitId && channel == o.channel; }
    };

    // The position alone cannot tell: held from beat 1 to beat 2 of the next pass, it only ever moved forward.
    void followTo(double beat, uint32_t pass) {
        // A tempo change rounds the position to a whole frame, which can step it back by a hair.
        const bool soughtBack = beat < m_last - 1e-3;
        if (pass != m_pass) endWhere(std::max(m_last, m_loopEnd), [](const Held&) { return true; });
        else if (soughtBack) endWhere(m_last, [](const Held&) { return true; });
        m_last = beat;
        m_pass = pass;
    }

    void endReleased(uint64_t unit, uint8_t channel, double beat) {
        if (std::find(m_pedals.begin(), m_pedals.end(), Pedal{unit, channel}) != m_pedals.end()) return;
        endWhere(beat, [&](const Held& h) { return h.is(unit, channel) && !h.keyDown; });
    }

    template <typename Which> void endWhere(double beat, Which which) {
        for (const auto& h : m_held) {
            if (!which(h)) continue;
            MidiNote note;
            note.pitch = h.pitch;
            note.startBeat = h.from;
            // Both ends of a very short tap can fall in one audio block; it is still a note.
            note.durationBeats = std::max(kShortestBeats, beat - h.from);
            note.velocity = static_cast<float>(h.velocity) / 127.0f;
            note.unitId = h.unitId;
            m_notes.push_back(note);
        }
        m_held.erase(std::remove_if(m_held.begin(), m_held.end(), which), m_held.end());
    }

    static constexpr double kShortestBeats = 1.0 / 32.0;

    double m_loopEnd;
    double m_last{0.0};
    uint32_t m_pass;
    std::vector<Held> m_held;
    std::vector<Pedal> m_pedals;
    std::vector<MidiNote> m_notes;
};

} // namespace Aestra::Audio
