// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The transport bar's DSP load readout: percent of the callback budget, rising at once and falling slowly, with the
// amber and red thresholds a producer reads it by.

#include "Panels/DspLoadReadout.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using Aestra::DspLoadReadout;

int main() {
    // 2.9 ms of work in a 5.33 ms (256 @ 48 kHz) callback is 54 %.
    const float p = DspLoadReadout::percentOf(2'900'000, 5'333'333);
    assert(std::fabs(p - 54.4f) < 0.2f);
    assert(DspLoadReadout::percentOf(1, 0) == 0.0f && "an unknown budget reads 0, not infinity");
    assert(DspLoadReadout::percentOf(100'000'000, 1'000'000) == 999.0f && "clamped for display");
    std::printf("[PASS] percent of the callback budget\n");

    DspLoadReadout r;
    assert(r.update(80.0f, 0.016) == 80.0f && "a spike shows at once");
    const float after = r.update(20.0f, 1.0); // one second later, the load fell to 20
    assert(std::fabs(after - 50.0f) < 0.01f && "falls 30 points a second, readable");
    assert(r.update(20.0f, 2.0) == 20.0f && "and settles on the real value");
    std::printf("[PASS] rises at once, falls at 30 points a second\n");

    // Redrawing the number repaints the whole window, so an idle engine's callback jitter (3 %, 5 %, 4 %...) must not
    // redraw it every frame: a changed digit waits for the next refresh tick; a spike or a level change does not wait.
    assert(!DspLoadReadout::refreshDue(5.0f, 4.0f, 0.05) && "a digit that moved 50 ms ago is not drawn yet");
    assert(DspLoadReadout::refreshDue(5.0f, 4.0f, 0.6) && "but it is drawn at the next refresh tick");
    assert(!DspLoadReadout::refreshDue(4.2f, 4.0f, 5.0) && "the same whole percent never redraws");
    assert(DspLoadReadout::refreshDue(72.0f, 20.0f, 0.01) && "going amber at once");
    assert(DspLoadReadout::refreshDue(96.0f, 80.0f, 0.01) && "going red at once");
    assert(DspLoadReadout::refreshDue(40.0f, 20.0f, 0.01) && "a jump of 10 points or more at once");
    assert(DspLoadReadout::refreshDue(5.0f, -1.0f, 0.0) && "the first value after hidden at once");
    std::printf("[PASS] the readout redraws on a tick, not on every digit\n");

    // The region's name and the readout share one row: the name at the left, the number at the right. At the width the
    // bar gives the region at 1280 px (84 px, 56 inside the padding) "OUTPUT" (38) and "DSP 0%" (32) overlapped.
    using RN = DspLoadReadout::RegionName;
    assert(DspLoadReadout::regionName(120.0f, 38.0f, 20.0f, 32.0f) == RN::Full && "room for both: the full name");
    assert(DspLoadReadout::regionName(64.0f, 38.0f, 20.0f, 32.0f) == RN::Short && "room for the short name only");
    assert(DspLoadReadout::regionName(56.0f, 38.0f, 20.0f, 32.0f) == RN::None && "the 1280 px case: the number alone");
    assert(DspLoadReadout::regionName(78.0f, 38.0f, 20.0f, 32.0f) == RN::Full && "exactly enough is enough (38+8+32)");
    assert(DspLoadReadout::regionName(77.9f, 38.0f, 20.0f, 32.0f) == RN::Short && "a hair less is not");
    assert(DspLoadReadout::regionName(56.0f, 38.0f, 20.0f, 0.0f) == RN::Full && "no readout shown: the name has the row");
    std::printf("[PASS] the region's name gives way to the readout, never overlaps it\n");

    assert(DspLoadReadout::levelFor(69.9f) == DspLoadReadout::Level::Normal);
    assert(DspLoadReadout::levelFor(70.0f) == DspLoadReadout::Level::Busy);
    assert(DspLoadReadout::levelFor(95.0f) == DspLoadReadout::Level::Overload);
    std::printf("[PASS] amber from 70 %%, red from 95 %%\n");
    return 0;
}
