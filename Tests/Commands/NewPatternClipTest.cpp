// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// A new pattern made on the timeline: where it fits, the sound it starts with, and undo.
#include "Commands/NewPatternClip.h"
#include "Models/TrackManager.h"

#include <iostream>
#include <string>

using namespace Aestra::Audio;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "  FAIL: " << what << "\n";
    ++failures;
}
ClipInstance clip(double start, double length, PatternID pattern = PatternID{1}) {
    ClipInstance c;
    c.id = ClipInstanceID::generate();
    c.startBeat = start;
    c.durationBeats = length;
    c.patternId = pattern;
    return c;
}

void room() {
    const std::vector<ClipInstance> clips{clip(6, 4), clip(0, 1)};
    check(freeAround(clips, 3, 0, 4) == std::pair(1.0, 4.0), "it starts where the clip before ends");
    check(freeAround(clips, 5, 4, 8) == std::pair(4.0, 6.0), "it stops where the clip after starts");
    check(freeAround(clips, 7, 4, 8) == std::pair(7.0, 7.0), "no room on a clip");
}

void sound() {
    TrackManager tm;
    auto& units = tm.getUnitManager();
    auto& patterns = tm.getPatternManager();
    const UnitID bass = units.createUnit("Bass", UnitType::Sampler), bell = units.createUnit("Bell", UnitType::Sampler);
    const auto with = [&](UnitID unit) {
        MidiPayload payload;
        MidiNote note;
        note.unitId = unit;
        note.pitch = 60;
        note.durationBeats = 1.0;
        payload.notes.push_back(note);
        return patterns.createMidiPattern("P", 4.0, payload);
    };
    const std::vector<ClipInstance> clips{clip(0, 4, with(bass)), clip(16, 4, with(bell)), clip(8, 4, with(99999)), clip(9, 1, patterns.createMidiPattern("Empty", 4.0, {}))};
    check(soundNear(clips, patterns, units, 5) == bass, "the sound of the nearest clip");
    check(soundNear(clips, patterns, units, 30) == bell, "from either side");
    check(soundNear(clips, patterns, units, 12) == bell, "clips with no notes, or a sound that is gone, do not count");
    check(soundNear({}, patterns, units, 5) == 0, "an empty track has none");
}

void undo() {
    TrackManager tm;
    auto& playlist = tm.getPlaylistModel();
    auto& patterns = tm.getPatternManager();
    patterns.createMidiPattern("Pattern 1", 4.0, {});
    const PlaylistLaneID lane = playlist.createLane("Track");
    auto make = std::make_shared<NewPatternClipCommand>(patterns, playlist, lane, 8.0, 4.0);
    tm.getCommandHistory().pushAndExecute(make);
    const PatternID id = make->patternId();
    check(make->wasApplied() && patterns.getPattern(id) && playlist.getLane(lane)->clips.size() == 1, "it makes a pattern and a clip");
    check(patterns.getPattern(id)->name == "Pattern 2" && patterns.getPattern(id)->lengthBeats == 4.0 && patterns.getPattern(id)->explicitLengthBeats == 4.0, "with a free name, as long as the clip");
    MidiNote note;
    note.pitch = 60;
    note.durationBeats = 1.0;
    std::get<MidiPayload>(patterns.getPattern(id)->payload).notes.push_back(note);
    tm.getCommandHistory().undo();
    check(!patterns.getPattern(id) && playlist.getLane(lane)->clips.empty(), "one undo takes both away");
    tm.getCommandHistory().redo();
    check(patterns.getPattern(id) && playlist.getLane(lane)->clips.size() == 1 && playlist.getLane(lane)->clips[0].patternId == id, "redo brings the same one back");
    check(patterns.getPattern(id) && std::get<MidiPayload>(patterns.getPattern(id)->payload).notes.size() == 1, "with its notes");
}
} // namespace

int main() {
    room();
    sound();
    undo();
    std::cout << (failures ? "[FAIL]" : "[PASS]") << " NewPatternClipTest\n";
    return failures ? 1 : 0;
}
