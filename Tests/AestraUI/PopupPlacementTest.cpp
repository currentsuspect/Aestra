// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The mixer's plugin finder "sometimes does not appear where it should" (founder, 2026-11-29): + insert on the
// Master strip, or on any strip too close to the right edge for the finder to fit, parked it at the far left of
// the mixer, ~900px from the button. A popup hangs from its trigger: left edges lined up when it fits, right
// edges lined up when it does not, and always inside the view.

#include "../../AestraUI/Helpers/PopupPlacement.h"

#include <cmath>
#include <iostream>
#include <string>

using namespace AestraUI::PopupPlacement;

namespace {
int g_failures = 0;
void expect(bool c, const std::string& m) {
    std::cout << (c ? "PASS: " : "FAIL: ") << m << "\n";
    if (!c)
        ++g_failures;
}
bool near(float a, float b) {
    return std::fabs(a - b) < 0.01f;
}
bool overlaps(float x, float w, float l, float r) {
    return x < r && x + w > l;
}
} // namespace

int main() {
    // The founder's screen: mixer view 267..1360, a 240px finder.
    const float viewL = 267.0f, viewR = 1360.0f, w = 240.0f;

    // A strip with room: the finder lines up with its left edge.
    expect(near(hangX(267.0f, 363.0f, w, viewL, viewR), 267.0f), "a strip with room: left edges line up");

    // The Master strip (1214..1360): no room to the right, so the right edges line up under the button.
    const float master = hangX(1214.0f, 1360.0f, w, viewL, viewR);
    expect(near(master, 1120.0f), "the Master strip: right edges line up");
    expect(overlaps(master, w, 1214.0f, 1360.0f), "the finder sits under the strip that opened it");

    // A strip too near the right edge for the finder to fit from its left edge.
    const float nearEdge = hangX(1150.0f, 1246.0f, w, viewL, viewR);
    expect(near(nearEdge, 1006.0f), "a strip near the edge: right edges line up");

    // A view narrower than the popup: pinned to the view's left edge.
    expect(near(hangX(300.0f, 340.0f, w, 280.0f, 400.0f), 280.0f), "a view narrower than the popup: pinned left");

    // Never off the left of the view.
    expect(hangX(100.0f, 150.0f, w, viewL, viewR) >= viewL, "never left of the view");

    // Beside its trigger (the inspector's "Add an effect" opens the finder to its left; owner, 13 Dec 2026: "goes
    // till the title bar when there is plenty space"). A 380px finder beside a button at y=431 on a 768px window
    // flipped above the button and its top landed at 47, under the title bar. Beside, it lines its top up with the
    // button and slides up only as far as the bottom needs.
    expect(near(besideY(200.0f, 380.0f, 0.0f, 768.0f), 200.0f), "beside, with room: top lines up with the button");
    const float slid = besideY(431.0f, 380.0f, 0.0f, 768.0f);
    expect(near(slid + 380.0f, 764.0f), "beside, near the bottom: slides up just enough to end 4px above the bottom");
    expect(slid > 300.0f, "and stays well clear of the title bar (it used to sit at 47)");
    expect(near(besideY(40.0f, 900.0f, 0.0f, 768.0f), 4.0f), "taller than the view: pinned 4px under the top");

    if (g_failures) {
        std::cout << g_failures << " placement check(s) failed\n";
        return 1;
    }
    std::cout << "All popup placement checks passed\n";
    return 0;
}
