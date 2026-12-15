// © 2026 Aestra Studios — All Rights Reserved.
// PatternContentEditDuringPlaybackTest
//
// Regression for #823: editing Arsenal steps while playing must neither sound
// a placed step before the playhead reaches it nor leave a deleted step
// ringing, and an edit must never re-fire notes that are currently sounding
// (the flam). Transport-entry catch-up (resuming a note already in progress
// when playback starts / seeks) must keep working.

#include "Playback/PatternPlaybackEngine.h"
#include "Models/PatternManager.h"
#include "Models/PatternSource.h"
#include "Models/UnitManager.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <vector>

using namespace Aestra;
using namespace Aestra::Audio;

namespace {

constexpr int kSampleRate = 48000;
constexpr uint64_t kBeat = 24000; // 120 BPM
constexpr uint64_t kLoopLength = kBeat * 4;
constexpr int kLookahead = static_cast<int>(kBeat * 2);
constexpr int kBlockSize = 512;

int g_failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        ++g_failures;
    }
}

struct NoteOn {
    uint64_t frame;
    uint8_t pitch;
};

struct MidiEventRecord {
    uint64_t frame;
    uint8_t status; // high nibble of the status byte
    uint8_t pitch;
    uint8_t velocity;
    uint32_t noteId;
};

class Harness {
public:
    explicit Harness(UnitType unitType = UnitType::Sampler) : m_engine(&m_clock, &m_patternMgr, &m_unitMgr) {
        m_unitId = m_unitMgr.createUnit("kick", unitType);
        MidiPayload payload;
        // One long gate per beat so a mid-edit "currently sounding" state exists.
        for (double beat : {0.0, 1.0, 2.0, 3.0}) {
            MidiNote note;
            note.pitch = 60 + static_cast<int>(beat);
            note.startBeat = beat;
            note.durationBeats = 1.0;
            note.velocity = 100.0f / 127.0f;
            note.unitId = m_unitId;
            payload.notes.push_back(note);
        }
        m_patternId = m_patternMgr.createMidiPattern("t", 4.0, payload);
    }

    void schedule() { m_engine.schedulePatternInstance(m_patternId, 0.0, 1); }

    // What TrackManager::patternContentEdited() forwards to when the Arsenal
    // grid or Piano Roll mutates pattern notes.
    void contentEdited() { m_engine.patternContentEdited(); }

    // Refill + process [from, to) one block at a time; returns note-ons observed
    // and (optionally) every MIDI event when eventLog is provided.
    std::vector<NoteOn> run(uint64_t from, uint64_t to, std::vector<MidiEventRecord>* eventLog = nullptr) {
        std::vector<NoteOn> ons;
        MidiBuffer buffer;
        std::vector<PatternPlaybackEngine::UnitMidiRoute> routes{{m_unitId, &buffer}};
        for (uint64_t f = from; f < to; f += kBlockSize) {
            const int size = static_cast<int>(std::min<uint64_t>(kBlockSize, to - f));
            m_engine.refillWindow(f, kSampleRate, kLookahead, kLoopLength);
            buffer.clear();
            m_engine.processAudio(f, size, routes.data(), routes.size());
            for (size_t i = 0; i < buffer.getEventCount(); ++i) {
                const auto& ev = buffer.getEvent(i);
                const uint8_t status = static_cast<uint8_t>(ev.data[0] & 0xF0);
                if (eventLog)
                    eventLog->push_back({f + ev.sampleOffset, status, ev.data[1], ev.data[2], ev.noteId});
                if (status == 0x90 && ev.data[2] != 0) {
                    ons.push_back({f + ev.sampleOffset, ev.data[1]});
                }
            }
        }
        return ons;
    }

    PatternManager& patterns() { return m_patternMgr; }
    PatternID patternId() const { return m_patternId; }
    uint64_t unitValue() const { return m_unitId; }

private:
    TimelineClock m_clock{120.0};
    PatternManager m_patternMgr;
    UnitManager m_unitMgr;
    PatternPlaybackEngine m_engine;
    UnitID m_unitId{};
    PatternID m_patternId{};
};

