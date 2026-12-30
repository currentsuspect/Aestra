// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The geometry of a stroked polyline: columns of four points across the line (soft edge, solid edge, solid edge, soft
// edge), one per vertex, or a small fan of them where the line turns sharply.
//
// The joins used to be mitres clamped to three times the thickness, so a sharp corner (every automation point, every
// EQ or envelope peak) grew a spike. The outside of a sharp turn is now an arc of the line's own radius, and the
// inside meets at the true intersection, so nothing overlaps and a translucent line stays one even tone.
#pragma once

#include "../Core/NUITypes.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace AestraUI {

/// Half the solid core, and the width of the soft edge outside it.
struct StrokeProfile {
    float core = 0.5f;
    float feather = 1.0f;
    float radius() const { return core + feather; }
};

/// The soft edge is at least a full pixel: anything narrower steps visibly on a shallow slope. The core gives up what
/// the edge gains, so a line keeps its visual weight.
inline StrokeProfile strokeProfile(float thickness) {
    const float half = thickness * 0.5f;
    const float natural = std::max(0.55f, thickness * 0.55f);
    const float feather = std::max(1.0f, natural);
    return {std::max(0.0f, half - (feather - natural) * 0.5f), feather};
}

/// The new look's: a line is as wide as it says, half a pixel of its edge outside and half inside.
inline StrokeProfile exactStrokeProfile(float thickness) { return {std::max(0.0f, thickness * 0.5f - 0.5f), 1.0f}; }

struct StrokeColumn {
    NUIPoint softLeft, coreLeft, coreRight, softRight;
};

/// Turns below this (radians) are drawn as one mitred column; it is at most 2 % wider than the line there.
inline constexpr float kStrokeRoundJoinAngle = 0.35f;

/// Replaces @p out with the columns of the stroke through @p points. Coincident points are skipped. Fewer than two
/// distinct points leave it empty.
inline void buildPolylineStroke(const NUIPoint* points, int count, const StrokeProfile& profile,
                                std::vector<StrokeColumn>& out) {
    out.clear();
    const auto distinctAfter = [&](int i) {
        int n = i + 1;
        while (n < count && std::hypot(points[n].x - points[i].x, points[n].y - points[i].y) < 1.0e-3f) ++n;
        return n;
    };
    const auto column = [&](const NUIPoint& p, const NUIPoint& left, const NUIPoint& right, float leftScale, float rightScale) {
        const auto at = [&](const NUIPoint& dir, float d) { return NUIPoint(p.x + dir.x * d, p.y + dir.y * d); };
        out.push_back({at(left, profile.radius() * leftScale), at(left, profile.core * leftScale),
                       at(right, profile.core * rightScale), at(right, profile.radius() * rightScale)});
    };

    int current = 0;
    int next = distinctAfter(0);
    if (count < 2 || next >= count) return;

    float length = std::hypot(points[next].x - points[current].x, points[next].y - points[current].y);
    NUIPoint dir((points[next].x - points[current].x) / length, (points[next].y - points[current].y) / length);
    column(points[0], {-dir.y, dir.x}, {dir.y, -dir.x}, 1.0f, 1.0f);

    for (current = next, next = distinctAfter(current); next < count; current = next, next = distinctAfter(current)) {
        const NUIPoint& p = points[current];
        const float nextLength = std::hypot(points[next].x - p.x, points[next].y - p.y);
        const NUIPoint nextDir((points[next].x - p.x) / nextLength, (points[next].y - p.y) / nextLength);
        const float cross = dir.x * nextDir.y - dir.y * nextDir.x;
        const float dot = dir.x * nextDir.x + dir.y * nextDir.y;
        const float turn = std::atan2(cross, dot); // positive turns toward the left normal (-dy, dx)
        const float halfCos = std::cos(turn * 0.5f);

        // The bisector of the two left normals.
        NUIPoint mitre(-dir.y - nextDir.y, dir.x + nextDir.x);
        const float mitreLength = std::hypot(mitre.x, mitre.y);
        mitre = mitreLength > 1.0e-4f ? NUIPoint(mitre.x / mitreLength, mitre.y / mitreLength) : NUIPoint(0.0f, 0.0f);

        if (std::abs(turn) < kStrokeRoundJoinAngle) {
            column(p, mitre, {-mitre.x, -mitre.y}, 1.0f / halfCos, 1.0f / halfCos);
        } else {
            // The inside corner is where the two inner edges cross, held back when a segment is too short to reach it.
            const float shortest = std::min(length, nextLength);
            const float reach = std::hypot(profile.radius(), shortest) / profile.radius();
            const float inner = std::min(halfCos > 1.0e-3f ? 1.0f / halfCos : reach, reach);
            const float side = turn > 0.0f ? 1.0f : -1.0f; // which side is inside
            const NUIPoint inside(mitre.x * side, mitre.y * side);
            const float start = std::atan2(dir.x, -dir.y) + (turn > 0.0f ? 3.14159265f : 0.0f); // outer normal's angle
            const int steps = std::max(2, static_cast<int>(std::ceil(std::abs(turn) / 0.3f)));
            for (int k = 0; k <= steps; ++k) {
                const float a = start + turn * static_cast<float>(k) / static_cast<float>(steps);
                const NUIPoint outside(std::cos(a), std::sin(a));
                if (turn > 0.0f) column(p, inside, outside, inner, 1.0f);
                else column(p, outside, inside, 1.0f, inner);
            }
        }
        dir = nextDir;
        length = nextLength;
    }
    column(points[current], {-dir.y, dir.x}, {dir.y, -dir.x}, 1.0f, 1.0f);
}

} // namespace AestraUI
