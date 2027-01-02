// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Split by sound (SplitBySound.h): what plays must not change, one undo takes it back, and the track's M and S cover it.
#include "Commands/DeleteLaneCommand.h"
#include "Commands/DuplicateTrackCommand.h"
#include "Commands/MoveClipToNewLane.h"
#include "Commands/RecordTakeInPlace.h"
#include "Commands/SetCompRangeCommand.h"
#include "Commands/SplitBySound.h"
#include "SplitGroups.h"

#include <algorithm>
#include <iostream>
#include <string>
#include <tuple>
#include <vector>

using namespace Aestra::Audio;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "  FAIL: " << what << "\n";
    ++failures;
}

struct Song {
    TrackManager tm;
    UnitID kick = 0, hat = 0, clap = 0;
    PatternID drums;
    PlaylistLaneID lane;
    uint64_t track = 0;

    Song() {
        kick = tm.getUnitManager().createUnit("Kick", UnitType::Sampler);
        hat = tm.getUnitManager().createUnit("Hat", UnitType::Sampler);
        clap = tm.getUnitManager().createUnit("Clap", UnitType::Sampler);
        MidiPayload payload;
        for (int beat = 0; beat < 4; ++beat) payload.notes.push_back(note(kick, beat));
        for (int half = 0; half < 8; ++half) payload.notes.push_back(note(hat, half * 0.5));
        payload.notes.push_back(note(clap, 1.0));
        drums = pattern("Drums", payload);
        lane = tm.getPlaylistModel().createLane("Drums");
        track = tm.createTrack(lane, "Drums");
    }
    static MidiNote note(UnitID unit, double start) {
        MidiNote n;
        n.pitch = 60;
        n.startBeat = start;
        n.durationBeats = 0.25;
        n.velocity = 0.8f;
        n.unitId = unit;
        return n;
    }
    PatternID pattern(const std::string& name, const MidiPayload& payload) { return tm.getPatternManager().createMidiPattern(name, 4.0, payload); }
    ClipInstanceID place(PatternID id, double start, PlaylistLaneID on = {}) {
        return tm.getPlaylistModel().addClipFromPattern(on.isValid() ? on : lane, id, start, 4.0);
    }
    /// Every note the song plays: where, which sound.
    std::vector<std::tuple<double, uint64_t, int>> heard() {
        std::vector<std::tuple<double, uint64_t, int>> out;
        for (const auto& clip : tm.getPlaylistModel().collectMidiClipInstances(tm.getPatternManager()))
            for (const auto& n : tm.getPatternManager().getPattern(clip.patternId)->getMidiNotes())
                if (n.startBeat >= clip.sourceOffsetBeats && n.startBeat < clip.sourceOffsetBeats + clip.durationBeats)
                    out.emplace_back(clip.startBeat + n.startBeat - clip.sourceOffsetBeats, n.unitId, n.pitch);
        std::sort(out.begin(), out.end());
        return out;
    }
    std::vector<std::string> soundLanes(uint64_t id) {
        std::vector<std::string> out;
        for (const auto& l : tm.getTrack(id)->laneIds)
            if (const auto* row = tm.getPlaylistModel().getLane(l); row->soundUnit != 0) out.push_back(row->name);
        return out;
    }
    size_t patterns() { return tm.getPatternManager().getAllPatterns().size(); }
};

