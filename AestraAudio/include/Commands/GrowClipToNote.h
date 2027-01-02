// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// A note drawn past the end of the clip that plays its pattern makes the clip longer, so it is heard (owner, 2 Jan 2027).
// Only for a pattern the song plays once: with more clips, one edit would move the arrangement in several places.
#pragma once

#include "Models/PlaylistModel.h"

#include <algorithm>
#include <limits>
#include <optional>

namespace Aestra {
namespace Audio {

/// The one clip that plays a pattern, in beats of the pattern's own.
struct OnlyClip {
    ClipInstanceID id;
    double startBeat = 0.0;
    double offset = 0.0; ///< where in the pattern the clip starts
    double end = 0.0;    ///< where in the pattern it stops
    double room = 0.0;   ///< how far `end` may go before the lane's next clip

    /// The clip's end on the timeline when it stops at @p patternBeat.
    double timelineEnd(double patternBeat) const { return startBeat + patternBeat - offset; }
};

/// Nothing when the song plays the pattern in no clip, or in more than one.
inline std::optional<OnlyClip> onlyClipOf(const PlaylistModel& playlist, PatternID pattern) {
    return playlist.withLanes([pattern](const auto& lanes) -> std::optional<OnlyClip> {
        std::optional<OnlyClip> found;
        for (const auto& lane : lanes)
            for (const auto& clip : lane.clips) {
                if (clip.patternId != pattern) continue;
                if (found) return std::nullopt;
                double next = std::numeric_limits<double>::max();
                for (const auto& other : lane.clips)
                    if (other.id != clip.id && other.endBeat() > clip.startBeat && other.startBeat >= clip.startBeat)
                        next = std::min(next, other.startBeat);
                found = OnlyClip{clip.id, clip.startBeat, clip.sourceOffset, clip.sourceOffset + clip.durationBeats, 0.0};
                for (const auto& other : lane.clips) // one that began earlier and goes on past this clip's end
                    if (other.id != clip.id && other.startBeat < clip.startBeat && other.endBeat() > clip.endBeat()) next = clip.startBeat;
                // One that already lies on this clip leaves no room: Aestra never adds to an overlap.
                found->room = std::max(found->end, next - clip.startBeat + clip.sourceOffset);
            }
        return found;
    });
}

} // namespace Audio
} // namespace Aestra
