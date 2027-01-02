// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Comping (SPEC-022): the pieces every command that touches a comp shares. SetCompRangeCommand makes a swipe;
// DeleteLaneCommand keeps the comp true when a take or the master goes. Both capture the track's comp state before they
// change it, and put it back on undo.

#include "Models/TrackManager.h" // first: Track.h needs the mixer channel header ahead of it
#include "Models/CompRanges.h"
#include "Models/PlaylistModel.h"
#include "Models/TakeNames.h"
#include "Models/Track.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

struct CompSnapshot {
    CompRanges comp;
    PlaylistLaneID compLaneId;
    std::vector<ClipInstance> clips;                    // the master lane's clips
    std::vector<std::pair<PlaylistLaneID, bool>> muted; // every lane the track owns
};

inline CompSnapshot captureComp(PlaylistModel& playlist, const Track& track) {
    CompSnapshot s;
    s.comp = track.comp;
    s.compLaneId = track.compLaneId;
    if (const PlaylistLane* master = track.compLaneId.isValid() ? playlist.getLane(track.compLaneId) : nullptr) s.clips = master->clips;
    for (const PlaylistLaneID& id : track.laneIds)
        if (const PlaylistLane* lane = playlist.getLane(id)) s.muted.emplace_back(id, lane->muted);
    return s;
}

inline void setMasterClips(PlaylistModel& playlist, PlaylistLaneID master, const std::vector<ClipInstance>& clips) {
    if (!master.isValid()) return;
    const PlaylistLane* lane = playlist.getLane(master);
    if (!lane) return;
    std::vector<ClipInstanceID> old;
    for (const ClipInstance& c : lane->clips) old.push_back(c.id);
    for (const ClipInstanceID& id : old) playlist.removeClip(id);
    for (const ClipInstance& c : clips) playlist.addClip(master, c);
}

/// Marks the lane that plays the picked takes, so its M and S count as the track's (PlaylistModel::isLaneMuted).
inline void markCompLane(PlaylistModel& playlist, const Track& track) {
    for (const PlaylistLaneID& id : track.laneIds)
        if (PlaylistLane* lane = playlist.getLane(id)) lane->playsComp = id == track.compLaneId;
}

inline void restoreComp(PlaylistModel& playlist, Track& track, const CompSnapshot& s) {
    track.comp = s.comp;
    track.compLaneId = s.compLaneId;
    for (const auto& [id, muted] : s.muted)
        if (PlaylistLane* lane = playlist.getLane(id)) lane->muted = muted;
    markCompLane(playlist, track);
    setMasterClips(playlist, track.compLaneId, s.clips);
}

/// The master lane plays the comp (each piece named for its take); the takes it reads from are silent.
inline void rebuildComp(PlaylistModel& playlist, Track& track) {
    std::vector<CompSourceLane> sources;
    for (const PlaylistLaneID& id : track.laneIds) {
        if (id == track.compLaneId) continue;
        PlaylistLane* lane = playlist.getLane(id);
        if (!lane || lane->soundUnit != 0) continue; // a split sound is no take: it plays on
        lane->muted = true;
        sources.push_back({id, &lane->clips});
    }
    std::vector<ClipInstance> pieces = compClipsFor(track.comp, sources, playlist.getBPM());
    for (ClipInstance& piece : pieces) {
        if (takeNumberIn(piece.name) > 0) continue; // it already says which take it is
        if (const PlaylistLane* take = playlist.getLane(track.comp.laneAt(piece.startBeat + kCompEpsilon)))
            piece.name = takeLaneName(track, *take);
    }
    markCompLane(playlist, track);
    setMasterClips(playlist, track.compLaneId, pieces);
}

/// True when the comp plays something from `laneId`.
inline bool compUsesLane(const Track& track, PlaylistLaneID laneId) {
    return std::any_of(track.comp.ranges().begin(), track.comp.ranges().end(), [&](const CompRange& r) { return r.laneId == laneId; });
}

/// A lane of the track is being removed: keep the comp true. Deleting the master ends the comp and the takes play
/// again; deleting a take the comp uses leaves a gap (silence, never a guess) where it played.
inline void compAfterLaneRemoved(PlaylistModel& playlist, Track& track, PlaylistLaneID removed, bool wasMaster) {
    if (wasMaster) {
        track.comp.clear();
        track.compLaneId = PlaylistLaneID{};
        for (const PlaylistLaneID& id : track.laneIds)
            if (PlaylistLane* lane = playlist.getLane(id); lane && lane->soundUnit == 0) lane->muted = false;
        return;
    }
    if (!track.compLaneId.isValid() || !compUsesLane(track, removed)) return;
    track.comp.removeLane(removed);
    rebuildComp(playlist, track);
}

/// A clip changed lane inside its own track: the comp follows the clip, not the lane. Every range that plays from
/// `from` within the clip's span is re-pointed at `to` (and only within that span — a range that reaches past the clip
/// keeps its remainder on the old lane), then the master is re-derived.
///
/// Without this a lane 3 → lane 2 move left the range on lane 3: the moved clip painted dimmed — not part of the comp
/// as far as the overlay could tell — while the master kept playing a copy of it, and the next rebuild turned that span
/// into a gap. The range is keyed by lane id, so nothing here depends on lane order.
///
/// Returns true when at least one range moved. Refuses the master lane in either direction (the master's clips are
/// derived from the comp, not part of it) and lanes that are not owned by `track`.
inline bool followCompForClipLaneChange(PlaylistModel& playlist, Track& track, PlaylistLaneID from, PlaylistLaneID to,
                                        double startBeat, double endBeat) {
    if (!track.compLaneId.isValid() || track.comp.empty()) return false;
    if (!from.isValid() || !to.isValid() || from == to) return false;
    if (from == track.compLaneId || to == track.compLaneId) return false;
    if (std::find(track.laneIds.begin(), track.laneIds.end(), to) == track.laneIds.end()) return false;
    if (!compUsesLane(track, from)) return false;

    // set() rewrites the vector we would be iterating.
    const std::vector<CompRange> ranges = track.comp.ranges();
    bool moved = false;
    for (const CompRange& r : ranges) {
        if (r.laneId != from) continue;
        const double a = std::max(r.startBeat, startBeat);
        const double b = std::min(r.endBeat, endBeat);
        if (b - a <= kCompEpsilon) continue;
        track.comp.set(a, b, to);
        moved = true;
    }
    if (moved) rebuildComp(playlist, track);
    return moved;
}

/// Two comp snapshots describing the same state: same ranges on the same lanes, same master, same master clips,
/// same take mutes. Used to decide whether a gesture owes an undo step for the comp at all.
inline bool compStatesEqual(const CompSnapshot& a, const CompSnapshot& b) {
    if (!(a.comp == b.comp) || a.compLaneId != b.compLaneId) return false;
    if (a.clips.size() != b.clips.size()) return false;
    for (size_t i = 0; i < a.clips.size(); ++i)
        if (a.clips[i].id != b.clips[i].id) return false;
    if (a.muted.size() != b.muted.size()) return false;
    for (size_t i = 0; i < a.muted.size(); ++i)
        if (a.muted[i].first != b.muted[i].first || a.muted[i].second != b.muted[i].second) return false;
    return true;
}

} // namespace Audio
} // namespace Aestra