void everySound() {
    Song s;
    s.tm.getPatternManager().getPattern(s.drums)->setUnitSwing(s.hat, 0.4f);
    s.place(s.drums, 0.0);
    s.place(s.drums, 4.0);
    auto& playlist = s.tm.getPlaylistModel();
    const auto elsewhere = playlist.createLane("Again");
    const auto other = s.tm.createTrack(elsewhere, "Again");
    s.place(s.drums, 8.0, elsewhere);
    const auto before = s.heard();

    const PlaylistLaneID first = splitBySound(s.tm, s.drums);
    check(first.isValid() && playlist.getLane(first)->soundUnit == s.kick, "it says which lane to show: the first sound's");
    check(s.heard() == before, "the song plays the same notes at the same times");
    check(s.soundLanes(s.track) == std::vector<std::string>({"Kick", "Hat", "Clap"}), "a lane for each sound, named for it, in the Arsenal's order");
    check(s.soundLanes(other).size() == 3, "also on the other track that plays it");
    check(playlist.getLane(s.lane)->clips.empty(), "the whole clip has left the track's own lane");
    check(playlist.getLane(first)->clips.size() == 2, "both clips of a sound share its lane");
    check(playlist.getLane(first)->clips[0].patternId == playlist.getLane(first)->clips[1].patternId, "and its pattern: change one, both change");
    const auto* kept = s.tm.getPatternManager().getPattern(s.drums);
    check(kept && kept->getMidiNotes().size() == 13, "the whole pattern is still there, as it was");
    for (const auto& id : s.tm.getTrack(s.track)->laneIds) {
        const auto* lane = playlist.getLane(id);
        if (lane->soundUnit == 0) continue;
        const auto* part = s.tm.getPatternManager().getPattern(lane->clips[0].patternId);
        check(part->name == lane->name && part->splitFrom == s.drums && !part->copiedFrom.isValid(), "a part has the sound's name and knows what it came from");
        check(part->lengthBeats == 4.0 && part->swingForUnit(s.hat) == 0.4f, "length and swing stay");
    }

    auto& history = s.tm.getCommandHistory();
    history.undo();
    check(s.heard() == before && s.soundLanes(s.track).empty() && s.soundLanes(other).empty(), "one undo puts all of it back");
    check(playlist.getLane(s.lane)->clips.size() == 2 && s.patterns() == 1, "clips and patterns too");
    history.redo();
    check(s.heard() == before && s.soundLanes(s.track).size() == 3 && s.patterns() == 4, "redo splits it again");
    history.undo();
    check(s.heard() == before && s.patterns() == 1, "and undo once more");
}

void oneSound() {
    Song s;
    s.place(s.drums, 0.0);
    const auto before = s.heard();
    const PlaylistLaneID kick = splitBySound(s.tm, s.drums, {s.kick});
    auto& playlist = s.tm.getPlaylistModel();
    check(kick.isValid() && s.soundLanes(s.track) == std::vector<std::string>({"Kick"}), "only the kick gets a lane");
    check(playlist.getLane(s.lane)->clips.size() == 1 && s.tm.getPatternManager().getPattern(s.drums)->getMidiNotes().size() == 9, "the rest stays together");
    check(s.heard() == before, "and the song plays the same");
    splitBySound(s.tm, s.drums, {s.clap});
    check(s.soundLanes(s.track) == std::vector<std::string>({"Kick", "Clap"}) && s.heard() == before, "then the clap");
    check(!splitBySound(s.tm, s.drums).isValid(), "one sound left: nothing to split");
    s.tm.getCommandHistory().undo();
    s.tm.getCommandHistory().undo();
    check(s.heard() == before && s.tm.getPatternManager().getPattern(s.drums)->getMidiNotes().size() == 13, "two undos give the notes back");
}

void lanesAreShared() {
    Song s;
    MidiPayload fill;
    fill.notes = {Song::note(s.kick, 0.0), Song::note(s.hat, 3.0)};
    const PatternID second = s.pattern("Fill", fill);
    s.place(s.drums, 0.0);
    s.place(second, 4.0);
    s.place(second, 2.0); // on top of both
    const auto before = s.heard();
    splitBySound(s.tm, s.drums);
    splitBySound(s.tm, second);
    check(s.heard() == before, "two split patterns still play the same");
    auto names = s.soundLanes(s.track);
    check(std::count(names.begin(), names.end(), "Clap") == 1, "no second lane where there is room");
    check(std::count(names.begin(), names.end(), "Kick") == 2, "a second one only for clips that lay on top of each other");
    for (const auto& id : s.tm.getTrack(s.track)->laneIds) {
        const auto* lane = s.tm.getPlaylistModel().getLane(id);
        if (lane->soundUnit == 0) continue;
        for (const auto& a : lane->clips)
            for (const auto& b : lane->clips)
                check(a.id == b.id || a.endBeat() <= b.startBeat || b.endBeat() <= a.startBeat, "the split puts no clip on another");
    }
}

