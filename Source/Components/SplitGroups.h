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

/// One sound of a group, with the length its own pattern repeats at.
struct SplitPart {
    double length = 0.0;
    bool muted = false;
    std::vector<MidiNote> notes;
};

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

/// The parts in one picture. Parts of different lengths repeat on their own, so theirs is written out over the whole clip.
inline void showParts(SplitGroup& group, const std::vector<SplitPart>& parts) {
    const double reach = group.sourceOffset + group.durationBeats;
    const bool even = std::all_of(parts.begin(), parts.end(), [&](const SplitPart& p) { return std::abs(p.length - parts.front().length) < 1.0e-6; });
    group.patternLength = even && !parts.empty() ? parts.front().length : reach;
    for (const auto& part : parts) {
        if (part.muted && !group.muted) continue; // silent next to one that sounds; all silent, all are shown
        if (even || part.length <= 0.0) {
            group.notes.insert(group.notes.end(), part.notes.begin(), part.notes.end());
            continue;
        }
        for (double at = 0.0; at < reach; at += part.length)
            for (MidiNote note : part.notes) {
                if (note.startBeat >= part.length || at + note.startBeat >= reach) continue;
                note.startBeat += at;
                group.notes.push_back(note);
            }
    }
}

/// What a track's sound lanes hold, in time order. Empty when nothing on the track was split.
inline std::vector<SplitGroup> splitGroups(TrackManager& manager, const Track& track) {
    constexpr double kSame = 1.0e-6;
    std::vector<SplitGroup> out;
    std::vector<std::vector<SplitPart>> parts; // of each group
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
                out.push_back(std::move(made));
                parts.emplace_back();
                group = out.end() - 1;
            }
            group->clips.push_back(clip.id);
            group->muted = group->muted && clip.edits.muted;
            parts[static_cast<size_t>(group - out.begin())].push_back({pattern->lengthBeats, clip.edits.muted, pattern->getMidiNotes()});
        }
    }
    for (size_t i = 0; i < out.size(); ++i) showParts(out[i], parts[i]);
    for (auto& group : out) // one sound alone keeps its own name; several have the name of what they were
        if (const auto* whole = group.clips.size() > 1 ? patterns.getPattern(group.from) : nullptr) group.name = whole->name;
    std::stable_sort(out.begin(), out.end(), [](const SplitGroup& a, const SplitGroup& b) { return a.startBeat < b.startBeat; });
    return out;
}

} // namespace Audio
} // namespace Aestra
