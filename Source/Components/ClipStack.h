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
#include <map>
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

/// Where a clip carries a number, and the clips it counts (bottom first, top last).
struct StackMark {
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
    if (a.id == b.id || a.edits.crossfadeFrom == b.id || b.edits.crossfadeFrom == a.id) return false;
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

/// The numbers a lane shows, from its clips in drawOrder. @p roomBeats is how much of a clip must show before the
/// overlap for the number to fit there; with less, the clip on top carries it.
inline std::map<ClipInstanceID, StackMark> marks(const std::vector<const ClipInstance*>& order, double roomBeats) {
    std::map<ClipInstanceID, StackMark> out;
    const auto soundingAt = [&](const ClipInstance& self, double beat) {
        std::vector<ClipInstanceID> ids;
        for (const ClipInstance* clip : order)
            if ((clip->id == self.id || stacked(*clip, self)) && clip->startBeat <= beat + kNearBeats && clip->endBeat() > beat + kNearBeats)
                ids.push_back(clip->id);
        return ids;
    };
    for (size_t i = 0; i < order.size(); ++i) {
        const ClipInstance& clip = *order[i];
        const ClipInstance* next = nullptr; // the first clip that covers this one's right part
        bool hidden = false;
        bool under = false;
        for (size_t j = 0; j < order.size() && !hidden; ++j) {
            const ClipInstance& other = *order[j];
            if (!stacked(clip, other)) continue;
            if (j > i && startTogether(clip, other)) hidden = true; // the one on top speaks for both
            if (j > i && !next) next = &other;
            if (j < i) under = under || startTogether(clip, other) || clip.startBeat - other.startBeat < roomBeats;
        }
        if (hidden) continue;
        const bool fitsBeforeNext = next && next->startBeat - clip.startBeat >= roomBeats;
        if (under) {
            StackMark mark{fitsBeforeNext ? next->startBeat : clip.endBeat(), false, soundingAt(clip, clip.startBeat)};
            if (mark.clips.size() > 1) out[clip.id] = std::move(mark);
        } else if (fitsBeforeNext) {
            out[clip.id] = StackMark{next->startBeat, true, soundingAt(clip, next->startBeat)};
        }
    }
    return out;
}

/// The clip under the top one that plays exactly the same, so taking it away loses nothing but the doubled level.
inline ClipInstanceID copyUnder(const std::vector<const ClipInstance*>& clips) {
    if (clips.size() < 2 || !clips.back()) return {};
    const ClipInstance& top = *clips.back();
    for (size_t i = clips.size() - 1; i-- > 0;) {
        const ClipInstance* clip = clips[i];
        if (clip && clip->patternId == top.patternId && startTogether(*clip, top) &&
            std::abs(clip->durationBeats - top.durationBeats) < kNearBeats &&
            std::abs(clip->sourceOffset - top.sourceOffset) < kNearBeats &&
            std::abs(clip->sourceOffsetSeconds - top.sourceOffsetSeconds) < 1.0e-4 && clip->edits == top.edits)
            return clip->id;
    }
    return {};
}

} // namespace ClipStack
} // namespace Audio
} // namespace Aestra
