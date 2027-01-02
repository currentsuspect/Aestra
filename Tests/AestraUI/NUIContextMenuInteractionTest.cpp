// © 2026 Aestra Studios — All Rights Reserved.

#include "NUIButton.h"
#include "NUIContextMenu.h"
#include "NUIThemeSystem.h"
#include "../Support/NullRenderer.h"

#include <iostream>
#include <memory>

using namespace AestraUI;

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cout << "[FAIL] " << message << '\n';
        ++failures;
    }
}

NUIKeyEvent press(NUIKeyCode key, NUIModifiers modifiers = NUIModifiers::None) {
    NUIKeyEvent event;
    event.keyCode = key;
    event.modifiers = modifiers;
    event.pressed = true;
    return event;
}

void testKeyboardNavigationAndFocusRestoration() {
    auto previous = std::make_shared<NUIComponent>();
    previous->setFocused(true);

    auto menu = std::make_shared<NUIContextMenu>();
    auto disabled = std::make_shared<NUIContextMenuItem>("Unavailable");
    disabled->setEnabled(false);
    menu->addItem(disabled);
    menu->addSeparator();
    int activations = 0;
    menu->addItem("Copy", [&]() { ++activations; });
    menu->addSeparator();
    menu->addItem("Delete", [&]() { activations += 10; });

    menu->showAt(10, 10);
    check(NUIComponent::getFocusedComponent() == menu.get(), "opening a menu transfers keyboard focus to it");
    check(menu->getHoveredItemIndex() == 2, "initial focus skips disabled items and separators");

    menu->onKeyEvent(press(NUIKeyCode::Down));
    check(menu->getHoveredItemIndex() == 4, "Down skips separators");
    menu->onKeyEvent(press(NUIKeyCode::Up));
    check(menu->getHoveredItemIndex() == 2, "Up skips separators and disabled items");
    menu->onKeyEvent(press(NUIKeyCode::Enter));

    check(activations == 1, "Enter activates the highlighted action exactly once");
    check(!menu->isVisible(), "choosing an action closes the menu");
    check(NUIComponent::getFocusedComponent() == previous.get(), "closing a menu restores prior focus");
}

// Owner, 2026-12-22: the browser's right-click menu stayed white after the theme changed. The browser keeps one menu and
// takes it out of the tree while it is closed, so the theme change never reached it.
void testAMenuKeptOutOfTheTreeOpensInTheCurrentTheme() {
    auto& themes = NUIThemeManager::getInstance();
    const std::string before = themes.getActiveTheme();
    check(themes.setActiveTheme("Aestra-light"), "the light theme exists");
    auto kept = std::make_shared<NUIContextMenu>();
    auto custom = std::make_shared<NUIContextMenu>();
    custom->setBackgroundColor(NUIColor(1.0f, 0.0f, 0.0f, 1.0f));
    const NUIColor light = kept->getBackgroundColor();
    check(themes.setActiveTheme("Aestra-dark"), "the dark theme exists");
    kept->addItem("Open", []() {});
    kept->showAt(10, 10);
    const NUIColor now = kept->getBackgroundColor(), want = themes.getColor("surfaceTertiary");
    check(light.g != want.g && now.r == want.r && now.g == want.g && now.b == want.b, "a kept menu opens in the current theme");
    check(kept->getTextColor().g == themes.getColor("textPrimary").g, "and so does its text");
    custom->showAt(10, 10);
    check(custom->getBackgroundColor().r == 1.0f && custom->getBackgroundColor().g == 0.0f, "a menu given its own colour keeps it");
    kept->hide();
    custom->hide();
    themes.setActiveTheme(before);
}

