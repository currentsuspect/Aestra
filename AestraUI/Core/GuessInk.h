// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The ink of a guess (owner, 22 Dec 2026): what Aestra worked out by itself, not yet confirmed, reads orange with a question mark.
#pragma once

#include "NUIThemeSystem.h"

#include <algorithm>
#include <cmath>

namespace AestraUI {

inline float inkContrast(const NUIColor& a, const NUIColor& b) {
    const auto luminance = [](const NUIColor& c) {
        const auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
        return 0.2126f * lin(c.r) + 0.7152f * lin(c.g) + 0.0722f * lin(c.b);
    };
    const float x = luminance(a), y = luminance(b);
    return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f);
}

/// The theme's orange, readable as text (4.5:1) on the ground, cards and controls. The dark themes' orange already is; the light
/// ones' is not, so it leans toward the text colour, and only as far as it must.
inline NUIColor guessInk(const NUIThemeProperties& t) {
    NUIColor ink = t.warning;
    for (int step = 0; step <= 20; ++step) {
        ink = NUIColor::lerp(t.warning, t.textPrimary, static_cast<float>(step) * 0.05f);
        if (inkContrast(ink, t.backgroundPrimary) >= 4.5f && inkContrast(ink, t.backgroundSecondary) >= 4.5f &&
            inkContrast(ink, t.surfaceTertiary) >= 4.5f)
            break;
    }
    return ink;
}

} // namespace AestraUI
