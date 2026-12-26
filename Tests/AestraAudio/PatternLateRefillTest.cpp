// © 2026 Aestra Studios — All Rights Reserved.
// PatternLateRefillTest
//
// The Arsenal's hits are queued by refillWindow() on the main loop. When the UI thread
// stalls past the lookahead, the playhead overtakes the last queued frame and the hits in
// between were silently skipped: the beat stuttered for up to a second and a half with no
// xrun anywhere (tutorial takes, 2026-10-18). This pins three things:
//   A. a stall shorter than the live lookahead (a quarter second) loses no hit (150 ms here: the
//      main loop resumes on a block edge, so a stall effectively rounds up by up to a block);
//   B. a stall longer than the lookahead is counted: getSchedulingStats() reports the late
//      refill, every hit that never sounded, and how late the refill was;
//   C. with the longer window, an edit nobody announced (no patternContentEdited(): the piano
//      roll, Muse note verbs, undo) is still heard at its exact frame, and a deleted hit that
//      was already queued does not sound.

#include "Playback/PatternPlaybackEngine.h"
#include "Models/PatternManager.h"
#include "Models/PatternSource.h"
#include "Models/UnitManager.h"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <vector>

using namespace Aestra;
using namespace Aestra::Audio;

namespace {

constexpr int kSampleRate = 48000;
constexpr uint64_t kBeat = 24000; // 120 BPM
constexpr uint64_t kLoopLength = kBeat * 4;
constexpr uint64_t kStep = kBeat / 4; // a 16th
constexpr int kBlockSize = 2048;
constexpr int kLiveLookahead = kSampleRate / 4; // AudioEngine::performNonRealtimeMaintenance
constexpr int kOldLookahead = 4096;

int g_failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        ++g_failures;
    }
}

class Harness {
public:
    Harness() : m_engine(&m_clock, &m_patternMgr, &m_unitMgr) {
        m_unitId = m_unitMgr.createUnit("hats", UnitType::Sampler);
        MidiPayload payload;
        for (int s = 0; s < 16; ++s) { // a hat on every 16th, short like the real one
            MidiNote note;
            note.pitch = 60;
            note.startBeat = s * 0.25;
            note.durationBeats = 0.1;
            note.velocity = 0.8f;
            note.unitId = m_unitId;
            payload.notes.push_back(note);
        }
        m_patternId = m_patternMgr.createMidiPattern("hats", 4.0, payload);
        m_engine.schedulePatternInstance(m_patternId, 0.0, 1);
    }

    // Process [from, to) block by block. A refill runs before each block unless the block
    // starts inside [stallFrom, stallTo): the main loop is stuck there, the audio is not.
    std::vector<uint64_t> run(uint64_t from, uint64_t to, int lookahead, uint64_t stallFrom = 0, uint64_t stallTo = 0) {
        std::vector<uint64_t> ons;
        MidiBuffer buffer;
        std::vector<PatternPlaybackEngine::UnitMidiRoute> routes{{m_unitId, &buffer}};
        for (uint64_t f = from; f < to; f += kBlockSize) {
            const int size = static_cast<int>(std::min<uint64_t>(kBlockSize, to - f));
            if (f < stallFrom || f >= stallTo) {
                m_engine.refillWindow(f, kSampleRate, lookahead, kLoopLength);
            }
            buffer.clear();
            m_engine.processAudio(f, size, routes.data(), routes.size());
            for (size_t i = 0; i < buffer.getEventCount(); ++i) {
                const auto& ev = buffer.getEvent(i);
                if ((ev.data[0] & 0xF0) == 0x90 && ev.data[2] != 0) ons.push_back(f + ev.sampleOffset);
            }
        }
        return ons;
    }

    PatternPlaybackEngine& engine() { return m_engine; }
    PatternManager& patterns() { return m_patternMgr; }
    PatternID patternId() const { return m_patternId; }

private:
    TimelineClock m_clock{120.0};
    PatternManager m_patternMgr;
    UnitManager m_unitMgr;
    PatternPlaybackEngine m_engine;
    UnitID m_unitId{};
    PatternID m_patternId{};
};

bool firesAt(const std::vector<uint64_t>& ons, uint64_t frame) {
    return std::find(ons.begin(), ons.end(), frame) != ons.end();
}

size_t hitsBetween(uint64_t from, uint64_t to) { // hats on the 16th grid in [from, to)
    return static_cast<size_t>((to + kStep - 1) / kStep - (from + kStep - 1) / kStep);
}

} // namespace

