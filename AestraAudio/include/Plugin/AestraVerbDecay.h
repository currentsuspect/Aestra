// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cmath>

namespace Aestra {
namespace Audio {
namespace Plugins {
namespace VerbDecay {

/// Low-end decay time over mid decay time, by AestraVerb::Mode.
inline float lowRatio(int mode) {
    constexpr float kRatios[] = {0.85f, 0.95f, 0.90f, 1.00f, 0.90f, 0.90f, 0.80f, 0.95f, 0.90f};
    return mode >= 0 && mode < 9 ? kRatios[mode] : 0.85f;
}

/// 8 kHz decay time over mid decay time: 0 damping decays alike (1.0), 0.98 about 0.13x.
inline float highRatio(float damping) { return std::pow(0.12f, damping); }

/// The decay time at @p hz the loop filters give: a low shelf at 110 Hz and a one-pole low-pass that together lose
/// what the two ratios ask for. For the editor's picture; the DSP works per delay line.
inline float secondsAt(float hz, float midSeconds, float low, float high, float sampleRate) {
    const float t60 = std::max(0.1f, midSeconds);
    const auto extraRate = [&](float ratio) {
        return ratio >= 1.0f ? 0.0f : (1.0f / std::max(0.02f, ratio) - 1.0f) / t60;
    };
    const float w = 6.2831853f / sampleRate;
    const float reference = std::min(8000.0f, 0.45f * sampleRate);
    const float f = std::min(hz, 0.45f * sampleRate);
    const float top = (1.0f - std::cos(w * f)) / (1.0f - std::cos(w * reference));
    const float shelf = 1.0f / (1.0f + (f / 110.0f) * (f / 110.0f));
    return 1.0f / (1.0f / t60 + extraRate(high) * top + extraRate(low) * shelf);
}

} // namespace VerbDecay
} // namespace Plugins
} // namespace Audio
} // namespace Aestra