void testSubmenuKeyboardLifecycle() {
    auto previous = std::make_shared<NUIComponent>();
    previous->setFocused(true);
    auto parent = std::make_shared<NUIContextMenu>();
    auto child = std::make_shared<NUIContextMenu>();
    child->addItem("Master", []() {});
    parent->addSubmenu("Route Source", child);

    parent->showAt(20, 20);
    parent->onKeyEvent(press(NUIKeyCode::Right));
    check(child->isVisible(), "Right opens the highlighted submenu");
    check(NUIComponent::getFocusedComponent() == child.get(), "an open submenu owns keyboard focus");

    child->onKeyEvent(press(NUIKeyCode::Escape));
    check(!child->isVisible() && parent->isVisible(), "Escape closes only the active submenu first");
    check(NUIComponent::getFocusedComponent() == parent.get(), "closing a submenu returns focus to its parent");

    parent->onKeyEvent(press(NUIKeyCode::Escape));
    check(!parent->isVisible(), "a second Escape closes the parent menu");
    check(NUIComponent::getFocusedComponent() == previous.get(), "the complete menu stack restores original focus");
}

void testTallMenuScrollingAndViewportContainment() {
    auto root = std::make_shared<NUIComponent>();
    root->setBounds({0.0f, 0.0f, 480.0f, 220.0f});

    auto parent = std::make_shared<NUIContextMenu>();
    auto child = std::make_shared<NUIContextMenu>();
    child->setMaxHeight(120.0f);
    int activated = -1;
    for (int index = 0; index < 20; ++index) {
        child->addItem("Destination " + std::to_string(index), [&, index]() { activated = index; });
    }
    parent->addSubmenu("Route Linked Clips", child);
    root->addChild(parent);

    parent->showAt(430, 190);
    parent->onKeyEvent(press(NUIKeyCode::Right));
    check(child->isVisible(), "keyboard opens a tall submenu");
    check(child->getBounds().right() <= root->getBounds().right() &&
              child->getBounds().bottom() <= root->getBounds().bottom(),
          "tall submenu stays inside its viewport");

    NUIMouseEvent wheel;
    wheel.type = NUIMouseEventType::Scroll;
    wheel.position = {child->getBounds().x + 20.0f, child->getBounds().y + 14.0f};
    wheel.wheelDelta = -1.0f;
    check(child->onMouseEvent(wheel), "wheel input is consumed by a scrollable menu");

    NUIMouseEvent pressEvent;
    pressEvent.type = NUIMouseEventType::Down;
    pressEvent.position = wheel.position;
    pressEvent.button = NUIMouseButton::Left;
    pressEvent.pressed = true;
    child->onMouseEvent(pressEvent);
    pressEvent.type = NUIMouseEventType::Up;
    pressEvent.pressed = false;
    pressEvent.released = true;
    child->onMouseEvent(pressEvent);
    check(activated == 1, "scrolling exposes and activates the next routing destination");
}

// A submenu near the right edge opens on the LEFT of its parent menu. showSubmenu() decided that with the provisional
// width, but the submenu's first paint measures the real text and re-fits it from its requested position, and a
// submenu has no parent to clamp against, so that paint put it back on the right, half off the window. The Snap
// submenu of the timeline's menu showed only its check mark.
void testSubmenuStaysOnLeftOfItsParentAfterMeasuring() {
    auto root = std::make_shared<NUIComponent>();
    root->setBounds({0.0f, 0.0f, 480.0f, 220.0f});
    auto parent = std::make_shared<NUIContextMenu>();
    auto child = std::make_shared<NUIContextMenu>();
    for (int index = 0; index < 4; ++index) child->addItem("Option number " + std::to_string(index));
    parent->addSubmenu("Snap", child);
    parent->addItem("Loop");
    root->addChild(parent);

    parent->showAt(340, 40); // the parent fits; the submenu has no room to its right
    parent->onKeyEvent(press(NUIKeyCode::Right));
    check(child->isVisible(), "the submenu opens");
    Aestra::Testing::NullRenderer renderer;
    parent->onRender(renderer); // the first paint measures the text and re-fits every open menu
    const NUIRect c = child->getBounds();
    const NUIRect p = parent->getBounds();
    check(c.x >= 0.0f && c.right() <= root->getBounds().right(), "after measuring, the submenu is inside the window");
    check(c.right() <= p.x + 0.5f, "and it sits on the left of its parent, not over it");

    // With room on the right it stays on the right.
    auto roomy = std::make_shared<NUIComponent>();
    roomy->setBounds({0.0f, 0.0f, 900.0f, 220.0f});
    auto parent2 = std::make_shared<NUIContextMenu>();
    auto child2 = std::make_shared<NUIContextMenu>();
    child2->addItem("Option");
    parent2->addSubmenu("Snap", child2);
    roomy->addChild(parent2);
    parent2->showAt(100, 40);
    parent2->onKeyEvent(press(NUIKeyCode::Right));
    parent2->onRender(renderer);
    check(child2->getBounds().x >= parent2->getBounds().right(), "with room on the right the submenu stays there");
}

