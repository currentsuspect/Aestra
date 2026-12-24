// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// KnobPass.h — SPEC-033 KA-2: what recording a knob writes into its curve. "Touch": the curve is replaced only where the
// knob was held, and letting go returns to what was there (founder, 2026-12-22). No UI, no engine: points in, points out.
#pragma once

#include "Core/AutomationCurve.h"
#include "Core/AutomationRegions.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

/// One hold of a knob: where it stood, beat by beat. A loop coming round starts another stretch.
class KnobPass {
public:
    struct Move {
        double beat;
        float value;
    };

    /// The knob stands at @p value at @p beat. Call it every frame while the knob is held, moved or not.
    void at(double beat, float value) {
        if (m_stretches.empty() || std::exchange(m_lifted, false) || beat < m_stretches.back().back().beat) m_stretches.push_back({});
        auto& stretch = m_stretches.back();
        if (!stretch.empty() && stretch.back().beat == beat) stretch.back().value = value;
        else stretch.push_back({beat, value});
    }
    /// The playhead was moved: what comes next is another stretch, and nothing is written between the two.
    void lift() { m_lifted = !m_stretches.empty(); }
    bool empty() const { return m_stretches.empty(); }

    /// @p curve with the pass written into it. @p rest is where the knob stood before: what an empty curve returns to.
    AutomationCurve writtenInto(AutomationCurve curve, float rest) const {
        for (const auto& stretch : m_stretches) write(curve, stretch, rest);
        return curve;
    }

    /// The fewest of @p moves that stay within @p tolerance of all of them when joined by straight lines.
    static std::vector<Move> thinned(const std::vector<Move>& moves, float tolerance = kTolerance) {
        if (moves.size() < 3) return moves;
        std::vector<bool> keep(moves.size(), false);
        keep.front() = keep.back() = true;
        std::vector<std::pair<size_t, size_t>> spans{{0, moves.size() - 1}};
        while (!spans.empty()) {
            const auto [a, b] = spans.back();
            spans.pop_back();
            double worst = tolerance;
            size_t at = a;
            for (size_t i = a + 1; i < b; ++i) {
                const double t = (moves[i].beat - moves[a].beat) / (moves[b].beat - moves[a].beat);
                const double off = std::fabs(moves[i].value - (moves[a].value + t * (moves[b].value - moves[a].value)));
                if (off > worst) worst = off, at = i;
            }
            if (at == a) continue;
            keep[at] = true;
            spans.push_back({a, at});
            spans.push_back({at, b});
        }
        std::vector<Move> out;
        for (size_t i = 0; i < moves.size(); ++i)
            if (keep[i]) out.push_back(moves[i]);
        return out;
    }

    static constexpr float kTolerance = 0.01f; ///< of the knob's travel: under a pixel in the lane

private:
    static AutomationPoint point(double beat, float value, float tension = 0.0f) {
        AutomationPoint p;
        p.beat = beat;
        p.value = value;
        p.curve = tension;
        return p;
    }

    /// Puts a point on the curve at @p beat without changing its shape. Part of an exponential bend is an exponential bend,
    /// weaker by the share of the segment it covers, so both halves are exact.
    static void cut(AutomationCurve& curve, double beat) {
        auto& points = curve.points;
        const float value = curve.getValueAtBeat(beat);
        size_t next = 0;
        while (next < points.size() && points[next].beat <= beat) ++next;
        if (next > 0 && points[next - 1].beat == beat) return;
        float right = 0.0f;
        if (next > 0 && next < points.size()) {
            auto& left = points[next - 1];
            const auto share = static_cast<float>((beat - left.beat) / (points[next].beat - left.beat));
            const float bend = std::clamp(left.curve, -1.0f, 1.0f);
            left.curve = bend * share;
            right = bend * (1.0f - share);
        }
        points.insert(points.begin() + static_cast<std::ptrdiff_t>(next), point(beat, value, right));
    }

    static void write(AutomationCurve& curve, const std::vector<Move>& moves, float rest) {
        const double from = moves.front().beat, to = moves.back().beat;
        if (to <= from) return; // a touch shorter than a frame: nothing was heard
        if (curve.points.empty()) curve.points.push_back(point(from, rest));
        cut(curve, from);
        cut(curve, to);
        // Up to the hold: everything before it, and the first point on its beat (what the curve reached there). After it:
        // the last point on its beat, and everything later.
        auto& old = curve.points;
        auto first = std::find_if(old.begin(), old.end(), [&](const auto& p) { return p.beat >= from; });
        auto last = std::find_if(old.begin(), old.end(), [&](const auto& p) { return p.beat > to; }) - 1;
        std::vector<AutomationPoint> points(old.begin(), first + 1);
        points.back().curve = 0.0f;
        for (const auto& move : thinned(moves))
            if (move.beat != from || move.value != points.back().value) points.push_back(point(move.beat, move.value));
        if (points.back().value != last->value) points.push_back(*last);
        else points.back().curve = last->curve;
        points.insert(points.end(), last + 1, old.end());
        old = std::move(points);
        if (!curve.regions.empty()) AutomationRegions::retighten(curve);
    }

    std::vector<std::vector<Move>> m_stretches;
    bool m_lifted = false;
};

} // namespace Audio
} // namespace Aestra
