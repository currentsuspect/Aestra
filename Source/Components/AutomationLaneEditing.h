// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Core/AutomationCurve.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

/// A point at beat 0 sits on the lane's left edge, so its left half is over the row header. A press this close to the
/// edge (still in the header strip) belongs to the lane's points, not the header, so the first point can be picked up.
constexpr float kAutomationEdgeSlop = 6.0f;

/// What the row header's level readout shows. With exactly ONE node selected on the edited curve it is that node's
/// level: the click means "where is this one", usually to compare it with its neighbour, and it follows the node live
/// while it is dragged. With none, or several, it is the level at the playhead, as before. @p isNode tells the header
/// to mark the number as a node's (a small square, like the node itself).
struct AutomationHeaderReadout {
    double value{0.0};
    bool isNode{false};
    /// For a node: how far it sits from its neighbour, e.g. "+3.2 dB vs prev"; "vs next" for the first node; empty when it
    /// is the only node. The reason for clicking a node is usually to compare it with the one next to it.
    std::string delta;
};
inline std::string automationDeltaLabel(AutomationTarget target, double value, double neighbour); // below
inline AutomationHeaderReadout automationHeaderReadout(const AutomationCurve* curve, double defaultValue,
                                                       double playheadBeat) {
    if (!curve || curve->getPoints().empty()) return {defaultValue, false};
    const auto& points = curve->getPoints();
    size_t onlyIndex = 0;
    int selected = 0;
    for (size_t i = 0; i < points.size(); ++i) {
        if (!points[i].selected) continue;
        onlyIndex = i;
        ++selected;
    }
    if (selected == 1) {
        AutomationHeaderReadout readout{points[onlyIndex].value, true, {}};
        if (points.size() > 1) {
            const bool hasPrevious = onlyIndex > 0;
            const AutomationPoint& neighbour = points[hasPrevious ? onlyIndex - 1 : onlyIndex + 1];
            readout.delta = automationDeltaLabel(curve->getAutomationTarget(), readout.value, neighbour.value) +
                            (hasPrevious ? " vs prev" : " vs next");
        }
        return readout;
    }
    return {curve->getValueAtBeat(playheadBeat), false, {}};
}

/// The part of a curve segment, from screen x1 to x2, that lies inside the lane [left, right], as a range of t (0 at x1,
/// 1 at x2) along it; empty when none does. x grows linearly with t, so the curve is only ever sampled where it will be
/// seen: sampling the whole segment and dropping what lies outside left too few samples when zoomed in, and not
/// clipping drew it across the track header when a segment began off-screen to the left.
struct SegmentSpan {
    float t0{0.0f};
    float t1{1.0f};
    bool empty() const { return t1 <= t0; }
};
inline SegmentSpan visibleSegmentSpan(float x1, float x2, float left, float right) {
    SegmentSpan span;
    if (x2 > x1) {
        span.t0 = std::clamp((left - x1) / (x2 - x1), 0.0f, 1.0f);
        span.t1 = std::clamp((right - x1) / (x2 - x1), 0.0f, 1.0f);
    } else if (x1 < left || x1 > right) {
        span.t1 = span.t0; // a zero-length segment outside the lane
    }
    return span;
}

/// Where the level held before the first point and after the last is drawn, inside the lane [left, right]. Either is
/// empty (from >= to) when none of it shows. Without the clamp a last point scrolled off to the left drew its level
/// across the track's name and buttons (owner, 22 Dec 2026).
struct HeldLevel {
    float from{0.0f};
    float to{0.0f};
    bool empty() const { return from >= to; }
};
inline HeldLevel heldBefore(float firstX, float left, float right) { return {left, std::min(firstX, right)}; }
inline HeldLevel heldAfter(float lastX, float left, float right) { return {std::max(lastX, left), right}; }

