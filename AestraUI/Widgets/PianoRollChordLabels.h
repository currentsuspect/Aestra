// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Which chord names the ruler shows at a zoom (owner, 5 Dec 2026): the names follow the grid. The grid's lines appear as
// there is room for them; so do the names. Up close every chord is named, passing chords too, with its numeral. Zooming
// out, a chord is named only while it is wide enough to carry a name, so the short passing chords fold away first and the
// progression's backbone stays, in order. A chord that comes straight back after a hidden passing chord is one run.

#include "NUIPianoRollWidgets.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <vector>

namespace AestraUI::ChordLabels {

constexpr float kDetailBarPx = 200.0f; ///< at or above this many pixels per bar, every chord is named with its numeral
constexpr float kMinChordPx = 24.0f;   ///< in detail, a chord narrower than this is not named (it was always so)
constexpr float kMinNamedPx = 48.0f;   ///< below the detail zoom, a chord needs this much room to be named (a short name and air)

struct Label {
    std::size_t chord = 0;  ///< index into the chords the ruler was given
    double startBeat = 0.0; ///< where the name sits
    double endBeat = 0.0;   ///< the run it names, up to the next name (lit while the playhead is inside)
    bool numeral = false;   ///< show the roman numeral too
};

inline std::vector<Label> labels(const std::vector<PianoRollChord>& chords, float pixelsPerBeat, int beatsPerBar) {
    std::vector<Label> out;
    beatsPerBar = std::max(1, beatsPerBar);
    std::vector<std::size_t> order(chords.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    order.erase(std::remove_if(order.begin(), order.end(),
                               [&](std::size_t i) { return chords[i].root < 0 || chords[i].endBeat <= chords[i].startBeat; }),
                order.end());
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b) { return chords[a].startBeat < chords[b].startBeat; });

    const bool detail = pixelsPerBeat * static_cast<float>(beatsPerBar) >= kDetailBarPx;
    const float minPx = detail ? kMinChordPx : kMinNamedPx;
    for (const std::size_t i : order) {
        const auto& c = chords[i];
        if (static_cast<float>((c.endBeat - c.startBeat) * pixelsPerBeat) < minPx) continue;
        if (!detail && !out.empty() && chords[out.back().chord].name == c.name) {
            out.back().endBeat = c.endBeat; // the same chord again after a hidden passing chord: one run, one name
            continue;
        }
        if (!detail && !out.empty()) out.back().endBeat = std::max(out.back().endBeat, c.startBeat); // over hidden ones
        out.push_back({i, c.startBeat, c.endBeat, detail});
    }
    return out;
}

} // namespace AestraUI::ChordLabels
