// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cmath>

namespace AestraUI {
namespace StripWash {

/**
 * @brief The strip's colour mark: one thin line of the track's colour across the top of the strip, and no tint
 *        anywhere (owner, 13 Dec 2026, mixer redesign canvas 1kUVUZZRNRsZxYtezR54YM: "minimal, doesn't say too
 *        much"). This replaces the 22 / 29 Nov tint over the channel name: the name now sits on the plain strip, so
 *        the music (meters, track colours) is the only colour in the mixer. Buses, returns and the master follow the
 *        same rule; the master's line is neutral. Pure functions.
 */
inline constexpr float kLineH = 2.0f;

/// Height of the colour line on a strip @p heightPx tall: kLineH, or nothing for a strip with no height.
inline float markHeight(float heightPx) {
    if (!(heightPx > 0.0f) || !std::isfinite(heightPx)) return 0.0f;
    return std::min(kLineH, heightPx);
}

/// Whether row @p y (px from the strip's top) is part of the colour line.
inline bool inMark(float y, float heightPx) {
    return std::isfinite(y) && y >= 0.0f && y < markHeight(heightPx);
}

} // namespace StripWash
} // namespace AestraUI