/**
 * @brief How an automation lane reads and draws its curves (V8-A2).
 *
 * A lane holds several curves (Volume, Pan, plugin parameters) and edits one at
 * a time: the curve for its edited target. Pure functions, so the lane's
 * gesture code and the tests share one definition.
 */

/// The value span a target's curve covers. The engine applies Pan on -1…+1, so a
/// Pan curve is drawn and edited on that span; everything else is 0…1.
struct AutomationValueRange {
    double min = 0.0;
    double max = 1.0;
};

inline AutomationValueRange automationValueRange(AutomationTarget target) {
    return target == AutomationTarget::Pan ? AutomationValueRange{-1.0, 1.0} : AutomationValueRange{0.0, 1.0};
}

/// Value at a height in the lane: @p fraction 0 is the bottom edge, 1 the top.
inline double automationValueAtHeight(AutomationTarget target, double fraction) {
    const auto r = automationValueRange(target);
    return r.min + std::clamp(fraction, 0.0, 1.0) * (r.max - r.min);
}

/// Height in the lane (0 bottom, 1 top) where @p value is drawn.
inline double automationHeightOfValue(AutomationTarget target, double value) {
    const auto r = automationValueRange(target);
    return std::clamp((value - r.min) / (r.max - r.min), 0.0, 1.0);
}

/// Room kept above the highest and below the lowest value of an automation row, so a point at either end is drawn whole.
inline constexpr float kAutomationRowPad = 7.0f;
inline float automationRowPad(float height) { return std::min(kAutomationRowPad, height * 0.25f); }

/// Screen y of @p value in a row at @p top. Drawing, hit-testing and the marquee all read this.
inline float automationYOfValue(AutomationTarget target, double value, float top, float height) {
    const float pad = automationRowPad(height);
    return top + pad + (1.0f - static_cast<float>(automationHeightOfValue(target, value))) * (height - 2.0f * pad);
}

/// Its inverse: the height fraction (0 bottom, 1 top) under a pointer at @p y.
inline double automationFractionAtY(float y, float top, float height) {
    const double pad = automationRowPad(height);
    return height <= 0.0f ? 0.0 : 1.0 - std::clamp((static_cast<double>(y) - top - pad) / (height - 2.0 * pad), 0.0, 1.0);
}

/// Index of the lane's curve for @p target, or -1 when it has none.
inline int automationCurveIndexFor(const std::vector<AutomationCurve>& curves, AutomationTarget target) {
    for (size_t i = 0; i < curves.size(); ++i) {
        if (curves[i].getAutomationTarget() == target) return static_cast<int>(i);
    }
    return -1;
}

/// A new, neutral curve for @p target: unity volume, centre pan.
inline AutomationCurve makeAutomationCurve(AutomationTarget target) {
    AutomationCurve curve(target == AutomationTarget::Pan ? "Pan" : "Volume", target);
    curve.setDefaultValue(target == AutomationTarget::Pan ? 0.0f : 1.0f);
    return curve;
}

/// A point under the pointer: which curve, which point. -1/-1 for none.
struct AutomationPointHit {
    int curve = -1;
    int point = -1;
    bool found() const { return curve >= 0 && point >= 0; }
};

/**
 * @brief The point within @p radius of (x, y), the edited curve's points first.
 *
 * Every visible curve is reachable, so a lane with Volume and Pan can have
 * either edited: a press on another curve's point is how that curve becomes the
 * edited one. @p screenOf maps (curveIndex, point) to its screen position.
 */
template <typename ScreenOf>
AutomationPointHit hitAutomationPoint(const std::vector<AutomationCurve>& curves, int editedCurve, float x, float y,
                                      float radius, ScreenOf screenOf) {
    auto search = [&](int c) -> AutomationPointHit {
        if (c < 0 || c >= static_cast<int>(curves.size()) || !curves[static_cast<size_t>(c)].isVisible()) return {};
        const auto& points = curves[static_cast<size_t>(c)].getPoints();
        for (int i = 0; i < static_cast<int>(points.size()); ++i) {
            const auto [px, py] = screenOf(c, points[static_cast<size_t>(i)]);
            if (std::hypot(px - x, py - y) < radius) return {c, i};
        }
        return {};
    };
    if (const auto hit = search(editedCurve); hit.found()) return hit;
    for (int c = 0; c < static_cast<int>(curves.size()); ++c) {
        if (c == editedCurve) continue;
        if (const auto hit = search(c); hit.found()) return hit;
    }
    return {};
}