void severalAtOnce() {
    Song s;
    MidiPayload fill, hats;
    fill.notes = {Song::note(s.kick, 0.0), Song::note(s.clap, 3.0)};
    hats.notes = {Song::note(s.hat, 0.0), Song::note(s.hat, 2.0)};
    const PatternID second = s.pattern("Fill", fill), alone = s.pattern("Hats only", hats);
    s.place(s.drums, 0.0);
    s.place(second, 4.0);
    s.place(alone, 8.0);
    const auto before = s.heard();
    check(splitBySound(s.tm, {s.drums, second, alone}).isValid(), "several patterns split together");
    check(s.heard() == before, "and the song plays the same");
    check(s.soundLanes(s.track).size() == 3, "on one lane for each sound");
    check(s.tm.getPlaylistModel().getLane(s.lane)->clips.empty(), "a pattern with one sound goes to that sound's lane too");
    const size_t made = s.patterns();
    std::vector<PatternID> parts;
    for (const auto& id : s.tm.getTrack(s.track)->laneIds)
        for (const auto& clip : s.tm.getPlaylistModel().getLane(id)->clips) parts.push_back(clip.patternId);
    check(!splitBySound(s.tm, parts).isValid() && s.patterns() == made, "what is split already stays as it is");
    s.tm.getCommandHistory().undo();
    check(s.heard() == before && s.soundLanes(s.track).empty() && s.patterns() == 3, "one undo puts all of them back");
    s.tm.getCommandHistory().redo();
    check(s.heard() == before && s.soundLanes(s.track).size() == 3, "and redo splits them again");
}

void muteAndSolo() {
    Song s;
    s.place(s.drums, 0.0);
    splitBySound(s.tm, s.drums);
    auto& playlist = s.tm.getPlaylistModel();
    auto* head = playlist.getLane(s.lane);
    PlaylistLane* hat = nullptr;
    for (const auto& id : s.tm.getTrack(s.track)->laneIds)
        if (auto* lane = playlist.getLane(id); lane->soundUnit == s.hat) hat = lane;
    head->muted = true;
    check(s.heard().empty(), "M on the track silences its sounds");
    head->muted = false;
    hat->muted = true;
    check(s.heard().size() == 5, "M on a sound silences that one");
    hat->muted = false;
    const auto hatLane = hat->id;
    const auto bassLane = playlist.createLane("Bass");
    s.tm.createTrack(bassLane, "Bass");
    MidiPayload bass;
    bass.notes = {Song::note(s.clap, 0.0)};
    s.place(s.pattern("Bass", bass), 0.0, bassLane);
    head = playlist.getLane(s.lane); // a new lane moves the others in memory
    hat = playlist.getLane(hatLane);
    head->solo = true;
    check(s.heard().size() == 13, "S on the track plays its sounds and nothing else");
    head->solo = false;
    hat->solo = true;
    check(s.heard().size() == 8 && playlist.isLaneSoloed(s.lane), "S on a sound plays that one, and its track is not greyed out");
    head->muted = true;
    check(s.heard().size() == 1, "a solo that M silences holds nobody back");
}

void beforeTheSplit() {
    Song s;
    auto& playlist = s.tm.getPlaylistModel();
    const auto muted = playlist.createLane("Muted");
    s.tm.attachLaneToTrack(s.track, muted);
    playlist.getLane(muted)->muted = true;
    s.place(s.drums, 0.0);
    s.place(s.drums, 4.0, muted);
    const auto before = s.heard();
    splitBySound(s.tm, s.drums);
    check(s.heard() == before, "what was silent stays silent");
}

