// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// A stroked polyline stays inside its own thickness at every corner. Owner, 2026-12-22: automation, fades and
// crossfades "look jagged and rough". The joins were mitres clamped at three times the thickness, so each automation
// point grew a spike.

#include "../../AestraUI/Graphics/PolylineStroke.h"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace AestraUI;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cout << "[FAIL] " << what << '\n';
        ++g_failures;
    }
}

float distanceToLine(const NUIPoint& p, const std::vector<NUIPoint>& line) {
    float best = 1.0e9f;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const float dx = line[i + 1].x - line[i].x, dy = line[i + 1].y - line[i].y;
        const float len2 = dx * dx + dy * dy;
        const float t = len2 > 0.0f ? std::fmin(1.0f, std::fmax(0.0f, ((p.x - line[i].x) * dx + (p.y - line[i].y) * dy) / len2)) : 0.0f;
        best = std::fmin(best, std::hypot(p.x - line[i].x - dx * t, p.y - line[i].y - dy * t));
    }
    return best;
}

std::vector<StrokeColumn> strokeOf(const std::vector<NUIPoint>& line, float thickness) {
    std::vector<StrokeColumn> out;
    buildPolylineStroke(line.data(), static_cast<int>(line.size()), strokeProfile(thickness), out);
    return out;
}

void testNoCornerGrowsASpike() {
    const std::vector<std::vector<NUIPoint>> lines = {
        {{0, 50}, {40, 5}, {80, 50}},                    // a peak
        {{0, 5}, {40, 50}, {80, 5}},                     // a valley: the other turn direction
        {{0, 50}, {40, 0}, {42, 50}, {90, 48}},          // almost straight back down
        {{0, 10}, {40, 10}, {40, 60}},                   // a step
        {{0, 0}, {30, 0}, {0, 0.5f}},                    // a hairpin
        {{0, 50}, {40, 5}, {40, 5}, {80, 50}, {80, 50}}, // points sampled twice, as segment ends are
    };
    for (size_t l = 0; l < lines.size(); ++l) {
        const StrokeProfile profile = strokeProfile(2.0f);
        for (const StrokeColumn& c : strokeOf(lines[l], 2.0f)) {
            for (const NUIPoint& p : {c.softLeft, c.coreLeft, c.coreRight, c.softRight}) {
                check(std::isfinite(p.x) && std::isfinite(p.y), "line " + std::to_string(l) + ": finite");
                // 2 % is the most a gentle mitre adds.
                check(distanceToLine(p, lines[l]) <= profile.radius() * 1.02f + 1.0e-3f,
                      "line " + std::to_string(l) + ": a vertex lies " + std::to_string(distanceToLine(p, lines[l])) +
                          " px off the line, radius " + std::to_string(profile.radius()));
            }
        }
    }
}

void testTheOutsideOfACornerIsRound() {
    // At a sharp peak the outer edge keeps its distance from the corner all the way round: no notch, no flat bevel.
    const std::vector<NUIPoint> peak = {{0, 50}, {40, 5}, {80, 50}};
    const float radius = strokeProfile(2.0f).radius();
    int onArc = 0;
    for (const StrokeColumn& c : strokeOf(peak, 2.0f))
        for (const NUIPoint& p : {c.softLeft, c.softRight})
            if (p.y < 5.0f && std::abs(std::hypot(p.x - 40.0f, p.y - 5.0f) - radius) < 1.0e-3f) ++onArc;
    check(onArc >= 4, "the peak is capped by an arc, got " + std::to_string(onArc) + " points on it");
}

void testAStraightLineStaysSimpleAndKeepsItsWeight() {
    const auto columns = strokeOf({{0, 10}, {50, 10}, {100, 10}}, 2.0f);
    check(columns.size() == 3, "no extra geometry on a straight run");
    for (const float thickness : {1.0f, 1.25f, 1.5f, 2.0f, 3.0f}) {
        const StrokeProfile p = strokeProfile(thickness);
        const float weight = 2.0f * p.core + p.feather;
        const float before = thickness + std::fmax(0.55f, thickness * 0.55f);
        check(std::abs(weight - before) < 1.0e-3f, "a " + std::to_string(thickness) + " px line keeps its weight");
        check(p.feather >= 1.0f, "its soft edge is a full pixel");
    }
}

void testDegenerateInput() {
    check(strokeOf({{5, 5}, {5, 5}, {5, 5}}, 2.0f).empty(), "a line with no length draws nothing");
    check(strokeOf({{5, 5}}, 2.0f).empty(), "one point draws nothing");
}

} // namespace

int main() {
    testNoCornerGrowsASpike();
    testTheOutsideOfACornerIsRound();
    testAStraightLineStaysSimpleAndKeepsItsWeight();
    testDegenerateInput();
    if (g_failures == 0) std::cout << "[PASS] PolylineStrokeTest\n";
    return g_failures == 0 ? 0 : 1;
}
