// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// LiveNoteTakeTest — a played performance becomes the notes that were heard (FD-114, record MIDI).
#include "Models/NotesRecorder.h"

#include <cmath>
#include <iostream>
#include <string>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  PASS " : "  FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}
constexpr double kBeat = 1000.0; // frames
constexpr uint64_t kUnit = 7;
StampedMidiEvent at(double beat, uint8_t status, uint8_t d1, uint8_t d2, uint64_t unit = kUnit) {
    return {unit, static_cast<uint64_t>(beat * kBeat), status, d1, d2};
}
bool is(const MidiNote& n, int pitch, double start, double length) {
    return n.pitch == pitch && std::fabs(n.startBeat - start) < 1e-6 && std::fabs(n.durationBeats - length) < 1e-6;
}
std::vector<MidiNote> play(std::initializer_list<StampedMidiEvent> events, double stop, double loopEnd = 0.0) {
    LiveNoteTake take(kBeat, static_cast<uint64_t>(loopEnd * kBeat));
    for (const auto& ev : events) take.add(ev);
    return take.finish(static_cast<uint64_t>(stop * kBeat));
}
} // namespace

int main() {
    auto n = play({at(1, 0x90, 60, 127), at(1.5, 0x90, 64, 64), at(2, 0x80, 60, 0), at(3, 0x90, 64, 0)}, 4);
    check(n.size() == 2 && is(n[0], 60, 1, 1) && is(n[1], 64, 1.5, 1.5), "two overlapping notes; velocity 0 is a note off");
    check(n.size() == 2 && n[0].velocity == 1.0f && std::fabs(n[1].velocity - 64.0f / 127.0f) < 1e-6 && n[0].unitId == kUnit,
          "each keeps how hard it was played, and its sound");

    n = play({at(0, 0x90, 60, 100)}, 2);
    check(n.size() == 1 && is(n[0], 60, 0, 2), "a key still down at the end of the take ends there");

    n = play({at(0, 0xB0, 64, 127), at(0, 0x90, 60, 100), at(1, 0x80, 60, 0), at(3, 0xB0, 64, 0)}, 4);
    check(n.size() == 1 && is(n[0], 60, 0, 3), "the pedal holds the note until it lifts");

    n = play({at(0, 0x90, 60, 100), at(1, 0xB0, 64, 127), at(2, 0xB0, 64, 0), at(3, 0x80, 60, 0)}, 4);
    check(n.size() == 1 && is(n[0], 60, 0, 3), "lifting the pedal leaves a key that is still down");

    n = play({at(0, 0xB0, 64, 127), at(0, 0x90, 60, 100), at(1, 0x80, 60, 0), at(2, 0x90, 60, 100), at(2.5, 0x80, 60, 0)}, 4);
    check(n.size() == 2 && is(n[0], 60, 0, 2) && is(n[1], 60, 2, 2), "striking a ringing note again ends the first one");

    n = play({at(3, 0x90, 60, 100), at(0.5, 0x80, 60, 0), at(1, 0x90, 62, 100), at(2, 0x80, 62, 0)}, 3, 4);
    check(n.size() == 2 && is(n[0], 62, 1, 1) && is(n[1], 60, 3, 1), "a note held round the loop ends at the loop end");

    n = play({at(1, 0x90, 60, 100), at(1, 0x80, 60, 0)}, 2);
    check(n.size() == 1 && n[0].durationBeats > 0.0, "a tap inside one block is still a note");

    n = play({at(0, 0x90, 60, 100, 1), at(1, 0x80, 60, 0, 2), at(2, 0x80, 60, 0, 1)}, 3);
    check(n.size() == 1 && is(n[0], 60, 0, 2) && n[0].unitId == 1, "another sound's note off does not end this one");

    check(play({at(1, 0xE0, 0, 80), at(1, 0xB0, 1, 90)}, 2).empty(), "wheels alone make no notes");

    std::cout << "following the transport\n";
    {
        LiveNoteStamps stamps;
        NotesRecorder rec;
        const auto at = [](bool armed, bool rolling, double beat) {
            return NotesRecorder::Transport{armed, rolling, static_cast<uint64_t>(beat * kBeat), kBeat, 0};
        };
        const LiveMidiQueue::Event down{kUnit, 0x90, 60, 100}, up{kUnit, 0x80, 60, 0};
        rec.update(stamps, at(false, true, 0));
        stamps.stamp(down, true, 100);
        check(!rec.update(stamps, at(false, true, 1)) && !rec.running(), "Record off: nothing is recorded");
        rec.update(stamps, at(true, false, 2));
        stamps.stamp(down, true, 2000); // the first beat, before the next frame
        check(!rec.update(stamps, at(true, true, 2.1)) && rec.running(), "a take starts when the song rolls");
        stamps.stamp(up, true, 3000);
        stamps.stamp(down, true, 3500);
        rec.update(stamps, at(true, true, 4));
        const auto taken = rec.update(stamps, at(true, false, 2)); // stop puts the playhead back
        check(taken && taken->size() == 2 && is((*taken)[0], 60, 2, 1) && is((*taken)[1], 60, 3.5, 0.5),
              "stopping hands back what was played, from the first beat to where it stopped");
        check(!rec.running() && !rec.update(stamps, at(true, false, 2)), "once");
        rec.update(stamps, at(true, true, 5));
        const auto quiet = rec.update(stamps, at(false, true, 6));
        check(quiet && quiet->empty(), "switching Record off ends a take too, and nothing carries over");
    }

    std::cout << "more notes than there is room for\n";
    {
        LiveNoteStamps stamps;
        stamps.setRecording(true);
        for (int i = 0; i < 5000; ++i) stamps.stamp({1, 0x90, 60, 100}, true, static_cast<uint64_t>(i));
        uint32_t kept = 0;
        for (StampedMidiEvent ev; stamps.pop(ev);) ++kept;
        const uint32_t lost = stamps.takeLost();
        check(lost > 0 && kept + lost == 5000, "every one that did not fit is counted, so the producer can be told");
        check(stamps.takeLost() == 0, "and told once");
    }

    std::cout << (g_failures ? "[FAIL] LiveNoteTakeTest\n" : "[PASS] LiveNoteTakeTest\n");
    return g_failures ? 1 : 0;
}