void pickedTakes() {
    Song s;
    MidiPayload bass;
    bass.notes = {Song::note(s.clap, 0.0), Song::note(s.clap, 3.0)};
    auto& playlist = s.tm.getPlaylistModel();
    const auto take = playlist.createLane("Take 2");
    s.tm.attachLaneToTrack(s.track, take);
    s.place(s.drums, 0.0);
    s.place(s.pattern("Other", bass), 0.0, take);
    s.tm.getCommandHistory().pushAndExecute(std::make_shared<SetCompRangeCommand>(s.tm, s.track, 0.0, 2.0, s.lane));
    s.tm.getCommandHistory().pushAndExecute(std::make_shared<SetCompRangeCommand>(s.tm, s.track, 2.0, 4.0, take));
    const auto before = s.heard();
    check(before.size() == 8, "the picked takes play: two beats of drums, then the other");
    const PlaylistLaneID first = splitBySound(s.tm, s.drums);
    check(s.heard() == before, "after the split they still do");
    check(first.isValid() && playlist.getLane(first)->trackId != s.track, "the sounds are on a track of their own");
    s.tm.getCommandHistory().undo();
    check(s.heard() == before && s.soundLanes(s.track).empty(), "undo brings the takes back");

    // The other way round: takes picked on a track that was split leave its sounds playing.
    Song t;
    t.place(t.drums, 0.0);
    splitBySound(t.tm, t.drums);
    const auto a = t.tm.getPlaylistModel().createLane("Take 1");
    t.tm.attachLaneToTrack(t.track, a);
    t.place(t.pattern("Other", bass), 4.0, a);
    const auto all = t.heard();
    t.tm.getCommandHistory().pushAndExecute(std::make_shared<SetCompRangeCommand>(t.tm, t.track, 4.0, 8.0, a));
    check(t.heard() == all, "picking a take silences no split sound");
    DuplicateTrackCommand copy(t.tm, a);
    copy.execute();
    check(t.heard().size() == all.size() * 2, "and a copy of that track plays all of it too");
}

void recordingStaysOut() {
    Song s;
    s.place(s.drums, 0.0);
    splitBySound(s.tm, s.drums);
    ClipInstance take;
    take.startBeat = 32.0;
    const auto slot = findReusableTakeLane(s.tm.getPlaylistModel(), *s.tm.getTrack(s.track), take, s.lane);
    check(!slot.isValid(), "a recording never lands in a sound's lane, however empty");
}

PlaylistLane* laneOf(Song& s, UnitID unit) {
    for (const auto& id : s.tm.getTrack(s.track)->laneIds)
        if (auto* lane = s.tm.getPlaylistModel().getLane(id); lane && lane->soundUnit == unit) return lane;
    return nullptr;
}

// A lane is shared only when the clip that comes to it plays, or stays silent, as it did.
void sharedLanesKeepTheirFlags() {
    for (const bool solo : {false, true}) {
        Song s;
        s.place(s.drums, 0.0);
        splitBySound(s.tm, s.drums);
        (solo ? laneOf(s, s.hat)->solo : laneOf(s, s.hat)->muted) = true;
        MidiPayload fill;
        fill.notes = {Song::note(s.kick, 0.0), Song::note(s.hat, 3.0)};
        const PatternID second = s.pattern("Fill", fill);
        s.place(second, 8.0);
        const auto before = s.heard();
        splitBySound(s.tm, second);
        check(s.heard() == before, solo ? "a soloed sound's lane exposes no new clip" : "a muted sound's lane swallows no new clip");
    }
}

void soundsNextToPickedTakes() {
    Song s;
    MidiPayload other;
    other.notes = {Song::note(s.clap, 0.0)};
    s.place(s.drums, 0.0);
    splitBySound(s.tm, s.drums);
    s.place(s.drums, 8.0, laneOf(s, s.hat)->id); // the whole pattern, pasted on a sound's lane
    const auto take = s.tm.getPlaylistModel().createLane("Take 1");
    s.tm.attachLaneToTrack(s.track, take);
    s.place(s.pattern("Other", other), 16.0, take);
    s.place(s.drums, 20.0, take); // and in the picked take
    s.tm.getCommandHistory().pushAndExecute(std::make_shared<SetCompRangeCommand>(s.tm, s.track, 16.0, 24.0, take));
    const auto before = s.heard();
    check(before.size() == 40, "premise: the split, the pasted and the picked drums all play");
    check(splitBySound(s.tm, s.drums).isValid(), "premise: it is split");
    check(s.heard() == before, "a clip on a sound's lane plays on when its track has picked takes");
}

