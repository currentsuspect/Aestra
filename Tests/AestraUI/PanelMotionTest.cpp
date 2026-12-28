// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Panels open and close with motion (owner-approved spec, 13 Dec 2026): fade + 97%->100% over 250 ms ease-out on
// open, fade + 100%->98% over 150 ms ease-in on close; a reversal mid-way never jumps; duration 0 snaps.

#include "../../AestraUI/Core/PanelMotion.h"

#include <cmath>
#include <iostream>
#include <string>

using AestraUI::PanelMotion;

namespace {
int failures = 0;
void expect(bool c, const std::string& m) {
    std::cout << (c ? "PASS: " : "FAIL: ") << m << "\n";
    if (!c) ++failures;
}
bool near(float a, float b, float eps = 0.002f) { return std::fabs(a - b) < eps; }
} // namespace

int main() {
    PanelMotion m;
    m.setDurations(250.0f, 150.0f);
    expect(m.hidden() && m.amount() == 0.0f, "starts hidden");

    m.open();
    expect(m.moving() && near(m.amount(), 0.0f) && near(m.scale(), 0.97f), "opening starts invisible at 97%");
    m.update(0.125);
    expect(m.amount() > 0.8f, "ease-out: well past half way at half time");
    m.update(0.125);
    expect(!m.moving() && m.amount() == 1.0f && m.scale() == 1.0f, "open after 250 ms, full size");

    m.close();
    expect(m.closing() && near(m.amount(), 1.0f) && near(m.scale(), 1.0f), "closing starts fully shown");
    m.update(0.075);
    expect(m.amount() < 0.2f, "ease-in: mostly gone at half time");
    m.update(0.075);
    expect(m.hidden() && m.amount() == 0.0f, "hidden after 150 ms");

    // Reversal: open again half way through a close; the shown amount does not jump.
    m.open();
    m.update(0.5);
    m.close();
    m.update(0.05);
    const float before = m.amount();
    m.open();
    expect(near(m.amount(), before), "re-opening mid-close keeps the shown amount (no jump)");
    m.update(0.01);
    expect(m.amount() > before, "and carries on opening from there");

    PanelMotion reduced;
    reduced.setDurations(0.0f, 0.0f);
    reduced.open();
    expect(!reduced.moving() && reduced.amount() == 1.0f, "reduced motion: opens at once");
    reduced.close();
    expect(reduced.hidden(), "reduced motion: closes at once");

    if (failures) {
        std::cout << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "All panel motion checks passed\n";
    return 0;
}
