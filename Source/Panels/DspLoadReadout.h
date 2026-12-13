// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// The transport bar's DSP load: how much of each audio callback's time budget the engine used (the last callback's
// time over its buffer's duration). It rises at once, so a spike is seen, and falls at 30 points a second, so the
// number is readable instead of flickering. Amber from 70 %, red from 95 %: past 100 % the callback missed its
// deadline and the audio dropped out.

#include <algorithm>
#include <cstdint>

namespace Aestra {

struct DspLoadReadout {
    enum class Level { Normal, Busy, Overload };

    static constexpr float kFallPerSecond = 30.0f;
    static constexpr float kBusyAt = 70.0f;
    static constexpr float kOverloadAt = 95.0f;

    float shown = 0.0f;

    /// Percent of the budget the last callback used; 0 when either is unknown.
    static float percentOf(uint64_t lastCallbackNs, uint64_t budgetNs) {
        if (budgetNs == 0)
            return 0.0f;
        return std::min(999.0f, 100.0f * static_cast<float>(lastCallbackNs) / static_cast<float>(budgetNs));
    }

    float update(float percent, double dtSeconds) {
        if (percent >= shown) {
            shown = percent;
        } else {
            shown = std::max(percent, shown - static_cast<float>(dtSeconds) * kFallPerSecond);
        }
        return shown;
    }

    static constexpr double kRefreshSeconds = 0.5; ///< how often a drifting digit is allowed to redraw the window
    static constexpr float kJumpPoints = 10.0f;    ///< a rise this big is a spike: shown at once

    /// Whether the transport bar should redraw its DSP number now. Redrawing it repaints the whole window, so a digit
    /// that only drifts (an idle engine's callback time varies a few percent) waits for the refresh tick; a spike, a
    /// change of amber/red level, or the first value after the readout was hidden does not wait.
    static bool refreshDue(float candidate, float lastDrawn, double secondsSinceDrawn) {
        if (lastDrawn < 0.0f)
            return candidate >= 0.0f;
        if (candidate < 0.0f)
            return true;
        if (levelFor(candidate) != levelFor(lastDrawn))
            return true;
        if (candidate - lastDrawn >= kJumpPoints)
            return true;
        return secondsSinceDrawn >= kRefreshSeconds &&
               static_cast<int>(candidate + 0.5f) != static_cast<int>(lastDrawn + 0.5f);
    }

    enum class RegionName { Full, Short, None };
    static constexpr float kNameGap = 8.0f; ///< the least room between the region's name and the readout

    /// The meter region names itself at its left edge while the readout sits at its right edge, in one row. When the
    /// region is narrow the two met ("OUTDSP 0%", 12 Dec 2026): the name gives way, first to its short form, then
    /// entirely; the readout is the live number, so it always keeps its place. `available` is the row's inner width.
    static RegionName regionName(float available, float fullWidth, float shortWidth, float readoutWidth) {
        const float gap = readoutWidth > 0.0f ? kNameGap : 0.0f;
        if (fullWidth + gap + readoutWidth <= available)
            return RegionName::Full;
        if (shortWidth + gap + readoutWidth <= available)
            return RegionName::Short;
        return RegionName::None;
    }

    static Level levelFor(float percent) {
        return percent >= kOverloadAt ? Level::Overload : percent >= kBusyAt ? Level::Busy : Level::Normal;
    }
};

} // namespace Aestra
