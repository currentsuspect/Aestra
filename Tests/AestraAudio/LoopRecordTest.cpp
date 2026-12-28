// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// LoopRecordTest — Loop record: recording across the timeline loop gives one take per pass.
//
// The transport's Loop record key used to light up and do nothing (DAW Essentials Checklist, P0): a recording that
// ran over the loop came out as one long clip running past the loop end.

#include "../Support/TestTempDirectory.h"
#include "Core/AudioEngine.h"
#include "Core/MixerChannel.h"
#include "Models/LoopRecordPasses.h"
#include "Models/TrackManager.h"
#include "Playback/PlaybackContextController.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {

constexpr uint32_t kSampleRate = 48000;
constexpr double kBpm = 120.0; // 2 beats a second: an 8-beat loop is 4 s
int g_failures = 0;
std::filesystem::path g_projectDir;

void check(bool condition, const std::string& label) {
    if (!condition) {
        std::cerr << "FAIL: " << label << "\n";
        ++g_failures;
    } else {
        std::cout << "  PASS: " << label << "\n";
    }
}

std::shared_ptr<TrackManager> makeRecorder(bool loopRecord) {
    auto tm = std::make_shared<TrackManager>();
    tm->setOutputSampleRate(static_cast<double>(kSampleRate));
    tm->getPlaylistModel().setBPM(kBpm);
    tm->setInputChannelCount(1);
    tm->setRecordingProjectPath(g_projectDir.string());
    tm->setTransportLoopRegion(0.0, 8.0, true);
    tm->setLoopRecordEnabled(loopRecord);
    return tm;
}

uint64_t armTrack(TrackManager& tm) {
    const PlaylistLaneID laneId = tm.getPlaylistModel().createLane("Vocal");
    MixerChannel* ch = tm.addChannel("Vocal");
    if (!ch) return 0;
    ch->setInputChannelIndex(0);
    const uint64_t trackId = tm.createTrack(laneId, "Vocal", ch->getChannelId());
    if (trackId != 0) tm.setTrackArmed(trackId, true);
    return trackId;
}

void record(TrackManager& tm, double seconds) {
    tm.record();
    tm.onTransportStateApplied(true, 0, static_cast<double>(kSampleRate));
    const auto frames = static_cast<uint32_t>(seconds * kSampleRate);
    std::vector<float> input(frames, 0.25f);
    constexpr uint32_t kBlock = 512;
    for (uint32_t off = 0; off < frames; off += kBlock) {
        tm.processInput(input.data() + off, std::min(kBlock, frames - off));
        if (off % (kSampleRate / 2) < kBlock) tm.drainRecordingCaptures();
    }
    tm.onTransportStateApplied(false, frames, static_cast<double>(kSampleRate));
}

