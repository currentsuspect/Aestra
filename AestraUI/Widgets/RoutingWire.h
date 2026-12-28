// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// The shape of a wire in the routing graph. One function, so a wire is grabbed exactly where it is drawn.

#include "NUITypes.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace AestraUI {

inline constexpr int kWireSteps = 40;
using WirePoints = std::array<NUIPoint, kWireSteps + 1>;

/// Outputs and sends leave and arrive level; a sidechain drops onto the top of its box (@p vertical).
inline WirePoints wirePoints(NUIPoint a, NUIPoint b, bool vertical) {
    const float dx = std::max(40.0f, std::abs(b.x - a.x) * 0.5f);
    const NUIPoint c1{a.x + dx, a.y};
    const NUIPoint c2 = vertical ? NUIPoint{b.x, b.y - std::max(60.0f, std::abs(b.y - a.y) * 0.6f)} : NUIPoint{b.x - dx, b.y};
    WirePoints pts;
    for (int i = 0; i <= kWireSteps; ++i) {
        const float t = static_cast<float>(i) / kWireSteps, u = 1.0f - t;
        pts[static_cast<size_t>(i)] = {u * u * u * a.x + 3 * u * u * t * c1.x + 3 * u * t * t * c2.x + t * t * t * b.x,
                                       u * u * u * a.y + 3 * u * u * t * c1.y + 3 * u * t * t * c2.y + t * t * t * b.y};
    }
    return pts;
}

/// How far @p p is from the wire.
inline float wireDistance(const WirePoints& pts, NUIPoint p) {
    float best = 1.0e9f;
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        const NUIPoint a = pts[i], b = pts[i + 1];
        const float vx = b.x - a.x, vy = b.y - a.y, len2 = vx * vx + vy * vy;
        const float t = len2 > 0.0f ? std::clamp(((p.x - a.x) * vx + (p.y - a.y) * vy) / len2, 0.0f, 1.0f) : 0.0f;
        best = std::min(best, std::hypot(a.x + vx * t - p.x, a.y + vy * t - p.y));
    }
    return best;
}

} // namespace AestraUI
