// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// A floating panel can go as far as its title bar stays reachable (owner, 13 Dec 2026): a 540 px Verb editor on a
// 768 px window used to stop with its bottom 14 px above the area's bottom, a hard line in empty space.

#include "../../AestraUI/Helpers/PanelReach.h"

#include <cmath>
#include <iostream>
#include <string>

using namespace AestraUI::PanelReach;

namespace {
int failures = 0;
void expect(bool c, const std::string& m) {
    std::cout << (c ? "PASS: " : "FAIL: ") << m << "\n";
    if (!c) ++failures;
}
bool near(float a, float b) { return std::fabs(a - b) < 0.01f; }
} // namespace

int main() {
    // The owner's screen: the area under the panels 0..1366 x 88..768, a Verb editor 760 x 540, title bar 32.
    const float aX = 0, aY = 88, aW = 1366, aH = 680, w = 760, h = 540, t = 32;

    expect(near(keepTitleBarReachable(330, 600, w, h, t, aX, aY, aW, aH).y, 600),
           "it can go lower than its own height above the bottom (the old stop was 214)");
    expect(near(keepTitleBarReachable(330, 900, w, h, t, aX, aY, aW, aH).y, 768 - 32),
           "it stops when only its title bar is left above the bottom");
    expect(near(keepTitleBarReachable(330, 40, w, h, t, aX, aY, aW, aH).y, 88),
           "its title bar never goes above the top of the area");
    expect(near(keepTitleBarReachable(2000, 300, w, h, t, aX, aY, aW, aH).x, 1366 - 96),
           "to the right, 96 px of title bar stays on screen");
    expect(near(keepTitleBarReachable(-2000, 300, w, h, t, aX, aY, aW, aH).x, 96 - 760),
           "to the left, the same 96 px");
    expect(near(keepTitleBarReachable(330, 300, w, h, t, aX, aY, aW, aH).x, 330) &&
               near(keepTitleBarReachable(330, 300, w, h, t, aX, aY, aW, aH).y, 300),
           "anywhere in the middle is left alone");
    expect(near(keepTitleBarReachable(500, 300, 60, 40, t, aX, aY, aW, aH).x, 500),
           "a panel narrower than the handle keeps all of it on screen");

    if (failures) {
        std::cout << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "All panel reach checks passed\n";
    return 0;
}