/**
 * @brief V8-A4: a press selects a point. Without @p extend it becomes the only
 * selected point on the lane (every curve); with it (Shift) it toggles.
 * Selection is UI state: undo comparison and the project file ignore it.
 */
inline void selectAutomationPoint(std::vector<AutomationCurve>& curves, int curve, int point, bool extend) {
    if (curve < 0 || curve >= static_cast<int>(curves.size())) return;
    auto& points = curves[static_cast<size_t>(curve)].getPoints();
    if (point < 0 || point >= static_cast<int>(points.size())) return;
    const bool wasSelected = points[static_cast<size_t>(point)].selected;
    if (!extend) {
        for (auto& c : curves) {
            for (auto& p : c.getPoints()) p.selected = false;
        }
    }
    points[static_cast<size_t>(point)].selected = extend ? !wasSelected : true;
}

/// Number of selected points on the lane, every curve.
inline int selectedAutomationPointCount(const std::vector<AutomationCurve>& curves) {
    int n = 0;
    for (const auto& c : curves) {
        for (const auto& p : c.getPoints()) n += p.selected ? 1 : 0;
    }
    return n;
}

/// Drawn point radii: a selected point is larger, so selection reads at a glance.
inline constexpr float kAutomationPointRadius = 3.0f;
inline constexpr float kAutomationSelectedPointRadius = 4.5f;

/// Tension presets for the point menu (Prompt 1 A). Straight is linear (0).
/// Smooth is 0.5: the value the lane's own add-point path originally called
/// "smooth" before V8-A6 made new points linear, and the gentle early bend
/// automationTensionShape gives it. Tension lives on AutomationPoint::curve.
inline constexpr float kAutomationStraightTension = 0.0f;
inline constexpr float kAutomationSmoothTension = 0.5f;

/// A marquee box in ONE curve's beat/value domain (Prompt 1 C). The caller
/// converts the screen rectangle per curve, because Pan and Volume read the
/// same lane height on different ranges. Corners are normalized on creation.
struct AutomationMarqueeRect {
    double beatMin{0.0};
    double beatMax{0.0};
    double valueMin{0.0};
    double valueMax{0.0};
};

inline AutomationMarqueeRect makeAutomationMarqueeRect(double beatA, double valueA, double beatB, double valueB) {
    return {std::min(beatA, beatB), std::max(beatA, beatB), std::min(valueA, valueB), std::max(valueA, valueB)};
}

/// Inclusive on every edge: a point cornered exactly by the box is inside it.
/// The epsilon covers float point values read as doubles (0.6f is 0.60000002…).
inline bool automationPointInMarquee(const AutomationPoint& point, const AutomationMarqueeRect& rect) {
    constexpr double eps = 1e-6;
    const double value = static_cast<double>(point.value);
    return point.beat >= rect.beatMin - eps && point.beat <= rect.beatMax + eps &&
           value >= rect.valueMin - eps && value <= rect.valueMax + eps;
}

/// Selects the curve's points inside @p rect. Without @p extend the curve's
/// selection is replaced first (a plain Ctrl+drag, as in the piano roll);
/// with it (Ctrl+Shift+drag) the inside points are added. Returns how many
/// points are selected on the curve afterwards.
inline int selectAutomationPointsInMarquee(AutomationCurve& curve, const AutomationMarqueeRect& rect, bool extend) {
    if (!extend) {
        for (auto& p : curve.getPoints()) p.selected = false;
    }
    int selected = 0;
    for (auto& p : curve.getPoints()) {
        if (automationPointInMarquee(p, rect)) p.selected = true;
        selected += p.selected ? 1 : 0;
    }
    return selected;
}

