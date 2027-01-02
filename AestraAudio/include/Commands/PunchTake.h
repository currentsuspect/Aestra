// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// A punched take over something the track already plays (FD-114): a comp plays the new take inside the punch and the old
// one around it. Nothing is cut or overwritten, and a swipe brings the old take back.

#include "Models/Track.h"
#include "SetCompRangeCommand.h"

#include <memory>
#include <vector>

namespace Aestra::Audio {

/// After a punched take landed on `takeLane` as `take`: the steps, already run, that make the track play it over what was there.
/// Empty when nothing of the track's plays under it. The caller puts them in the same undo step as the take.
inline std::vector<std::shared_ptr<ICommand>> playPunchOverTrack(TrackManager& tracks, uint64_t trackId,
                                                                 PlaylistLaneID takeLane, ClipInstanceID take, double from, double to) {
    std::vector<std::shared_ptr<ICommand>> steps;
    Track* track = tracks.getTrack(trackId);
    if (!track) return steps;
    auto& playlist = tracks.getPlaylistModel();
    const auto run = [&](double a, double b, PlaylistLaneID lane) {
        auto step = std::make_shared<SetCompRangeCommand>(tracks, trackId, a, b, lane);
        step->execute();
        if (step->isUndoable()) steps.push_back(std::move(step));
    };
    if (!track->compLaneId.isValid()) {
        // No comp yet: what is heard now becomes its base, the track's own lane last so it wins where lanes overlap.
        struct Heard { double from, to; PlaylistLaneID lane; };
        std::vector<Heard> heard;
        bool under = false;
        std::vector<PlaylistLaneID> order;
        for (const auto& id : track->laneIds)
            if (id != track->activeLaneId) order.push_back(id);
        order.push_back(track->activeLaneId);
        for (const auto& id : order) {
            const PlaylistLane* lane = playlist.getLane(id);
            if (!lane || lane->muted || lane->soundUnit != 0) continue; // a take replaces recordings, not the split sounds
            for (const ClipInstance& clip : lane->clips) {
                if (clip.edits.muted || clip.id == take) continue; // the lane may hold earlier takes too
                heard.push_back({clip.startBeat, clip.endBeat(), id});
                under = under || (clip.startBeat < to - kCompEpsilon && clip.endBeat() > from + kCompEpsilon);
            }
        }
        if (!under) return steps;
        for (const Heard& h : heard) run(h.from, h.to, h.lane);
    }
    run(from, to, takeLane);
    return steps;
}

} // namespace Aestra::Audio
