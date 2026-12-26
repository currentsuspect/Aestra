// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// KnobPassTest — SPEC-033 KA-2: recording a knob changes its curve only where the knob was held.
#include "Models/KnobPass.h"

#include <cmath>
#include <iostream>
#include <random>
#include <string>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  PASS " : "  FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}
AutomationCurve curveOf(std::initializer_list<AutomationPoint> points) {
    AutomationCurve curve("Gain", AutomationTarget::Custom);
    for (const auto& p : points) curve.addPoint(p.beat, p.value, 24000.0, p.curve);
    return curve;
}
AutomationPoint pt(double beat, float value, float bend = 0.0f) {
    AutomationPoint p;
    p.beat = beat;
    p.value = value;
    p.curve = bend;
    return p;
}
/// A hold from @p from to @p to, 60 frames a second at 120 BPM, along @p value.
template <typename F> KnobPass held(double from, double to, F value) {
    KnobPass pass;
    for (double b = from; b < to; b += 1.0 / 30.0) pass.at(b, value(b));
    pass.at(to, value(to));
    return pass;
}
double furthest(const AutomationCurve& a, const AutomationCurve& b, double from, double to) {
    double worst = 0.0;
    for (double beat = from; beat < to; beat += 0.003)
        worst = std::max(worst, static_cast<double>(std::fabs(a.getValueAtBeat(beat) - b.getValueAtBeat(beat))));
    return worst;
}
bool ordered(const AutomationCurve& c) {
    for (size_t i = 1; i < c.points.size(); ++i)
        if (c.points[i].beat < c.points[i - 1].beat) return false;
    return true;
}
} // namespace

int main() {
    const auto wave = [](double b) { return static_cast<float>(0.5 + 0.4 * std::sin(b * 2.0)); };

    std::cout << "a hold in the middle of a bent curve\n";
    {
        const auto old = curveOf({pt(0, 0.1f, 0.8f), pt(8, 0.9f, -0.6f), pt(16, 0.2f)});
        const auto now = held(3.0, 6.0, wave).writtenInto(old, 0.5f);
        std::cout << "    outside: " << std::max(furthest(old, now, 0.0, 3.0), furthest(old, now, 6.0, 20.0)) << ", points: " << now.points.size() << "\n";
        check(furthest(old, now, 0.0, 3.0) < 1e-5 && furthest(old, now, 6.0, 20.0) < 1e-5, "nothing changes before or after it");
        double worst = 0.0;
        for (double b = 3.0; b < 6.0; b += 0.01) worst = std::max(worst, static_cast<double>(std::fabs(now.getValueAtBeat(b) - wave(b))));
        check(worst < 0.015, "inside, the curve is the knob's movement");
        check(now.points.size() < 25 && ordered(now), "in a few points, not one per frame (90)");
    }

    std::cout << "no curve yet\n";
    {
        const auto now = held(4.0, 6.0, wave).writtenInto(curveOf({}), 0.3f);
        check(std::fabs(now.getValueAtBeat(0.0) - 0.3f) < 1e-6 && std::fabs(now.getValueAtBeat(3.99) - 0.3f) < 1e-6 &&
                  std::fabs(now.getValueAtBeat(6.01) - 0.3f) < 1e-6, "before and after, the knob is where it stood");
        check(std::fabs(now.getValueAtBeat(5.0) - wave(5.0)) < 0.015, "between, it moves");
    }

    std::cout << "held still\n";
    {
        const auto old = curveOf({pt(0, 0.0f), pt(8, 1.0f)});
        const auto now = held(2.0, 4.0, [](double) { return 0.7f; }).writtenInto(old, 0.5f);
        check(std::fabs(now.getValueAtBeat(3.0) - 0.7f) < 1e-6 && furthest(old, now, 4.0, 8.0) < 1e-6, "it holds the value, then the old curve carries on");
        check(now.points.size() == 6, "in six points");
    }

    std::cout << "a loop comes round\n";
    {
        const auto old = curveOf({pt(0, 0.5f)});
        KnobPass pass;
        for (double b = 6.0; b <= 8.0; b += 0.1) pass.at(b, 0.9f);
        for (double b = 0.0; b <= 1.0; b += 0.1) pass.at(b, 0.1f);
        const auto now = pass.writtenInto(old, 0.5f);
        check(std::fabs(now.getValueAtBeat(7.0) - 0.9f) < 1e-6 && std::fabs(now.getValueAtBeat(0.5) - 0.1f) < 1e-6 &&
                  std::fabs(now.getValueAtBeat(3.0) - 0.5f) < 1e-6, "both ends of the loop are written, the middle is not");
    }

    std::cout << "a tap\n";
    {
        const auto old = curveOf({pt(0, 0.2f), pt(4, 0.8f)});
        KnobPass pass;
        pass.at(2.0, 0.9f);
        check(automationCurvesEqual({old}, {pass.writtenInto(old, 0.5f)}), "shorter than a frame changes nothing");
    }

    std::cout << "two thousand random holds\n";
    {
        std::mt19937 rng(33);
        std::uniform_real_distribution<double> unit(0.0, 1.0);
        double worst = 0.0;
        bool inOrder = true;
        for (int n = 0; n < 2000; ++n) {
            AutomationCurve old = curveOf({});
            double beat = 0.0;
            for (int i = 0, count = static_cast<int>(unit(rng) * 6); i < count; ++i) {
                old.addPoint(beat, static_cast<float>(unit(rng)), 24000.0, static_cast<float>(unit(rng) * 2.0 - 1.0));
                if (unit(rng) > 0.2) beat += std::floor(unit(rng) * 4.0) + 0.5; // else a step: two points on one beat
            }
            // On the grid half the time, so holds begin and end exactly on points and steps.
            const bool grid = unit(rng) < 0.5;
            double from = unit(rng) * 10.0, to = from + 0.2 + unit(rng) * 4.0;
            if (grid) from = std::floor(from * 2.0) / 2.0, to = from + 0.5 + std::floor(unit(rng) * 6.0) / 2.0;
            const auto now = held(from, to, wave).writtenInto(old, 0.4f);
            const auto was = old.points.empty() ? curveOf({pt(0, 0.4f)}) : old;
            worst = std::max({worst, furthest(was, now, 0.0, from), furthest(was, now, to + 1e-9, 16.0)});
            inOrder = inOrder && ordered(now);
        }
        std::cout << "    furthest anything moved outside a hold: " << worst << "\n";
        check(worst < 1e-5 && inOrder, "never touch what is outside it");
    }

    std::cout << (g_failures ? "[FAIL] KnobPassTest\n" : "[PASS] KnobPassTest\n");
    return g_failures ? 1 : 0;
}