std::vector<NoteOn> onsFor(const std::vector<NoteOn>& ons, uint8_t pitch) {
    std::vector<NoteOn> out;
    std::copy_if(ons.begin(), ons.end(), std::back_inserter(out),
                 [pitch](const NoteOn& n) { return n.pitch == pitch; });
    return out;
}

bool firesNear(const std::vector<NoteOn>& ons, uint8_t pitch, uint64_t frame) {
    return std::any_of(ons.begin(), ons.end(), [pitch, frame](const NoteOn& n) {
        return n.pitch == pitch && std::llabs(static_cast<long long>(n.frame) - static_cast<long long>(frame)) < kBlockSize;
    });
}

size_t countNoteOns(const std::vector<MidiEventRecord>& events, uint8_t pitch) {
    return static_cast<size_t>(std::count_if(events.begin(), events.end(), [pitch](const MidiEventRecord& event) {
        return event.status == 0x90 && event.pitch == pitch && event.velocity != 0;
    }));
}

size_t countNoteOffs(const std::vector<MidiEventRecord>& events, uint8_t pitch) {
    return static_cast<size_t>(std::count_if(events.begin(), events.end(), [pitch](const MidiEventRecord& event) {
        return event.status == 0x80 && event.pitch == pitch;
    }));
}

} // namespace

