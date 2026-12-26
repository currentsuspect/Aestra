// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// LiveNoteTakeTest — a played performance becomes the notes that were heard (FD-114, record MIDI).
#include "Models/NotesRecorder.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <string>
#include <thread>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  PASS " : "  FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}
constexpr uint64_t kUnit = 7;
StampedMidiEvent at(double beat, uint8_t status, uint8_t d1, uint8_t d2, uint64_t unit = kUnit, uint32_t pass = 0) {
    return {unit, beat, pass, status, d1, d2};
}
bool is(const MidiNote& n, int pitch, double start, double length) {
    return n.pitch == pitch && std::fabs(n.startBeat - start) < 1e-6 && std::fabs(n.durationBeats - length) < 1e-6;
}
std::vector<MidiNote> play(std::initializer_list<StampedMidiEvent> events, double stop, double loopEnd = 0.0, uint32_t pass = 0) {
    LiveNoteTake take(loopEnd);
    for (const auto& ev : events) take.add(ev);
    return take.finish(stop, pass);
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

    n = play({at(3, 0x90, 60, 100), at(0.5, 0x80, 60, 0, kUnit, 1), at(1, 0x90, 62, 100, kUnit, 1), at(2, 0x80, 62, 0, kUnit, 1)}, 3, 4, 1);
    check(n.size() == 2 && is(n[0], 62, 1, 1) && is(n[1], 60, 3, 1), "a note held round the loop ends at the loop end");
    n = play({at(1, 0x90, 60, 100), at(2, 0x80, 60, 0, kUnit, 1)}, 3, 4, 1);
    check(n.size() == 1 && is(n[0], 60, 1, 3), "also when it is let go later in the bar than it was struck");
    n = play({at(1, 0x90, 60, 100)}, 2, 4, 3);
    check(n.size() == 1 && is(n[0], 60, 1, 3), "and when it is never let go");
    n = play({at(4, 0x90, 60, 100), at(3.99999, 0xB0, 1, 9), at(5, 0x80, 60, 0)}, 6, 8);
    check(n.size() == 1 && is(n[0], 60, 4, 1), "a tempo change rounding the position back a hair does not cut a note");

    n = play({at(1, 0x90, 60, 100), at(1, 0x80, 60, 0)}, 2);
    check(n.size() == 1 && n[0].durationBeats > 0.0, "a tap inside one block is still a note");

    n = play({at(0, 0x90, 60, 100, 1), at(1, 0x80, 60, 0, 2), at(2, 0x80, 60, 0, 1)}, 3);
    check(n.size() == 1 && is(n[0], 60, 0, 2) && n[0].unitId == 1, "another sound's note off does not end this one");

    check(play({at(1, 0xE0, 0, 80), at(1, 0xB0, 1, 90)}, 2).empty(), "wheels alone make no notes");

    std::cout << "following the transport\n";
    {
        LiveNoteStamps stamps;
        NotesRecorder rec;
        const auto at = [&](bool armed, bool rolling, double beat) { // as the engine does: it only says where it is while it rolls
            if (rolling) stamps.rolledTo(beat);
            return rec.update(stamps, {armed, rolling, 4.0});
        };
        const LiveMidiQueue::Event down{kUnit, 0x90, 60, 100}, up{kUnit, 0x80, 60, 0};
        at(false, true, 0);
        stamps.stamp(down, true, 0.1);
        check(!at(false, true, 1) && !rec.running(), "Record off: nothing is recorded");
        at(true, false, 2);
        stamps.stamp(down, true, 2.0); // the first beat, before the next frame
        check(!at(true, true, 2.1) && rec.running(), "a take starts when the song rolls");
        stamps.stamp(up, true, 3.0);
        stamps.stamp(down, true, 3.5);
        at(true, true, 4);
        const auto taken = at(true, false, 2); // stop puts the playhead back
        check(taken && taken->size() == 2 && is((*taken)[0], 60, 2, 1) && is((*taken)[1], 60, 3.5, 0.5),
              "stopping hands back what was played, from the first beat to where it stopped");
        check(!rec.running() && !at(true, false, 2), "once");
        at(true, true, 5);
        const auto quiet = at(false, true, 6);
        check(quiet && quiet->empty(), "switching Record off ends a take too, and nothing carries over");

        at(true, true, 1);
        stamps.stamp(down, true, 1.0);
        at(true, true, 1.5);
        const auto off = at(false, true, 2.25);
        check(off && off->size() == 1 && is((*off)[0], 60, 1, 1.25), "Record off while the song plays on: a held note lasts until then");

        at(true, true, 1);
        stamps.stamp(down, true, 1.0);
        stamps.loopWrapped();
        const auto round = at(false, true, 2);
        check(round && round->size() == 1 && is((*round)[0], 60, 1, 3), "the loop going round is seen between two frames");

        at(true, true, 1);
        stamps.stamp(down, true, 1.0);
        rec.discard(stamps);
        check(!rec.running() && !at(false, false, 0), "a new project: the take is gone");
        at(true, true, 0);
        const auto fresh = at(true, false, 0);
        check(fresh && fresh->empty(), "and none of it reaches the next one");
    }

    std::cout << "a note arriving just as a take is forgotten\n";
    {
        // The worst moment, every time: the note is let in, the song is replaced and a frame goes by, and then it lands.
        LiveNoteStamps stamps;
        NotesRecorder rec;
        rec.update(stamps, {true, true, 0.0});
        stamps.stamp({kUnit, 0x90, 60, 100}, true, 1.0, [&] {
            rec.discard(stamps);
            rec.update(stamps, {true, true, 0.0}); // Record is still on, and the new song rolls
        });
        rec.update(stamps, {true, true, 0.0});
        const auto next = rec.update(stamps, {true, false, 0.0});
        check(next && next->empty(), "the next take does not have it");
    }
    {
        // The song is replaced while one note is on its way in. Whenever it lands, the next take must not have it.
        LiveNoteStamps stamps;
        NotesRecorder rec;
        std::atomic<int> round{0}, played{0};
        constexpr int kRounds = 20000;
        std::thread audio([&] {
            for (int r = 1; r <= kRounds; ++r) {
                while (round.load() < r) {}
                stamps.stamp({kUnit, 0x90, 60, 100}, true, 1.0);
                played.store(r);
            }
        });
        int leaked = 0;
        for (int r = 1; r <= kRounds; ++r) {
            rec.update(stamps, {true, true, 0.0});
            round.store(r);
            for (volatile int gap = 0; gap < r % 64; gap = gap + 1) {}
            rec.discard(stamps);
            while (played.load() < r) {}
            rec.update(stamps, {true, false, 0.0}); // Record is still on in the new song
            StampedMidiEvent late;
            while (stamps.pop(late)) ++leaked;
        }
        audio.join();
        check(leaked == 0, "the next take never has it (" + std::to_string(leaked) + " of " + std::to_string(kRounds) + ")");
    }

    std::cout << "the place the song is at\n";
    {
        LiveNoteStamps stamps;
        std::atomic<bool> done{false};
        std::thread audio([&] {
            for (uint32_t pass = 0; pass < 200000; ++pass) { // beat and pass always match, if they are from one moment
                stamps.rolledTo(pass % 1000);
                stamps.loopWrapped();
            }
            done = true;
        });
        int torn = 0;
        while (!done) {
            const auto place = stamps.place();
            if (static_cast<uint32_t>(place.beat) != place.pass % 1000) ++torn;
        }
        audio.join();
        check(torn == 0, "beat and pass are always from the same moment");
        stamps.rolledTo(123456.789);
        check(std::fabs(stamps.place().beat - 123456.789) < 1e-5, "far into a song too");
    }

    std::cout << "a note arriving just as the take ends\n";
    {
        // The audio thread plays without pause while takes start and stop: a note is in one take, whole, or in none.
        LiveNoteStamps stamps;
        NotesRecorder rec;
        std::atomic<bool> done{false};
        std::thread audio([&] {
            for (double beat = 1.0; !done; beat += 1.0) {
                stamps.stamp({kUnit, 0x90, 60, 100}, true, beat);
                for (volatile int gap = 0; gap < 300; gap = gap + 1) {} // or there is always one more to read
            }
        });
        int carried = 0, takes = 0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (takes < 20000 && std::chrono::steady_clock::now() < deadline) {
            rec.update(stamps, {true, true, 0.0});
            std::optional<std::vector<MidiNote>> notes;
            while (!(notes = rec.update(stamps, {false, false, 0.0}))) {}
            StampedMidiEvent late;
            if (stamps.pop(late)) ++carried;
            ++takes;
        }
        done = true;
        audio.join();
        check(takes > 100 && carried == 0, "nothing turns up after a take was handed over (" + std::to_string(takes) + " takes, " + std::to_string(carried) + " late)");
    }

    std::cout << "more notes than there is room for\n";
    {
        LiveNoteStamps stamps;
        stamps.setRecording(true);
        for (int i = 0; i < 5000; ++i) stamps.stamp({1, 0x90, 60, 100}, true, i);
        uint32_t kept = 0;
        for (StampedMidiEvent ev; stamps.pop(ev);) ++kept;
        const uint32_t lost = stamps.takeLost();
        check(lost > 0 && kept + lost == 5000, "every one that did not fit is counted, so the producer can be told");
        check(stamps.takeLost() == 0, "and told once");
    }

    std::cout << (g_failures ? "[FAIL] LiveNoteTakeTest\n" : "[PASS] LiveNoteTakeTest\n");
    return g_failures ? 1 : 0;
}
