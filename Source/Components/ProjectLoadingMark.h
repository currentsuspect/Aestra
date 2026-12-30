// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// The loading animation shown while a project opens: the Aestra mark drawn the way the website's loader
// (aestra-website, LoadingFallback) and the logo sting draw it. A hairline outline draws on, the violet floods
// in, a light travels along the cut, the shard slides into the gap, and the mark settles slightly larger, on a
// 2 s loop with a short rest. This header is the whole timing and geometry model, with no renderer: the
// overlay (ProjectLoadingOverlay) only paints what frameAt() returns, and the tests check it here.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace Aestra {
namespace ProjectLoadingMark {

struct Point {
    float x{0.0f};
    float y{0.0f};
};

// The mark's paths, in the website loader's 1000-unit space (viewBox -20 -20 1040 1040). All straight segments.
inline constexpr const char* kMainPath =
    "M93.9 979.5L93.3 981.7L93.8 985.8L97 989.9L99.6 991.2L103 991.6L105.3 991.1L108.3 989.3L277.4 836.1L348.5 773.1"
    "L390.3 737.1L434.6 700.3L469.7 672.5L508.5 643.6L546.2 617.7L573.2 600.5L600.8 584L638.3 563.1L672.3 545.3"
    "L705.4 528.7L768.2 498.5L960.2 409.2L963.5 407.1L965.5 404.3L966.2 401.5L965.5 397L962.6 393.4L958.3 391.7"
    "L648.9 355.4L647.4 354.8L646 353.2L508.9 5.7L507.3 3.1L504 0.7L500 0L496.5 0.9L493.8 3.1L492.2 5.6L353.4 354"
    "L351.3 355.1L41.6 392.8L36.9 394.8L34.7 397.6L33.8 400.9L34.3 404.9L35.8 407.4L38.5 409.6L287.1 542.7"
    "L288.5 543.9L289.2 545.6L288.9 547.9Z";
inline constexpr const char* kShardPath =
    "M574 681.8L571.2 685.5L570.6 687.8L570.9 691.3L573.3 695.3L882.1 997.8L885.1 999.5L888.6 1000L891.9 999.1"
    "L894.7 997L896.6 993.5L896.9 990.6L896.3 987.8L713.3 600.4L711.2 597.5L708.7 595.9L706.4 595.3L702.9 595.5"
    "L700.7 596.4Z";
inline constexpr const char* kCutPath =
    "M508.5 643.6 L546.2 617.7 L573.2 600.5 L600.8 584 L638.3 563.1 L672.3 545.3 L705.4 528.7 L768.2 498.5 L960.2 409.2";
inline constexpr float kViewMin = -20.0f;
inline constexpr float kViewSize = 1040.0f;
inline constexpr float kLoopSeconds = 2.0f;
inline constexpr float kCutWindow = 0.18f; // the travelling light's length, as a share of the cut

/// Points of an absolute M/L/Z path (Z repeats the first point so the outline closes).
inline std::vector<Point> parsePath(const char* d) {
    std::vector<Point> points;
    const char* p = d;
    while (*p) {
        const char c = *p;
        if (c == 'Z' || c == 'z') {
            if (!points.empty())
                points.push_back(points.front());
            ++p;
            continue;
        }
        if (c == 'M' || c == 'L' || c == ' ') {
            ++p;
            continue;
        }
        char* end = nullptr;
        const float x = std::strtof(p, &end);
        if (end == p)
            break; // not a number: stop rather than loop
        p = end;
        const float y = std::strtof(p, &end);
        if (end == p)
            break;
        p = end;
        points.push_back({x, y});
    }
    return points;
}

inline float polylineLength(const std::vector<Point>& pts) {
    float total = 0.0f;
    for (size_t i = 1; i < pts.size(); ++i)
        total += std::hypot(pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y);
    return total;
}

/// The part of @p pts between fractions @p from and @p to of its length (each clamped to 0..1).
inline std::vector<Point> polylineSpan(const std::vector<Point>& pts, float from, float to) {
    std::vector<Point> out;
    from = std::clamp(from, 0.0f, 1.0f);
    to = std::clamp(to, 0.0f, 1.0f);
    if (pts.size() < 2 || to <= from)
        return out;
    const float total = polylineLength(pts);
    const float a = from * total;
    const float b = to * total;
    float at = 0.0f;
    for (size_t i = 1; i < pts.size(); ++i) {
        const Point p0 = pts[i - 1];
        const Point p1 = pts[i];
        const float len = std::hypot(p1.x - p0.x, p1.y - p0.y);
        const float s0 = at;
        const float s1 = at + len;
        at = s1;
        if (s1 < a || s0 > b || len <= 0.0f)
            continue;
        const auto lerpAt = [&](float s) {
            const float t = std::clamp((s - s0) / len, 0.0f, 1.0f);
            return Point{p0.x + (p1.x - p0.x) * t, p0.y + (p1.y - p0.y) * t};
        };
        if (out.empty())
            out.push_back(lerpAt(std::max(a, s0)));
        out.push_back(lerpAt(std::min(b, s1)));
    }
    return out;
}

/// CSS cubic-bezier(x1, y1, x2, y2) at progress @p t (0..1).
inline float cubicBezier(float x1, float y1, float x2, float y2, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const auto bez = [](float p1, float p2, float s) {
        const float u = 1.0f - s;
        return 3.0f * u * u * s * p1 + 3.0f * u * s * s * p2 + s * s * s;
    };
    float lo = 0.0f, hi = 1.0f, s = t;
    for (int i = 0; i < 40; ++i) { // x(s) is monotonic for 0 <= x1, x2 <= 1: bisect for x(s) = t
        s = 0.5f * (lo + hi);
        if (bez(x1, x2, s) < t)
            lo = s;
        else
            hi = s;
    }
    return bez(y1, y2, 0.5f * (lo + hi));
}

struct Key {
    float at;    // 0..1 of the loop
    float value;
};
struct Ease {
    float x1, y1, x2, y2;
};
inline constexpr Ease kEaseDraw{0.65f, 0.0f, 0.35f, 1.0f};   // outline
inline constexpr Ease kEaseInOut{0.42f, 0.0f, 0.58f, 1.0f};  // fill, settle
inline constexpr Ease kEaseShard{0.22f, 0.8f, 0.3f, 1.0f};   // shard
inline constexpr Ease kLinear{0.0f, 0.0f, 1.0f, 1.0f};       // cut light

/// A CSS-style keyframe track: holds the first/last value outside its keys, eases each segment.
template <size_t N>
inline float track(const Key (&keys)[N], float t, Ease e) {
    if (t <= keys[0].at)
        return keys[0].value;
    for (size_t i = 1; i < N; ++i) {
        if (t <= keys[i].at) {
            const float span = keys[i].at - keys[i - 1].at;
            const float local = span > 0.0f ? (t - keys[i - 1].at) / span : 1.0f;
            return keys[i - 1].value + (keys[i].value - keys[i - 1].value) * cubicBezier(e.x1, e.y1, e.x2, e.y2, local);
        }
    }
    return keys[N - 1].value;
}

/// Everything the painter needs for one moment of the loop.
struct Frame {
    float outlineDrawn{0.0f};   ///< share of the outline drawn, from its start
    float outlineOpacity{0.0f};
    float fillOpacity{0.0f};
    float shardOpacity{0.0f};
    float shardOffset{0.0f};    ///< shard displacement down-right, in mark units (both axes)
    float cutFrom{0.0f};        ///< the light's span along the cut, 0..1
    float cutTo{0.0f};
    float cutOpacity{0.0f};
    float scale{1.0f};          ///< the settle, about the mark's centre
};

/// The frame @p seconds into the animation. @p reducedMotion shows the finished mark, still.
inline Frame frameAt(double seconds, bool reducedMotion = false) {
    Frame f;
    if (reducedMotion) {
        f.fillOpacity = 1.0f;
        f.shardOpacity = 1.0f;
        return f;
    }
    const float t = static_cast<float>(std::fmod(std::max(0.0, seconds), static_cast<double>(kLoopSeconds)) / kLoopSeconds);

    static constexpr Key outlineDash[] = {{0.0f, 1.0f}, {0.25f, 0.0f}, {1.0f, 1.0f}};
    static constexpr Key outlineOp[] = {{0.0f, 1.0f}, {0.25f, 1.0f}, {0.31f, 0.12f}, {0.76f, 0.12f}, {0.90f, 0.0f}};
    static constexpr Key fillOp[] = {{0.19f, 0.0f}, {0.31f, 1.0f}, {0.76f, 1.0f}, {0.90f, 0.0f}};
    static constexpr Key shardOp[] = {{0.34f, 0.0f}, {0.50f, 1.0f}, {0.76f, 1.0f}, {0.90f, 0.0f}};
    static constexpr Key shardMove[] = {{0.34f, 120.0f}, {0.50f, 0.0f}};
    static constexpr Key cutOp[] = {{0.28f, 0.0f}, {0.30f, 1.0f}, {0.46f, 1.0f}, {0.55f, 0.0f}};
    static constexpr Key cutDash[] = {{0.28f, kCutWindow}, {0.30f, kCutWindow}, {0.46f, kCutWindow - 1.0f}};
    static constexpr Key settle[] = {{0.30f, 1.0f}, {0.80f, 1.03f}};

    f.outlineDrawn = 1.0f - track(outlineDash, t, kEaseDraw);
    f.outlineOpacity = track(outlineOp, t, kEaseDraw);
    f.fillOpacity = track(fillOp, t, kEaseInOut);
    f.shardOpacity = track(shardOp, t, kEaseShard);
    f.shardOffset = track(shardMove, t, kEaseShard);
    f.cutOpacity = track(cutOp, t, kLinear);
    const float dashOffset = track(cutDash, t, kLinear); // the light covers [-offset, -offset + window]
    f.cutFrom = std::clamp(-dashOffset, 0.0f, 1.0f);
    f.cutTo = std::clamp(-dashOffset + kCutWindow, 0.0f, 1.0f);
    f.scale = track(settle, t, kEaseInOut);
    return f;
}

/// About: the loop played @p times, then the finished mark, still. The last time round the fill stays instead of fading.
inline Frame playThenRest(double seconds, int times) {
    const double last = (times - 1) * static_cast<double>(kLoopSeconds);
    const double hold = last + 0.9 * kLoopSeconds; // by here the outline has gone and the settle is done
    Frame f = frameAt(std::min(seconds, hold));
    if (seconds >= last + 0.76 * kLoopSeconds) f.fillOpacity = f.shardOpacity = 1.0f;
    return f;
}
inline bool resting(double seconds, int times) { return seconds >= (times - 0.1) * static_cast<double>(kLoopSeconds); }

/// How much of the overlay shows @p seconds after a load starts: nothing for a load that finishes almost at
/// once (no flash on a small project), then a short fade in.
inline float overlayVisibility(double seconds) {
    constexpr double kDelay = 0.12;
    constexpr double kFade = 0.15;
    if (seconds <= kDelay)
        return 0.0f;
    return static_cast<float>(std::min(1.0, (seconds - kDelay) / kFade));
}

/// "3 of 18 audio files", or "" before the count is known.
inline std::string progressLine(size_t done, size_t total) {
    if (total == 0)
        return {};
    return std::to_string(std::min(done, total)) + " of " + std::to_string(total) +
           (total == 1 ? " audio file" : " audio files");
}

} // namespace ProjectLoadingMark
} // namespace Aestra
