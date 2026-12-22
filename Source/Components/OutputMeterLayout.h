// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// The transport's output meter: the mixer's LEDs (MeterLeds.h) laid on their side, left over right, each row ending in a
// clip lamp. Pure geometry, so OutputMeterLayoutTest checks it headless.

#include "../../AestraUI/Core/NUITypes.h"
#include "../../AestraUI/Widgets/MeterLeds.h"
#include "../../AestraUI/Widgets/MeterZones.h"

#include <algorithm>
#include <cmath>

namespace AestraUI::OutputMeter {

inline constexpr float kPadX = 5.0f, kPadY = 5.0f, kRowGap = 2.0f;
inline constexpr float kLampW = 4.0f, kLampGap = 3.0f;

struct Rows {
    NUIRect left, right, leftLamp, rightLamp;
};

inline Rows layout(const NUIRect& b) {
    const float rowH = std::max(1.0f, std::floor((b.height - 2.0f * kPadY - kRowGap) * 0.5f));
    const float room = std::max(0.0f, b.width - 2.0f * kPadX - kLampGap - kLampW);
    // Whole LEDs only, so the lamp follows the last one by the same gap at any width.
    const int count = MeterLeds::ledCount(room);
    const float laneW = count > 0 ? static_cast<float>(count) * MeterLeds::kPitch - (MeterLeds::kPitch - MeterLeds::kLedH) : 0.0f;
    const float x = std::round(b.x + (b.width - laneW - kLampGap - kLampW) * 0.5f);
    const float y = std::round(b.y + (b.height - 2.0f * rowH - kRowGap) * 0.5f);
    Rows r;
    r.left = {x, y, laneW, rowH};
    r.right = {x, y + rowH + kRowGap, laneW, rowH};
    r.leftLamp = {x + laneW + kLampGap, y, kLampW, rowH};
    r.rightLamp = {r.leftLamp.x, r.right.y, kLampW, rowH};
    return r;
}

/// LED @p index of a row, 0 at the left (quiet) end.
inline NUIRect led(const NUIRect& lane, int index) {
    return {lane.x + MeterLeds::kPitch * static_cast<float>(index), lane.y, MeterLeds::kLedH, lane.height};
}

} // namespace AestraUI::OutputMeter
