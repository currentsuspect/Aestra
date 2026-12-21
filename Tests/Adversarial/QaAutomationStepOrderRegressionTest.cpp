// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// QA campaign finding QA-016 (Dec 2026): automation points that share a beat (a vertical step) swap order on
// every load, so each save+load flips the step and changes the automation's shape. AutomationCurve::addPoint
// inserts a new point BEFORE existing points at the same beat (the loader adds points in file order), and
// sortPoints() uses an unstable std::sort.
//
// Expected: points at the same beat keep the order they were added in, and a project round-trips unchanged.

#include "Core/AutomationCurve.h"

#include <iostream>

using Aestra::Audio::AutomationCurve;

namespace {
int g_failures = 0;
void check(bool cond, const char* what) {
    std::cout << (cond ? "  ok   " : "  FAIL ") << what << "\n";
    if (!cond) ++g_failures;
}
} // namespace

int main() {
    // A flat line at 0.2 that steps up to 0.9 at beat 4, added in time order (as the loader does).
    AutomationCurve curve;
    curve.addPoint(0.0, 0.2f, 24000.0);
    curve.addPoint(4.0, 0.2f, 24000.0);
    curve.addPoint(4.0, 0.9f, 24000.0);
    curve.addPoint(8.0, 0.9f, 24000.0);
    const auto& p = curve.getPoints();
    check(p.size() == 4, "four points kept");
    if (p.size() == 4) {
        std::cout << "    order at beat 4: " << p[1].value << ", " << p[2].value << "\n";
        check(p[1].value == 0.2f && p[2].value == 0.9f, "addPoint keeps same-beat points in insertion order (0.2 then 0.9)");
    }

    // sortPoints() must not reorder points that share a beat either.
    curve.sortPoints();
    if (p.size() == 4)
        check(p[1].value == 0.2f && p[2].value == 0.9f, "sortPoints keeps same-beat points in order");

    std::cout << (g_failures ? "FAILED\n" : "PASSED\n");
    return g_failures ? 1 : 0;
}
