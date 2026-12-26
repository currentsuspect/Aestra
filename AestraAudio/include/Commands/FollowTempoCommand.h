// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "CommandTransaction.h"
#include "SetClipEditsCommand.h"
#include "TrimClipCommand.h"
#include "../Models/TrackManager.h"

#include <memory>

namespace Aestra {
namespace Audio {

/// Switch "Follow tempo" on one clip, as one undo step. The clip goes on playing the same part of its recording, so its
/// length on the timeline changes with its speed. A clip whose tempo nobody knows is taken to fit the song as it is now.
inline bool setClipFollowsTempo(TrackManager& tracks, const ClipInstanceID& id, bool follow) {
    PlaylistModel& playlist = tracks.getPlaylistModel();
    const ClipInstance* clip = playlist.getClip(id);
    if (!clip || clip->edits.followTempo == follow || !(playlist.getBPM() > 0.0))
        return false;
    ClipEdits edits = clip->edits;
    edits.followTempo = follow;
    if (!(edits.tempoBpm > 0.0f))
        edits.tempoBpm = static_cast<float>(playlist.getBPM());
    const double before = clip->edits.effectiveVarispeed();
    edits.tempoStretch = follow ? TempoFollow::stretchAt(edits.tempoBpm, playlist.getBPM()) : 1.0f;
    const double end = clip->startBeat + clip->durationBeats * before / edits.effectiveVarispeed();

    auto& history = tracks.getCommandHistory();
    history.beginTransaction(std::make_shared<CommandTransaction>(follow ? "Follow tempo" : "Stop following tempo"));
    // Edits first: the trim works its seconds out from the clip's speed (AudioClipEditorPanel::applyFitToBars).
    history.pushAndExecute(std::make_shared<SetClipEditsCommand>(playlist, id, edits));
    history.pushAndExecute(std::make_shared<TrimClipCommand>(playlist, id, -1.0, end));
    history.commitTransaction();
    tracks.markModified();
    return true;
}

} // namespace Audio
} // namespace Aestra
