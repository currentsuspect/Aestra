// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// NoteScheduleKeeperTest
//
// Switching to another desktop workspace while the Arsenal played dropped hits and played the
// rest out of shape (Dylan's testing, 2026-12-16). The hits are queued a quarter second ahead by
// the app's main loop, and the main loop also presents every frame: a window on a hidden
// workspace gets no frame callbacks, so a synced swap blocks on the compositor's fallback timer
// (about a second under XWayland), and the playhead overtakes the queue.
//
// Through the real engine with an Arsenal instrument that records the MIDI it receives:
//   A. the bug: a main loop stuck for one second in a present skips hits (what develop did);
//   B. with the keeper standing in while the main loop is parked, every hit sounds once, on its
//      exact frame, and no refill is reported late;
//   C. the keeper never refills while the main loop is not parked, however stale the queue is;
//   D. on its own thread: it refills while parked, unpark() waits out a refill in flight, and
//      nothing runs after unpark() returns.

#include "Playback/NoteScheduleKeeper.h"

#include "Core/AudioEngine.h"
#include "Core/AudioGraphBuilder.h"
#include "Headless/PDCTestHelpers.h"
#include "Models/TrackManager.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>

using namespace Aestra;
using namespace Aestra::Audio;
using Keeper = NoteScheduleKeeper;

namespace {

constexpr uint32_t kRate = 48000;
constexpr uint32_t kBlock = 256;
constexpr uint64_t kBeat = 24000;    // 120 BPM
constexpr uint64_t kBar = kBeat * 4; // the pattern: one bar of 16ths
constexpr uint64_t kStep = kBeat / 4;
constexpr int kUiEveryBlocks = 4;    // ~21 ms frames
constexpr int kKeeperPollBlocks = 2; // ~11 ms, the keeper's poll interval

int g_failures = 0;
void check(bool cond, const char* what) {
    std::printf("  %s %s\n", cond ? "PASS" : "FAIL", what);
    g_failures += cond ? 0 : 1;
}

class RecordingInstrument : public PDCTest::MockLatencyPlugin {
public:
    RecordingInstrument() : MockLatencyPlugin(0, "RecordingInstrument") {}
    void process(const float* const* inputs, float** outputs, uint32_t numInputChannels, uint32_t numOutputChannels,
                 uint32_t numFrames, const MidiBuffer* midiInput, MidiBuffer* midiOutput) override {
        MockLatencyPlugin::process(inputs, outputs, numInputChannels, numOutputChannels, numFrames, midiInput,
                                   midiOutput);
        if (!midiInput)
            return;
        for (size_t i = 0; i < midiInput->getEventCount(); ++i) {
            const auto& e = midiInput->getEvent(i);
            if ((e.data[0] & 0xF0) == 0x90 && e.data[2] > 0)
                ons.push_back(renderedBefore + e.sampleOffset);
        }
    }
    uint64_t renderedBefore = 0; // frames rendered before this block (monotonic, unlike the looping playhead)
    std::vector<uint64_t> ons;
};

struct Rig {
    std::shared_ptr<TrackManager> tm = std::make_shared<TrackManager>();
    AudioEngine engine;
    std::shared_ptr<RecordingInstrument> hats = std::make_shared<RecordingInstrument>();
    std::vector<float> out = std::vector<float>(kBlock * 2);
    uint64_t rendered = 0;

    Rig() {
        tm->setOutputSampleRate(kRate);
        engine.setSampleRate(kRate);
        engine.setBufferConfig(kBlock, 2);
        engine.setBPM(120.0f);
        engine.setGraph(AudioGraphBuilder::buildFromTrackManager(*tm));
        if (auto slotMap = tm->getChannelSlotMapShared())
            engine.setChannelSlotMap(slotMap);
        engine.setUnitManager(&tm->getUnitManager());
        engine.setPatternPlaybackEngine(&tm->getPatternPlaybackEngine());
        engine.setMetronomeEnabled(false);

        auto& units = tm->getUnitManager();
        const UnitID unit = units.createUnit("hats", UnitType::Instrument);
        units.attachPlugin(unit, "aestra.test.recording", hats);
        units.setUnitEnabled(unit, true);
        MidiPayload payload;
        for (int s = 0; s < 16; ++s) { // a short hat on every 16th
            MidiNote note;
            note.pitch = 42;
            note.startBeat = s * 0.25;
            note.durationBeats = 0.1;
            note.velocity = 0.8f;
            note.unitId = unit;
            payload.notes.push_back(note);
        }
        const PatternID pid = tm->getPatternManager().createMidiPattern("hats", 4.0, payload);
        tm->getPatternPlaybackEngine().schedulePatternInstance(pid, 0.0, 1);
        engine.setPatternPlaybackMode(true, 4.0); // the Arsenal: the bar loops
        engine.setGlobalSamplePos(0);
        engine.setTransportPlaying(true);
        engine.performNonRealtimeMaintenance(); // the first frame's refill
    }

    static Keeper::Clock::time_point at(uint64_t frame) {
        return Keeper::Clock::time_point{} + std::chrono::microseconds(frame * 1000000ull / kRate);
    }

    // Play [0, total). The main loop refills every kUiEveryBlocks, except while it is stuck in a present
    // during [stallFrom, stallTo). With a keeper, the main loop parks for the stall and the keeper looks
    // every kKeeperPollBlocks, as its thread would.
    void play(uint64_t total, uint64_t stallFrom, uint64_t stallTo, Keeper* keeper) {
        int block = 0;
        bool stalled = false;
        while (rendered < total) {
            const bool inStall = rendered >= stallFrom && rendered < stallTo;
            if (keeper && inStall != stalled) {
                if (inStall)
                    keeper->park();
                else
                    keeper->unpark();
            }
            stalled = inStall;
            hats->renderedBefore = rendered;
            engine.processBlock(out.data(), nullptr, kBlock, 0.0);
            rendered += kBlock;
            ++block;
            if (stalled) {
                if (keeper && block % kKeeperPollBlocks == 0)
                    keeper->service(at(rendered));
            } else if (block % kUiEveryBlocks == 0) {
                engine.performNonRealtimeMaintenance();
                if (keeper)
                    keeper->noteRefilled(at(rendered));
            }
        }
        if (keeper && stalled)
            keeper->unpark();
    }