void lanesThatGoAndComeBack() {
    Song s;
    s.place(s.drums, 0.0);
    splitBySound(s.tm, s.drums);
    auto& playlist = s.tm.getPlaylistModel();
    auto& history = s.tm.getCommandHistory();
    auto* hat = laneOf(s, s.hat);
    const auto hatLane = hat->id;
    hat->muted = true;
    hat->volume = 0.5f;
    hat->colorRGBA = 0xFF112233;
    history.pushAndExecute(std::make_shared<DeleteLaneCommand>(s.tm, hatLane));
    check(!playlist.getLane(hatLane), "premise: the lane is gone");
    history.undo();
    hat = playlist.getLane(hatLane);
    check(hat && hat->soundUnit == s.hat && hat->muted && hat->volume == 0.5f && hat->colorRGBA == 0xFF112233 && hat->clips.size() == 1,
          "undo brings a lane back with its sound, mute, level and colour");
    if (hat) hat->muted = false;

    history.pushAndExecute(std::make_shared<DeleteLaneCommand>(s.tm, s.lane));
    check(playlist.getLane(s.lane) != nullptr, "the track's own row stays while it has sounds under it");
    if (!playlist.getLane(s.lane)) return;
    playlist.getLane(s.lane)->muted = true;
    check(s.heard().empty(), "so M on the track still covers them");
    playlist.getLane(s.lane)->muted = false;

    // A song from before that rule, where the row was deleted: the first sound speaks for the track.
    s.tm.detachLaneFromTrack(s.track, s.lane);
    playlist.removeLane(s.lane);
    laneOf(s, s.kick)->muted = true;
    check(s.heard().empty(), "with no row of its own, M on the track's first lane covers the others");
}

void aClipMovesToALaneOfItsOwn() {
    Song s;
    s.place(s.drums, 0.0);
    splitBySound(s.tm, s.drums);
    auto& playlist = s.tm.getPlaylistModel();
    const auto made = moveClipToNewLane(s.tm, laneOf(s, s.hat)->clips.front().id, "Hat 2");
    check(made.isValid() && playlist.getLane(made)->soundUnit == s.hat, "a sound's clip moves to another lane of that sound");
    playlist.getLane(s.lane)->muted = true;
    check(s.heard().empty(), "which M on the track silences too");
    playlist.getLane(s.lane)->muted = false;
    s.tm.getCommandHistory().undo();
    check(!playlist.getLane(made) && s.heard().size() == 13, "one undo takes it back");
}

void theOnePicture() {
    Song s;
    const auto clip = s.place(s.drums, 0.0);
    s.tm.getPlaylistModel().getClip(clip)->durationBeats = 16.0;
    splitBySound(s.tm, s.drums);
    const auto shown = [&] { return splitGroups(s.tm, *s.tm.getTrack(s.track)).front(); };
    check(shown().notes.size() == 13 && shown().patternLength == 4.0, "all sounds in one picture");
    const auto count = [&](UnitID unit) {
        const auto notes = shown().notes;
        return std::count_if(notes.begin(), notes.end(), [&](const MidiNote& n) { return n.unitId == unit; });
    };
    for (const UnitID unit : {s.kick, s.hat, s.clap}) { // whichever lane comes first
        laneOf(s, unit)->clips.front().edits.muted = true;
        check(count(unit) == 0 && shown().notes.size() > 0, "a muted sound is not in it");
        laneOf(s, unit)->clips.front().edits.muted = false;
    }
    for (const UnitID unit : {s.kick, s.hat, s.clap}) laneOf(s, unit)->clips.front().edits.muted = true;
    check(shown().muted && shown().notes.size() == 13, "all muted, all are shown");
    for (const UnitID unit : {s.kick, s.hat, s.clap}) laneOf(s, unit)->clips.front().edits.muted = false;
    s.tm.getPatternManager().getPattern(laneOf(s, s.hat)->clips.front().patternId)->lengthBeats = 8.0;
    check(shown().patternLength == 16.0 && count(s.clap) == 4 && count(s.hat) == 16, "sounds of different lengths each repeat on their own");
}
} // namespace

int main() {
    everySound();
    oneSound();
    lanesAreShared();
    severalAtOnce();
    muteAndSolo();
    beforeTheSplit();
    pickedTakes();
    recordingStaysOut();
    sharedLanesKeepTheirFlags();
    soundsNextToPickedTakes();
    lanesThatGoAndComeBack();
    aClipMovesToALaneOfItsOwn();
    theOnePicture();
    if (failures == 0) std::cout << "SplitBySoundTest passed\n";
    return failures == 0 ? 0 : 1;
}