// The window dismisses a menu-bar menu on a press outside it. A submenu sits outside its parent, so the test it asks
// must cover the open submenus too: asking only the parent's rect closed File > Open Recent before its item could fire.
void testMenuTreeContainsItsOpenSubmenu() {
    auto root = std::make_shared<NUIComponent>();
    root->setBounds({0.0f, 0.0f, 900.0f, 400.0f});
    auto parent = std::make_shared<NUIContextMenu>();
    auto child = std::make_shared<NUIContextMenu>();
    child->addItem("A recent project");
    parent->addSubmenu("Open Recent", child);
    root->addChild(parent);
    parent->showAt(10, 32);
    parent->onKeyEvent(press(NUIKeyCode::Right));
    check(child->isVisible(), "the submenu opens");
    const NUIRect c = child->getBounds();
    const NUIPoint inChild{c.x + c.width * 0.5f, c.y + c.height * 0.5f};
    check(!parent->getBounds().contains(inChild), "the submenu lies outside its parent's rect");
    check(parent->containsPointInMenuTree(inChild), "but the parent's menu tree contains it");
    check(!parent->containsPointInMenuTree({880.0f, 380.0f}), "a point outside both is outside the tree");
}

// A context menu is attached to the *root* component so it can draw outside its
// owner's bounds, which means it outlives the component that built it, while its
// callbacks capture that component. Destroying the owner with the menu still up
// (refreshTracks() rebuilding lanes is the common way) therefore left every
// callback holding a dangling pointer.
void testOwnerLifetimeGatesCallbacks() {
    NUIComponent::clearFocusedComponent();

    // No owner bound: menus that are not owned by a component must be untouched.
    // A default-constructed weak_ptr is already expired, so this is the case a
    // naive expired() check would break.
    {
        auto menu = std::make_shared<NUIContextMenu>();
        int activations = 0;
        menu->addItem("Copy", [&]() { ++activations; });
        check(menu->hasLiveOwner(), "a menu with no owner bound is never gated");
        menu->showAt(10, 10);
        menu->onKeyEvent(press(NUIKeyCode::Enter));
        check(activations == 1, "an un-owned menu still activates its items");
    }

    // Live owner. Without this half, the dead-owner checks below would pass just
    // as happily if the gate blocked every callback unconditionally.
    {
        auto owner = std::make_shared<NUIComponent>();
        auto menu = std::make_shared<NUIContextMenu>();
        int activations = 0;
        int hides = 0;
        menu->addItem("Copy", [&]() { ++activations; });
        menu->setOnHide([&]() { ++hides; });
        menu->setOwner(owner);
        check(menu->hasLiveOwner(), "a bound, live owner reports live");
        menu->showAt(10, 10);
        menu->onKeyEvent(press(NUIKeyCode::Enter));
        check(activations == 1, "a live owner does not block item activation");
        check(hides == 1, "a live owner does not block the hide handler");
    }

    // Dead owner: the use-after-free. Both callbacks below would have run
    // against freed owner state.
    {
        auto doomed = std::make_shared<NUIComponent>();
        auto menu = std::make_shared<NUIContextMenu>();
        int activations = 0;
        int hides = 0;
        menu->addItem("Delete Clip", [&]() { ++activations; });
        menu->setOnHide([&]() { ++hides; });
        menu->setOwner(doomed);
        menu->showAt(10, 10);

        doomed.reset(); // refreshTracks() destroying the lane component

        check(!menu->hasLiveOwner(), "a destroyed owner reports dead");
        menu->onKeyEvent(press(NUIKeyCode::Enter));
        check(activations == 0, "a destroyed owner blocks item activation");
        check(hides == 0, "a destroyed owner blocks the hide handler");
        check(!menu->isVisible(), "activating against a dead owner dismisses the menu");
    }

    NUIComponent::clearFocusedComponent();
}

