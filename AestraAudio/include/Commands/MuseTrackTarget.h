// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Models/TrackManager.h"

#include <cstddef>
#include <optional>

namespace Aestra {
namespace Audio {

/**
 * @brief The timeline row that "track N" means, N being the `track` handle list_tracks gives.
 *
 * Volume, pan and effects always took N as the mixer channel's index, but clip commands took it as the row's index.
 * With one bus in the mixer the two disagree, and a clip landed on the wrong track. A channel's row is now the track
 * that plays through it. A bus has none. Rows no channel belongs to (older projects) keep their own index.
 */
inline std::optional<size_t> laneIndexForTrack(TrackManager& tm, size_t n) {
    auto& playlist = tm.getPlaylistModel();
    if (const MixerChannel* channel = tm.getChannel(n)) {
        for (const Track* track : tm.getTracks()) {
            if (!track || track->channelId != channel->getChannelId()) continue;
            const int index = playlist.getLaneIndex(track->primaryLaneId());
            if (index >= 0) return static_cast<size_t>(index);
        }
        const PlaylistLane* lane = playlist.getLane(playlist.getLaneId(n));
        const Track* owner = lane && lane->trackId != 0 ? tm.getTrack(lane->trackId) : nullptr;
        if (owner && owner->channelId != MASTER_MIXER_CHANNEL_ID) return std::nullopt; // someone else's row
    }
    return n;
}

/// The lane of that row; invalid when track N has none.
inline PlaylistLaneID laneForTrack(TrackManager& tm, size_t n) {
    const auto index = laneIndexForTrack(tm, n);
    return index ? tm.getPlaylistModel().getLaneId(*index) : PlaylistLaneID{};
}

} // namespace Audio
} // namespace Aestra
