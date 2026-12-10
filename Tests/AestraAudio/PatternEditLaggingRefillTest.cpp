// © 2026 Aestra Studios — All Rights Reserved.
// PatternEditLaggingRefillTest
//
// The scheduler runs on the main loop and plans from the frame the audio thread published at the
// start of its last block (AudioEngine::refillNoteSchedule). That frame lags the audio thread: by the
// time a refill runs, more blocks have played. A content edit while playing (a step toggled, a clip
// duplicated -> refreshTimelinePatternInstances, a pattern opened in the Piano Roll that resized it)
// pulls every frontier back to that lagging frame and re-queues from live data. Notes between the
// lagging frame and the real playhead had ALREADY played from the old queue; re-queued, their frame is
// in the past, processAudio clamps them to offset 0 and they sound a second time: an extra hi-hat,
// an 808 struck again. This test refills from a lagging frame, as the engine does, and counts.

#include "Models/PatternManager.h"
#include "Models/PatternSource.h"
#include "Models/UnitManager.h"
#include "Playback/PatternPlaybackEngine.h"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using namespace Aestra;
using namespace Aestra::Audio;

namespace {

constexpr int kSampleRate = 48000;
constexpr uint64_t kBeat = 24000; // 120 BPM
constexpr uint64_t kSixteenth = kBeat / 4;
constexpr uint64_t kLoopLength = kBeat * 4;
constexpr int kLookahead = static_cast<int>(kBeat / 2); // 250 ms, like the engine
constexpr int kBlockSize = 512;
constexpr uint64_t kLag = 3072; // the refill sees the playhead six blocks late (64 ms)

int g_failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        ++g_failures;
    }
}

class Harness {
public:
    explicit Harness(const std::vector<MidiNote>& notesTemplate) : m_engine(&m_clock, &m_patternMgr, &m_unitMgr) {
        m_unitId = m_unitMgr.createUnit("drum", UnitType::Sampler);
        MidiPayload payload;
        for (auto note : notesTemplate) {
            note.unitId = m_unitId;
            payload.notes.push_back(note);
        }
        m_patternId = m_patternMgr.createMidiPattern("t", 4.0, payload);
        m_engine.schedulePatternInstance(m_patternId, 0.0, 1);
    }

    // Plays [from, to) block by block. Each refill plans from a playhead kLag behind the block, as the
    // main-loop scheduler does. Returns the note-on count per pitch.
    void run(uint64_t from, uint64_t to, std::vector<uint64_t>& onFrames, uint8_t pitch) {
        MidiBuffer buffer;
        std::vector<PatternPlaybackEngine::UnitMidiRoute> routes{{m_unitId, &buffer}};
        for (uint64_t f = from; f < to; f += kBlockSize) {
            const uint64_t seen = f > kLag ? f - kLag : 0;
            m_engine.refillWindow(seen, kSampleRate, kLookahead, kLoopLength);
            buffer.clear();
            m_engine.processAudio(f, kBlockSize, routes.data(), routes.size());
            for (size_t i = 0; i < buffer.getEventCount(); ++i) {
                const auto& ev = buffer.getEvent(i);
                if ((ev.data[0] & 0xF0) == 0x90 && ev.data[2] != 0 && ev.data[1] == pitch)
                    onFrames.push_back(f + ev.sampleOffset);
            }
        }
    }

    // An edit that changes nothing near the playhead: one far-away note gets quieter.
    void editFarNote() {
        m_patternMgr.applyPatch(m_patternId, [](PatternSource& p) {
            auto& notes = std::get<MidiPayload>(p.payload).notes;
            notes.back().velocity *= 0.9f;
        });
        m_engine.patternContentEdited();
    }

    // A pad (grid step) placed while playing, announced the way the Arsenal grid announces it.
    void addStep(int pitch, double beat) {
        m_patternMgr.applyPatch(m_patternId, [pitch, beat](PatternSource& p) {
            MidiNote n;
            n.pitch = pitch;
            n.startBeat = beat;
            n.durationBeats = 0.1;
            n.velocity = 100.0f / 127.0f;
            n.unitId = std::get<MidiPayload>(p.payload).notes.front().unitId;
            std::get<MidiPayload>(p.payload).notes.push_back(n);
        });
        m_engine.patternContentEdited();
    }

    // What the Piano Roll's open used to do: grow the pattern's length.
    void growLength() {
        m_patternMgr.applyPatch(m_patternId, [](PatternSource& p) { p.lengthBeats = 4.0001; });
    }

private:
    TimelineClock m_clock{120.0};
    PatternManager m_patternMgr;
    UnitManager m_unitMgr;
    PatternPlaybackEngine m_engine;
    UnitID m_unitId{};
    PatternID m_patternId{};
};

MidiNote note(int pitch, double start, double length) {
    MidiNote n;
    n.pitch = pitch;
    n.startBeat = start;
    n.durationBeats = length;
    n.velocity = 100.0f / 127.0f;
    return n;
}

int countNear(const std::vector<uint64_t>& frames, uint64_t frame) {
    return static_cast<int>(std::count_if(frames.begin(), frames.end(), [frame](uint64_t f) {
        return f + kBlockSize > frame && f <= frame + kBlockSize;
    }));
}

} // namespace

