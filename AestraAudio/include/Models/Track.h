// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Models/ClipInstance.h"
#include "Models/CompRanges.h"
#include "Models/MusicalRole.h"
#include "Core/MixerChannel.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief The user's recording and arrangement identity (FD-14).
 *
 * A Track owns its lanes and references its mixer Channel as the routing
 * destination. Ownership is by STABLE ID only — never by lane index, track
 * index, or channel index (the positional pairings FD-14 forbids).
 *
 *   Track ──── owns ────> Lane(s)
 *   Track ──── routes ──> Channel
 *   Lane  ──── belongs ──> Track
 */
struct Track {
    /** Stable track identity (serialized; never positional). */
    uint64_t trackId{0};
    /** Mixer routing destination (MASTER_MIXER_CHANNEL_ID = master). */
    uint32_t channelId{MASTER_MIXER_CHANNEL_ID};
    /** User-facing name. */
    std::string name;
    /** What this track is in the song (MusicalRole.h): the user's choice, else what its name says, else unknown. */
    MusicalRole role;
    /** Recording arm state — the authoritative recording arm (FD-14 #6). */
    bool armed{false};
    /** Primary/visible lane when the track is collapsed. */
    PlaylistLaneID activeLaneId;
    /** Owned lanes in display order; track-local numbering by position. */
    std::vector<PlaylistLaneID> laneIds;
    /** Comping (SPEC-022, FD-70): the master lane the comp plays from, once a comp exists. Invalid = no comp. It is
     *  one of laneIds; the others are the takes it reads from. */
    PlaylistLaneID compLaneId;
    /** Which take plays where. The master lane's clips are derived from this (compClipsFor). */
    CompRanges comp;

    /** The row that carries the track's header: the comp (master) lane once a comp exists, else the first lane. */
    PlaylistLaneID primaryLaneId() const {
        if (compLaneId.isValid()) return compLaneId;
        return laneIds.empty() ? PlaylistLaneID{} : laneIds.front();
    }

    /** Nested (non-primary) lane number, 1-based among nested lanes; 0 when the lane
     *  is the primary row or not owned. Nested lane numbering starts at Lane 1
     *  (track numbering itself is separate; FD-14 track-local lane order unchanged). */
    int nestedLaneNumber(PlaylistLaneID laneId) const {
        const PlaylistLaneID primary = primaryLaneId();
        if (laneId == primary) {
            return 0;
        }
        int n = 0;
        for (const auto& id : laneIds) {
            if (id == primary) {
                continue;
            }
            ++n;
            if (id == laneId) {
                return n;
            }
        }
        return 0;
    }

    /** The take lanes under the primary row, newest first (the comp lane, if any, is not one of them). */
    std::vector<PlaylistLaneID> takeLanesNewestFirst() const {
        std::vector<PlaylistLaneID> out;
        for (auto it = laneIds.rbegin(); it != laneIds.rend(); ++it)
            if (*it != compLaneId) out.push_back(*it);
        return out;
    }

    /** Track-local lane number (1-based position in laneIds), or 0 when the
     * lane is not owned by this track. */
    int laneNumber(PlaylistLaneID laneId) const {
        for (size_t i = 0; i < laneIds.size(); ++i) {
            if (laneIds[i] == laneId) {
                return static_cast<int>(i) + 1;
            }
        }
        return 0;
    }
};

} // namespace Audio
} // namespace Aestra
