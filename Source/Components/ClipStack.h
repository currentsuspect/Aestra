// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Two things a clip's name strip says (owner, 30 Dec 2026): the chain, "this clip shares its pattern with others", and
// the number, "clips lie on top of each other here". Pure rules, free of the renderer, so ClipStackTest runs headless.
#pragma once

#include "Models/ClipInstance.h"
#include "Models/CrossfadeResolve.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Aestra {
namespace Audio {

/// Which patterns more than one clip plays, and which of them the user has a clip of selected. Counted once per redraw.
struct LinkedClips {
    std::unordered_map<uint64_t, int> uses;
    std::unordered_set<uint64_t> picked;

    bool linked(const ClipInstance& clip) const {
        const auto it = uses.find(clip.patternId.value);
        return clip.patternId.isValid() && it != uses.end() && it->second > 1;
    }
    /// An edit to the selected clip's notes changes this one too.
    bool changesWithPicked(const ClipInstance& clip) const { return linked(clip) && picked.count(clip.patternId.value) != 0; }
};

/// A number, the clip it is drawn on, and the clips it counts (bottom first, top last).
struct StackMark {
    ClipInstanceID carrier;
    double endBeat = 0.0; ///< the number's right edge
    bool partial = false; ///< the overlap starts at endBeat, rather than the clips covering each other from the start
    std::vector<ClipInstanceID> clips;
};

namespace ClipStack {

/// Closer than this, two clips touch or start together: not an overlap anyone can see.
constexpr double kNearBeats = 0.01;

inline bool startTogether(const ClipInstance& a, const ClipInstance& b) { return std::abs(a.startBeat - b.startBeat) < kNearBeats; }

/// Both sound at once, and not because of a crossfade, which shows its own X.
inline bool stacked(const ClipInstance& a, const ClipInstance& b) {
    if (a.id == b.id) return false;
    if (a.edits.crossfadeFrom == b.id && crossfadeOverlapBeats(b, a) > 0.0) return false;
    if (b.edits.crossfadeFrom == a.id && crossfadeOverlapBeats(a, b) > 0.0) return false;
    return std::min(a.endBeat(), b.endBeat()) - std::max(a.startBeat, b.startBeat) > kNearBeats;
}

/// The order a lane's clips are painted in, last on top: a later start covers an earlier one, a short clip lies on a
/// long one that starts with it, and of clips that start together the @p isPicked one comes to the front.
template <typename IsPicked>
std::vector<const ClipInstance*> drawOrder(const std::vector<ClipInstance>& clips, IsPicked&& isPicked) {
    struct Item {
        const ClipInstance* clip;
        long long start;
        bool picked;
    };
    std::vector<Item> items;
    items.reserve(clips.size());
    for (const auto& clip : clips) items.push_back({&clip, std::llround(clip.startBeat / kNearBeats), isPicked(clip.id)});
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        if (a.start != b.start) return a.start < b.start;
        if (a.picked != b.picked) return b.picked;
        return a.clip->durationBeats > b.clip->durationBeats;
    });
    std::vector<const ClipInstance*> out;
    out.reserve(items.size());
    for (const auto& item : items) out.push_back(item.clip);
    return out;
}

/// The numbers a lane shows, from its clips in drawOrder: one for each place where clips begin to lie on others. The
/// clip underneath carries it, right before the overlap, when at least @p roomBeats of it show there; else the clip on
/// top does, at its own right end. A number is never put where another clip covers it.
inline std::vector<StackMark> marks(const std::vector<const ClipInstance*>& order, double roomBeats) {
    std::vector<StackMark> out;
    // The part of order[i] that ends at `end` and no clip above it covers, in beats.
    const auto shownBefore = [&](size_t i, double end) {
        double from = order[i]->startBeat;
        for (size_t j = i + 1; j < order.size(); ++j)
            if (order[j]->startBeat < end - kNearBeats) from = std::max(from, order[j]->endBeat());
        return end - from;
    };
    const auto taken = [&](const ClipInstance& clip, double end) {
        return std::any_of(out.begin(), out.end(), [&](const StackMark& m) { return m.carrier == clip.id && std::abs(m.endBeat - end) < kNearBeats; });
    };
    for (size_t i = 0; i < order.size(); ++i) {
        const ClipInstance& top = *order[i];
        std::vector<size_t> group;
        bool hidden = false; // one that starts with it lies on it and speaks for both
        for (size_t j = 0; j < order.size(); ++j) {
            const ClipInstance& other = *order[j];
            if (j != i && !stacked(top, other)) continue;
            hidden = hidden || (j > i && startTogether(top, other));
            if (other.startBeat <= top.startBeat + kNearBeats && other.endBeat() > top.startBeat + kNearBeats) group.push_back(j);
        }
        if (hidden || group.size() < 2) continue;
        StackMark mark;
        for (const size_t j : group) mark.clips.push_back(order[j]->id);
        for (size_t g = group.size(); g-- > 0 && !mark.carrier.isValid();) {
            const ClipInstance& under = *order[group[g]];
            if (group[g] >= i || startTogether(under, top) || shownBefore(group[g], top.startBeat) < roomBeats || taken(under, top.startBeat)) continue;
            mark.carrier = under.id;
            mark.endBeat = top.startBeat;
            mark.partial = true;
        }
        if (!mark.carrier.isValid()) {
            // On top itself: at the right end of the first part of it that shows and has the room.
            std::vector<double> ends{top.endBeat()};
            for (size_t j = i + 1; j < order.size(); ++j)
                if (order[j]->startBeat > top.startBeat && order[j]->startBeat < top.endBeat()) ends.push_back(order[j]->startBeat);
            std::sort(ends.begin(), ends.end());
            for (const double end : ends) {
                if (ends.size() > 1 && shownBefore(i, end) < roomBeats) continue;
                mark.carrier = top.id;
                mark.endBeat = end;
                break;
            }
        }
        if (mark.carrier.isValid()) out.push_back(std::move(mark));
    }
    return out;
}

/// The clip under the top one that plays exactly the same, so taking it away loses nothing but the doubled level. One
/// that fades into or out of another of the lane's clips is never a copy: that clip would lose its crossfade.
inline ClipInstanceID copyUnder(const std::vector<const ClipInstance*>& clips, const std::vector<ClipInstance>& laneClips) {
    if (clips.size() < 2 || !clips.back()) return {};
    constexpr double kSameBeats = 1.0e-6; // heard, not seen: far finer than kNearBeats
    const auto crossfades = [&](const ClipInstance& clip) {
        const ResolvedFades fades = resolveClipFades(laneClips, clip);
        return fades.fadeInIsCrossfade || fades.fadeOutIsCrossfade;
    };
    const ClipInstance& top = *clips.back();
    if (crossfades(top)) return {};
    for (size_t i = clips.size() - 1; i-- > 0;) {
        const ClipInstance* clip = clips[i];
        if (clip && clip->patternId == top.patternId && std::abs(clip->startBeat - top.startBeat) < kSameBeats &&
            std::abs(clip->durationBeats - top.durationBeats) < kSameBeats && std::abs(clip->sourceOffset - top.sourceOffset) < kSameBeats &&
            std::abs(clip->sourceOffsetSeconds - top.sourceOffsetSeconds) < kSameBeats && clip->edits == top.edits && !crossfades(*clip))
            return clip->id;
    }
    return {};
}

} // namespace ClipStack
} // namespace Audio
} // namespace Aestra