int main() {
    // --- A: a 150 ms stall inside the quarter-second lookahead loses nothing.
    {
        Harness fx;
        const uint64_t stallFrom = kLoopLength;                 // second bar, mid-loop playback
        const uint64_t stallTo = stallFrom + 3 * kSampleRate / 20; // 150 ms
        const auto ons = fx.run(0, kLoopLength * 3, kLiveLookahead, stallFrom, stallTo);
        check(ons.size() == hitsBetween(0, kLoopLength * 3), "A: every hat sounds through a 150 ms stall");
        bool onGrid = true;
        for (uint64_t f = 0; f < kLoopLength * 3; f += kStep) onGrid = onGrid && firesAt(ons, f);
        check(onGrid, "A: and each lands on its exact frame");
        const auto stats = fx.engine().getSchedulingStats();
        check(stats.lateRefills == 0 && stats.missedNoteOns == 0, "A: nothing is reported missed");
    }

    // --- B: the old 4096-sample window under a 300 ms stall: hits are lost, and now counted.
    {
        Harness fx;
        const uint64_t stallFrom = kLoopLength;
        const uint64_t stallTo = stallFrom + 3 * kSampleRate / 10; // 300 ms
        const auto ons = fx.run(0, kLoopLength * 3, kOldLookahead, stallFrom, stallTo);
        const size_t expected = hitsBetween(0, kLoopLength * 3);
        const auto stats = fx.engine().getSchedulingStats();
        check(ons.size() < expected, "B: a stall past the window still skips hits (the scheduler cannot invent time)");
        check(stats.lateRefills >= 1, "B: the late refill is counted");
        check(stats.missedNoteOns == expected - ons.size(), "B: every hit that never sounded is counted, no more");
        check(stats.maxLateFrames > 0 && stats.maxLateFrames <= 3 * kSampleRate / 10,
              "B: lateness is reported and bounded by the stall");
    }

    // --- C: an unannounced edit is heard at its exact frame; a queued, deleted hit is not.
    {
        Harness fx;
        (void)fx.run(0, kBeat, kLiveLookahead); // one beat in; the next quarter second is queued
        const uint64_t playhead = kBeat;
        // Add a hit 100 ms ahead (off the 16th grid, so it is unmistakable) and delete the
        // queued hat at beat 1.25 — WITHOUT patternContentEdited().
        const double addedBeat = 1.0 + 0.2;  // 100 ms past the playhead at 120 BPM
        const double deletedBeat = 1.25; // already queued: the window reached beat ~1.44
        fx.patterns().applyPatch(fx.patternId(), [&](PatternSource& p) {
            auto& notes = std::get<MidiPayload>(p.payload).notes;
            notes.erase(std::remove_if(notes.begin(), notes.end(),
                                       [&](const MidiNote& n) { return n.startBeat == deletedBeat; }),
                        notes.end());
            MidiNote added = notes.front();
            added.startBeat = addedBeat;
            added.pitch = 61;
            notes.push_back(added);
        });
        const auto ons = fx.run(playhead, kLoopLength, kLiveLookahead);
        check(firesAt(ons, static_cast<uint64_t>(addedBeat * kBeat)), "C: the added hit sounds at its exact frame");
        check(!firesAt(ons, static_cast<uint64_t>(deletedBeat * kBeat)), "C: the deleted hit does not sound");
        check(firesAt(ons, static_cast<uint64_t>(1.75 * kBeat)), "C: untouched hats keep playing");
    }

    // --- D: more notes in one window than the queue holds (8191). Every note that starts also ends: the ones that did
    // not fit used to be dropped for good, note-offs among them, and those notes rang on. Then the same with a stall
    // until those note-offs are overdue and an edit, or a tempo change, that has everything planned again: while they
    // still wait for room, or (Late) when they are in the queue and the audio thread has not been round yet.
    enum class Then { Nothing, Edit, Retime, LateEdit, LateRetime };
    for (const Then then : {Then::Nothing, Then::Edit, Then::Retime, Then::LateEdit, Then::LateRetime}) {
        TimelineClock clock{120.0};
        PatternManager patterns;
        UnitManager units;
        PatternPlaybackEngine engine(&clock, &patterns, &units);
        constexpr int kUnits = 100, kClips = 300, kChord = 16;
        std::vector<MidiBuffer> buffers(kUnits);
        std::vector<PatternPlaybackEngine::UnitMidiRoute> routes;
        std::vector<PatternID> chords;
        for (int u = 0; u < kUnits; ++u) {
            const UnitID unit = units.createUnit("unit", UnitType::Sampler);
            routes.push_back({unit, &buffers[static_cast<size_t>(u)]});
            MidiPayload payload;
            for (int n = 0; n < kChord; ++n) {
                MidiNote note;
                note.pitch = 40 + n;
                note.durationBeats = 0.25;
                note.velocity = 0.8f;
                note.unitId = unit;
                payload.notes.push_back(note);
            }
            chords.push_back(patterns.createMidiPattern("chord", 4.0, payload));
        }
        for (int c = 0; c < kClips; ++c)
            engine.schedulePatternInstance(chords[static_cast<size_t>(c % kUnits)], 0.0, static_cast<uint32_t>(c + 2), 0.0, 4.0, true);
        size_t ons = 0, offs = 0, misplaced = 0;
        for (uint64_t f = 0; f < kBeat; f += kBlockSize) {
            const bool stalled = then != Then::Nothing && f > 0 && f < 4 * kBlockSize; // past the note-offs, at 6000
            if (then != Then::Nothing && f == 4 * kBlockSize) {
                if (then == Then::LateEdit || then == Then::LateRetime) engine.refillWindow(f, kSampleRate, kLiveLookahead, 0);
                if (then == Then::Edit || then == Then::LateEdit) engine.patternContentEdited();
                else engine.retimeScheduledInstances();
            }
            // A tempo change can reach the audio thread a block before the next refill does.
            const bool audioFirst = then == Then::LateRetime && f == 4 * kBlockSize;
            if (!stalled && !audioFirst) engine.refillWindow(f, kSampleRate, kLiveLookahead, 0);
            for (auto& b : buffers) b.clear();
            engine.processAudio(f, kBlockSize, routes.data(), routes.size());
            for (const auto& b : buffers) {
                for (size_t i = 0; i < b.getEventCount(); ++i) {
                    const auto& ev = b.getEvent(i);
                    const bool on = (ev.data[0] & 0xF0) == 0x90;
                    ++(on ? ons : offs);
                    if (f + ev.sampleOffset != (on ? 0 : kStep)) ++misplaced;
                }
            }
        }
        std::cout << "D: " << ons << " note-ons, " << offs << " note-offs\n";
        check(ons == static_cast<size_t>(kClips * kChord), "D: every note of a very dense moment starts");
        check(offs == ons, "D: and every one of them ends");
        check(then != Then::Nothing || misplaced == 0, "D: at its exact frame");
        check(engine.getOverflowCount() > 0, "D: the fixture did fill the queue");
    }

    // --- E: a note deleted while it sounds, with a tempo change, then an edit before the audio thread comes round: its
    // release was queued by the first and dropped by the second.
    {
        TimelineClock clock{120.0};
        PatternManager patterns;
        UnitManager units;
        PatternPlaybackEngine engine(&clock, &patterns, &units);
        MidiNote held;
        held.unitId = units.createUnit("pad", UnitType::Sampler);
        held.pitch = 60;
        held.durationBeats = 2.0;
        held.velocity = 0.8f;
        MidiPayload payload;
        payload.notes.push_back(held);
        const PatternID pattern = patterns.createMidiPattern("pad", 4.0, payload);
        engine.schedulePatternInstance(pattern, 0.0, 1);
        MidiBuffer buffer;
        const PatternPlaybackEngine::UnitMidiRoute route{held.unitId, &buffer};
        const auto count = [&](uint8_t kind) {
            size_t n = 0;
            for (size_t i = 0; i < buffer.getEventCount(); ++i) n += (buffer.getEvent(i).data[0] & 0xF0) == kind;
            return n;
        };
        engine.refillWindow(0, kSampleRate, kLiveLookahead, 0);
        engine.processAudio(0, kBlockSize, &route, 1);
        check(count(0x90) == 1, "E: the note sounds");
        buffer.clear();
        patterns.applyPatch(pattern, [](PatternSource& p) { std::get<MidiPayload>(p.payload).notes.clear(); });
        engine.retimeScheduledInstances();
        engine.refillWindow(kBlockSize, kSampleRate, kLiveLookahead, 0);
        engine.patternContentEdited();
        engine.refillWindow(kBlockSize, kSampleRate, kLiveLookahead, 0);
        engine.processAudio(kBlockSize, kBlockSize, &route, 1);
        check(count(0x80) == 1, "E: and it is released, once");
    }

    if (g_failures == 0) {
        std::cout << "PatternLateRefillTest: all checks passed\n";
        return 0;
    }
    std::cerr << "PatternLateRefillTest: " << g_failures << " check(s) failed\n";
    return 1;
}
