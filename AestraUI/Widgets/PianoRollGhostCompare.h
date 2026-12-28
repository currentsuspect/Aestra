// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIPianoRollWidgets.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace AestraUI {

// What a ghost overlay draws. PianoRollPanel rebuilds the ghosts from every pattern on
// every frame; re-setting identical ones must not force a repaint (SPEC 3 §4).
inline bool sameGhostPatterns(const std::vector<PianoRollNoteLayer::GhostPattern>& a,
                              const std::vector<PianoRollNoteLayer::GhostPattern>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const auto& x = a[i];
        const auto& y = b[i];
        if (x.color != y.color || x.fillAlpha != y.fillAlpha || x.strokeAlpha != y.strokeAlpha || x.otherPattern != y.otherPattern || x.patternId != y.patternId ||
            x.notes.size() != y.notes.size()) {
            return false;
        }
        for (size_t n = 0; n < x.notes.size(); ++n) {
            const auto& p = x.notes[n];
            const auto& q = y.notes[n];
            if (p.pitch != q.pitch || p.startBeat != q.startBeat || p.durationBeats != q.durationBeats ||
                p.velocity != q.velocity || p.pan != q.pan || p.unitId != q.unitId || p.isDeleted != q.isDeleted) {
                return false;
            }
        }
    }
    return true;
}

/// The ghost note under a point in the grid, as (its pattern, its unit). The last one drawn is the one on top.
/// Other patterns count only while they are shown.
inline std::optional<std::pair<uint64_t, uint64_t>> ghostNoteAt(const std::vector<PianoRollNoteLayer::GhostPattern>& ghosts,
                                                                bool showOtherPatterns, float localX, float localY,
                                                                float pixelsPerBeat, float keyHeight) {
    for (auto ghost = ghosts.rbegin(); ghost != ghosts.rend(); ++ghost) {
        if (ghost->otherPattern && !showOtherPatterns) continue;
        for (auto n = ghost->notes.rbegin(); n != ghost->notes.rend(); ++n) {
            const float x = static_cast<float>(n->startBeat * pixelsPerBeat);
            const float w = std::max(5.0f, static_cast<float>(n->durationBeats * pixelsPerBeat)); // as wide as it is drawn
            const float y = static_cast<float>(127 - n->pitch) * keyHeight;
            if (localX >= x && localX < x + w && localY >= y && localY < y + keyHeight)
                return std::make_pair(ghost->patternId, n->unitId);
        }
    }
    return std::nullopt;
}

} // namespace AestraUI
