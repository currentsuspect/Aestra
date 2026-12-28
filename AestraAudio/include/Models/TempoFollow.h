// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

namespace Aestra {
namespace Audio {

/**
 * @brief The arithmetic behind "Follow tempo": which recordings are loops, and how fast they play in a song.
 *
 * Pitch is not involved: a clip that follows plays a copy stretched in time only (ClipStretchService).
 */
namespace TempoFollow {

constexpr float kMinStretch = 0.25f; ///< the clip speed range the renderer supports (ClipEdits)
constexpr float kMaxStretch = 4.0f;
constexpr double kMinLoopBeats = 4.0;       ///< shorter files are hits, whatever tempo their name carries
constexpr double kWholeBeatSlack = 0.1;     ///< how far from a whole number of beats a loop may end
constexpr double kMaxSourceSeconds = 600.0; ///< a stretched copy is held in memory, so there is a limit

/// How much faster than recorded a clip made at @p clipBpm plays in a song at @p songBpm. 1 when either is unknown.
inline float stretchAt(double clipBpm, double songBpm) {
    if (!(clipBpm > 0.0) || !(songBpm > 0.0) || !std::isfinite(clipBpm) || !std::isfinite(songBpm))
        return 1.0f;
    return std::clamp(static_cast<float>(songBpm / clipBpm), kMinStretch, kMaxStretch);
}

struct Loop {
    double bpm = 0.0;   ///< the tempo at which it fills exactly @c beats
    double beats = 0.0; ///< how many beats of the song it takes
};

/**
 * @brief Read a file as a loop, given the tempo its name or header states. Nothing when it is not one: no tempo, too
 * short, or not a whole number of beats (a hit, a riser, a long take).
 *
 * The same loop can be counted at half or double its stated tempo (70 is 140), so the count that needs the least
 * stretching at @p songBpm is used. It is chosen once, when the loop is placed; a later tempo change keeps it, or a
 * clip would jump to twice its length part-way through a tempo drag.
 */
inline std::optional<Loop> readLoop(double statedBpm, double seconds, double songBpm) {
    if (!(statedBpm > 0.0) || !(seconds > 0.0) || !(songBpm > 0.0) || seconds > kMaxSourceSeconds ||
        !std::isfinite(statedBpm) || !std::isfinite(songBpm))
        return std::nullopt;
    double beats = std::round(seconds * statedBpm / 60.0);
    if (beats < kMinLoopBeats || std::abs(seconds * statedBpm / 60.0 - beats) > kWholeBeatSlack)
        return std::nullopt;
    const double root2 = std::sqrt(2.0);
    double bpm = beats * 60.0 / seconds;
    for (; songBpm / bpm > root2; bpm *= 2.0) beats *= 2.0;
    for (; songBpm / bpm < 1.0 / root2; bpm /= 2.0) beats /= 2.0;
    return Loop{bpm, beats};
}

/// Make a clip just built from a whole file follow the tempo as @p loop. PlaylistModel works out the rest on adding it.
template <typename Clip> void makeFollow(Clip& clip, const Loop& loop) {
    clip.durationBeats = loop.beats;
    clip.edits.tempoBpm = static_cast<float>(loop.bpm);
    clip.edits.followTempo = true;
}

} // namespace TempoFollow
} // namespace Audio
} // namespace Aestra
