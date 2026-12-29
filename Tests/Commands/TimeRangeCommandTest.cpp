// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Add, delete and clear time (owner, 22 Dec 2026): clips on every lane, automation, markers and comps move together, one
// undo step gives everything back, and redo repeats it.

#include "Commands/CommandHistory.h"
#include "Commands/CompSync.h"
#include "Commands/CreateLaneCommand.h"
#include "Commands/CreateTrackWithLaneCommand.h"
#include "Commands/PasteTimeCommand.h"
#include "Commands/SetCompRangeCommand.h"
#include "Commands/TimeRangeCommand.h"
#include "Models/TrackManager.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <sstream>
#include <string>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what.c_str());
        ++g_failures;
    }
}

struct Song {
    std::shared_ptr<TrackManager> tm = std::make_shared<TrackManager>();
    PlaylistLaneID lane(size_t i) { return tm->getPlaylistModel().getLaneId(i); }
    ClipInstanceID clip(size_t lane_, double start, double length) {
        auto& pl = tm->getPlaylistModel();
        MidiPayload notes;
        notes.notes.push_back(MidiNote{60, 0.0, 1.0, 0.8f});
        return pl.addClipFromPattern(lane(lane_), tm->getPatternManager().createMidiPattern("P", length, notes), start, length);
    }
    explicit Song(int tracks) {
        for (int i = 0; i < tracks; ++i) CreateTrackWithLaneCommand(*tm, "T" + std::to_string(i)).execute();
    }
    void edit(TimeEdit kind, double a, double b) {
        tm->getCommandHistory().pushAndExecute(std::make_shared<TimeRangeCommand>(*tm, kind, a, b));
    }
    /// Everything a time edit may touch, ids included. Master clips get fresh ids on a rebuild, so only their place counts.
    std::string state() {
        std::ostringstream out;
        tm->getPlaylistModel().withLanes([&](const std::vector<PlaylistLane>& lanes) {
            for (const auto& l : lanes) {
                const Track* t = tm->getTrack(l.trackId);
                const bool master = t && t->compLaneId == l.id;
                std::vector<std::string> rows;
                for (const auto& c : l.clips) {
                    std::ostringstream r;
                    r << c.startBeat << "+" << c.durationBeats << "@" << c.sourceOffset;
                    if (!master) r << "#" << c.id.low;
                    rows.push_back(r.str());
                }
                std::sort(rows.begin(), rows.end());
                out << "L" << l.muted << ":";
                for (const auto& r : rows) out << r << " ";
                for (const auto& c : l.automationCurves) {
                    out << "A";
                    for (const auto& p : c.points) out << p.beat << "=" << p.value << "~" << p.curve << " ";
                    for (const auto& r : c.regions) out << "[" << r.startBeat << "," << r.endBeat << "]";
                }
                if (master)
                    for (const auto& r : t->comp.ranges()) out << "C" << r.startBeat << "-" << r.endBeat << "/" << r.laneId.low << " ";
                out << "\n";
            }
            return 0;
        });
        for (const auto& m : tm->markers().markers()) out << "M" << m.id << "@" << m.beat << " ";
        return out.str();
    }
    std::string places(size_t i) {
        std::vector<std::pair<double, double>> v;
        for (const auto& c : tm->getPlaylistModel().getLane(lane(i))->clips) v.push_back({c.startBeat, c.endBeat()});
        std::sort(v.begin(), v.end());
        std::ostringstream out;
        for (const auto& [a, b] : v) out << a << "-" << b << " ";
        return out.str();
    }
};