/// Removes selected points. @p curve < 0 removes them on every curve of the
/// lane (the Delete key's scope); a curve index scopes it to that curve (the
/// point menu's scope is the selection, so callers pass -1 there too).
/// Returns how many points were removed. Selection is the caller's undo
/// concern: this only mutates the model, the snapshot push makes it one step.
inline int deleteSelectedAutomationPoints(std::vector<AutomationCurve>& curves, int curve) {
    const auto eraseSelected = [](AutomationCurve& target) {
        auto& points = target.getPoints();
        const size_t before = points.size();
        points.erase(std::remove_if(points.begin(), points.end(),
                                    [](const AutomationPoint& p) { return p.selected; }),
                     points.end());
        return static_cast<int>(before - points.size());
    };
    if (curve >= 0) {
        if (curve >= static_cast<int>(curves.size())) return 0;
        return eraseSelected(curves[static_cast<size_t>(curve)]);
    }
    int removed = 0;
    for (auto& c : curves) removed += eraseSelected(c);
    return removed;
}

/// Every point on the curve selected (the point menu's "Select All Points").
inline void selectAllAutomationPoints(AutomationCurve& curve) {
    for (auto& p : curve.getPoints()) p.selected = true;
}

/// Clears the point selection on every curve of the lane (Escape, Prompt 1 H).
inline void clearAutomationPointSelection(std::vector<AutomationCurve>& curves) {
    for (auto& c : curves) {
        for (auto& p : c.getPoints()) p.selected = false;
    }
}

/// Sets the tension (AutomationPoint::curve) of the curve's selected points,
/// clamped to the shape's own [-1, 1]. Unselected points keep their tension.
inline void setSelectedAutomationTension(AutomationCurve& curve, float tension) {
    const float clamped = std::clamp(tension, -1.0f, 1.0f);
    for (auto& p : curve.getPoints())
        if (p.selected) p.curve = clamped;
}

/// Moves every selected point by the same delta (Prompt 1 D: dragging one
/// selected point drags the selection together, keeping offsets), and
/// returns the delta actually applied after clamping. The beat delta is
/// clamped as ONE value so offsets cannot compress: the selection may touch
/// but never cross the nearest unselected neighbours outside its span, nor
/// beat 0. The value delta is clamped the same way against the curve's
/// range. Points stay sorted by beat.
inline std::pair<double, float> moveSelectedAutomationPointsBy(AutomationCurve& curve, double beatDelta,
                                                               float valueDelta) {
    auto& points = curve.getPoints();
    double firstBeat = 0.0, lastBeat = 0.0;
    float minValue = 0.0f, maxValue = 0.0f;
    bool any = false;
    for (const auto& p : points) {
        if (!p.selected) continue;
        if (!any) {
            firstBeat = lastBeat = p.beat;
            minValue = maxValue = p.value;
            any = true;
        }
        firstBeat = std::min(firstBeat, p.beat);
        lastBeat = std::max(lastBeat, p.beat);
        minValue = std::min(minValue, p.value);
        maxValue = std::max(maxValue, p.value);
    }
    if (!any) return {0.0, 0.0f};

    double previousBeat = -std::numeric_limits<double>::infinity();
    double nextBeat = std::numeric_limits<double>::infinity();
    for (const auto& p : points) {
        if (p.selected) continue;
        // Equality included: a group already touching its neighbour must stay
        // clamped there on the next move, not slip past it (CR round 1).
        if (p.beat <= firstBeat) previousBeat = std::max(previousBeat, p.beat);
        if (p.beat >= lastBeat) nextBeat = std::min(nextBeat, p.beat);
    }

    double beatLo = -firstBeat; // never before beat 0
    if (std::isfinite(previousBeat)) beatLo = std::max(beatLo, previousBeat - firstBeat);
    const double beatHi = std::isfinite(nextBeat) ? nextBeat - lastBeat : std::numeric_limits<double>::infinity();
    const double appliedBeat = std::clamp(beatDelta, beatLo, beatHi);

    const AutomationValueRange range = automationValueRange(curve.getAutomationTarget());
    const float appliedValue = static_cast<float>(std::clamp(static_cast<double>(valueDelta),
                                                             range.min - static_cast<double>(minValue),
                                                             range.max - static_cast<double>(maxValue)));

    for (auto& p : points) {
        if (!p.selected) continue;
        p.beat += appliedBeat;
        p.value += appliedValue;
    }
    curve.sortPoints();
    return {appliedBeat, appliedValue};
}

