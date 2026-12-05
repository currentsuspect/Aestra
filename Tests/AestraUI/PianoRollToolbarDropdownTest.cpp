// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PianoRollToolbarDropdownTest — the piano roll's title-bar Pattern / Unit / Snap controls drop down.
//
// PianoRollToolbar::onMouseEvent overrides NUIComponent::onMouseEvent; it must still
// forward to its title-bar controls. Previously it forwarded only a subset (and the
// legacy Pattern/Unit/Snap dropdowns it did forward are not rendered — Pattern / Unit
// use crumb chips, Snap a button), so those controls never saw the press.

#include "NUIPianoRollWidgets.h"
#include "NUIButton.h"
#include "NUIContextMenu.h"
#include "NUIComponent.h"
#include "NUIThemeSystem.h"
#include "../../Tests/Support/NullRenderer.h"

#include <iostream>
#include <memory>

using namespace AestraUI;
using Aestra::Testing::NullRenderer;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

std::shared_ptr<NUIComponent> findButtonByTooltip(const std::shared_ptr<NUIComponent>& c, const std::string& tip) {
    for (auto& ch : c->getChildren()) {
        if (auto* btn = dynamic_cast<NUIButton*>(ch.get()); btn && btn->getTooltip() == tip) return ch;
        if (auto found = findButtonByTooltip(ch, tip)) return found;
    }
    return nullptr;
}

int countVisibleMenus(const std::shared_ptr<NUIComponent>& c) {
    int n = dynamic_cast<NUIContextMenu*>(c.get()) && c->isVisible() ? 1 : 0;
    for (auto& ch : c->getChildren()) n += countVisibleMenus(ch);
    return n;
}

bool click(NUIComponent& target, const NUIPoint& at) {
    // Use the guarded dispatcher: a menu opened by a press appends children to the
    // parent while it is iterating; dispatchMouseEvent defers that until dispatch completes.
    NUIMouseEvent down; down.type = NUIMouseEventType::Down; down.pressed = true; down.button = NUIMouseButton::Left; down.position = at;
    NUIComponent::dispatchMouseEvent(&target, down);
    NUIMouseEvent up = down; up.type = NUIMouseEventType::Up; up.pressed = false; up.released = true;
    return NUIComponent::dispatchMouseEvent(&target, up);
}
} // namespace

int main() {
    auto parent = std::make_shared<NUIComponent>();
    parent->setBounds(NUIRect(0, 0, 1200, 600));
    auto toolbar = std::make_shared<PianoRollToolbar>();
    toolbar->setBounds(NUIRect(100, 100, 600, 32));
    parent->addChild(toolbar);
    toolbar->setPatternChoices({{1, "A"}, {2, "B"}}, 1);
    toolbar->setUnitChoices({{1, "Kick"}, {2, "Snare"}}, 1);
    toolbar->setOnPatternChoiceSelected([](int) {});
    toolbar->setOnUnitChoiceSelected([](int) {});

    NullRenderer rend;
    for (int i = 0; i < 3; ++i) parent->onRender(rend);

    auto pattern = findButtonByTooltip(toolbar, "Pattern");
    check(pattern != nullptr, "Pattern crumb button exists");
    auto unit = findButtonByTooltip(toolbar, "Unit");
    check(unit != nullptr, "Unit crumb button exists");
    auto snap = findButtonByTooltip(toolbar, "Snap");
    check(snap != nullptr, "Snap button exists");

    auto dispatchThrough = [&](const std::shared_ptr<NUIComponent>& btn) {
        auto b = btn->getBounds();
        return click(*parent, NUIPoint(b.x + b.width / 2, b.y + b.height / 2)); // dispatch from parent, as the app does
    };

    const int before = countVisibleMenus(parent);
    dispatchThrough(pattern);
    check(countVisibleMenus(parent) == before + 1, "Pattern opens a dropdown/context menu");
    dispatchThrough(pattern);
    dispatchThrough(unit);
    check(countVisibleMenus(parent) >= before + 1, "Unit drops down too");

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}
