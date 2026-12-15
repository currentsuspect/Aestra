// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Toasts stack (at most three, newest at the bottom), every one stays the same time, a fourth pushes the oldest
// off, and a repeat of a showing message restarts it instead of stacking a copy (ToastStack.h). Header-only.

#include "../../AestraUI/Widgets/ToastStack.h"

#include <cmath>
#include <iostream>
#include <string>

namespace {
int g_failures = 0;
void check(bool c, const std::string& what) {
    if (!c) {
        std::cerr << "[FAIL] " << what << '\n';
        ++g_failures;
    }
}
} // namespace

int main() {
    using namespace AestraUI;
    ToastStack s;
    check(s.empty(), "starts empty");

    s.push("Saved");
    s.push("Exported");
    check(s.entries().size() == 2 && s.entries().back().text == "Exported", "messages stack, the newest last (at the bottom)");

    s.push("Placed");
    s.push("Bounced");
    check(s.entries().size() == kMaxToasts, "never more than kMaxToasts at once");
    check(s.entries().front().text == "Exported" && s.entries().back().text == "Bounced",
          "a fourth pushes the oldest off and keeps the newest");

    s.update(1.0);
    s.push("Exported");
    check(s.entries().size() == kMaxToasts && s.entries().back().text == "Exported" && s.entries().back().age == 0.0,
          "a repeat moves the showing one to the bottom and restarts its time");
    int copies = 0;
    for (const auto& e : s.entries()) copies += e.text == "Exported";
    check(copies == 1, "and never stacks a copy of itself");

    ToastStack t;
    t.push("A");
    t.update(1.0);
    t.push("B"); // one word each: the same time, 2250 ms
    check(!t.update(toastSecondsFor("A") - 1.0 - 0.01), "nothing leaves early");
    check(t.update(0.02) && t.entries().size() == 1 && t.entries().front().text == "B",
          "every toast leaves after the same time, each from when it arrived");
    t.update(toastSecondsFor("B"));
    check(t.empty(), "and the stack empties");

    // Owner, 13 Dec 2026: a toast waits as long as its text takes to read, T = T_base + (W / R) x 1000 ms with
    // R = 4 words a second, and shows that it is waiting.
    check(std::fabs(toastSecondsFor("Saved") - 2.25) < 1e-9, "one word: 2000 + 1/4 x 1000 = 2250 ms");
    check(std::fabs(toastSecondsFor("Bounced to Renders") - 2.75) < 1e-9, "three words: 2750 ms");
    const std::string longText = "Lead vox has no sound yet. Load a sample or an instrument from the browser to hear it.";
    check(std::fabs(toastSecondsFor(longText) - (2.0 + 18.0 / 4.0)) < 1e-9, "eighteen words: 2000 + 18/4 x 1000 = 6500 ms");
    check(toastSecondsFor(longText + " " + longText) == kToastMaxSeconds, "a 36-word toast stops at the 10 s ceiling");
    ToastStack r;
    r.push(longText);
    check(!r.update(5.0), "a long message is still there after 5 s");
    check(!r.update(1.4), "still there at 6.4 s");
    check(r.update(0.2) && r.empty(), "and leaves when its own 6.5 s are up");

    // Owner, 13 Dec 2026: the time stands still while the pointer is over a toast, and resumes when it leaves.
    ToastStack h;
    h.push("Saved");
    h.update(1.0);
    h.setHeld(true);
    check(!h.update(30.0) && h.entries().size() == 1, "held under the pointer, it never leaves");
    h.setHeld(false);
    check(!h.update(1.2), "released, it carries on from where it was (1.0 of 2.25 s used)");
    check(h.update(0.1) && h.empty(), "and leaves when the rest of its time is up");
    check(kToastMaxSeconds == 10.0, "ordinary notifications wait 10 s at most");

    // Fade-in is separate from the held lifetime: a toast pushed while another is held still fades in
    // (its fadeAge advances), while no lifetime is spent until the hold releases (CodeRabbit, #1571).
    ToastStack f;
    f.push("Held");
    f.setHeld(true);
    f.update(2.0);
    f.push("Fresh");
    f.update(0.3);
    check(f.entries().size() == 2 && f.entries().back().fadeAge == 0.3,
          "a toast pushed during a hold still ages its fade-in");
    check(f.entries().back().age == 0.0, "but spends no lifetime while held");
    f.setHeld(false);
    f.update(0.2);
    check(f.entries().back().age == 0.2 && f.entries().back().fadeAge > 0.3,
          "after release, lifetime and fade both advance");

    if (g_failures) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "ToastStackTest: all checks passed\n";
    return 0;
}