/// The parameter an automation lane's header names (V82-T1).
inline std::string automationTargetLabel(AutomationTarget target) {
    switch (target) {
        case AutomationTarget::Volume: return "Volume";
        case AutomationTarget::Pan: return "Pan";
        default: return "Parameter";
    }
}

/// A value as the lane header shows it at the playhead: volume (a gain, unity at 1) in dB with one decimal and
/// "-∞ dB" at silence, as the mixer writes it; pan as "C", or "L 40" / "R 25" in percent of full.
inline std::string automationValueLabel(AutomationTarget target, double value) {
    char text[32];
    if (target == AutomationTarget::Pan) {
        const int percent = static_cast<int>(std::lround(std::clamp(value, -1.0, 1.0) * 100.0));
        if (percent == 0) return "C";
        std::snprintf(text, sizeof(text), "%c %d", percent < 0 ? 'L' : 'R', std::abs(percent));
        return text;
    }
    if (target != AutomationTarget::Volume) {
        std::snprintf(text, sizeof(text), "%.0f%%", std::clamp(value, 0.0, 1.0) * 100.0);
        return text;
    }
    if (!(value > 1.0e-5)) return "-\xE2\x88\x9E dB"; // -∞ in UTF-8
    const double db = 20.0 * std::log10(value);
    std::snprintf(text, sizeof(text), "%.1f dB", std::abs(db) < 0.05 ? 0.0 : db);
    return text;
}

/// How far a node sits from its neighbour, signed, in the unit the lane reads in: volume in dB ("+3.2 dB"), pan in percent
/// points of full ("+25"), anything else in percent. Silence has no dB, so a node above silence is "+\xE2\x88\x9E dB" and one
/// that is silent against a sounding neighbour is "-\xE2\x88\x9E dB". Without a suffix: the caller says which neighbour.
inline std::string automationDeltaLabel(AutomationTarget target, double value, double neighbour) {
    char text[32];
    if (target == AutomationTarget::Pan) {
        const int points = static_cast<int>(std::lround((std::clamp(value, -1.0, 1.0) - std::clamp(neighbour, -1.0, 1.0)) * 100.0));
        std::snprintf(text, sizeof(text), "%+d", points);
        return points == 0 ? "0" : text;
    }
    if (target != AutomationTarget::Volume) {
        const double points = (std::clamp(value, 0.0, 1.0) - std::clamp(neighbour, 0.0, 1.0)) * 100.0;
        std::snprintf(text, sizeof(text), "%+.0f%%", points);
        return std::fabs(points) < 0.5 ? "0%" : text;
    }
    const bool silent = !(value > 1.0e-5);
    const bool neighbourSilent = !(neighbour > 1.0e-5);
    if (silent && neighbourSilent) return "0.0 dB";
    if (neighbourSilent) return "+\xE2\x88\x9E dB";
    if (silent) return "-\xE2\x88\x9E dB";
    const double db = 20.0 * std::log10(value / neighbour);
    if (std::fabs(db) < 0.05) return "0.0 dB";
    std::snprintf(text, sizeof(text), "%+.1f dB", db);
    return text;
}

} // namespace Audio
} // namespace Aestra
