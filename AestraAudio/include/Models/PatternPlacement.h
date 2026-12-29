// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief Where "Place in timeline" puts an Arsenal pattern (V81-AR1, FD-27: the mock's "Place in timeline").
 *
 * A button press has no pointer position, so the rule decides the start beat and the lane.
 * Only ELIGIBLE lanes can take a clip; callers mark which lanes are eligible (a lane index outside
 * `laneEligible`, or one marked false, is not). Eligible means: the lane is the only lane of its
 * track, the track is a plain pattern track (no take lanes, no comp, no audio clips on it).
 * Which lane, in order:
 *  - A. If a copy of this pattern already sits on an eligible lane, put the new copy straight after
 *    the last copy (the one ending latest) on that copy's lane, provided nothing is in its way;
 *  - B. Otherwise, the first eligible lane in order that is completely empty (no clips at all);
 *  - C. Otherwise, a new lane (-1). Never squeeze into a gap on a lane that holds other clips.
 * Copies of this pattern on non-eligible lanes are ignored for A, but still count towards the start. Copies of other patterns never count towards stacking.
 * Start beat:
 *  - rule A: straight after that last copy;
 *  - rules B/C: the first bar, under what is already there: an idea is tried against the song at
 *    once, and moved from there (owner, 29 Dec 2026; it used to go after the end of the song, far
 *    from view). When copies of it exist that it cannot follow on their lane, the bar after the last
 *    of them, so a pattern never plays twice at once. A clip is never placed over another.
 * Pure, so it is tested without a project.
 */
struct PlacedClip {
    int lane{0};
    double startBeat{0.0};
    double endBeat{0.0};
    uint64_t patternId{0};
};

struct PlacementTarget {
    int lane{-1}; ///< -1 = make a new lane
    double startBeat{0.0};
};

inline PlacementTarget planPlacement(const std::vector<PlacedClip>& clips, int laneCount,
                                     const std::vector<bool>& laneEligible, uint64_t patternId, double patternBeats,
                                     double beatsPerBar) {
    const double length = std::max(patternBeats, 0.25);
    const double bar = std::max(beatsPerBar, 1.0);

    const auto eligible = [&](int lane) {
        return lane >= 0 && lane < laneCount && static_cast<size_t>(lane) < laneEligible.size() &&
               laneEligible[static_cast<size_t>(lane)];
    };

    const PlacedClip* last = nullptr;
    for (const auto& c : clips)
        if (c.patternId == patternId && eligible(c.lane) && (!last || c.endBeat > last->endBeat))
            last = &c;

    const auto freeOn = [&](int lane, double start) {
        for (const auto& c : clips)
            if (c.lane == lane && c.startBeat < start + length - 1e-9 && c.endBeat > start + 1e-9)
                return false;
        return true;
    };

    PlacementTarget out;

    // A. Stack after the last copy on an eligible lane.
    if (last && freeOn(last->lane, last->endBeat)) {
        out.lane = last->lane;
        out.startBeat = last->endBeat;
        return out;
    }

    // B/C. The first bar, or the bar after the copies it could not follow.
    double copiesEnd = 0.0;
    for (const auto& c : clips)
        if (c.patternId == patternId)
            copiesEnd = std::max(copiesEnd, c.endBeat);
    out.startBeat = std::ceil(copiesEnd / bar - 1e-9) * bar;
    out.lane = -1;

    const auto emptyOn = [&](int lane) {
        for (const auto& c : clips)
            if (c.lane == lane)
                return false;
        return true;
    };
    for (int lane = 0; lane < laneCount; ++lane)
        if (eligible(lane) && emptyOn(lane)) {
            out.lane = lane;
            return out;
        }
    return out;
}

} // namespace Audio
} // namespace Aestra
