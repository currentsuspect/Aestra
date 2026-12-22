// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// What a recorded take is called on screen: "Take 3", in the clip, on its lane and in the comp alike. The file on disk
// keeps its long unique name (track_1_take_20261101_...); nobody should have to read that.
#pragma once

#include "Models/PlaylistModel.h"
#include "Models/Track.h"

#include <algorithm>
#include <cstdio>
#include <string>

namespace Aestra {
namespace Audio {

/// 3 for "Take 3"; 0 for any other name.
inline int takeNumberIn(const std::string& name) {
    int number = 0, read = 0;
    if (std::sscanf(name.c_str(), "Take %d%n", &number, &read) != 1) return 0;
    return static_cast<size_t>(read) == name.size() && number > 0 ? number : 0;
}

/// A name that is really a recording's file name (projects saved before takes had names).
inline bool isRecordingFileName(const std::string& name) {
    int track = 0, day = 0;
    return std::sscanf(name.c_str(), "track_%d_take_%8d", &track, &day) == 2;
}

/// What a take lane is called. A name someone gave stays; the track's first lane carries the track's name, which says
/// nothing about the take, and a file name says nothing at all: those read as their place among the takes.
inline std::string takeLaneName(const Track& track, const PlaylistLane& lane) {
    int place = 0, count = 0;
    for (const PlaylistLaneID& id : track.laneIds) {
        if (id == track.compLaneId) continue;
        ++count;
        if (id == lane.id) place = count;
    }
    if (takeNumberIn(lane.name) > 0) return lane.name;
    if (place > 1 && !lane.name.empty() && !isRecordingFileName(lane.name)) return lane.name;
    return "Take " + std::to_string(std::max(1, place));
}

/// The name for the next recording on `track`: one past every take it already shows.
inline std::string nextTakeName(PlaylistModel& playlist, const Track& track) {
    int highest = 0, lanesInUse = 0;
    for (const PlaylistLaneID& id : track.laneIds) {
        const PlaylistLane* lane = playlist.getLane(id);
        if (!lane || id == track.compLaneId) continue;
        if (!lane->clips.empty()) ++lanesInUse;
        highest = std::max(highest, takeNumberIn(lane->name));
        for (const ClipInstance& clip : lane->clips) highest = std::max(highest, takeNumberIn(clip.name));
    }
    return "Take " + std::to_string(std::max(highest, lanesInUse) + 1);
}

} // namespace Audio
} // namespace Aestra
