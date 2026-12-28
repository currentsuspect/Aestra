// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The transport's output meter: two equal rows of whole LEDs and a clip lamp, inside the well at any width, and the same
// level lighting the same share of LEDs as the mixer's meter.

#include "../../Source/Components/OutputMeterLayout.h"
#include "../../AestraUI/Widgets/MixerScale.h"

#include <iostream>
#include <string>

using namespace AestraUI;

int main() {
    int failures = 0;
    const auto check = [&](bool ok, const std::string& what) {
        if (!ok) { std::cout << "[FAIL] " << what << "\n"; ++failures; }
    };
    for (float w = 40.0f; w <= 220.0f; w += 1.0f) {
        const NUIRect b{1137.0f, 54.0f, w, 28.0f};
        const auto r = OutputMeter::layout(b);
        const std::string at = "width " + std::to_string(static_cast<int>(w)) + ": ";
        const int count = MeterLeds::ledCount(r.left.width);
        check(count > 0, at + "has LEDs");
        check(r.left.width == r.right.width && r.left.height == r.right.height && r.left.x == r.right.x, at + "the rows match");
        check(r.left.x >= b.x + 3.0f && r.leftLamp.right() <= b.right() - 3.0f, at + "stays inside the well");
        check(r.left.y - b.y == b.bottom() - r.right.bottom(), at + "is centred top to bottom");
        check(std::abs(OutputMeter::led(r.left, count - 1).right() - r.left.right()) < 1e-3f, at + "the last LED ends the row");
        check(std::abs(r.leftLamp.x - r.left.right() - OutputMeter::kLampGap) < 1e-3f, at + "the lamp follows by one gap");
    }
    const auto r = OutputMeter::layout({0.0f, 0.0f, 112.0f, 28.0f});
    const int count = MeterLeds::ledCount(r.left.width);
    const auto lit = [&](float db) { return MeterLeds::litCount(MixerScale::norm(db), count); };
    check(lit(-120.0f) == 0, "silence lights nothing");
    check(lit(6.0f) == count, "+6 dB lights the row");
    check(lit(-24.0f) < lit(-12.0f) && lit(-12.0f) < lit(-6.0f) && lit(-6.0f) < lit(0.0f), "each step of the mixer's scale adds LEDs");
    // Owner, 22 Dec 2026: "it straight clips from green to clip, no orange is visible". A normal loud mix: average -14, peaks -3.
    const auto solid = [&](float rmsDb, float peakDb, MeterZones::Zone zone) {
        int n = 0;
        for (int i = 0; i < count; ++i)
            n += OutputMeter::zoneOf(i, count) == zone && OutputMeter::inkAlpha(i, count, lit(rmsDb), lit(peakDb)) == 1.0f;
        return n;
    };
    using Zone = MeterZones::Zone;
    check(solid(-20.0f, -9.0f, Zone::Amber) == 0, "a comfortable mix stays green");
    check(solid(-14.0f, -3.0f, Zone::Amber) >= 1, "peaks at -3 dB light the orange, fully");
    check(solid(-14.0f, -0.3f, Zone::Amber) >= 3, "just under clipping, the orange is easy to see");
    check(solid(-14.0f, -0.3f, Zone::Red) == 0, "red means over 0 dB, never just under");
    check(solid(-3.0f, 4.0f, Zone::Red) >= 1, "over 0 dB lights the red");
    check(solid(-20.0f, -9.0f, Zone::Green) == lit(-20.0f), "in the green, solid is still the average level");
    std::cout << (failures ? "FAILED\n" : "OutputMeterLayoutTest: all passed\n");
    return failures ? 1 : 0;
}
