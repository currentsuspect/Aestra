// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PunchRecordTest — punch in and out (FD-114): play along from anywhere, and only what falls inside the loop region is
// kept on the timeline. The file keeps the whole performance, and what the track had there is replaced, never cut.

#include "../Support/TestTempDirectory.h"
#include "Commands/SetCompRangeCommand.h"
#include "Core/MixerChannel.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {

constexpr uint32_t kRate = 48000;
constexpr double kBpm = 120.0; // two beats a second
int g_failures = 0;
std::filesystem::path g_dir;

void check(bool ok, const std::string& label) {
    std::cout << (ok ? "  PASS " : "  FAIL ") << label << "\n";
    if (!ok) ++g_failures;
}
bool isClose(double a, double b) { return std::abs(a - b) < 1e-3; }

struct Session {
    std::shared_ptr<TrackManager> tm = std::make_shared<TrackManager>();
    uint64_t track = 0;
    int missed = 0;

    explicit Session(bool punch, double from = 4.0, double to = 8.0) {
        tm->setOutputSampleRate(kRate);
        tm->getPlaylistModel().setBPM(kBpm);
        tm->setInputChannelCount(1);
        tm->setRecordingProjectPath(g_dir.string());
        tm->setTransportLoopRegion(from, to, false); // the region, without looping
        tm->setPunchEnabled(punch);
        tm->setOnPunchMissed([this] { ++missed; });
        const auto lane = tm->getPlaylistModel().createLane("Vocal");
        auto* ch = tm->addChannel("Vocal");
        ch->setInputChannelIndex(0);
        track = tm->createTrack(lane, "Vocal", ch->getChannelId());
        tm->setTrackArmed(track, true);
    }

    // Records @p seconds from the top. Every sample says when it was played.
    void record(double seconds) {
        if (!tm->isRecordArmed()) tm->record();
        tm->onTransportStateApplied(true, 0, kRate);
        const auto frames = static_cast<uint32_t>(seconds * kRate);
        std::vector<float> in(512);
        for (uint32_t at = 0; at < frames; at += 512) {
            const uint32_t n = std::min(512u, frames - at);
            for (uint32_t i = 0; i < n; ++i) in[i] = static_cast<float>(at + i) / (kRate * 100.0f);
            tm->processInput(in.data(), n, nullptr, at);
            if (at % kRate < 512) tm->drainRecordingCaptures();
        }
        tm->onTransportStateApplied(false, 0, kRate); // stop goes back to where play began
    }

    struct Heard { double from, to, audioFrom; };
    // What the track plays: clips on lanes that are not silent, in order.
    std::vector<Heard> heard() const {
        std::vector<Heard> out;
        for (const auto& id : tm->getTrack(track)->laneIds) {
            const auto* lane = tm->getPlaylistModel().getLane(id);
            if (!lane || lane->muted) continue;
            for (const auto& c : lane->clips) out.push_back({c.startBeat, c.endBeat(), c.sourceOffsetSeconds});
        }
        std::sort(out.begin(), out.end(), [](const Heard& a, const Heard& b) { return a.from < b.from; });
        return out;
    }
    const ClipInstance* newest() const {
        const ClipInstance* found = nullptr;
        for (const auto& id : tm->getTrack(track)->laneIds)
            if (id != tm->getTrack(track)->compLaneId)
                for (const auto& c : tm->getPlaylistModel().getLane(id)->clips) found = &c;
        return found;
    }
};

void onlyThePunchIsKept() {
    std::cout << "[1] ten beats played, beats 4 to 8 kept\n";
    Session s(true);
    s.record(5.0);
    const auto h = s.heard();
    check(h.size() == 1 && isClose(h[0].from, 4.0) && isClose(h[0].to, 8.0), "one clip, from punch in to punch out");
    check(h.size() == 1 && isClose(h[0].audioFrom, 2.0), "playing what was played there: two seconds in");
    const auto* clip = s.newest();
    const auto* pattern = clip ? s.tm->getPatternManager().getPattern(clip->patternId) : nullptr;
    const auto* audio = pattern ? std::get_if<AudioSlicePayload>(&pattern->payload) : nullptr;
    const auto* source = audio ? s.tm->getSourceManager().getSource(audio->audioSourceId) : nullptr;
    check(source && source->getRawBuffer() && source->getRawBuffer()->numFrames == kRate * 5,
          "the file keeps all five seconds, so an edge can be dragged out");
    check(s.missed == 0, "and nothing is reported missing");
}

void withoutPunchNothingChanges() {
    std::cout << "[2] with Punch off the whole take is kept\n";
    Session s(false);
    s.record(5.0);
    const auto h = s.heard();
    check(h.size() == 1 && isClose(h[0].from, 0.0) && isClose(h[0].to, 10.0), "one clip, ten beats");
}

