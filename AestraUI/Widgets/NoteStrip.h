// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Notes drawn small: an Arsenal row's strip and the piano roll's overview. A chord used to melt into one bar there
// (owner, 2026-12-22: "it feels like it's smeared in"): every note was drawn at a fixed thickness, however little room
// a semitone had, and at half pixels, which blurs. The thickness now comes from the closest two notes that sound
// together, less a pixel of space, and every edge is on a whole pixel.

#include <algorithm>
#include <cmath>
#include <vector>

namespace AestraUI {
namespace NoteStrip {

struct Note {
    double start = 0.0;
    double end = 0.0;
    int pitch = 60;
};

constexpr int kMaxHeight = 4; ///< px; a lone line of notes stays a slim line
constexpr int kMinSemitones = 12; ///< a narrower melody is not stretched to the full height, it sits in the middle

struct Layout {
    float top = 0.0f;    ///< y of the highest pitch's row before rounding
    float step = 1.0f;   ///< px a semitone
    float height = 1.0f; ///< whole px
    int highest = 60;

    float y(int pitch) const { return std::round(top + static_cast<float>(highest - pitch) * step); }
};

/// The smallest distance in semitones between two different notes that sound together; 128 when none do.
inline int closestTogether(std::vector<Note> notes) {
    std::sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
    std::vector<Note> sounding;
    int closest = 128;
    for (const Note& n : notes) {
        sounding.erase(std::remove_if(sounding.begin(), sounding.end(), [&](const Note& s) { return s.end <= n.start + 1e-6; }),
                       sounding.end());
        for (const Note& s : sounding)
            if (s.pitch != n.pitch) closest = std::min(closest, std::abs(s.pitch - n.pitch));
        sounding.push_back(n);
    }
    return closest;
}

inline Layout layout(const std::vector<Note>& notes, float top, float height) {
    Layout l;
    l.top = top;
    if (notes.empty()) return l;
    const auto [low, high] = std::minmax_element(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.pitch < b.pitch; });
    const int range = high->pitch - low->pitch;
    const int closest = closestTogether(notes);
    l.highest = high->pitch;
    // The thickest note that still leaves a pixel between the closest two.
    for (int h = kMaxHeight; h >= 1; --h) {
        l.height = static_cast<float>(h);
        l.step = std::max(0.0f, height - l.height) / static_cast<float>(std::max(kMinSemitones, range));
        if (std::floor(static_cast<float>(closest) * l.step) >= l.height + 1.0f) break;
    }
    l.top = top + (height - l.height - static_cast<float>(range) * l.step) * 0.5f;
    return l;
}

} // namespace NoteStrip
} // namespace AestraUI
