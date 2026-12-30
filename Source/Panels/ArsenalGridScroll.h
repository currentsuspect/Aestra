// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>

// The Arsenal's sideways scroll in numbers: how the grid glides to where the wheel sent it, and where the bar's thumb is.
// Also how many bars are on screen (the zoom): long patterns open at a size you can press (owner, 30 Dec 2026).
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
    const float width = std::min(laneWidth, std::max(36.0f, laneWidth * laneWidth / (laneWidth + maxOffset)));
    return {(laneWidth - width) * std::clamp(offset / maxOffset, 0.0f, 1.0f), width};
}

/// The offset that puts the thumb's left edge at @p thumbX.
inline float offsetFor(float thumbX, float laneWidth, float maxOffset) {
    const float travel = laneWidth - thumbFor(laneWidth, 0.0f, maxOffset).width;
    return travel > 0.0f ? std::clamp(thumbX / travel, 0.0f, 1.0f) * maxOffset : 0.0f;
}

/// The pads' room and the loop in it. A beat is four steps and one gap.
struct Loop {
    float room{1.0f};
    int steps{16};
    int beatsPerBar{4};
    float gap{0.0f};
    float bars() const { return static_cast<float>(std::max(1, steps)) / static_cast<float>(4 * std::max(1, beatsPerBar)); }
};

inline constexpr float kPressablePad = 9.0f;
inline constexpr float kFewestBars = 1.0f;

inline bool canZoom(const Loop& loop) { return loop.bars() > kFewestBars + 0.01f; }

/// A step's width with @p bars on screen. All of them: the loop fills the room exactly.
inline float stepWidthFor(const Loop& loop, float bars) {
    if (bars >= loop.bars() - 0.001f) {
        const float gaps = static_cast<float>((loop.steps + 3) / 4) * loop.gap;
        return std::max(0.5f, (loop.room - gaps) / static_cast<float>(std::max(1, loop.steps)));
    }
    return std::max(0.5f, (loop.room / (std::max(0.01f, bars) * static_cast<float>(std::max(1, loop.beatsPerBar))) - loop.gap) * 0.25f);
}

/// How far the loop reaches past the room at that width.
inline float overflowFor(const Loop& loop, float stepWidth) {
    const float over = stepWidth * static_cast<float>(loop.steps) + static_cast<float>((loop.steps + 3) / 4) * loop.gap - loop.room;
    return over > 0.5f ? over : 0.0f;
}

/// The bars a pattern opens with: all of them, halved until a pad is wide enough to press.
inline float openingBars(const Loop& loop) {
    float bars = loop.bars();
    while (bars > kFewestBars && stepWidthFor(loop, bars) < kPressablePad) bars = std::max(kFewestBars, std::ceil(bars * 0.5f));
    return bars;
}

/// One press of plus or minus: the next of 1, 2, 4, 8... bars, and the whole loop at the far end.
inline float nextBars(const Loop& loop, float bars, bool closer) {
    float step = kFewestBars;
    if (closer) {
        while (step * 2.0f < bars - 0.01f) step *= 2.0f;
        return std::min(step, bars);
    }
    while (step <= bars + 0.01f) step *= 2.0f;
    return std::min(step, loop.bars());
}

/// One frame of the zoom, even in feel whichever way it goes.
inline float glideBars(float current, float target, double dt) {
    if (!(current > 0.0f) || !(target > 0.0f)) return target;
    const float left = std::log(target / current) * std::exp(-static_cast<float>(std::max(0.0, dt)) * 18.0f);
    return std::abs(left) < 0.0015f ? target : target / std::exp(left);
}

/// "4 of 8 bars", "All 8 bars", "1 bar". Part bars show one decimal under ten.
inline std::string zoomText(const Loop& loop, float bars) {
    const auto number = [](float v) {
        const float whole = std::round(v);
        if (std::abs(v - whole) < 0.05f || v >= 10.0f) return std::to_string(static_cast<int>(whole));
        const int tenths = static_cast<int>(std::round(v * 10.0f));
        return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10);
    };
    const float all = loop.bars();
    if (bars < all - 0.01f) return number(bars) + " of " + number(all) + " bars";
    return all <= 1.01f ? number(all) + " bar" : "All " + number(all) + " bars";
}

} // namespace ArsenalGridScroll
} // namespace Audio
} // namespace Aestra
