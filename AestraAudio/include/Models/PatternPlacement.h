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
 *  - H. With a highlight on the grid, where it starts, on the first highlighted lane with room (owner, 29 Dec 2026: the
 *    highlight wins); with room on none of them, an empty lane or a new one. Once this idea plays there the highlight has
 *    done its work, and the next press goes on with rule A.
 *  - A. If a copy of this pattern, or another version of it, already sits on an eligible lane, put the new copy straight
 *    after the last of them (the one ending latest) on that lane, provided nothing is in its way;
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

/// What else decides the spot.
struct PlacementHints {
    std::vector<uint64_t> versions;    ///< the other patterns of the same idea
    double highlightStart{-1.0};       ///< where the grid's highlight starts; below 0 there is none
    std::vector<int> highlightLanes{}; ///< the lanes it is on
};

struct PlacementTarget {
    int lane{-1}; ///< -1 = make a new lane
    double startBeat{0.0};
};

inline PlacementTarget planPlacement(const std::vector<PlacedClip>& clips, int laneCount,
                                     const std::vector<bool>& laneEligible, uint64_t patternId, double patternBeats,
                                     double beatsPerBar, const PlacementHints& hints = {}) {
    const double length = std::max(patternBeats, 0.25);
    const double bar = std::max(beatsPerBar, 1.0);

    const auto eligible = [&](int lane) {
        return lane >= 0 && lane < laneCount && static_cast<size_t>(lane) < laneEligible.size() &&
               laneEligible[static_cast<size_t>(lane)];
    };

    const auto sameIdea = [&](const PlacedClip& c) {
        return c.patternId == patternId || std::find(hints.versions.begin(), hints.versions.end(), c.patternId) != hints.versions.end();
    };
    const PlacedClip* last = nullptr;
    for (const auto& c : clips)
        if (sameIdea(c) && eligible(c.lane) && (!last || c.endBeat > last->endBeat))
            last = &c;

    const auto freeOn = [&](int lane, double start) {
        for (const auto& c : clips)
            if (c.lane == lane && c.startBeat < start + length - 1e-9 && c.endBeat > start + 1e-9)
                return false;
        return true;
    };

    PlacementTarget out;

    const auto emptyOn = [&](int lane) {
        return std::none_of(clips.begin(), clips.end(), [&](const PlacedClip& c) { return c.lane == lane; });
    };
    const auto firstEmpty = [&] {
        for (int lane = 0; lane < laneCount; ++lane)
            if (eligible(lane) && emptyOn(lane)) return lane;
        return -1;
    };

    // H. The highlight, until this idea plays there.
    const double at = hints.highlightStart;
    const bool there = std::any_of(clips.begin(), clips.end(), [&](const PlacedClip& c) {
        return sameIdea(c) && c.startBeat < at + 1e-9 && c.endBeat > at + 1e-9;
    });
    if (at >= 0.0 && !there) {
        out.startBeat = at;
        for (const int lane : hints.highlightLanes)
            if (eligible(lane) && freeOn(lane, at)) {
                out.lane = lane;
                return out;
            }
        out.lane = firstEmpty();
        return out;
    }

    // A. Stack after the last copy on an eligible lane.
    if (last && freeOn(last->lane, last->endBeat)) {
        out.lane = last->lane;
        out.startBeat = last->endBeat;
        return out;
    }

    // B/C. The first bar, or the bar after the copies it could not follow.
    double copiesEnd = 0.0;
    for (const auto& c : clips)
        if (sameIdea(c))
            copiesEnd = std::max(copiesEnd, c.endBeat);
    out.startBeat = std::ceil(copiesEnd / bar - 1e-9) * bar;
    out.lane = firstEmpty();
    return out;
}

} // namespace Audio
} // namespace Aestra
