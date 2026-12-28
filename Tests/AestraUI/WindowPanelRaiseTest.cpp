// © 2026 Aestra Studios — All Rights Reserved.
// WindowPanelRaiseTest — regression for the transport-click panel-raise bug.
//
// The overlay layer forwards every press to every visible floating panel so
// that clicks over empty overlay area pass through to the workspace. A
// WindowPanel must therefore only raise itself (bringToFront) when the press
// actually lands inside its bounds. Before the fix, any press anywhere —
// including a click on the transport bar's Stop button, which sits above the
// panels — popped every visible panel to the front, so double-clicking Stop
// in Arsenal mode raised the ARSENAL panel over the piano roll.

#include "NUIComponent.h"
#include "NUITypes.h"
#include "WindowPanel.h"

#include <iostream>

using namespace AestraUI;
using namespace Aestra::Audio;

namespace {

int g_failures = 0;
void check(bool cond, const char* what) {
    if (!cond) {
        std::cout << "[FAIL] " << what << "\n";
        ++g_failures;
    }
}

NUIMouseEvent leftPress(float x, float y) {
    NUIMouseEvent e;
    e.type = NUIMouseEventType::Down;
    e.pressed = true;
    e.button = NUIMouseButton::Left;
    e.position = {x, y};
    return e;
}

// Deliver one press exactly like OverlayLayer does: topmost child first, stop
// at the first panel that consumes it.
bool dispatchPress(NUIComponent& overlay, const NUIMouseEvent& event) {
    const auto& children = overlay.getChildren();
    for (auto it = children.rbegin(); it != children.rend(); ++it) {
        if ((*it)->isVisible() && (*it)->isHitTestVisible() && (*it)->onMouseEvent(event)) {
            return true;
        }
    }
    return false;
}

bool isTopmost(const NUIComponent& overlay, const WindowPanel& panel) {
    const auto& children = overlay.getChildren();
    return !children.empty() && children.back().get() == &panel;
}

void test_press_outside_bounds_does_not_raise() {
    NUIComponent overlay;
    overlay.setBounds({0, 0, 900, 600});

    auto panelA = std::make_shared<WindowPanel>("A");
    panelA->setBounds({100, 100, 300, 200});
    auto panelB = std::make_shared<WindowPanel>("B");
    panelB->setBounds({500, 100, 300, 200});
    overlay.addChild(panelA);
    overlay.addChild(panelB);

    // Press far away from both panels — e.g. the transport bar strip.
    const NUIMouseEvent press = leftPress(450, 20);
    const bool consumed = dispatchPress(overlay, press);
    check(!consumed, "an outside press must pass through to the workspace");
    check(isTopmost(overlay, *panelB), "topmost panel must stay topmost after an outside press");
    check(overlay.getChildren().size() == 2, "no panel may be removed or duplicated");
}

void test_press_inside_bounds_raises_panel() {
    NUIComponent overlay;
    overlay.setBounds({0, 0, 900, 600});

    auto panelA = std::make_shared<WindowPanel>("A");
    panelA->setBounds({100, 100, 300, 200});
    auto panelB = std::make_shared<WindowPanel>("B");
    panelB->setBounds({500, 100, 300, 200});
    overlay.addChild(panelA);
    overlay.addChild(panelB);
    check(isTopmost(overlay, *panelB), "sanity: last added panel is topmost");

    // Press inside panel A, which is behind panel B.
    const bool consumed = dispatchPress(overlay, leftPress(150, 150));
    check(consumed, "an inside press must be consumed by a panel");
    check(isTopmost(overlay, *panelA), "a press inside a panel must raise it to the front");
}

void test_press_inside_topmost_panel_stays_consumed() {
    NUIComponent overlay;
    overlay.setBounds({0, 0, 900, 600});

    auto panelA = std::make_shared<WindowPanel>("A");
    panelA->setBounds({100, 100, 300, 200});
    auto panelB = std::make_shared<WindowPanel>("B");
    panelB->setBounds({500, 100, 300, 200});
    overlay.addChild(panelA);
    overlay.addChild(panelB);

    const bool consumed = dispatchPress(overlay, leftPress(550, 150));
    check(consumed, "press inside the topmost panel must be consumed");
    check(isTopmost(overlay, *panelB), "topmost panel must remain topmost");
}

void test_raise_requires_bounds_not_z_position() {
    // A panel must not raise on a press that overlaps its z-order slot but not
    // its bounds — the exact transport-bar scenario.
    NUIComponent overlay;
    overlay.setBounds({0, 0, 900, 600});

    auto panelA = std::make_shared<WindowPanel>("A");
    panelA->setBounds({100, 100, 300, 200});
    auto panelB = std::make_shared<WindowPanel>("B");
    panelB->setBounds({500, 100, 300, 200});
    overlay.addChild(panelA);
    overlay.addChild(panelB);

    const bool consumed = dispatchPress(overlay, leftPress(650, 20));
    check(!consumed, "press above the topmost panel's bounds must pass through");
    check(isTopmost(overlay, *panelB), "no panel may be raised by an out-of-bounds press");
}

void test_deliberate_open_stays_in_front_of_the_panel_that_saw_the_click() {
    // File > Takes: the menu item opens the Takes panel, and the same press is also
    // forwarded to the maximized Arsenal underneath it, which raises itself. The
    // panel that was opened on purpose must still end up in front.
    NUIComponent overlay;
    overlay.setBounds({0, 0, 900, 600});

    auto takes = std::make_shared<WindowPanel>("Takes");
    takes->setBounds({100, 100, 300, 200});
    auto arsenal = std::make_shared<WindowPanel>("Arsenal");
    arsenal->setBounds({0, 0, 900, 600});
    overlay.addChild(takes);
    overlay.addChild(arsenal);
    check(isTopmost(overlay, *arsenal), "sanity: the Arsenal starts in front");

    NUIComponent::beginEventDispatch();
    takes->bringToFrontPriority();           // the menu action
    arsenal->onMouseEvent(leftPress(50, 50)); // the same press reaching the Arsenal
    NUIComponent::endEventDispatch();

    check(isTopmost(overlay, *takes), "a panel opened on purpose must end up in front of the one that saw the click");
}

void test_priority_raise_outside_dispatch_is_immediate() {
    NUIComponent overlay;
    auto a = std::make_shared<WindowPanel>("A");
    auto b = std::make_shared<WindowPanel>("B");
    overlay.addChild(a);
    overlay.addChild(b);
    a->bringToFrontPriority();
    check(isTopmost(overlay, *a), "outside a dispatch the priority raise happens at once");
}

// The timeline is not drawn under a panel that hides it (AestraContent::onRender). Panels are square, so one exactly as
// big as the timeline does; the old rule asked for more, and a maximized Arsenal still paid for the timeline under it.
void test_a_panel_exactly_over_an_area_hides_it() {
    WindowPanel panel("Arsenal");
    const NUIRect timeline(260, 88, 1340, 812);
    panel.setBounds(timeline);
    check(panel.hides(timeline), "a panel exactly as big hides what is under it");
    panel.setBounds({260, 88, 1330, 812});
    check(!panel.hides(timeline), "one that leaves an edge free does not");
    panel.setBounds(timeline);
    panel.setMinimized(true);
    check(!panel.hides(timeline), "nor does a rolled-up one");
    panel.setMinimized(false);
    panel.setBounds(timeline);
    panel.setVisible(false);
    check(!panel.hides(timeline), "nor a closed one");
    panel.setVisible(true);
    check(!panel.hides(timeline), "nor one still opening: it is see-through until it is there");
}

} // namespace

