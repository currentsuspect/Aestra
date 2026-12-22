// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>

namespace AestraUI {

/**
 * @brief Where letters go in a line of text (owner, 22 Dec 2026: "not well spaced out and clashes").
 *
 * Both edges of every letter used to be rounded to whole pixels by themselves. At 11 px the natural gap between two
 * letters is about one pixel, so rounding turned it into none or two, and the words looked squashed and uneven.
 */
namespace TextSpacing {

/// Extra room after each letter, in pixels. The font is drawn for display sizes and sets tight below them; the room
/// fades out as text grows, and headings keep the font's own fit.
inline float tracking(float fontSize) {
    constexpr float kEm = 0.025f, kFullBelow = 13.0f, kNoneFrom = 18.0f;
    return fontSize * kEm * std::clamp((kNoneFrom - fontSize) / (kNoneFrom - kFullBelow), 0.0f, 1.0f);
}

struct Span {
    float left = 0.0f, right = 0.0f; ///< on screen
    float texLeft = 0.0f, texRight = 0.0f; ///< in the letter sheet, in texels from the letter's own left edge
};

/// A letter's horizontal extent, exactly where the pen puts it. One empty texel is taken in on each side, so a letter
/// that starts partway through a pixel keeps its soft edge instead of being cut there.
inline Span place(float pen, float bearing, float width, float scale) {
    if (width <= 0.0f) return {pen, pen, 0.0f, 0.0f};
    const float left = pen + bearing * scale;
    return {left - scale, left + (width + 1.0f) * scale, -1.0f, width + 1.0f};
}

} // namespace TextSpacing
} // namespace AestraUI