int main() {
    // --- Scenario A: deleting a queued step silences it; sounding notes don't re-fire.
    {
        Harness fx;
        fx.schedule();
        (void)fx.run(0, 20000); // into the middle of beat 0's one-beat gate

        auto& patterns = fx.patterns();
        patterns.applyPatch(fx.patternId(), [](PatternSource& p) {
            if (!p.isMidi())
                return;
            auto& notes = std::get<MidiPayload>(p.payload).notes;
            notes.erase(std::remove_if(notes.begin(), notes.end(),
                                       [](const MidiNote& n) {
                                           return std::fabs(n.startBeat - 1.0) < 0.001;
                                       }),
                        notes.end());
        });
        fx.contentEdited();

        auto later = fx.run(20000, 72000);
        check(onsFor(later, 61).empty(), "deleted step must not fire after the edit");
        check(onsFor(later, 60).empty(), "the note sounding at edit time must not be re-fired (no flam)");
    }

    // --- Scenario B: a note added under the playhead resumes now and next pass;
    //     placement ahead enters at its exact frame.
    {
        Harness fx;
        fx.schedule();
        (void)fx.run(0, 20000);

        const uint64_t unit = fx.unitValue();
        fx.patterns().applyPatch(fx.patternId(), [unit](PatternSource& p) {
            if (!p.isMidi())
                return;
            auto& notes = std::get<MidiPayload>(p.payload).notes;
            MidiNote behind;
            behind.pitch = 64;
            behind.startBeat = 0.5; // frame 12000 — already behind the playhead
            behind.durationBeats = 1.0;
            behind.velocity = 100.0f / 127.0f;
            behind.unitId = unit;
            MidiNote ahead = behind;
            ahead.pitch = 65;
            ahead.startBeat = 1.5; // frame 36000 — ahead of the playhead
            notes.push_back(behind);
            notes.push_back(ahead);
        });
        fx.contentEdited();

        std::vector<MidiEventRecord> events;
        auto restOfPass1 = fx.run(20000, 96000, &events);
        check(onsFor(restOfPass1, 64).size() == 1 && firesNear(restOfPass1, 64, 20000),
              "step placed under the playhead resumes once near the edit frame");
        check(onsFor(restOfPass1, 65).size() == 1 && firesNear(restOfPass1, 65, 36000),
              "step placed ahead of the playhead fires once at its exact frame");

        auto pass2 = fx.run(96000, 168000, &events);
        check(onsFor(pass2, 64).size() == 1 && firesNear(pass2, 64, 96000 + 12000),
              "behind-playhead placement fires exactly once on the next pass");
        check(countNoteOns(events, 64) == 2 && countNoteOffs(events, 64) == 2,
              "each resumed or repeated note gets exactly one note-off");
    }

    // --- Scenario C: transport-entry catch-up still resumes an in-progress note once.
    {
        Harness fx;
        fx.schedule();
        // Enter playback mid-gate of beat 2 (gate spans frames 48000..72000).
        auto entered = fx.run(60000, 64000);
        check(onsFor(entered, 62).size() == 1, "entering playback mid-gate resumes the note exactly once");
    }

    // --- Scenario D (#823 review): deleting a step MID-GATE must still deliver
    //     exactly one note-off — the voice must not hang after the edit.
    {
        Harness fx;
        fx.schedule();
        std::vector<MidiEventRecord> preEdit;
        (void)fx.run(0, 12000, &preEdit); // into beat 0's gate (frames 0..24000)
        const auto onsBefore = std::count_if(preEdit.begin(), preEdit.end(), [](const MidiEventRecord& e) {
            return e.status == 0x90 && e.pitch == 60 && e.velocity != 0;
        });
        const auto offsBefore = std::count_if(preEdit.begin(), preEdit.end(), [](const MidiEventRecord& e) {
            return e.status == 0x80 && e.pitch == 60;
        });
        check(onsBefore == 1, "beat-0 ON fired before the edit");
        check(offsBefore == 0, "no premature OFF before the edit");

        fx.patterns().applyPatch(fx.patternId(), [](PatternSource& p) {
            if (!p.isMidi())
                return;
            auto& notes = std::get<MidiPayload>(p.payload).notes;
            notes.erase(std::remove_if(notes.begin(), notes.end(),
                                       [](const MidiNote& n) {
                                           return std::fabs(n.startBeat) < 0.001;
                                       }),
                        notes.end());
        });
        fx.contentEdited();

        std::vector<MidiEventRecord> postEdit;
        (void)fx.run(12000, 48000, &postEdit);
        const auto offsAfter = std::count_if(postEdit.begin(), postEdit.end(), [](const MidiEventRecord& e) {
            return e.status == 0x80 && e.pitch == 60;
        });
        check(offsAfter == 1, "deleting a sounding step delivers exactly one note-off");
    }

    // --- Note identity (#1001): an edit that moves and resizes a SOUNDING note keeps its note-off
    // on the voice that is playing. The re-queued off is computed from the edited note (a new
    // occurrence id), so it must be routed to the id the note-on carried, or the voice never stops.
    {
        Harness fx;
        fx.schedule();
        std::vector<MidiEventRecord> events;
        (void)fx.run(0, 30000, &events); // beat 1.25: pitch 61 (beats 1-2) is sounding

        fx.patterns().applyPatch(fx.patternId(), [](PatternSource& p) {
            if (!p.isMidi())
                return;
            for (auto& note : std::get<MidiPayload>(p.payload).notes) {
                if (note.pitch == 61) {
                    note.startBeat = 1.1;     // moved, still spanning the playhead
                    note.durationBeats = 1.4; // now ends at beat 2.5
                }
            }
        });
        fx.contentEdited();
        (void)fx.run(30000, 70000, &events);

        std::vector<MidiEventRecord> ons, offs;
        for (const auto& e : events) {
            if (e.pitch != 61) continue;
            if (e.status == 0x90 && e.velocity != 0) ons.push_back(e);
            if (e.status == 0x80) offs.push_back(e);
        }
        check(ons.size() == 1, "editing a sounding note does not re-fire it");
        check(offs.size() == 1, "the edited note gets exactly one note-off");
        check(!ons.empty() && !offs.empty() && ons[0].noteId != 0 && offs[0].noteId == ons[0].noteId,
              "the edited note's note-off carries the id its note-on had (the voice that is playing)");
        check(!offs.empty() && std::llabs(static_cast<long long>(offs[0].frame) - 60000) < kBlockSize,
              "the note-off lands at the edited end (beat 2.5)");
    }

    // --- Scenario E: duplicating a different pitch under a sounding note resumes
    //     the new occurrence but does not re-fire the original voice.
    {
        Harness fx;
        fx.schedule();
        (void)fx.run(0, 20000); // pitch 60 still sounds through frame 24000

        fx.patterns().applyPatch(fx.patternId(), [](PatternSource& p) {
            if (!p.isMidi())
                return;
            auto& notes = std::get<MidiPayload>(p.payload).notes;
            MidiNote duplicate;
            bool found = false;
            for (const auto& note : notes) {
                if (note.pitch == 60) {
                    duplicate = note;
                    found = true;
                    break;
                }
            }
            if (found) {
                duplicate.pitch = 63;
                duplicate.startBeat = 0.25;
                notes.push_back(duplicate);
            }
        });
        fx.contentEdited();

        std::vector<MidiEventRecord> events;
        const auto resumed = fx.run(20000, 48000, &events);
        check(countNoteOns(events, 63) == 1 && firesNear(resumed, 63, 20000),
              "a duplicate under the playhead resumes exactly once near the edit frame");
        check(countNoteOns(events, 60) == 0,
              "duplicating under the playhead does not re-fire the already-sounding note");
        check(countNoteOffs(events, 63) == 1,
              "the resumed duplicate receives exactly one note-off");
    }

    // --- Scenario F: moving a sounding note to another pitch releases the old
    //     pitch and resumes the edited note at the playhead.
    {
        Harness fx;
        fx.schedule();
        (void)fx.run(0, 20000); // pitch 60 is sounding

        fx.patterns().applyPatch(fx.patternId(), [](PatternSource& p) {
            if (!p.isMidi())
                return;
            for (auto& note : std::get<MidiPayload>(p.payload).notes) {
                if (note.pitch == 60)
                    note.pitch = 62;
            }
        });
        fx.contentEdited();

        std::vector<MidiEventRecord> events;
        const auto resumed = fx.run(20000, 48000, &events);
        check(countNoteOffs(events, 60) == 1,
              "moving a sounding note sends exactly one note-off for its old pitch");
        check(countNoteOns(events, 62) == 1,
              "the moved note resumes exactly once");
        check(firesNear(resumed, 62, 20000),
              "the moved note resumes near the edit frame");
        check(countNoteOffs(events, 62) == 1,
              "the moved note receives exactly one note-off");
    }

    // --- Scenario G: a spanning note with less than 1/16 beat remaining does not
    //     resume as a short blip.
    {
        Harness fx;
        fx.schedule();
        (void)fx.run(0, 20000);

        const uint64_t unit = fx.unitValue();
        fx.patterns().applyPatch(fx.patternId(), [unit](PatternSource& p) {
            if (!p.isMidi())
                return;
            MidiNote tiny;
            tiny.pitch = 64;
            tiny.startBeat = 0.5;
            tiny.durationBeats = 8500.0 / static_cast<double>(kBeat); // ends at frame 20500
            tiny.velocity = 100.0f / 127.0f;
            tiny.unitId = unit;
            std::get<MidiPayload>(p.payload).notes.push_back(tiny);
        });
        fx.contentEdited();

        std::vector<MidiEventRecord> events;
        (void)fx.run(20000, 30000, &events);
        check(countNoteOns(events, 64) == 0,
              "a spanning note with less than 1/16 beat remaining stays silent");
    }

    // --- Scenario H: a slide is live only until its successor starts. An edit
    //     after that handoff must not restart the old held voice.
    {
        Harness fx(UnitType::PitchedSampler);
        const uint64_t unit = fx.unitValue();
        fx.patterns().applyPatch(fx.patternId(), [unit](PatternSource& p) {
            if (!p.isMidi())
                return;
            MidiNote slide;
            slide.pitch = 60;
            slide.startBeat = 0.0;
            slide.durationBeats = 0.25;
            slide.velocity = 100.0f / 127.0f;
            slide.unitId = unit;
            slide.slide = true;

            MidiNote successor = slide;
            successor.pitch = 61;
            successor.startBeat = 0.25;
            successor.slide = false;

            MidiNote later = successor;
            later.pitch = 62;
            later.startBeat = 1.0;
            std::get<MidiPayload>(p.payload).notes = {slide, successor, later};
        });
        fx.schedule();

        std::vector<MidiEventRecord> events;
        (void)fx.run(0, 8400, &events); // beat 0.35, after the successor's beat-0.25 handoff
        check(countNoteOns(events, 60) == 1 && countNoteOns(events, 61) == 1,
              "slide and successor have each started before the later edit");

        fx.patterns().applyPatch(fx.patternId(), [](PatternSource& p) {
            if (!p.isMidi())
                return;
            for (auto& note : std::get<MidiPayload>(p.payload).notes) {
                if (std::fabs(note.startBeat - 1.0) < 0.001)
                    note.pitch = 63;
            }
        });
        fx.contentEdited();
        (void)fx.run(8400, 12000, &events);
        check(countNoteOns(events, 60) == 1,
              "an edit after the slide successor starts does not restart the held slide note");
    }

    // --- Scenario I: an edit during a still-active slide keeps the held voice
    //     matched without emitting a second ON or an intermediate OFF.
    {
        Harness fx(UnitType::PitchedSampler);
        const uint64_t unit = fx.unitValue();
        fx.patterns().applyPatch(fx.patternId(), [unit](PatternSource& p) {
            if (!p.isMidi())
                return;
            MidiNote slide;
            slide.pitch = 60;
            slide.startBeat = 0.0;
            slide.durationBeats = 0.25;
            slide.velocity = 100.0f / 127.0f;
            slide.unitId = unit;
            slide.slide = true;

            MidiNote successor = slide;
            successor.pitch = 61;
            successor.startBeat = 0.25;
            successor.slide = false;

            MidiNote later = successor;
            later.pitch = 62;
            later.startBeat = 1.0;
            std::get<MidiPayload>(p.payload).notes = {slide, successor, later};
        });
        fx.schedule();

        std::vector<MidiEventRecord> events;
        (void)fx.run(0, 2400, &events); // beat 0.1, while the slide still owns the voice
        check(countNoteOns(events, 60) == 1, "the slide note starts before the edit");
        fx.patterns().applyPatch(fx.patternId(), [](PatternSource& p) {
            if (!p.isMidi())
                return;
            for (auto& note : std::get<MidiPayload>(p.payload).notes) {
                if (std::fabs(note.startBeat - 1.0) < 0.001)
                    note.pitch = 63;
            }
        });
        fx.contentEdited();
        (void)fx.run(2400, 5000, &events);
        check(countNoteOns(events, 60) == 1,
              "an edit during a held slide does not re-fire the active occurrence");
        check(countNoteOffs(events, 60) == 0,
              "matching a held slide does not emit an intermediate note-off");
    }

    // --- Scenario J: a same-pitch gate that was queued for the future has not
    //     started yet. Moving it under the playhead must resume it now.
    {
        Harness fx;
        const uint64_t unit = fx.unitValue();
        fx.patterns().applyPatch(fx.patternId(), [unit](PatternSource& p) {
            if (!p.isMidi())
                return;
            MidiNote future;
            future.pitch = 60;
            future.startBeat = 1.0; // frame 24000, still ahead at the edit
            future.durationBeats = 1.0;
            future.velocity = 100.0f / 127.0f;
            future.unitId = unit;
            std::get<MidiPayload>(p.payload).notes = {future};
        });
        fx.schedule();

        std::vector<MidiEventRecord> events;
        (void)fx.run(0, 20000, &events);
        check(countNoteOns(events, 60) == 0, "the future same-pitch note has not started before the edit");
        fx.patterns().applyPatch(fx.patternId(), [](PatternSource& p) {
            if (!p.isMidi())
                return;
            std::get<MidiPayload>(p.payload).notes.front().startBeat = 0.5; // frame 12000
        });
        fx.contentEdited();

        const auto resumed = fx.run(20000, 48000, &events);
        check(countNoteOns(events, 60) == 1 && firesNear(resumed, 60, 20000),
              "moving an unplayed same-pitch note under the playhead resumes it once");
        check(countNoteOffs(events, 60) == 1,
              "the moved unplayed note gets exactly one note-off");
    }

    if (g_failures == 0) {
        std::cout << "PatternContentEditDuringPlaybackTest: all checks passed\n";
        return 0;
    }
    std::cerr << "PatternContentEditDuringPlaybackTest: " << g_failures << " failure(s)\n";
    return 1;
}