void testClipsAndMarkers() {
    Song s(2);
    s.clip(0, 0.0, 16.0); // runs across the stretch
    s.clip(1, 2.0, 2.0);  // before it
    s.clip(1, 5.0, 2.0);  // inside it
    s.clip(1, 8.0, 4.0);  // starts at its end
    const auto before = s.tm->markers().add(1.0, "Intro", 0), inside = s.tm->markers().add(6.0, "Break", 0),
               after = s.tm->markers().add(8.0, "Verse", 0);
    const std::string original = s.state();

    s.edit(TimeEdit::Add, 4.0, 8.0);
    check(s.places(0) == "0-4 8-20 ", "add: the clip across the start is split and its rest moves: " + s.places(0));
    check(s.places(1) == "2-4 9-11 12-16 ", "add: later clips on every track move, earlier ones stay: " + s.places(1));
    check(s.tm->markers().find(before)->beat == 1.0 && s.tm->markers().find(inside)->beat == 10.0 &&
              s.tm->markers().find(after)->beat == 12.0, "add: markers move with the music");
    const std::string added = s.state();
    s.tm->getCommandHistory().undo();
    check(s.state() == original, "add: one undo gives everything back");
    s.tm->getCommandHistory().redo();
    check(s.state() == added, "add: redo repeats it");
    s.tm->getCommandHistory().undo();

    s.edit(TimeEdit::Delete, 4.0, 8.0);
    check(s.places(0) == "0-4 4-12 ", "delete: the middle goes and the gap closes: " + s.places(0));
    check(s.places(1) == "2-4 4-8 ", "delete: what was inside is gone, what came after follows: " + s.places(1));
    check(s.tm->markers().find(inside) == nullptr && s.tm->markers().find(after)->beat == 4.0, "delete: so do the markers");
    s.tm->getCommandHistory().undo();
    check(s.state() == original, "delete: one undo gives everything back");

    s.edit(TimeEdit::Clear, 4.0, 8.0);
    check(s.places(0) == "0-4 8-16 " && s.places(1) == "2-4 8-12 ", "clear: empties the stretch and moves nothing");
    check(s.tm->markers().find(inside) != nullptr, "clear: markers stay");
    s.tm->getCommandHistory().undo();
    check(s.state() == original, "clear: one undo gives everything back");
}

void testAutomation() {
    Song s(1);
    auto* lane = s.tm->getPlaylistModel().getLane(s.lane(0));
    AutomationCurve curve("Volume", AutomationTarget::Volume);
    curve.addPoint(0.0, 0.0f, 1.0);
    curve.addPoint(16.0, 1.0f, 1.0);
    lane->automationCurves.push_back(curve);
    const auto at = [&](double beat) { return s.tm->getPlaylistModel().getLane(s.lane(0))->automationCurves[0].getValueAtBeat(beat); };
    const auto closeTo = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
    const std::string original = s.state();

    s.edit(TimeEdit::Add, 4.0, 8.0);
    check(closeTo(at(2.0), 0.125f) && closeTo(at(4.0), 0.25f), "add: the ramp before the stretch is as it was");
    check(closeTo(at(6.0), 0.25f), "add: the added time holds the value");
    check(closeTo(at(12.0), 0.5f) && closeTo(at(20.0), 1.0f), "add: and the ramp goes on after it");
    s.tm->getCommandHistory().undo();
    check(s.state() == original, "add: undo gives the curve back");

    s.edit(TimeEdit::Delete, 4.0, 8.0);
    check(closeTo(at(2.0), 0.125f) && closeTo(at(4.0), 0.5f) && closeTo(at(8.0), 0.75f) && closeTo(at(12.0), 1.0f),
          "delete: each side keeps its own values");
    s.tm->getCommandHistory().undo();
    check(s.state() == original, "delete: undo gives the curve back");
}

// A comped recording: the takes move with the song and the comp still plays the same take, from the same moment in it.
void testComp() {
    Song s(1);
    auto& pl = s.tm->getPlaylistModel();
    const uint64_t trackId = pl.getLane(s.lane(0))->trackId;
    const auto track = [&]() -> Track& { return *s.tm->getTrack(trackId); };
    CreateLaneCommand second(pl, "Take 2");
    second.execute();
    const PlaylistLaneID takes[2] = {s.lane(0), second.getLaneId()};
    s.tm->attachLaneToTrack(trackId, takes[1]);
    for (int i = 0; i < 2; ++i) {
        ClipInstance take;
        take.id = ClipInstanceID::generate();
        take.durationBeats = 16.0;
        take.durationSeconds = 8.0; // 120 BPM
        pl.addClip(takes[i], take);
    }
    SetCompRangeCommand(*s.tm, trackId, 0.0, 6.0, takes[0]).execute();
    SetCompRangeCommand(*s.tm, trackId, 6.0, 16.0, takes[1]).execute();

    // What plays at a beat: the take, and how many beats into it.
    const auto plays = [&](double beat) {
        std::string out = "-";
        for (const auto& c : pl.getLane(track().compLaneId)->clips) {
            if (beat < c.startBeat - 1e-6 || beat >= c.endBeat() - 1e-6) continue;
            std::ostringstream o;
            o << c.name << " @" << c.sourceOffset + beat - c.startBeat;
            out = o.str();
        }
        return out;
    };
    const std::string first = plays(2.0), late = plays(12.0), original = s.state();
    check(first == "Take 1 @2" && late == "Take 2 @12", "the comp plays both takes: " + first + ", " + late);

    s.edit(TimeEdit::Add, 4.0, 8.0);
    check(plays(2.0) == first && plays(6.0) == "-" && plays(16.0) == late, "add: silence in the new time, the same music after it: " + plays(16.0));
    const std::string added = s.state();
    s.tm->getCommandHistory().undo();
    check(s.state() == original && plays(12.0) == late, "add: one undo gives the comp back");
    s.tm->getCommandHistory().redo();
    check(s.state() == added, "add: redo repeats it");
    s.tm->getCommandHistory().undo();

    s.edit(TimeEdit::Delete, 4.0, 8.0);
    check(plays(2.0) == first && plays(8.0) == late, "delete: the take after the cut moves up: " + plays(8.0));
    s.tm->getCommandHistory().undo();
    check(s.state() == original, "delete: one undo gives the comp back");

    // No range is left, but the takes are: the comp's lane still stands for them.
    s.edit(TimeEdit::Delete, 0.0, 16.0);
    for (const auto& take : takes) pl.addClipFromPattern(take, s.tm->getPatternManager().createMidiPattern("P", 8.0, MidiPayload{}), 0.0, 8.0);
    check(track().comp.empty() && track().compLaneId.isValid(), "the comp has no ranges now (so the next check is not vacuous)");
    const auto beats = [&] {
        double sum = 0.0;
        for (const auto& take : takes)
            for (const auto& c : pl.getLane(take)->clips) sum += c.durationBeats;
        return sum;
    };
    const double before = beats();
    TimeRangeCommand(*s.tm, TimeEdit::Clear, 2.0, 4.0, {track().compLaneId}).execute();
    check(before == 16.0 && beats() == 12.0, "clear on a comp with no ranges reaches its takes");
}

