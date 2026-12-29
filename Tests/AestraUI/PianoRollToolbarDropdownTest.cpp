// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PianoRollToolbarDropdownTest — the piano roll's title-bar Pattern / Unit controls drop down, and its chord reading.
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
    // Owner, 22 Dec 2026: the chord takes Snap's place in the header; Snap is in More.
    check(findButtonByTooltip(toolbar, "Snap") == nullptr, "Snap left the header");
    check(toolbar->chordText() == "None", "no chord reads None");
    toolbar->setChord("Dadd9", false);
    check(toolbar->chordText() == "Dadd9?", "a chord Aestra worked out carries a question mark");
    toolbar->setChord("Dadd9", true);
    check(toolbar->chordText() == "Dadd9", "a chord the producer named does not");
    for (int i = 0; i < 2; ++i) parent->onRender(rend);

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

    // Owner, 27 Dec 2026: hear only the notes on screen, one click.
    int solos = 0;
    toolbar->setOnSoloToggled([&] { ++solos; });
    toolbar->setBounds(NUIRect(100, 100, 900, 32));
    parent->onRender(rend);
    auto solo = findButtonByTooltip(toolbar, "Solo: hear only this sound");
    check(solo && solo->getBounds().x >= unit->getBounds().right(), "the S key follows the sound's name");
    dispatchThrough(solo); // the first press may only close the menu left open above
    if (solos == 0) dispatchThrough(solo);
    check(solos == 1 && !toolbar->isSoloed(), "a press asks for the solo once; the key lights when it is so");

    // Owner, 22 Dec 2026: in a narrow piano roll "Draw" was printed over the Muse switch.
    const char* tips[] = {"Pattern", "Unit", "Solo: hear only this sound", "Draw", "Select", "Erase", "Muse listens and puts a dot on the ruler when an idea is ready; Tab shows it",
                          "Muse off: nothing drawn, nothing computed"};
    std::string clash;
    for (float w = 345.0f; w <= 1100.0f && clash.empty(); w += 5.0f) {
        toolbar->setBounds(NUIRect(100, 100, w, 32));
        parent->onRender(rend);
        float right = 100.0f;
        for (const char* tip : tips) {
            const auto r = findButtonByTooltip(toolbar, tip)->getBounds();
            if (r.width <= 0.0f) continue;
            if (r.x < right || r.right() > 100.0f + w - 28.0f) clash = std::string(tip) + " at width " + std::to_string(w);
            right = r.right();
        }
    }
    check(clash.empty(), "no control sits on another at any width" + (clash.empty() ? "" : ": " + clash));
    toolbar->setBounds(NUIRect(100, 100, 360, 32));
    parent->onRender(rend);
    check(findButtonByTooltip(toolbar, "Erase")->getBounds().width > 0.0f, "narrow, the tools stay");

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}
