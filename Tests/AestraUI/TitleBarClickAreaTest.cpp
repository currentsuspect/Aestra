// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Beta report, 26 Dec 2026 (Windows): "when i go into audition i cant go back to timeline and i cant go into arsenal".
// Windows asks the app what each point of the title bar is before it sends a click. The answer was worked out in
// scaled units while the bar is drawn, and pressed, in window pixels, so at 125 % and 150 % the tabs answered "drag
// surface" and never got the click. Rule: wherever a press reaches a control, the system is told it is a control.

#include "NUICustomTitleBar.h"
#include "NUISegmentedControl.h"

#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace AestraUI;

namespace {
int g_failures = 0, g_checks = 0;
void check(bool ok, const std::string& what) {
    ++g_checks;
    if (!ok) { std::cout << "  FAIL " << what << "\n"; ++g_failures; }
}
} // namespace

int main() {
    using Hit = Aestra::HitTestResult;
    // Window widths from the report: 1920 maximized, the 1280 it opens at, a small one.
    for (const int width : {1920, 1280, 1000}) {
        auto bar = std::make_shared<NUICustomTitleBar>();
        bar->setBounds(NUIRect(0.0f, 0.0f, static_cast<float>(width), 32.0f));
        bar->onResize(width, 32);
        auto tabs = std::make_shared<NUISegmentedControl>(std::vector<std::string>{"Arsenal", "Timeline", "Audition"});
        tabs->setBounds(NUIRect(width * 0.5f - 155.0f, 4.0f, 310.0f, 24.0f));
        bar->addChild(tabs);
        int picked = -1, minimized = 0, maximized = 0, closed = 0;
        tabs->setOnSelectionChanged([&picked](size_t i) { picked = static_cast<int>(i); });
        bar->setOnMinimize([&minimized]() { ++minimized; });
        bar->setOnMaximize([&maximized]() { ++maximized; });
        bar->setOnClose([&closed]() { ++closed; });

        const std::string at = " in a " + std::to_string(width) + " px window";
        int swallowed = 0, reached = 0;
        for (int x = 0; x < width; ++x) {
            picked = -1; minimized = maximized = closed = 0;
            NUIMouseEvent press;
            press.position = NUIPoint(static_cast<float>(x), 16.0f);
            press.button = NUIMouseButton::Left;
            press.pressed = true;
            bar->onMouseEvent(press);
            const bool control = picked >= 0 || minimized || maximized || closed;
            reached += control ? 1 : 0;
            if (control && bar->hitTestWindow(x, 16) != Hit::Client) ++swallowed;
        }
        check(reached > 310 + 3 * 30, "the sweep presses the tabs and the three window buttons" + at);
        check(swallowed == 0, std::to_string(swallowed) + " px of controls are given away as drag surface" + at);
        check(bar->hitTestWindow(width / 2 - 200, 16) == Hit::Caption, "the empty bar left of the tabs still drags" + at);
        check(bar->hitTestWindow(width / 2 + 200, 16) == Hit::Caption, "and right of them" + at);
        check(bar->hitTestWindow(width / 2, 33) == Hit::Default, "below the bar is not the bar" + at);
        bar->setVisible(false);
        check(bar->hitTestWindow(width / 2, 16) == Hit::Default, "a hidden bar answers for nothing" + at);
    }
    std::cout << "TitleBarClickAreaTest: " << g_checks << " checks, " << g_failures << " failed\n";
    return g_failures == 0 ? 0 : 1;
}
