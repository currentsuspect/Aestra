// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Record where the user armed: a finished take goes onto the track's own lane, as a clip you can see land under the
// playhead. A take lane (a new row under the track) used to be made every time, so the recording left the lane it was
// drawn on and the view followed it. A take lane is now the fallback, for when the lane already has something where the
// take goes: nothing is overwritten or hidden underneath.

#include "AddClipCommand.h"
#include "CommandHistory.h"
#include "CommandTransaction.h"
#include "../Models/PlaylistModel.h"
#include "../Models/UnitManager.h"
#include "../Models/Track.h"

#include <algorithm>
#include <functional>
#include <memory>

namespace Aestra {
namespace Audio {

/// True when `clip` fits on the lane without touching any clip already there.
inline bool takeFitsOnLane(const PlaylistLane& lane, const ClipInstance& clip) {
    const double end = clip.startBeat + clip.durationBeats;
    return std::none_of(lane.clips.begin(), lane.clips.end(), [&](const ClipInstance& other) {
        return other.startBeat < end - 1e-6 && other.startBeat + other.durationBeats > clip.startBeat + 1e-6;
    });
}

/// Put a take on `laneId` as one undoable "Record Take". Returns false, with nothing changed, when the lane is
/// missing, not on `track`, the span is taken, or history refuses it.
inline bool recordTakeOnLane(PlaylistModel& playlist, CommandHistory& history, uint64_t trackId, PlaylistLaneID laneId,
                             const ClipInstance& clip,
                             std::function<void()> captureBefore = nullptr,
                             std::function<std::shared_ptr<ICommand>()> finalizeComp = nullptr) {
    const PlaylistLane* lane = laneId.isValid() ? playlist.getLane(laneId) : nullptr;
    if (!lane || lane->trackId != trackId || !takeFitsOnLane(*lane, clip)) return false;
    if (captureBefore) captureBefore();
    auto add = std::make_shared<AddClipCommand>(playlist, laneId, clip);
    add->execute();
    if (!playlist.getClip(clip.id)) return false;
    auto transaction = std::make_shared<CommandTransaction>("Record Take");
    transaction->add(add);
    std::shared_ptr<ICommand> compCommand = finalizeComp ? finalizeComp() : nullptr;
    if (compCommand) transaction->add(compCommand);
    transaction->markExecuted();
    if (history.pushExecuted(transaction)) return true;
    if (compCommand) compCommand->undo(); // history refused it: restore the comp the rebuild replaced
    add->undo();                         // history refused it: take it back out
    return false;
}

/// Put the take on the track's own (active) lane as one undoable "Record Take". Returns false, with nothing changed,
/// when there is no such lane, the span is taken, or history refuses it; the caller then makes a take lane.
inline bool recordTakeInPlace(PlaylistModel& playlist, CommandHistory& history, const Track& track, const ClipInstance& clip,
                             std::function<void()> captureBefore = nullptr,
                             std::function<std::shared_ptr<ICommand>()> finalizeComp = nullptr) {
    return recordTakeOnLane(playlist, history, track.trackId, track.activeLaneId, clip, captureBefore, finalizeComp);
}

/// First existing lane/take slot that can hold `clip` without overwriting anything, scanned top-down in the order
/// the timeline shows the lanes: a comped track lists its takes newest first under the master (FD-70/71), any other
/// track in lane order. Skips `exclude` (already tried), the comp master, lanes not owned by the track, and lanes
/// whose span is taken. Returns an invalid id when no slot is reusable (a new take lane is then the caller's fallback).
inline PlaylistLaneID findReusableTakeLane(PlaylistModel& playlist, const Track& track, const ClipInstance& clip,
                                           PlaylistLaneID exclude = PlaylistLaneID()) {
    const std::vector<PlaylistLaneID> shown = track.compLaneId.isValid() ? track.takeLanesNewestFirst() : track.laneIds;
    for (const PlaylistLaneID& laneId : shown) {
        if (!laneId.isValid() || laneId == exclude || laneId == track.compLaneId) continue;
        const PlaylistLane* lane = playlist.getLane(laneId);
        if (!lane || lane->trackId != track.trackId || lane->soundUnit != 0) continue; // never in a sound's lane
        if (takeFitsOnLane(*lane, clip)) return laneId;
    }
    return PlaylistLaneID{};
}

} // namespace Audio
} // namespace Aestra