// Random songs and stretches: whatever happens, undo is exact, redo repeats, and a clip's total time adds up.
void testRandom() {
    for (unsigned seed = 1; seed <= 60; ++seed) {
        std::mt19937 rng(seed);
        const auto beat = [&](int max) { return static_cast<double>(rng() % static_cast<unsigned>(max * 4)) / 4.0; };
        Song s(3);
        for (int i = 0; i < 9; ++i) s.clip(static_cast<size_t>(i % 3), beat(32), 0.25 + beat(8));
        for (int i = 0; i < 3; ++i) s.tm->markers().add(beat(32) + 0.01 * i, "m", 0);
        for (size_t i = 0; i < 2; ++i) {
            AutomationCurve c("Pan", AutomationTarget::Pan);
            for (int k = 0; k < 6; ++k) c.addPoint(beat(32), static_cast<float>(rng() % 100) / 100.0f, 1.0);
            s.tm->getPlaylistModel().getLane(s.lane(i))->automationCurves.push_back(c);
        }
        std::vector<std::string> states{s.state()};
        for (int step = 0; step < 6; ++step) {
            const double a = beat(30), b = a + 0.25 + beat(6);
            s.edit(static_cast<TimeEdit>(rng() % 3), a, b);
            const std::string now = s.state();
            if (now != states.back()) states.push_back(now);
        }
        bool exact = true;
        for (size_t i = states.size() - 1; i-- > 0;) {
            s.tm->getCommandHistory().undo();
            exact = exact && s.state() == states[i];
        }
        for (size_t i = 1; i < states.size(); ++i) {
            s.tm->getCommandHistory().redo();
            exact = exact && s.state() == states[i];
        }
        check(exact, "random run " + std::to_string(seed) + ": undo and redo are exact");
    }
}
// Clear on some tracks only: the grid's highlight (owner, 29 Dec 2026). Delete always takes the whole song's time.
void testClearOnSomeTracks() {
    Song s(2);
    s.clip(0, 0.0, 16.0);
    s.clip(1, 0.0, 16.0);
    const std::string before = s.state();
    const auto beats = [&](size_t i) {
        double sum = 0.0;
        for (const auto& c : s.tm->getPlaylistModel().getLane(s.lane(i))->clips) sum += c.durationBeats;
        return sum;
    };
    const std::vector<PlaylistLaneID> second{s.lane(1)};
    auto& history = s.tm->getCommandHistory();
    history.pushAndExecute(std::make_shared<TimeRangeCommand>(*s.tm, TimeEdit::Clear, 4.0, 8.0, second));
    check(beats(0) == 16.0 && beats(1) == 12.0, "clear empties the track it was given and no other");
    history.undo();
    check(s.state() == before, "one undo puts it back");
    history.pushAndExecute(std::make_shared<TimeRangeCommand>(*s.tm, TimeEdit::Delete, 4.0, 8.0, second));
    check(beats(0) == 12.0 && beats(1) == 12.0, "delete takes the time from every track, or the song falls out of time");
    history.undo();
    const auto copy = copyTime(*s.tm, 4.0, 8.0, second);
    check(copy.pieces.size() == 1 && copy.pieces.front().lane == s.lane(1), "copy takes only what is lit");
}

} // namespace