void stoppedEarly() {
    std::cout << "[3] stopping inside the punch, and before it\n";
    Session s(true);
    s.record(3.0);
    const auto h = s.heard();
    check(h.size() == 1 && isClose(h[0].from, 4.0) && isClose(h[0].to, 6.0), "stopped at beat 6: the clip ends there");
    Session early(true);
    early.record(1.0);
    check(early.heard().empty() && early.missed == 1, "stopped before punch in: no clip, and it says so once");
    check(!early.tm->getCommandHistory().canUndo(), "and leaves no empty undo step");
}

void overAnOldTake() {
    std::cout << "[4] punching into a take: the old one plays around the new one\n";
    Session s(false);
    s.record(6.0); // the old take, 12 beats
    s.tm->setPunchEnabled(true);
    const auto before = s.heard();
    s.record(6.0);
    const auto h = s.heard();
    check(h.size() == 3 && isClose(h[0].from, 0.0) && isClose(h[0].to, 4.0) && isClose(h[1].from, 4.0) && isClose(h[1].to, 8.0) &&
              isClose(h[2].from, 8.0) && isClose(h[2].to, 12.0),
          "old, new, old, with no gap and nothing doubled (" + std::to_string(h.size()) + " pieces)");
    check(h.size() == 3 && isClose(h[0].audioFrom, 0.0) && isClose(h[2].audioFrom, 4.0), "the old take carries on in time");
    check(s.tm->getCommandHistory().undo(), "one undo");
    const auto after = s.heard();
    check(after.size() == 1 && before.size() == 1 && isClose(after[0].from, 0.0) && isClose(after[0].to, 12.0), "brings the old take back whole");
    check(s.tm->getCommandHistory().redo() && s.heard().size() == 3, "redo punches it in again");
}

void twice() {
    std::cout << "[5] punching the same bars again: the newest is heard\n";
    Session s(false);
    s.record(6.0);
    s.tm->setPunchEnabled(true);
    s.record(6.0);
    const size_t lanes = s.tm->getTrack(s.track)->laneIds.size();
    s.record(6.0);
    const auto h = s.heard();
    check(h.size() == 3 && isClose(h[1].from, 4.0) && isClose(h[1].to, 8.0), "still old, new, old");
    const Track* t = s.tm->getTrack(s.track);
    check(t->laneIds.size() == lanes + 1 && t->comp.laneAt(5.0) == t->laneIds.back(), "the second try, with the first kept beside it");
}

void whileLooping() {
    std::cout << "[6] Punch with Loop record: every pass is a take, and none holds the run-up\n";
    Session s(true);
    s.tm->setTransportLoopRegion(4.0, 8.0, true);
    s.tm->setLoopRecordEnabled(true);
    s.record(6.0); // run-up to beat 4, then two passes of four beats
    size_t takes = 0;
    bool inside = true;
    const Track* t = s.tm->getTrack(s.track);
    for (const auto& id : t->laneIds) {
        if (id == t->compLaneId) continue;
        for (const auto& c : s.tm->getPlaylistModel().getLane(id)->clips) {
            ++takes;
            inside = inside && isClose(c.startBeat, 4.0) && isClose(c.endBeat(), 8.0);
        }
    }
    check(takes == 2 && inside, "two takes, both exactly the punch (" + std::to_string(takes) + ")");
    check(s.heard().size() == 1, "one of them is heard");
}

void intoALaneWithRoom() {
    std::cout << "[7] the take lands on a lane that already plays something earlier: that is still heard\n";
    Session s(false);
    auto& playlist = s.tm->getPlaylistModel();
    s.record(6.0);
    const PlaylistLaneID own = s.tm->getTrack(s.track)->activeLaneId;
    const ClipInstance whole = playlist.getLane(own)->clips.front();
    const PlaylistLaneID other = playlist.createLane("Other");
    s.tm->attachLaneToTrack(s.track, other);
    ClipInstance under = whole;
    under.id = ClipInstanceID::generate();
    under.startBeat = 4.0;
    under.durationBeats = 4.0;
    playlist.addClip(other, under);
    ClipInstance start = whole;
    start.id = ClipInstanceID::generate();
    start.durationBeats = 2.0;
    playlist.removeClip(whole.id);
    playlist.addClip(own, start); // beats 0 to 2, with room for the punch after it
    s.tm->setPunchEnabled(true);
    s.record(6.0);
    const auto h = s.heard();
    check(h.size() == 2 && isClose(h[0].from, 0.0) && isClose(h[0].to, 2.0) && isClose(h[1].from, 4.0) && isClose(h[1].to, 8.0),
          "the start, then the punch (" + std::to_string(h.size()) + " pieces)");
}

} // namespace

int main() {
    Aestra::Tests::ScopedTempDirectory home("punch-record");
    g_dir = home.path();
    onlyThePunchIsKept();
    withoutPunchNothingChanges();
    stoppedEarly();
    overAnOldTake();
    twice();
    whileLooping();
    intoALaneWithRoom();
    std::cout << (g_failures ? "FAILED\n" : "All punch tests passed.\n");
    return g_failures ? 1 : 0;
}
