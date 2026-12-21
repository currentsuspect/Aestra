// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// V82-T2: which timeline tracks fold into the "N empty tracks · show" row. Only a track nobody has touched: one lane,
// no clips, no automation points, and still its default "Track N" name. Renaming or using a track keeps it in view,
// so folding can never hide work. Empty tracks are shown until the producer hides them (owner, 21 Dec 2026: a track
// you just added must not arrive hidden); the row under the last track then reads "hide empty tracks".

#include "Models/PlaylistModel.h"

#include <cctype>
#include <string>

namespace Aestra {
namespace Audio {

inline bool isDefaultTrackName(const std::string& name) {
    static const std::string prefix = "Track ";
    if (name.size() <= prefix.size() || name.compare(0, prefix.size(), prefix) != 0)
        return false;
    for (size_t i = prefix.size(); i < name.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(name[i])))
            return false;
    return true;
}

inline bool isUntouchedTrackLane(const PlaylistLane& lane, size_t lanesInItsTrack) {
    if (lanesInItsTrack > 1 || !lane.clips.empty() || !isDefaultTrackName(lane.name))
        return false;
    for (const auto& curve : lane.automationCurves)
        if (!curve.getPoints().empty())
            return false;
    return true;
}

/// Empty tracks are in view until the producer hides them.
inline constexpr bool kShowEmptyTracksByDefault = true;

/// What the row under the last track offers.
enum class EmptyTracksRow { None, Show, Hide };

/// @p foldable counts the untouched tracks that hiding would fold: never the first row, which always shows.
inline constexpr EmptyTracksRow emptyTracksRow(bool showing, size_t foldable) {
    if (foldable == 0)
        return EmptyTracksRow::None;
    return showing ? EmptyTracksRow::Hide : EmptyTracksRow::Show;
}

} // namespace Audio
} // namespace Aestra