int main() {
    // A: sixteen hi-hats, an edit one block after the fifth one -> each hat sounds once.
    {
        std::vector<MidiNote> hats;
        for (int i = 0; i < 16; ++i)
            hats.push_back(note(42, i * 0.25, 0.1));
        hats.push_back(note(50, 3.75, 0.1)); // the far note the edit touches
        Harness fx(hats);
        std::vector<uint64_t> ons;
        const uint64_t editAt = kSixteenth * 4 + kBlockSize; // just after the hat on beat 1
        fx.run(0, editAt, ons, 42);
        fx.editFarNote();
        fx.run(editAt, kLoopLength, ons, 42);
        // The last block reaches past the loop end into the next pass's downbeat: count one pass.
        ons.erase(std::remove_if(ons.begin(), ons.end(), [](uint64_t f) { return f >= kLoopLength; }), ons.end());
        std::string frames;
        for (uint64_t f : ons)
            frames += " " + std::to_string(f);
        check(ons.size() == 16,
              "16 hats play 16 times across an edit, got " + std::to_string(ons.size()) + ":" + frames);
        check(countNear(ons, kSixteenth * 4) == 1,
              "the hat just before the edit sounds once, got " + std::to_string(countNear(ons, kSixteenth * 4)));
    }

    // B: an 808 struck on beat 1 and held two beats; an edit while it rings must not strike it again.
    {
        Harness fx({note(36, 1.0, 2.0), note(50, 3.75, 0.1)});
        std::vector<uint64_t> ons;
        const uint64_t editAt = kBeat + 2 * kBlockSize;
        fx.run(0, editAt, ons, 36);
        fx.editFarNote();
        fx.run(editAt, kLoopLength, ons, 36);
        check(ons.size() == 1, "the 808 is struck once across an edit, got " + std::to_string(ons.size()));
    }

    // C: an unannounced change (the Piano Roll growing the length on open) is fingerprinted into an edit:
    // same rule, nothing sounds twice.
    {
        std::vector<MidiNote> hats;
        for (int i = 0; i < 16; ++i)
            hats.push_back(note(42, i * 0.25, 0.1));
        Harness fx(hats);
        std::vector<uint64_t> ons;
        const uint64_t editAt = kSixteenth * 8 + kBlockSize;
        fx.run(0, editAt, ons, 42);
        fx.growLength();
        fx.run(editAt, kLoopLength, ons, 42);
        check(countNear(ons, kSixteenth * 8) == 1, "an unannounced edit does not double the last hat, got " +
                                                       std::to_string(countNear(ons, kSixteenth * 8)));
    }

    // D: pads placed mid-play. One lands inside the lag (the audio already passed it): silent this pass.
    // One lands ahead: plays once. The hats around them play once each.
    {
        std::vector<MidiNote> hats;
        for (int i = 0; i < 16; ++i)
            hats.push_back(note(42, i * 0.25, 0.1));
        Harness fx(hats);
        std::vector<uint64_t> hatOns;
        std::vector<uint64_t> padOns; // each run records one pitch; the hats are checked in the third block
        const uint64_t editAt = kSixteenth * 4 + kBlockSize; // just after the hat on beat 1
        fx.run(0, editAt, hatOns, 42);
        fx.addStep(43, 0.95); // frame 22800: behind the audio (24512), inside the lag window
        fx.addStep(44, 1.5);  // frame 36000: ahead
        fx.run(editAt, kLoopLength, padOns, 44);
        check(padOns.size() == 1 && countNear(padOns, kSixteenth * 6) == 1,
              "a pad placed ahead of the playhead plays once, got " + std::to_string(padOns.size()));
    }
    {
        std::vector<MidiNote> hats;
        for (int i = 0; i < 16; ++i)
            hats.push_back(note(42, i * 0.25, 0.1));
        Harness fx(hats);
        std::vector<uint64_t> ons;
        const uint64_t editAt = kSixteenth * 4 + kBlockSize;
        fx.run(0, editAt, ons, 43);
        fx.addStep(43, 0.95);
        fx.run(editAt, kLoopLength, ons, 43);
        check(ons.empty(),
              "a pad placed where the audio already passed waits for the next pass, got " + std::to_string(ons.size()));
    }
    {
        std::vector<MidiNote> hats;
        for (int i = 0; i < 16; ++i)
            hats.push_back(note(42, i * 0.25, 0.1));
        Harness fx(hats);
        std::vector<uint64_t> ons;
        const uint64_t editAt = kSixteenth * 4 + kBlockSize;
        fx.run(0, editAt, ons, 42);
        fx.addStep(44, 1.5);
        fx.run(editAt, kLoopLength, ons, 42);
        ons.erase(std::remove_if(ons.begin(), ons.end(), [](uint64_t f) { return f >= kLoopLength; }), ons.end());
        check(ons.size() == 16, "placing a pad does not double the hats, got " + std::to_string(ons.size()));
    }

    // E: suppression follows what was really dispatched, not what was queued. The block holding a hat is
    // never played under the old queue (the audio thread ran it while the replan's new queue was not yet
    // pushed: modelled by skipping that block). The replacement arrives late and must still sound.
    {
        std::vector<MidiNote> hats;
        for (int i = 0; i < 16; ++i)
            hats.push_back(note(42, i * 0.25, 0.1));
        hats.push_back(note(50, 3.75, 0.1));
        Harness fx(hats);
        std::vector<uint64_t> ons;
        const uint64_t lastPlayed = kSixteenth * 4 - 448; // 23552: the block before the hat at 24000
        fx.run(0, lastPlayed, ons, 42);
        fx.editFarNote();
        fx.run(lastPlayed + kBlockSize, kLoopLength, ons, 42); // [23552, 24064) never dispatched
        check(countNear(ons, kSixteenth * 4) == 1, "a hat the old queue never dispatched still sounds, got " +
                                                       std::to_string(countNear(ons, kSixteenth * 4)));
    }

    if (g_failures == 0)
        std::cout << "PatternEditLaggingRefillTest: all checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
