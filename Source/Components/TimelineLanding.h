// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// How a clip arrives on the timeline: held over it, loading, landed. All three are the same clip at the same place, so
// nothing changes shape between them; only what is filled and lit changes. Pure maths, so it is testable; the drawing is
// in TrackManagerUIDragDrop.cpp.
#pragma once

#include <algorithm>
#include <cmath>

namespace Aestra {
namespace Audio {
namespace TimelineLanding {

inline constexpr float kUnknownWidth = 150.0f;   ///< px, for content whose length is only known once decoded (MP3, OGG)
inline constexpr float kMinWidth = 4.0f;         ///< px, a one-shot at a far zoom still shows
inline constexpr float kSettleSeconds = 0.30f;   ///< the light on a clip that has just landed
inline constexpr float kSettleStrength = 0.30f;

/// How wide a landing clip is drawn. @p beats 0 = not known yet.
inline float widthFor(double beats, float pixelsPerBeat) {
    if (!(beats > 0.0) || !std::isfinite(beats)) return kUnknownWidth;
    return std::max(kMinWidth, static_cast<float>(beats * pixelsPerBeat));
}

/// Move @p shown toward @p target, the same at any frame rate; lands exactly rather than creeping. @p rate is 1/seconds.
inline float glide(float shown, float target, float dt, float rate = 30.0f, float closeEnough = 0.5f) {
    const float next = shown + (target - shown) * (1.0f - std::exp(-std::max(0.0f, dt) * rate));
    return std::abs(target - next) <= closeEnough ? target : next;
}

/// The light on a landed clip, @p age seconds after it landed: full, then gone. 0 = finished.
inline float settleLight(float age) {
    if (age < 0.0f || age >= kSettleSeconds) return 0.0f;
    const float left = 1.0f - age / kSettleSeconds;
    return kSettleStrength * left * left;
}

} // namespace TimelineLanding
} // namespace Audio
} // namespace Aestra