// A submenu is a separate NUIContextMenu: onMouseEvent forwards to
// activeSubmenu_, and it consults its own gate. Binding only the parent left the
// deepest level ungated while its items captured the same component —
// TrackUIComponent's "Route Linked Clips" submenu is exactly that shape, and its
// radio callbacks dereference m_trackManager. Both attach orders are covered
// because showClipRoutingMenu attaches the submenu *before* the owner is bound.
void testSubmenuOwnerPropagation() {
    NUIComponent::clearFocusedComponent();

    // Live owner first: without this, the dead-owner half below would pass even
    // if propagation disabled submenus outright.
    {
        auto owner = std::make_shared<NUIComponent>();
        auto menu = std::make_shared<NUIContextMenu>();
        auto attachedFirst = std::make_shared<NUIContextMenu>();
        int activations = 0;
        attachedFirst->addItem("Master", [&]() { ++activations; });
        menu->addSubmenu("Route Linked Clips", attachedFirst);
        menu->setOwner(owner);

        auto attachedLater = std::make_shared<NUIContextMenu>();
        attachedLater->addItem("Channel 1", [&]() { activations += 10; });
        menu->addSubmenu("Added after binding", attachedLater);

        check(attachedFirst->hasLiveOwner(), "binding a parent reaches an already-attached submenu");
        check(attachedLater->hasLiveOwner(), "a submenu attached after binding inherits the owner");

        attachedFirst->showAt(20, 20);
        attachedFirst->onKeyEvent(press(NUIKeyCode::Enter));
        check(activations == 1, "a live owner does not block submenu item activation");
    }

    // Dead owner: this is the hole the top-level gate alone left open.
    {
        auto doomed = std::make_shared<NUIComponent>();
        auto menu = std::make_shared<NUIContextMenu>();
        auto submenu = std::make_shared<NUIContextMenu>();
        auto nested = std::make_shared<NUIContextMenu>();
        int activations = 0;
        nested->addItem("Deepest", [&]() { activations += 100; });
        submenu->addItem("Master", [&]() { ++activations; });
        submenu->addSubmenu("Nested", nested);
        menu->addSubmenu("Route Linked Clips", submenu);
        menu->setOwner(doomed);

        // Deliberately no live-owner assertion on `nested` here: hasLiveOwner()
        // is true both when the owner propagated and when nothing was ever
        // bound, so it would pass for the wrong reason. The dead-owner checks
        // below are what actually prove the owner reached this depth.
        menu->showAt(10, 10);
        doomed.reset(); // refreshTracks() destroying the lane component

        check(!submenu->hasLiveOwner(), "a destroyed owner reaches the submenu gate");
        check(!nested->hasLiveOwner(), "a destroyed owner reaches the nested submenu gate");

        submenu->showAt(20, 20);
        submenu->onKeyEvent(press(NUIKeyCode::Enter));
        check(activations == 0, "a destroyed owner blocks submenu item activation");

        nested->showAt(30, 30);
        nested->onKeyEvent(press(NUIKeyCode::Enter));
        check(activations == 0, "a destroyed owner blocks nested submenu item activation");
    }

    NUIComponent::clearFocusedComponent();
}

