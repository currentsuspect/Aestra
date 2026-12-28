// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "TrackManagerUIMath.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <string>

namespace {

int g_failures = 0;

void check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "[FAIL] " << what << '\n';
        ++g_failures;
    }
}

void expectNear(double got, double wanted, double tolerance, const std::string& what) {
    if (std::abs(got - wanted) > tolerance) {
        std::cerr << "[FAIL] " << what << ": got " << got << ", wanted " << wanted << '\n';
        ++g_failures;
    }
}

using namespace Aestra::Audio;

} // namespace

int main() {
    // Callers name the coordinate basis by supplying its origin. The formula is
    // otherwise identical for component-, window-, and ruler-relative paths.
    expectNear(timelineGridStartX(0.0f, 236.0f), 241.0, 0.0001, "component-relative grid origin");
    expectNear(timelineGridStartX(80.0f, 236.0f), 321.0, 0.0001, "window-absolute grid origin");
    expectNear(timelineGridStartX(17.5f, 236.0f), 258.5, 0.0001, "ruler-relative grid origin");

    // Derived from the constant rather than restating it: the contract is that
    // the grid stops exactly one scrollbar gutter short of the basis edge, not
    // that the gutter is any particular width — the gutter width is shared with
    // the rest of the DAW and is expected to be retuned (spec 2 §2). The check
    // below keeps that derivation from passing vacuously if it ever hits zero.
    check(kTimelineScrollbarWidth > 0.0f, "scrollbar gutter must reserve real width");
    expectNear(timelineGridEndX(80.0f, 800.0f), 80.0 + 800.0 - kTimelineScrollbarWidth, 0.0001,
               "grid end excludes exactly one scrollbar gutter");
    // Time band = toolbar row (30) + minimap row (24) + loop lane, marker lane and ruler (63); the
    // minimap surface is cropped to start at the track-controls boundary.
    expectNear(timelineTrackAreaTopY(40.0f), 157.0, 0.0001, "track area follows shared vertical stack");

    // Beat conversion is deliberately unclamped: zoom anchoring and dragging
    // left of bar one must preserve negative intermediate values.
    expectNear(timelineGridOffsetToBeat(-50.0f, 10.0f, 20.0f), -2.0, 0.0001,
               "negative beat remains available to caller");
    expectNear(timelineGridOffsetToBeat(150.0f, 50.0f, 25.0f), 8.0, 0.0001, "scroll participates exactly once");

    for (double beat : {-8.0, 0.0, 1.25, 64.0}) {
        const float offset = timelineBeatToGridOffset(beat, 37.0f, 18.0f);
        expectNear(timelineGridOffsetToBeat(offset, 37.0f, 18.0f), beat, 0.0001, "beat/pixel conversion roundtrip");
    }

    const float infinity = std::numeric_limits<float>::infinity();
    // SPEC 3 §2.3: a track row ends where the grid does, at the scrollbar. Rows used to stop 5px
    // short while gridlines ran on, leaving a strip clips never painted into.
    expectNear(timelineTrackRowWidth(800.0f), timelineGridEndX(0.0f, 800.0f), 0.0001,
               "a track row spans the whole grid, up to the scrollbar");
    check(timelineTrackRowWidth(4.0f) == 0.0f, "a manager narrower than the scrollbar has no row");
    check(timelineGridOffsetToBeat(100.0f, 0.0f, 0.0f) == 0.0, "zero zoom has deterministic fallback");
    check(timelineGridOffsetToBeat(100.0f, 0.0f, -4.0f) == 0.0, "negative zoom has deterministic fallback");
    check(timelineGridOffsetToBeat(100.0f, 0.0f, infinity) == 0.0, "non-finite zoom has deterministic fallback");
    check(timelineBeatToGridOffset(8.0, 0.0f, infinity) == 0.0f, "inverse conversion shares invalid-zoom fallback");

    if (g_failures != 0) {
        std::cerr << "[FAIL] TimelineGeometryTest: " << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "[PASS] TimelineGeometryTest\n";
    return 0;
}
