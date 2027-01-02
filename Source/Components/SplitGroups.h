// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// A track whose pattern was split by sound still shows it as one clip on its own row: the sounds that lie at the same
// place and came from the same pattern, together (owner, 29 Dec 2026).
#pragma once

#include "Models/TrackManager.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

struct SplitGroup {
    PatternID from; ///< the pattern they were split from; invalid for a clip made on the lane later
    std::string name;
    double startBeat = 0.0;
    double durationBeats = 0.0;
    double sourceOffset = 0.0;
    double patternLength = 4.0;
    bool muted = true; ///< every clip of it is
    std::vector<ClipInstanceID> clips;
    std::vector<MidiNote> notes; ///< of all its sounds, in one picture
};

/// What a track's sound lanes hold, in time order. Empty when nothing on the track was split.
inline std::vector<SplitGroup> splitGroups(TrackManager& manager, const Track& track) {
    constexpr double kSame = 1.0e-6;
    std::vector<SplitGroup> out;
    auto& playlist = manager.getPlaylistModel();
    const auto& patterns = manager.getPatternManager();
    for (const auto& id : track.laneIds) {
        const PlaylistLane* lane = playlist.getLane(id);
        if (!lane || lane->soundUnit == 0) continue;
        for (const auto& clip : lane->clips) {
            const PatternSource* pattern = patterns.getPattern(clip.patternId);
            if (!pattern || !pattern->isMidi()) continue;
            auto group = std::find_if(out.begin(), out.end(), [&](const SplitGroup& g) {
                return g.from == pattern->splitFrom && std::abs(g.startBeat - clip.startBeat) < kSame &&
                       std::abs(g.durationBeats - clip.durationBeats) < kSame && std::abs(g.sourceOffset - clip.sourceOffset) < kSame;
            });
            if (group == out.end()) {
                SplitGroup made;
                made.from = pattern->splitFrom;
                made.name = clip.name.empty() ? pattern->name : clip.name;
                made.startBeat = clip.startBeat;
                made.durationBeats = clip.durationBeats;
                made.sourceOffset = clip.sourceOffset;
                made.patternLength = pattern->lengthBeats;
                out.push_back(std::move(made));
                group = out.end() - 1;
            }
            group->clips.push_back(clip.id);
            group->muted = group->muted && clip.edits.muted;
            group->patternLength = std::max(group->patternLength, pattern->lengthBeats);
            const auto& notes = pattern->getMidiNotes();
            if (!clip.edits.muted || group->muted) group->notes.insert(group->notes.end(), notes.begin(), notes.end());
        }
    }
    for (auto& group : out) // one sound alone keeps its own name; several have the name of what they were
        if (const auto* whole = group.clips.size() > 1 ? patterns.getPattern(group.from) : nullptr) group.name = whole->name;
    std::stable_sort(out.begin(), out.end(), [](const SplitGroup& a, const SplitGroup& b) { return a.startBeat < b.startBeat; });
    return out;
}

} // namespace Audio
} // namespace Aestra
