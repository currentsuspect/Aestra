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
    check(MeterZones::meterZone(MeterLeds::ledFraction(lit(-12.0f) - 1, count)) == MeterZones::Zone::Green &&
              MeterZones::meterZone(MeterLeds::ledFraction(count - 1, count)) == MeterZones::Zone::Red,
          "a mix level is green and the top is red");
    std::cout << (failures ? "FAILED\n" : "OutputMeterLayoutTest: all passed\n");
    return failures ? 1 : 0;
}
