// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <cmath>
#include <string>
#include <cstdio>

namespace Aestra {

/**
 * @brief Math utilities for mixer UI dB/linear conversions and formatting.
 *
 * Audio thread writes LINEAR peaks (0..1), UI converts to dB for display.
 * UI smoothing happens in dB space (looks nicer, more natural decay).
 *
 * Requirements: 8.1, 8.2 - Fader range from -infinity dB to +6 dB,
 * minimum value maps to ≤ -90 dB and displays "-∞".
 */
namespace MixerMath {

/// Minimum dB value (below this is treated as silence)
constexpr float DB_MIN = -90.0f;

/// Threshold below which we display "-∞"
constexpr float DB_SILENCE_THRESHOLD = -90.0f;

/// Maximum fader dB value
constexpr float DB_MAX = 6.0f;

/**
 * @brief Convert linear amplitude to dB.
 *
 * @param linear Linear amplitude (0.0 to 1.0+)
 * @return Decibel value (clamped to DB_MIN for silence)
 */
inline float linearToDb(float linear) {
    if (linear <= 0.0f) return DB_MIN;
    float db = 20.0f * std::log10(linear);
    return std::max(db, DB_MIN);
}

} // namespace MixerMath
} // namespace Aestra
