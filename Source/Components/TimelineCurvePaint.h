// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// How the timeline draws the lines a producer pulls on: automation curves, fades and crossfades (owner, 2026-12-22:
// they "look jagged and rough" and should "feel like they belong in this ecosystem"). One line weight, one round grip,
// soft fills instead of boxes, always in the clip's own colour.
#pragma once

#include "../AestraUI/Graphics/NUIRenderer.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace Aestra {
namespace Audio {
namespace CurvePaint {

inline constexpr float kLine = 1.5f;
inline constexpr float kGripRadius = 3.5f;
inline constexpr float kGripRadiusHot = 4.5f;

/// A grip: a round dot with a gap of @p ground around it, so it reads as sitting on its line, not as part of it.
inline void grip(AestraUI::NUIRenderer& renderer, const AestraUI::NUIPoint& at, float radius, const AestraUI::NUIColor& fill,
                 const AestraUI::NUIColor& ground) {
    renderer.fillCircle(at, radius + 1.5f, ground);
    renderer.fillCircle(at, radius, fill);
}

/// The fade's gain at @p t (0…1 along the ramp): the law playback applies (Smooth bends the ramp, Straight leaves it).
inline float rampGain(float t, bool equalPower) {
    t = std::clamp(t, 0.0f, 1.0f);
    return equalPower ? std::sin(t * 1.57079633f) : t;
}

/// The points of a fade ramp from silence at @p xSilent to full level at @p xFull (either may be the left one), left to
/// right. A straight ramp is two points; a bent one gets a point every few pixels.
inline std::vector<AestraUI::NUIPoint> rampPoints(float xSilent, float xFull, float yFull, float ySilent, bool equalPower) {
    const int steps = equalPower ? std::clamp(static_cast<int>(std::abs(xFull - xSilent) / 3.0f), 8, 64) : 1;
    std::vector<AestraUI::NUIPoint> points;
    points.reserve(static_cast<size_t>(steps) + 1);
    for (int i = 0; i <= steps; ++i) {
        const float along = static_cast<float>(i) / static_cast<float>(steps);
        const float t = xSilent < xFull ? along : 1.0f - along;
        points.emplace_back(xSilent + (xFull - xSilent) * t, ySilent + (yFull - ySilent) * rampGain(t, equalPower));
    }
    return points;
}

/// Shades the part of @p area a ramp takes away: darkest at the line, gone at the top.
inline void shadeAbove(AestraUI::NUIRenderer& renderer, const std::vector<AestraUI::NUIPoint>& line, float top,
                       const AestraUI::NUIColor& shade) {
    std::vector<AestraUI::NUIPoint> edge;
    edge.reserve(line.size());
    for (const auto& p : line) edge.emplace_back(p.x, top);
    renderer.fillWaveformGradient(edge.data(), line.data(), static_cast<int>(line.size()), shade.withAlpha(0.0f), shade);
}

/// The soft fill under an automation curve, down to @p bottom.
inline void fillBelow(AestraUI::NUIRenderer& renderer, const std::vector<AestraUI::NUIPoint>& line, float bottom,
                      const AestraUI::NUIColor& ink) {
    if (line.size() < 2) return;
    std::vector<AestraUI::NUIPoint> edge;
    edge.reserve(line.size());
    for (const auto& p : line) edge.emplace_back(p.x, bottom);
    renderer.fillWaveformGradient(line.data(), edge.data(), static_cast<int>(line.size()), ink.withAlpha(0.20f),
                                  ink.withAlpha(0.03f));
}

} // namespace CurvePaint
} // namespace Audio
} // namespace Aestra
