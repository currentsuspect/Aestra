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
#include <numeric>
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
    const auto taken = [&](const ClipInstance& clip, double end) {
        return std::any_of(out.begin(), out.end(), [&](const StackMark& m) { return m.carrier == clip.id && std::abs(m.endBeat - end) < kNearBeats; });
    };
    // drawOrder treats starts within kNearBeats as one. Zoomed far in that is wider than a number, so what hides a number
    // is asked in the order the clips really start.
    std::vector<size_t> byStart(order.size());
    std::iota(byStart.begin(), byStart.end(), size_t{0});
    std::stable_sort(byStart.begin(), byStart.end(), [&](size_t a, size_t b) { return order[a]->startBeat < order[b]->startBeat; });
    // In this order a clip meets only the earlier ones that still go on and the next few that start with it, so a lane
    // whose clips lie side by side costs one pass.
    std::vector<size_t> going;
    for (size_t i = 0; i < order.size(); ++i) {
        const ClipInstance& top = *order[i];
        going.erase(std::remove_if(going.begin(), going.end(), [&](size_t j) { return order[j]->endBeat() <= top.startBeat; }), going.end());
        std::vector<size_t> near = going;
        for (size_t j = i; j < order.size() && order[j]->startBeat <= top.startBeat + 2.0 * kNearBeats; ++j) near.push_back(j);
        going.push_back(i);
        std::vector<size_t> group;
        bool hidden = false; // one that starts with it lies on it and speaks for both
        for (const size_t j : near) {
            const ClipInstance& other = *order[j];
            if (j != i && !stacked(top, other)) continue;
            hidden = hidden || (j > i && startTogether(top, other));
            if (other.startBeat <= top.startBeat + kNearBeats && other.endBeat() > top.startBeat + kNearBeats) group.push_back(j);
        }
        if (hidden || group.size() < 2) continue;
        StackMark mark;
        for (const size_t j : group) mark.clips.push_back(order[j]->id);
        // Going down from the top, `cover` is where the clips above the one at hand stop hiding it. One pass over the lane.
        // `edge` is where the first of the clips that start with the top one begins: the number ends there.
        double cover = top.startBeat - 1.0e9;
        double edge = top.startBeat;
        size_t g = group.size();
        for (size_t j = group.back() + 1; j-- > 0 && g > 0;) {
            const ClipInstance& under = *order[j];
            if (group[g - 1] == j) {
                --g;
                if (j < i && !startTogether(under, top) && edge - std::max(under.startBeat, cover) >= roomBeats && !taken(under, edge)) {
                    mark.carrier = under.id;
                    mark.endBeat = edge;
                    mark.partial = true;
                    break;
                }
            }
            if (under.startBeat < top.startBeat - kNearBeats) cover = std::max(cover, under.endBeat());
            else if (j < i) edge = std::min(edge, under.startBeat);
        }
        if (!mark.carrier.isValid()) {
            // On top itself: at the right end of the first part of it that shows and has the room. The clips above it are
            // taken in the order they start, so `hiddenTo` only ever grows.
            double hiddenTo = top.startBeat;
            const auto from = std::lower_bound(byStart.begin(), byStart.end(), top.startBeat - 2.0 * kNearBeats, [&](size_t a, double beat) { return order[a]->startBeat < beat; });
            size_t next = static_cast<size_t>(from - byStart.begin()); // in byStart: the first not yet counted in hiddenTo
            bool alone = true;
            const auto showsBefore = [&](double end) {
                for (; next < byStart.size() && order[byStart[next]]->startBeat < end; ++next)
                    if (byStart[next] > i) hiddenTo = std::max(hiddenTo, order[byStart[next]]->endBeat());
                return end - hiddenTo >= roomBeats;
            };
            const auto carry = [&](double end) {
                mark.carrier = top.id;
                mark.endBeat = end;
            };
            for (auto it = from; it != byStart.end(); ++it) {
                const size_t j = *it;
                const double start = order[j]->startBeat;
                if (start >= top.endBeat() || hiddenTo > top.endBeat()) break;
                if (j <= i || start <= top.startBeat) continue;
                alone = false;
                if (!showsBefore(start)) continue;
                carry(start);
                break;
            }
            if (!mark.carrier.isValid() && (alone || showsBefore(top.endBeat()))) carry(top.endBeat());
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
