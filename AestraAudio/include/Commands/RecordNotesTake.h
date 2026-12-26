// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// A MIDI take lands on the timeline (FD-114, record MIDI): the notes become a new pattern, in a clip where they were
// played, as one undo step.

#include "Commands/AddClipCommand.h"
#include "Commands/CommandTransaction.h"
#include "Commands/CreateTrackWithLaneCommand.h"
#include "Commands/ImportMidiPatternsCommand.h"
#include "Models/PunchWindow.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace Aestra::Audio {

struct NotesTakePlan {
    double startBeat{0.0};
    double lengthBeats{0.0};     ///< 0 = nothing to keep
    std::vector<MidiNote> notes; ///< from the clip's start
};

/// The clip a take makes: whole bars around what was played. With a punch, only notes struck inside it are kept, they
/// end with it, and the clip is exactly the punch, so it can sit beside what was there.
inline NotesTakePlan planNotesTake(std::vector<MidiNote> notes, double beatsPerBar, const PunchWindow& punch) {
    NotesTakePlan plan;
    if (punch.active()) {
        notes.erase(std::remove_if(notes.begin(), notes.end(),
                                   [&](const MidiNote& n) {
                                       return n.startBeat < punch.startBeat - 1e-9 || n.startBeat >= punch.endBeat - 1e-9;
                                   }),
                    notes.end());
        for (auto& n : notes) n.durationBeats = std::min(n.durationBeats, punch.endBeat - n.startBeat);
    }
    if (notes.empty()) return plan;
    double first = notes.front().startBeat, last = 0.0;
    for (const auto& n : notes) {
        first = std::min(first, n.startBeat);
        last = std::max(last, n.startBeat + n.durationBeats);
    }
    const double bar = std::max(1.0, beatsPerBar);
    plan.startBeat = punch.active() ? punch.startBeat : std::floor(first / bar + 1e-9) * bar;
    const double end = punch.active() ? punch.endBeat : std::ceil(last / bar - 1e-9) * bar;
    plan.lengthBeats = std::max(end - plan.startBeat, punch.active() ? 0.0 : bar);
    for (auto& n : notes) n.startBeat -= plan.startBeat;
    plan.notes = std::move(notes);
    return plan;
}

/// The lane a take can go on without covering anything: its track has just that lane, everything on it is patterns
/// playing only this sound, and the span is free. Invalid = make a new track.
inline PlaylistLaneID findNotesLane(TrackManager& tracks, uint64_t unitId, double from, double to) {
    for (const Track* track : tracks.getTracks()) {
        if (!track || track->laneIds.size() != 1 || track->compLaneId.isValid()) continue;
        const auto* lane = tracks.getPlaylistModel().getLane(track->laneIds.front());
        if (!lane || lane->clips.empty()) continue;
        const bool fits = std::all_of(lane->clips.begin(), lane->clips.end(), [&](const ClipInstance& clip) {
            if (clip.startBeat < to - 1e-9 && clip.endBeat() > from + 1e-9) return false;
            const auto* pattern = tracks.getPatternManager().getPattern(clip.patternId);
            if (!pattern || pattern->isAudio()) return false;
            const auto& notes = pattern->getMidiNotes();
            return !notes.empty() &&
                   std::all_of(notes.begin(), notes.end(), [&](const MidiNote& n) { return n.unitId == unitId; });
        });
        if (fits) return lane->id;
    }
    return {};
}

/// Put a take on the timeline. Returns the lane it went on; invalid when there was nothing to keep or it failed, and
/// then nothing has changed.
inline PlaylistLaneID recordNotesTake(TrackManager& tracks, std::vector<MidiNote> played, const std::string& soundName,
                                      double beatsPerBar, const PunchWindow& punch = {}) {
    NotesTakePlan plan = planNotesTake(std::move(played), beatsPerBar, punch);
    if (plan.notes.empty()) return {};
    const uint64_t unitId = plan.notes.front().unitId;
    const std::string name = soundName.empty() ? "Recorded notes" : soundName;

    auto pattern = std::make_shared<ImportMidiPatternsCommand>(
        tracks.getPatternManager(),
        std::vector<Midi::ImportedPattern>{{name + " take", plan.lengthBeats, std::move(plan.notes)}});
    pattern->execute();
    if (pattern->createdIds().empty()) return {};

    std::shared_ptr<CreateTrackWithLaneCommand> newTrack;
    PlaylistLaneID laneId = findNotesLane(tracks, unitId, plan.startBeat, plan.startBeat + plan.lengthBeats);
    if (!laneId.isValid()) {
        newTrack = std::make_shared<CreateTrackWithLaneCommand>(tracks, name);
        newTrack->execute();
        laneId = newTrack->getLaneId();
    }

    ClipInstance clip;
    clip.id = ClipInstanceID::generate();
    clip.name = name + " take";
    clip.startBeat = plan.startBeat;
    clip.durationBeats = plan.lengthBeats;
    clip.patternId = pattern->createdIds().front();
    clip.sourceId = clip.patternId.value;
    auto add = std::make_shared<AddClipCommand>(tracks.getPlaylistModel(), laneId, clip);
    if (laneId.isValid()) add->execute();
    if (!laneId.isValid() || !tracks.getPlaylistModel().getClip(clip.id)) {
        if (newTrack) newTrack->undo();
        pattern->undo();
        return {};
    }

    auto step = std::make_shared<CommandTransaction>("Record Notes");
    step->add(pattern);
    if (newTrack) step->add(newTrack);
    step->add(add);
    step->markExecuted();
    tracks.getCommandHistory().pushExecuted(step);
    return laneId;
}

} // namespace Aestra::Audio