void testDeleteVerbsAreDestructiveAndChecksShareOneLeadingSlot() {
    auto menu = std::make_shared<NUIContextMenu>();
    menu->addItem("Rename", nullptr);
    menu->addItem("Delete Unit", nullptr);
    menu->addItem("Deleted items", nullptr); // starts with Delete: same rule, the verb is what counts
    const auto items = menu->getItems();
    check(!items[0]->isDestructive(), "an ordinary verb is not destructive");
    check(items[1]->isDestructive(), "a Delete verb is destructive in every menu");

    // A menu with a check row reserves the same leading slot for every row, so labels keep one left edge:
    // it is wider than the same labels with no check row.
    auto plain = std::make_shared<NUIContextMenu>();
    plain->addItem("Show grid", nullptr);
    auto withCheck = std::make_shared<NUIContextMenu>();
    withCheck->addCheckbox("Show grid", true, nullptr);
    check(withCheck->getBounds().width >= plain->getBounds().width,
          "a menu with a check column is never narrower than one without");
}

} // namespace


NUIMouseEvent mouse(NUIPoint at, bool down) {
    NUIMouseEvent e;
    e.type = down ? NUIMouseEventType::Down : NUIMouseEventType::Up;
    e.position = at;
    e.button = NUIMouseButton::Left;
    e.pressed = down;
    e.released = !down;
    return e;
}

// The menu system (owner-approved 12 Dec): a choice row picks the step under the pointer and closes; a group's name is
// never a thing to choose.
void testChoiceRowsAndHeaders() {
    auto root = std::make_shared<NUIComponent>();
    root->setBounds({0.0f, 0.0f, 800.0f, 600.0f});
    auto menu = std::make_shared<NUIContextMenu>();
    menu->addHeader("Even pieces");
    int picked = -1;
    auto row = menu->addChoiceRow("Even pieces", {"4", "8", "16", "32"}, -1, [&](int i) { picked = i; });
    root->addChild(menu);
    menu->showAt(20, 20);
    Aestra::Testing::NullRenderer renderer;
    menu->onRender(renderer);

    const NUIRect card = menu->getBounds();
    check(menu->getItems().size() == 2, "a header and a choice row are two rows");
    // The header row: pressing it chooses nothing and keeps the menu open.
    const NUIPoint onHeader{card.x + 40.0f, card.y + 9.0f};
    menu->onMouseEvent(mouse(onHeader, true));
    menu->onMouseEvent(mouse(onHeader, false));
    check(menu->isVisible() && picked == -1, "a group's name is not a choice");
    // The chips sit at the row's right: the track ends 6 px in from the row (the row is the card less its 5 px pad).
    const float trackRight = card.right() - 5.0f - 6.0f;
    const float rowY = card.y + 5.0f + 18.0f + 17.0f; // card pad, first header, half a choice row
    menu->onMouseEvent(mouse({trackRight - 6.0f, rowY}, true));
    menu->onMouseEvent(mouse({trackRight - 6.0f, rowY}, false));
    check(picked == 3, "a press and release on the last chip picks its step");
    check(row->getChosen() == 3, "the picked step is lit next time the menu opens");
    check(!menu->isVisible(), "picking a step closes the menu");
}