    // Hats after the first that sounded exactly once on their 16th. The first one is the play start, which
    // this rig does not hold for the first refill (AestraTransportEdgesTest covers that edge).
    size_t onGridOnce(uint64_t total) const {
        size_t good = 0;
        for (uint64_t f = kStep; f < total; f += kStep) {
            size_t n = 0;
            for (uint64_t on : hats->ons)
                n += on == f ? 1 : 0;
            good += n == 1 ? 1 : 0;
        }
        return good;
    }
};

constexpr uint64_t kTotal = kBar * 3;
constexpr uint64_t kStallFrom = kBar;       // one bar in
constexpr uint64_t kStallTo = kBar + kRate; // a one-second present on a hidden workspace
constexpr size_t kExpectedHits = kTotal / kStep;

void testStallWithoutKeeperDropsHits() {
    std::printf("A: main loop stuck one second in a present, nothing standing in (develop)\n");
    Rig rig;
    rig.play(kTotal, kStallFrom, kStallTo, nullptr);

    const auto stats = rig.tm->getPatternPlaybackEngine().getSchedulingStats();
    std::printf("  (%zu of %zu hats sounded; %llu reported missed)\n", rig.hats->ons.size(), kExpectedHits,
                static_cast<unsigned long long>(stats.missedNoteOns));
    check(rig.hats->ons.size() < kExpectedHits, "A: the stall skips hats (the bug)");
    check(stats.lateRefills >= 1, "A: and the late refill is reported");
}

void testKeeperFillsDuringStall() {
    std::printf("B: the same stall with the keeper standing in\n");
    Rig rig;
    Keeper keeper([&rig] { rig.engine.refillNoteSchedule(); });
    rig.play(kTotal, kStallFrom, kStallTo, &keeper);
    const auto stats = rig.tm->getPatternPlaybackEngine().getSchedulingStats();
    std::printf("  (%zu of %zu hats sounded; keeper refilled %llu times)\n", rig.hats->ons.size(), kExpectedHits,
                static_cast<unsigned long long>(keeper.keeperRefills()));
    check(rig.hats->ons.size() == kExpectedHits, "B: every hat sounds");
    check(rig.onGridOnce(kTotal) == kExpectedHits - 1, "B: each exactly once, on its exact frame");

    check(stats.lateRefills == 0 && stats.missedNoteOns == 0, "B: no refill is late");
    check(keeper.keeperRefills() > 0, "B: the keeper did the refilling during the stall");
}

void testKeeperIdleWhileMainLoopWorks() {
    std::printf("C: the keeper leaves the main loop alone when it is not parked\n");
    int refills = 0;
    Keeper keeper([&refills] { ++refills; });
    const auto t0 = Keeper::Clock::time_point{};
    keeper.noteRefilled(t0);
    check(!keeper.service(t0 + std::chrono::seconds(5)), "C: not parked, stale for 5 s: no refill");
    keeper.park();
    check(!keeper.service(t0 + std::chrono::milliseconds(20)), "C: parked but fresh: no refill");
    check(keeper.service(t0 + std::chrono::milliseconds(60)), "C: parked and stale: refill");
    check(!keeper.service(t0 + std::chrono::milliseconds(70)), "C: and that refill counts as fresh");
    keeper.unpark();
    check(!keeper.service(t0 + std::chrono::seconds(10)), "C: unparked again: no refill");
    check(refills == 1, "C: exactly one refill ran");
}

void testKeeperThread() {
    std::printf("D: the keeper's own thread\n");
    std::atomic<int> inside{0};
    std::atomic<int> refills{0};
    std::atomic<bool> overlapped{false};
    std::atomic<bool> mainWorking{false};
    Keeper::Options options;
    options.staleAfter = std::chrono::milliseconds(20);
    options.pollInterval = std::chrono::milliseconds(5);
    Keeper keeper(
        [&] {
            if (mainWorking.load())
                overlapped = true;
            inside.fetch_add(1);
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
            inside.fetch_sub(1);
            refills.fetch_add(1);
        },
        options);
    keeper.start();
    keeper.noteRefilled();
    for (int frame = 0; frame < 5; ++frame) {
        {
            Keeper::Parked parked(&keeper); // a present stuck for 150 ms
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
        }
        mainWorking = true; // the main loop is back on the project model
        check(inside.load() == 0, "D: nothing runs once unpark() returns");
        std::this_thread::sleep_for(std::chrono::milliseconds(60)); // stale, but not parked
        mainWorking = false;
    }
    keeper.stop();
    std::printf("  (%d refills over five 150 ms stalls)\n", refills.load());
    check(refills.load() >= 5, "D: the thread refills during each stall");
    check(!overlapped.load(), "D: no refill ran while the main loop was working");
    keeper.stop(); // idempotent
}

} // namespace

int main() {
    testStallWithoutKeeperDropsHits();
    testKeeperFillsDuringStall();
    testKeeperIdleWhileMainLoopWorks();
    testKeeperThread();
    if (g_failures == 0) {
        std::printf("NoteScheduleKeeperTest: all checks passed\n");
        return 0;
    }
    std::printf("NoteScheduleKeeperTest: %d check(s) failed\n", g_failures);
    return 1;
}