// Owner, 27 Dec 2026: a rolled-up panel shows its title bar only, yet it still took every press in its full height, so the
// timeline under it was dead.
void test_rolled_up_panel_takes_only_its_title_bar() {
    NUIComponent overlay;
    overlay.setBounds({0, 0, 900, 600});
    auto panel = std::make_shared<WindowPanel>("ROLLED");
    panel->setBounds({100, 100, 400, 300});
    overlay.addChild(panel);
    check(dispatchPress(overlay, leftPress(300, 300)), "open, a press in the panel is the panel's");
    panel->setMinimized(true);
    check(!dispatchPress(overlay, leftPress(300, 300)), "rolled up, a press below the title bar goes to what is there");
    check(dispatchPress(overlay, leftPress(200, 106)), "its title bar still takes a press");
    check(panel->getShownBounds().height == panel->getTitleBarHeight(), "it shows its title bar");
    check(panel->isDropPassThrough(), "and a drop below it goes through too");
    panel->setMinimized(false);
    check(panel->getShownBounds().height == 300.0f && !panel->isDropPassThrough(), "opened again, all of it is back");
}

int main() {
    test_a_panel_exactly_over_an_area_hides_it();
    std::cout << "=== WindowPanelRaise Unit Tests ===\n\n";

    test_press_outside_bounds_does_not_raise();
    test_press_inside_bounds_raises_panel();
    test_press_inside_topmost_panel_stays_consumed();
    test_raise_requires_bounds_not_z_position();
    test_deliberate_open_stays_in_front_of_the_panel_that_saw_the_click();
    test_priority_raise_outside_dispatch_is_immediate();
    test_rolled_up_panel_takes_only_its_title_bar();

    if (g_failures != 0) {
        std::cout << "\n=== Results: " << g_failures << " failed ===\n";
        return 1;
    }
    std::cout << "\n=== Results: all passed ===\n";
    return 0;
}