// Rule 8: a second click on a menu's button closes it, and a click on another menu's button switches to that menu,
// while a click anywhere else only closes.
void testSecondClickClosesAndOtherMenuButtonsSwitch() {
    auto root = std::make_shared<NUIComponent>();
    root->setBounds({0.0f, 0.0f, 800.0f, 600.0f});
    auto opener = std::make_shared<NUIButton>("Slice by");
    opener->setTrailingChevron(true);
    opener->setBounds({20.0f, 20.0f, 100.0f, 28.0f});
    auto other = std::make_shared<NUIButton>("Snap");
    other->setOpensMenu(true);
    other->setBounds({130.0f, 20.0f, 80.0f, 28.0f});
    auto plain = std::make_shared<NUIButton>("Bounce");
    plain->setBounds({230.0f, 20.0f, 80.0f, 28.0f});
    for (const auto& b : {opener, other, plain}) root->addChild(b);

    const auto open = [&]() {
        auto menu = std::make_shared<NUIContextMenu>();
        menu->addItem("Even", [] {});
        const bool shown = NUIContextMenu::attachAndShow(root.get(), menu, {20.0f, 52.0f}, opener->getBounds());
        return std::make_pair(menu, shown);
    };
    auto [menu, shown] = open();
    check(shown && menu->isVisible(), "the first click opens the menu under its button");

    // Second click: the press lands on the button, outside the menu, so the menu closes; the button's release asks
    // to open again, and that must open nothing.
    const NUIPoint onOpener{70.0f, 34.0f};
    menu->onMouseEvent(mouse(onOpener, true));
    check(!menu->isVisible(), "a press on the menu's own button closes it");
    auto [again, reopened] = open();
    check(!reopened && !again->isVisible(), "that click's release does not open the menu again");
    auto [third, thirdShown] = open();
    check(thirdShown, "the click after that opens it again");

    check(!third->onMouseEvent(mouse({170.0f, 34.0f}, true)), "a press on another menu's button goes on through");
    check(!third->isVisible(), "and closes this menu as it goes");
    auto [fourth, fourthShown] = open();
    check(fourthShown, "a button that never closed a menu opens one");
    check(fourth->onMouseEvent(mouse({270.0f, 34.0f}, true)), "a press anywhere else only closes the menu");
    NUIContextMenu::detach(fourth);
}

// A third-level menu stays inside the window too (owner report, 21 Nov: a cascade opened near the bottom of the
// window was cut off). A submenu is painted by its owner, not attached to the window, so it has no parent of its own:
// a submenu that opens a submenu must hand down the window it was given, or the deepest menu is never clamped.
void testNestedSubmenuStaysInsideTheWindow() {
    auto root = std::make_shared<NUIComponent>();
    root->setBounds({0.0f, 0.0f, 480.0f, 220.0f});
    auto parent = std::make_shared<NUIContextMenu>();
    auto child = std::make_shared<NUIContextMenu>();
    auto grandchild = std::make_shared<NUIContextMenu>();
    for (int index = 0; index < 8; ++index) grandchild->addItem("Destination number " + std::to_string(index));
    child->addSubmenu("Send to", grandchild);
    for (int index = 0; index < 3; ++index) child->addItem("Route option " + std::to_string(index));
    parent->addSubmenu("Routing", child);
    parent->addItem("Rename");
    root->addChild(parent);

    parent->showAt(20, 150); // near the bottom of the window
    parent->onKeyEvent(press(NUIKeyCode::Right));
    check(child->isVisible(), "the second-level menu opens");
    child->onKeyEvent(press(NUIKeyCode::Right));
    check(grandchild->isVisible(), "the third-level menu opens");
    Aestra::Testing::NullRenderer renderer;
    parent->onRender(renderer); // the first paint measures the text and re-fits every open menu
    const NUIRect g = grandchild->getBounds();
    const NUIRect w = root->getBounds();
    check(g.bottom() <= w.bottom() && g.y >= w.y, "the third-level menu is inside the window, top to bottom");
    check(g.x >= w.x && g.right() <= w.right(), "the third-level menu is inside the window, side to side");
}

