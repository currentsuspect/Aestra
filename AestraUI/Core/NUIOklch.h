// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUITypes.h"

#include <algorithm>
#include <cmath>

namespace AestraUI {

/// Colour by how it looks: lightness (0-1), chroma (how colourful) and hue. A bright colour made darker by mixing black or
/// a grey bed into it loses its chroma and turns to mud; made darker here, it keeps it.
struct Oklch {
    float l = 0.0f, c = 0.0f, h = 0.0f; ///< hue in radians
};

inline Oklch toOklch(const NUIColor& color) {
    const auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    const float r = lin(color.r), g = lin(color.g), b = lin(color.b);
    const float l = std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float m = std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float s = std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    const float a = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
    const float bb = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
    return {0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s, std::hypot(a, bb), std::atan2(bb, a)};
}

/// The colour on screen, opaque. Chroma a screen cannot show is given up a step at a time; lightness and hue are kept.
inline NUIColor fromOklch(Oklch want) {
    const auto gam = [](float v) { return v <= 0.0031308f ? 12.92f * v : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f; };
    for (;; want.c = std::max(0.0f, want.c - 0.002f)) {
        const float a = want.c * std::cos(want.h), b = want.c * std::sin(want.h);
        const auto cube = [](float v) { return v * v * v; };
        const float l = cube(want.l + 0.3963377774f * a + 0.2158037573f * b);
        const float m = cube(want.l - 0.1055613458f * a - 0.0638541728f * b);
        const float s = cube(want.l - 0.0894841775f * a - 1.2914855480f * b);
        const float rgb[3] = {4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s,
                              -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s,
                              -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s};
        const bool shows = std::all_of(rgb, rgb + 3, [](float v) { return v >= -1e-4f && v <= 1.0001f; });
        if (!shows && want.c > 0.0f) continue;
        const auto out = [&](float v) { return gam(std::clamp(v, 0.0f, 1.0f)); };
        return {out(rgb[0]), out(rgb[1]), out(rgb[2]), 1.0f};
    }
}

} // namespace AestraUI