void testCopyAndPaste() {
    Song s(3);
    s.clip(0, 0.0, 16.0);  // runs across the stretch
    s.clip(1, 6.0, 4.0);   // starts inside it and runs out
    s.clip(1, 20.0, 8.0);  // where the paste lands
    s.clip(2, 20.0, 4.0);  // on a track the copy has nothing from
    s.tm->getPlaylistModel().getLane(s.lane(0))->clips[0].sourceOffset = 1.0;
    const auto copy = copyTime(*s.tm, 4.0, 8.0);
    check(copy.pieces.size() == 2 && copy.lengthBeats == 4.0, "copy: a piece from each track with something there");
    const std::string original = s.state();
    const auto paste = [&](double at) { s.tm->getCommandHistory().pushAndExecute(std::make_shared<PasteTimeCommand>(*s.tm, copy, at)); };
    paste(22.0);
    check(s.places(0) == "0-16 22-26 ", "paste: cut to the stretch: " + s.places(0));
    check(s.places(1) == "6-10 20-22 24-26 26-28 ", "paste: in place inside it, and instead of what was there: " + s.places(1));
    check(s.places(2) == "20-24 ", "paste: other tracks are left alone: " + s.places(2));
    for (const auto& c : s.tm->getPlaylistModel().getLane(s.lane(0))->clips)
        if (c.startBeat == 22.0) check(c.sourceOffset == 5.0, "paste: it plays what was played there");
    const std::string pasted = s.state();
    s.tm->getCommandHistory().undo();
    check(s.state() == original, "paste: one undo gives everything back");
    s.tm->getCommandHistory().redo();
    check(s.state() == pasted, "paste: redo repeats it");
    s.tm->getCommandHistory().undo();
    paste(0.0);
    check(s.places(0) == "0-4 4-16 ", "paste: at the very start, though the clip it came from began long before: " + s.places(0));

    // Audio plays by the second, and faster than the song when it is sped up.
    ClipInstance audio;
    audio.startBeat = 2.0;
    audio.durationBeats = 8.0;
    audio.edits.playbackRate = 2.0f;
    audio.edits.fadeInBeats = audio.edits.fadeOutBeats = 1.0f;
    audio.durationSeconds = 8.0 * 0.5 / audio.edits.effectiveVarispeed();
    const auto part = clipBetween(audio, 4.0, 6.0, 120.0);
    const double speed = audio.edits.effectiveVarispeed();
    check(speed == 2.0 && std::abs(part.sourceOffsetSeconds - 1.0 * speed) < 1e-9 && std::abs(part.durationSeconds - 1.0 / speed) < 1e-9,
          "copy: audio reads from the matching second");
    check(part.edits.fadeInBeats == 0.0f && part.edits.fadeOutBeats == 0.0f, "copy: a cut edge has no fade");
    check(clipBetween(audio, 0.0, 20.0, 120.0).edits.fadeInBeats == 1.0f, "copy: an edge that was not cut keeps it");
}

void testPasteOnAComp() {
    Song s(1);
    s.clip(0, 0.0, 16.0);
    const uint64_t track = s.tm->getPlaylistModel().getLane(s.lane(0))->trackId;
    SetCompRangeCommand(*s.tm, track, 0.0, 16.0, s.lane(0)).execute();
    const auto copy = copyTime(*s.tm, 0.0, 4.0);
    check(copy.pieces.size() == 1, "comp: what is heard is copied once, not once a take");
    const std::string original = s.state();
    s.tm->getCommandHistory().pushAndExecute(std::make_shared<PasteTimeCommand>(*s.tm, copy, 8.0));
    const Track* t = s.tm->getTrack(track);
    check(t->comp.laneAt(9.0) == t->laneIds.back() && t->comp.laneAt(9.0) != s.lane(0) && t->comp.laneAt(13.0) == s.lane(0),
          "comp: the paste is a new take, played only there");
    s.tm->getCommandHistory().undo();
    check(s.state() == original, "comp: one undo gives everything back");
}

int main() {
    testClearOnSomeTracks();
    testCopyAndPaste();
    testPasteOnAComp();
    testClipsAndMarkers();
    testAutomation();
    testComp();
    testRandom();
    std::printf(g_failures ? "%d failure(s)\n" : "Time range tests passed\n", g_failures);
    return g_failures ? 1 : 0;
}