// Owner, 22 Dec 2026: "the chevrons are pointing the wrong direction": by the right edge submenus open left, chevrons pointed right.
void testChevronPointsWhereTheSubmenuOpens() {
    for (const bool rightEdge : {false, true}) {
        auto root = std::make_shared<NUIComponent>();
        root->setBounds(NUIRect(0, 0, 1000, 600));
        auto menu = std::make_shared<NUIContextMenu>();
        auto child = std::make_shared<NUIContextMenu>();
        child->addItem("Smart (follows the zoom)", []() {});
        menu->addSubmenu("Snap", child);
        menu->addItem("Plain", []() {});
        root->addChild(menu);
        menu->showAt(rightEdge ? 860 : 100, 20);
        Aestra::Testing::NullRenderer renderer;
        menu->onRender(renderer);
        const bool before = menu->submenuOpensLeft(0);
        check(before == rightEdge, "the closed row already points the right way");
        check(!menu->submenuOpensLeft(1), "a plain row opens nothing");
        menu->onKeyEvent(press(NUIKeyCode::Right));
        menu->onRender(renderer);
        const bool openedLeft = child->getBounds().x < menu->getBounds().x;
        check(openedLeft == before && menu->submenuOpensLeft(0) == openedLeft, "and the submenu opens on that side");
    }
}

struct RowsMenu : NUIContextMenu { using NUIContextMenu::getItemRect; };

void testAColourRowIsPickedByItsSquare() {
    auto root = std::make_shared<NUIComponent>();
    root->setBounds({0, 0, 800, 600});
    auto menu = std::make_shared<RowsMenu>();
    root->addChild(menu);
    menu->addItem("Rename", []() {});
    int picked = -1;
    menu->addColors(std::vector<NUIColor>(8, NUIColor::white()), 2, [&](int i) { picked = i; });
    menu->showAt(100, 100);
    const NUIRect row = menu->getItemRect(1);
    check(row.width - 16.0f >= 8.0f * 20.0f, "the menu is wide enough for eight squares");
    const auto at = [&](float x, bool down) {
        NUIMouseEvent e;
        e.position = {x, row.y + row.height * 0.5f};
        e.button = NUIMouseButton::Left;
        e.pressed = down;
        e.released = !down;
        menu->onMouseEvent(e);
    };
    const float x = row.x + 8.0f + (row.width - 12.0f) / 8.0f * 5.4f; // inside the sixth square
    at(x, true);
    at(x, false);
    check(picked == 5, "a click picks the square under it");
    check(!menu->isVisible(), "and closes the menu");

    picked = -1;
    menu->showAt(100, 100);
    menu->onKeyEvent(press(NUIKeyCode::End));
    menu->onKeyEvent(press(NUIKeyCode::Enter));
    check(picked == -1, "Enter picks nothing before a square is reached");
    menu->showAt(100, 100);
    menu->onKeyEvent(press(NUIKeyCode::End));
    menu->onKeyEvent(press(NUIKeyCode::Right));
    menu->onKeyEvent(press(NUIKeyCode::Right));
    menu->onKeyEvent(press(NUIKeyCode::Enter));
    check(picked == 1, "the arrow keys walk the squares and Enter picks one");
}

int main() {
    testAColourRowIsPickedByItsSquare();
    testAMenuKeptOutOfTheTreeOpensInTheCurrentTheme();
    testChevronPointsWhereTheSubmenuOpens();
    testDeleteVerbsAreDestructiveAndChecksShareOneLeadingSlot();
    testKeyboardNavigationAndFocusRestoration();
    testSubmenuKeyboardLifecycle();
    testTallMenuScrollingAndViewportContainment();
    testSubmenuStaysOnLeftOfItsParentAfterMeasuring();
    testNestedSubmenuStaysInsideTheWindow();
    testOwnerLifetimeGatesCallbacks();
    testSubmenuOwnerPropagation();
    testMenuTreeContainsItsOpenSubmenu();
    testChoiceRowsAndHeaders();
    testSecondClickClosesAndOtherMenuButtonsSwitch();
    NUIComponent::clearFocusedComponent();

    if (failures == 0) {
        std::cout << "Context menu interaction tests passed\n";
        return 0;
    }
    std::cout << failures << " context menu interaction test(s) failed\n";
    return 1;
}
