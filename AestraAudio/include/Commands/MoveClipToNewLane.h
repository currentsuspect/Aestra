// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/AttachLaneToTrackCommand.h"
#include "Commands/CommandTransaction.h"
#include "Commands/CreateLaneCommand.h"
#include "Commands/MoveClipCommand.h"
#include "Commands/SetLaneMuteSoloCommand.h"
#include "Commands/SetLaneSoundCommand.h"
#include "Models/TrackManager.h"

#include <memory>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

/// Gives a clip a lane of its own inside the same track, at the same time, as one undo step. The lane is named @p name.
/// Returns the lane, or an invalid id when nothing changed: an unknown clip, a lane no track owns, or a track with a
/// comp, which plays the picked takes and would leave the clip silent.
inline PlaylistLaneID moveClipToNewLane(TrackManager& manager, const ClipInstanceID& clipId, const std::string& name) {
    auto& playlist = manager.getPlaylistModel();
    const auto* clip = playlist.getClip(clipId);
    const auto* from = clip ? playlist.getLane(playlist.findClipLane(clipId)) : nullptr;
    const Track* track = from && from->trackId != 0 ? manager.getTrack(from->trackId) : nullptr;
    if (!track || track->compLaneId.isValid()) return {};
    const uint64_t trackId = from->trackId;
    const double startBeat = clip->startBeat;
    const UnitID sound = from->soundUnit; // a sound's lane follows its track's M and S, so the new one must too
    const bool muted = from->muted, solo = from->solo; // the clip must sound, or stay silent, as it did

    auto create = std::make_shared<CreateLaneCommand>(playlist, name);
    create->execute();
    const PlaylistLaneID laneId = create->getLaneId();
    if (!laneId.isValid()) return {};
    auto attach = std::make_shared<AttachLaneToTrackCommand>(manager, trackId, laneId);
    attach->execute();
    auto move = std::make_shared<MoveClipCommand>(playlist, clipId, startBeat, laneId);
    move->execute();
    std::vector<std::shared_ptr<ICommand>> flags;
    if (sound != 0) flags.push_back(std::make_shared<SetLaneSoundCommand>(playlist, laneId, sound, false));
    if (muted) flags.push_back(std::make_shared<SetLaneMuteSoloCommand>(manager, laneId, LaneFlag::Mute, true));
    if (solo) flags.push_back(std::make_shared<SetLaneMuteSoloCommand>(manager, laneId, LaneFlag::Solo, true));
    for (const auto& flag : flags) flag->execute();

    auto step = std::make_shared<CommandTransaction>("Move to a new lane");
    step->add(create);
    step->add(attach);
    step->add(move);
    for (const auto& flag : flags) step->add(flag);
    step->markExecuted();
    const auto* lane = playlist.getLane(laneId);
    if (!lane || lane->trackId != trackId || playlist.findClipLane(clipId) != laneId ||
        !manager.getCommandHistory().pushExecuted(step)) {
        for (const auto& flag : flags) flag->undo();
        move->undo();
        attach->undo();
        create->undo();
        return {};
    }
    return laneId;
}

} // namespace Audio
} // namespace Aestra
