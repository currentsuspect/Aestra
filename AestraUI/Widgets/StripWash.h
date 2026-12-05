// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include <cmath>

namespace AestraUI {
namespace StripWash {

/**
 * @brief The strip's top tint: a flat solid tint of the track colour (the master's textSecondary) over the channel
 *        name, and nothing below it. Owner, 22 Nov: "solid, and only the top"; 29 Nov: "cover only the channel name
 *        area". It ends kBelowName px under the name's box, so the output chip, inserts, sends, pan and M/S/IN under
 *        it are the plain strip. The edge comes from the layout (the name's box), never a percentage. Buses, returns
 *        and the master follow the same rule as channels. Pure functions.
 */
inline constexpr float kAlpha = 0.11f; // low and desaturated (MixerMinimal.h): colour names the track, it does not paint it
inline constexpr float kBelowName = 4.0f; // the tint runs this far past the name's bottom, so the name sits inside it

/// Height of the tinted top, in px (the name's bottom plus kBelowName), of a strip @p heightPx tall whose name box
/// ends @p nameBottomPx below the strip's top. No name (0 or less, or not a number): no tint.
inline float tintHeight(float nameBottomPx, float heightPx) {
    if (!(heightPx > 0.0f) || !std::isfinite(nameBottomPx) || !(nameBottomPx > 0.0f))
        return 0.0f;
    return std::min(heightPx, std::round(nameBottomPx) + kBelowName);
}

/// The tint's opacity @p y px down the strip: kAlpha over the name zone, nothing below it.
inline float alphaAt(float y, float nameBottomPx, float heightPx) {
    if (!std::isfinite(y))
        return 0.0f;
    return (y < tintHeight(nameBottomPx, heightPx)) ? kAlpha : 0.0f;
}

/// How far in from each side row @p row of the tint starts, so the top rows follow the strip's rounded corners
/// (circle edge at the row's centre, to whole pixels). Zero past the radius.
inline float cornerInset(int row, float radius) {
    const float centre = static_cast<float>(row) + 0.5f;
    if (!(centre < radius))
        return 0.0f;
    const float dy = radius - centre;
    return std::floor(radius - std::sqrt(std::max(0.0f, radius * radius - dy * dy)));
}

} // namespace StripWash
} // namespace AestraUI
