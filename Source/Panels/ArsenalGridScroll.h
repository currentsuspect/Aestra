// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cmath>

// The Arsenal's sideways scroll in numbers: how the grid glides to where the wheel sent it, and where the bar's thumb is.
// It used to land on bar lines, a whole bar for each notch; the owner asked for it to move under the hand (30 Dec 2026).

namespace Aestra {
namespace Audio {
namespace ArsenalGridScroll {

/// One frame closer to the target: quick at first, then settling. The same feel as the list's up-and-down scroll.
inline float glide(float current, float target, double dt) {
    const float next = current + (target - current) * (1.0f - std::exp(-static_cast<float>(std::max(0.0, dt)) * 18.0f));
    return std::abs(target - next) < 0.25f ? target : next;
}

struct Thumb {
    float x{0.0f}, width{0.0f}; ///< inside the lane
};

/// As much of the lane as the pads on screen are of the loop, and never too short to grab. The lane is as wide as the pads.
inline Thumb thumbFor(float laneWidth, float offset, float maxOffset) {
    if (!(laneWidth > 0.0f) || !(maxOffset > 0.0f)) return {0.0f, std::max(0.0f, laneWidth)};
    const float width = std::min(laneWidth, std::max(28.0f, laneWidth * laneWidth / (laneWidth + maxOffset)));
    return {(laneWidth - width) * std::clamp(offset / maxOffset, 0.0f, 1.0f), width};
}

/// The offset that puts the thumb's left edge at @p thumbX.
inline float offsetFor(float thumbX, float laneWidth, float maxOffset) {
    const float travel = laneWidth - thumbFor(laneWidth, 0.0f, maxOffset).width;
    return travel > 0.0f ? std::clamp(thumbX / travel, 0.0f, 1.0f) * maxOffset : 0.0f;
}

} // namespace ArsenalGridScroll
} // namespace Audio
} // namespace Aestra