/** Every recorded clip on the track's lanes, as {startBeat, seconds}, sorted by length (longest first). */
std::vector<std::pair<double, double>> takes(TrackManager& tm, uint64_t trackId) {
    std::vector<std::pair<double, double>> out;
    if (auto* track = tm.getTrack(trackId)) {
        for (const auto& laneId : track->laneIds) {
            if (auto* lane = tm.getPlaylistModel().getLane(laneId)) {
                for (const auto& clip : lane->clips) out.emplace_back(clip.startBeat, clip.durationBeats * 60.0 / kBpm);
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    return out;
}

void testPassesAreCutAtTheLoopEnd() {
    std::cout << "[1] loopRecordPasses cuts at the loop end, then every loop length\n";
    const double fpb = 1000.0;
    auto p = loopRecordPasses(20000, 0.0, 0.0, 0.0, 0.0, 8.0, fpb, 250);
    check(p.size() == 3, "20 beats over an 8-beat loop = 3 passes");
    check(p.size() == 3 && p[0].lengthFrames == 8000 && p[1].offsetFrames == 8000 && p[2].lengthFrames == 4000,
          "8 + 8 + 4 beats");
    check(p.size() == 3 && p[1].startBeat == 0.0 && p[2].startBeat == 0.0, "later passes sit at the loop start");
    p = loopRecordPasses(20000, 1.5, 2.0, 0.5, 0.0, 8.0, fpb, 250);
    check(!p.empty() && p[0].lengthFrames == 6500, "first pass runs from the capture start to the loop end, plus latency");
    check(p.size() >= 2 && p[1].offsetFrames == 6500, "the second pass starts where the first ends");
    p = loopRecordPasses(16100, 0.0, 0.0, 0.0, 0.0, 8.0, fpb, 250);
    check(p.size() == 2, "a 0.1-beat tail after a wrap is dropped");
    p = loopRecordPasses(5000, 0.0, 0.0, 0.0, 0.0, 8.0, fpb, 250);
    check(p.size() == 1 && p[0].lengthFrames == 5000, "a take inside the loop stays one take");
    p = loopRecordPasses(20000, 9.0, 9.0, 0.0, 0.0, 8.0, fpb, 250);
    check(p.size() == 1, "a take started after the loop is not cut");
}

void testLoopRecordMakesOneTakePerPass() {
    std::cout << "[2] recording 10 s over a 4 s loop with Loop record on gives three takes at the loop start\n";
    auto tm = makeRecorder(true);
    const uint64_t trackId = armTrack(*tm);
    check(trackId != 0, "track armed");
    record(*tm, 10.0);
    const auto t = takes(*tm, trackId);
    check(t.size() == 3, "three takes (got " + std::to_string(t.size()) + ")");
    if (t.size() == 3) {
        check(std::abs(t[0].second - 4.0) < 0.01 && std::abs(t[1].second - 4.0) < 0.01 && std::abs(t[2].second - 2.0) < 0.01,
              "4 s, 4 s and 2 s");
        check(t[0].first < 0.01 && t[1].first < 0.01 && t[2].first < 0.01, "every pass starts at the loop start");
    }
}

void testLoopRecordOffKeepsOneTake() {
    std::cout << "[3] with Loop record off the same recording stays one 10 s take\n";
    auto tm = makeRecorder(false);
    const uint64_t trackId = armTrack(*tm);
    record(*tm, 10.0);
    const auto t = takes(*tm, trackId);
    check(t.size() == 1 && std::abs(t[0].second - 10.0) < 0.01, "one 10 s take");
}

// The engine and the recorder together: the playhead has to do what the cutting assumes. Loop record's takes were
// stacked at the loop start while the engine, told never to wrap during a take, had played on past the loop end.
struct Session {
    std::shared_ptr<TrackManager> tm;
    AudioEngine engine;
    PlaybackContextController context;
    uint64_t trackId;

    explicit Session(bool loopRecord) : tm(makeRecorder(loopRecord)), context(*tm), trackId(armTrack(*tm)) {
        engine.setSampleRate(kSampleRate);
        engine.initialize();
        engine.setBufferConfig(512, 2);
        engine.setBPM(static_cast<float>(kBpm));
        context.setEngine(&engine);
        context.setTimelineLoopZone(0.0, 8.0); // 4 s
        tm->setCommandSink([this](const AudioQueueCommand& cmd) { return engine.commandQueue().push(cmd); });
    }

    struct Heard {
        double furthest{0.0}, end{0.0}; // seconds
        size_t takes{0};
    };
    // Six seconds of recording from the top; `midTake` happens a quarter of the way in.
    Heard record(const std::function<void()>& midTake = {}) {
        const size_t before = takes(*tm, trackId).size();
        engine.setGlobalSamplePos(0); // rewind, both halves of it
        tm->setPosition(0.0);
        if (!tm->isRecordArmed()) tm->record(); // it stays armed after a take, and pressing it again would disarm it
        engine.setTransportPlaying(true);
        tm->onTransportStateApplied(true, 0, static_cast<double>(kSampleRate));
        std::vector<float> out(512 * 2), in(512, 0.25f);
        uint64_t furthest = 0;
        const uint32_t blocks = kSampleRate * 6 / 512;
        for (uint32_t b = 0; b < blocks; ++b) {
            if (midTake && b == blocks / 4) midTake();
            tm->processInput(in.data(), 512, nullptr, engine.getGlobalSamplePos());
            engine.processBlock(out.data(), nullptr, 512, 0.0);
            furthest = std::max(furthest, engine.getGlobalSamplePos());
            if (b % 50 == 0) tm->drainRecordingCaptures();
        }
        Heard heard;
        heard.furthest = static_cast<double>(furthest) / kSampleRate;
        heard.end = static_cast<double>(engine.getGlobalSamplePos()) / kSampleRate;
        engine.setTransportPlaying(false);
        tm->onTransportStateApplied(false, engine.getGlobalSamplePos(), static_cast<double>(kSampleRate));
        heard.takes = takes(*tm, trackId).size() - before;
        return heard;
    }
};

void checkLooped(const Session::Heard& h, bool looped, const std::string& which) {
    const std::string saw = " (playhead at " + std::to_string(h.end) + " s, " + std::to_string(h.takes) + " takes)";
    if (looped) {
        check(h.furthest <= 4.0 && h.end > 1.5 && h.end < 2.5, which + ": the song goes round the 4 s loop" + saw);
        check(h.takes == 2, "  and gives one take per pass" + saw);
    } else {
        check(h.end > 5.9, which + ": the song plays on past the loop end" + saw);
        check(h.takes == 1, "  and gives one take" + saw);
    }
}

void testTheSongReallyLoops(bool loopRecord) {
    Session s(loopRecord);
    checkLooped(s.record(), loopRecord, loopRecord ? "Loop record on" : "Loop record off");
}

void testTheSwitchWaitsForTheNextTake(bool loopRecord) {
    Session s(loopRecord);
    checkLooped(s.record([&] { s.tm->setLoopRecordEnabled(!loopRecord); }), loopRecord, "this take");
    checkLooped(s.record(), !loopRecord, "the next take");
}

// Clearing or moving the loop while recording: the passes already played stay where they were played.
void testTheLoopHoldsStillDuringATake(double newStart, double newEnd) {
    Session s(true);
    checkLooped(s.record([&] { s.context.setTimelineLoopZone(newStart, newEnd); }), true, "this take");
    const bool on = newEnd > newStart;
    check(s.engine.isLoopEnabled() == on && s.context.timelineLoopZone().enabled == on &&
              (!on || (s.engine.getLoopStartBeat() == newStart && s.engine.getLoopEndBeat() == newEnd)),
          "  and the change is in place once it ends");
    if (!on) checkLooped(s.record(), false, "the next take");
}

// Recording notes needs no armed track, but its loop holds still in the same way, and so do both together.
void testNotesHoldTheLoopToo() {
    std::cout << "[notes] a take of notes keeps its loop\n";
    Session s(false);
    const double start = s.engine.getLoopStartBeat(), end = s.engine.getLoopEndBeat();
    s.tm->setNotesTakeRunning(true);
    s.context.setTimelineLoopZone(2.0, 6.0);
    check(s.engine.getLoopStartBeat() == start && s.engine.getLoopEndBeat() == end, "moved while recording: the song goes on round the old one");
    s.tm->setNotesTakeRunning(false);
    check(s.engine.getLoopStartBeat() == 2.0 && s.engine.getLoopEndBeat() == 6.0, "and the new one starts when the take ends");
    s.context.setTimelineLoopZone(0.0, 4.0);
    check(s.engine.getLoopEndBeat() == 4.0, "with no take running it moves at once");
}

// Pressing record a bar or two before the loop: the run-up belongs to the first pass, then every pass is its own take.
void testStartingBeforeTheLoop() {
    std::cout << "[8] recording that starts before the loop\n";
    auto tm = makeRecorder(true);
    tm->setTransportLoopRegion(4.0, 8.0, true); // 2 s to 4 s
    AudioEngine engine;
    engine.setSampleRate(kSampleRate);
    engine.initialize();
    engine.setBufferConfig(512, 2);
    engine.setBPM(static_cast<float>(kBpm));
    engine.setLoopRegion(4.0, 8.0);
    engine.setLoopEnabled(true);
    tm->setCommandSink([&engine](const AudioQueueCommand& cmd) { return engine.commandQueue().push(cmd); });
    const uint64_t trackId = armTrack(*tm);
    tm->record();
    engine.setTransportPlaying(true);
    tm->onTransportStateApplied(true, 0, static_cast<double>(kSampleRate));
    std::vector<float> out(512 * 2), in(512, 0.25f);
    for (uint32_t b = 0; b < kSampleRate * 7 / 512; ++b) {
        tm->processInput(in.data(), 512, nullptr, engine.getGlobalSamplePos());
        engine.processBlock(out.data(), nullptr, 512, 0.0);
        if (b % 50 == 0) tm->drainRecordingCaptures();
    }
    const double at = static_cast<double>(engine.getGlobalSamplePos()) / kSampleRate;
    tm->onTransportStateApplied(false, engine.getGlobalSamplePos(), static_cast<double>(kSampleRate));
    check(at > 2.9 && at < 3.1, "7 s from the top: up to 4 s, round once, and 1 s into the next (at " + std::to_string(at) + " s)");
    const auto t = takes(*tm, trackId);
    check(t.size() == 3, "three takes (got " + std::to_string(t.size()) + ")");
    if (t.size() == 3) {
        check(t[0].first < 0.01 && std::abs(t[0].second - 4.0) < 0.02, "the first keeps the run-up: 4 s from the top");
        check(std::abs(t[1].first - 4.0) < 0.01 && std::abs(t[1].second - 2.0) < 0.02, "then a whole pass at the loop start");
        check(std::abs(t[2].first - 4.0) < 0.01 && std::abs(t[2].second - 1.0) < 0.03, "and the last, cut short by the stop");
    }
}

} // namespace

int main() {
    Aestra::Tests::ScopedTempDirectory home("loop-record");
    g_projectDir = home.path();
    testPassesAreCutAtTheLoopEnd();
    testLoopRecordMakesOneTakePerPass();
    testLoopRecordOffKeepsOneTake();
    std::cout << "[4] the playhead and the takes agree\n";
    testTheSongReallyLoops(true);
    testTheSongReallyLoops(false);
    std::cout << "[5] pressing Loop record during a take changes the next one, not this one\n";
    testTheSwitchWaitsForTheNextTake(true);
    testTheSwitchWaitsForTheNextTake(false);
    std::cout << "[6] clearing the loop during a take\n";
    testTheLoopHoldsStillDuringATake(0.0, 0.0);
    std::cout << "[7] moving the loop during a take\n";
    testTheLoopHoldsStillDuringATake(2.0, 6.0);
    testNotesHoldTheLoopToo();
    testStartingBeforeTheLoop();
    if (g_failures > 0) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "All loop record checks passed\n";
    return 0;
}
