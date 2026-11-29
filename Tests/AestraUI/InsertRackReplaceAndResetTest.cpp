// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// InsertRackReplaceAndResetTest — the mixer inspector's insert rack: replacing a plugin in place, and the
// dry/wet knob returning to its default on a double-click.
//
// Reported by the founder: "the knob for inserts doesn't reset on double-click" and "there is no way to
// replace — once you've placed a plugin you only delete it and add another". The rack hit-tested the knob
// first on every left press, so the second press of a double-click just grabbed the knob again and started
// another drag; and its right-click menu offered only Bypass and Delete.

#include "Widgets/PluginBrowserPanel.h"
#include "NUIContextMenu.h"
#include "../Support/NullRenderer.h"

#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace AestraUI;

namespace {

int failures = 0;

void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << std::endl;
    if (!condition) ++failures;
}

NUIMouseEvent press(const NUIPoint& at, NUIMouseButton button, bool doubleClick = false) {
    NUIMouseEvent e;
    e.type = NUIMouseEventType::Down;
    e.position = at;
    e.button = button;
    e.pressed = true;
    e.doubleClick = doubleClick;
    return e;
}

NUIMouseEvent release(const NUIPoint& at, NUIMouseButton button) {
    NUIMouseEvent e;
    e.type = NUIMouseEventType::Up;
    e.position = at;
    e.button = button;
    e.released = true;
    return e;
}

// The rack's first row: y = bounds.y + 8, and the dry/wet knob sits at the row's right edge.
constexpr float kRackTop = 8.0f;
constexpr float kRowMid = kRackTop + EffectChainRack::rowHeight() * 0.5f;
constexpr float kKnobX = 300.0f - 8.0f - 22.0f + 9.0f; // slotRect.right() - knobSize - 4 + half the knob

std::shared_ptr<EffectChainRack> populatedRack() {
    auto rack = std::make_shared<EffectChainRack>();
    rack->setBounds(NUIRect(0.0f, 0.0f, 300.0f, 400.0f));
    EffectChainRack::EffectSlotInfo slot;
    slot.name = "Aestra EQ";
    slot.isEmpty = false;
    slot.dryWet = 0.4f;
    rack->setSlot(0, slot);
    return rack;
}

NUIContextMenu* openMenu(EffectChainRack& rack, float y) {
    rack.onMouseEvent(press(NUIPoint(40.0f, y), NUIMouseButton::Right));
    for (const auto& child : rack.getChildren()) {
        if (auto menu = std::dynamic_pointer_cast<NUIContextMenu>(child)) {
            if (menu->isVisible()) return menu.get();
        }
    }
    return nullptr;
}

NUIContextMenuItem* itemNamed(NUIContextMenu* menu, const std::string& text) {
    if (!menu) return nullptr;
    for (const auto& item : menu->getItems()) {
        if (item && item->getText() == text) return item.get();
    }
    return nullptr;
}

// A double-click on the dry/wet knob puts the insert back to fully wet, the value a fresh insert has.
void testKnobDoubleClickResetsToWet() {
    auto rack = populatedRack();
    std::vector<std::pair<int, float>> mixes;
    rack->setOnSlotMixChanged([&mixes](int slot, float mix) { mixes.emplace_back(slot, mix); });

    const NUIPoint knob(kKnobX, kRowMid);
    // The presses carry no doubleClick flag: the platform pairing is not what makes this work.
    rack->onMouseEvent(press(knob, NUIMouseButton::Left));
    rack->onMouseEvent(release(knob, NUIMouseButton::Left));
    check(mixes.empty(), "one press on the knob does not reset it");

    rack->onMouseEvent(press(knob, NUIMouseButton::Left));
    check(mixes.size() == 1 && mixes.back().first == 0 && mixes.back().second == 1.0f,
          "a second press on the same knob resets that slot to fully wet");
    check(rack->getSlot(0).dryWet == 1.0f, "and the row reads wet");
}

// The platform's own doubleClick flag works too, for a backend that sets it.
void testPlatformDoubleClickFlagResets() {
    auto rack = populatedRack();
    float mix = -1.0f;
    rack->setOnSlotMixChanged([&mix](int, float value) { mix = value; });

    rack->onMouseEvent(press(NUIPoint(kKnobX, kRowMid), NUIMouseButton::Left, /*doubleClick=*/true));
    check(mix == 1.0f, "a press carrying the platform doubleClick flag resets the knob");
}

// A single press on the knob still starts a drag: the reset must not swallow the ordinary gesture.
void testSinglePressStillDrags() {
    auto rack = populatedRack();
    std::vector<float> mixes;
    rack->setOnSlotMixChanged([&mixes](int, float mix) { mixes.push_back(mix); });

    const NUIPoint knob(kKnobX, kRowMid);
    rack->onMouseEvent(press(knob, NUIMouseButton::Left));
    NUIMouseEvent drag;
    drag.type = NUIMouseEventType::Drag;
    drag.button = NUIMouseButton::Left;
    drag.position = knob;
    drag.delta = NUIPoint(-20.0f, 0.0f); // left = down
    rack->onMouseEvent(drag);

    check(!mixes.empty() && mixes.back() < 0.4f, "a single press and drag still lowers the dry/wet");
}

// Right-clicking a populated slot offers a replace that names the slot it was opened on.
void testContextMenuOffersReplace() {
    auto rack = populatedRack();
    int replaced = -1;
    int removed = -1;
    rack->setOnSlotReplaceRequested([&replaced](int slot) { replaced = slot; });
    rack->setOnSlotRemoveRequested([&removed](int slot) { removed = slot; });

    NUIContextMenu* menu = openMenu(*rack, kRowMid);
    check(menu != nullptr, "right-clicking a populated insert opens a menu");

    NUIContextMenuItem* replace = itemNamed(menu, "Replace...");
    check(replace != nullptr, "the menu offers Replace...");
    check(itemNamed(menu, "Delete") != nullptr, "and still offers Delete");
    check(itemNamed(menu, "Bypass") != nullptr || itemNamed(menu, "Enable") != nullptr, "and still offers the bypass");

    if (replace && replace->getOnClick()) replace->getOnClick()();
    check(replaced == 0, "choosing Replace names the slot the menu was opened on");
    check(removed == -1, "and deletes nothing on its own");
}

// Delete and bypass keep working after the menu was rebuilt around them.
void testContextMenuDeleteAndBypassStillFire() {
    {
        auto rack = populatedRack();
        int removed = -1;
        rack->setOnSlotRemoveRequested([&removed](int slot) { removed = slot; });
        NUIContextMenuItem* del = itemNamed(openMenu(*rack, kRowMid), "Delete");
        check(del && del->getOnClick(), "Delete is present and clickable");
        if (del && del->getOnClick()) del->getOnClick()();
        check(removed == 0, "Delete names the slot it was opened on");
    }
    {
        auto rack = populatedRack();
        bool bypassed = false;
        rack->setOnSlotBypassToggled([&bypassed](int, bool state) { bypassed = state; });
        NUIContextMenuItem* item = itemNamed(openMenu(*rack, kRowMid), "Bypass");
        check(item && item->getOnClick(), "Bypass is present and clickable");
        if (item && item->getOnClick()) item->getOnClick()();
        check(bypassed, "Bypass bypasses the slot");
    }
}


// Records rounded-rect fills so the row's painted bounds can be asserted.
class FillRecorder : public Aestra::Testing::NullRenderer {
public:
    std::vector<std::pair<NUIRect, NUIColor>> rounded;
    void fillRoundedRect(const NUIRect& rect, float, const NUIColor& color) override { rounded.emplace_back(rect, color); }
};

bool sameRect(const NUIRect& a, const NUIRect& b) {
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

// The row fill on @p slot, or nullptr when nothing was painted for it.
const NUIColor* rowFill(const FillRecorder& rec, const NUIRect& slot) {
    for (const auto& [rect, color] : rec.rounded) {
        if (sameRect(rect, slot)) return &color;
    }
    return nullptr;
}

// An empty slot's row is the add row, not a menu target.
void testEmptySlotOpensNoMenu() {
    auto rack = std::make_shared<EffectChainRack>();
    rack->setBounds(NUIRect(0.0f, 0.0f, 300.0f, 400.0f));
    check(openMenu(*rack, kRowMid) == nullptr, "right-clicking the add row opens no menu");
}


// An empty insert is a quiet row with the same bounds as a filled one, not a hole; hover lifts it the same way.
void testEmptyInsertsAreFilledWithHoverBounds() {
    auto rack = std::make_shared<EffectChainRack>();
    rack->setBounds(NUIRect(100.0f, 50.0f, 240.0f, 400.0f));
    // One empty slot is drawn when nothing is inserted: the "Add an effect" row.
    const NUIRect kSlot(104.0f, 58.0f, 232.0f, 28.0f); // rack inset 4, first row at y+8, 28 high

    FillRecorder atRest;
    rack->onRender(atRest);
    const NUIColor* resting = rowFill(atRest, kSlot);
    check(resting != nullptr, "an empty insert paints a row, not nothing");

    NUIMouseEvent move;
    move.type = NUIMouseEventType::Move;
    move.button = NUIMouseButton::None;
    move.position = NUIPoint(120.0f, 58.0f + 14.0f);
    rack->onMouseEvent(move);

    FillRecorder hovered;
    rack->onRender(hovered);
    const NUIColor* hoverFill = rowFill(hovered, kSlot);
    check(hoverFill != nullptr, "hovering the empty insert paints the same row");
    check(resting && hoverFill && *resting != *hoverFill, "and lifts it the way a filled insert lifts on hover");

    // Same bounds as a filled insert, resting and hovered.
    auto filled = populatedRack();
    filled->setBounds(NUIRect(100.0f, 50.0f, 240.0f, 400.0f));
    FillRecorder filledRest;
    filled->onRender(filledRest);
    const NUIColor* filledFill = rowFill(filledRest, kSlot);
    check(filledFill != nullptr, "a filled insert paints the same row");
    check(resting && filledFill && *resting == *filledFill, "an empty insert rests at the filled insert's colour");
}

} // namespace

int main() {
    testKnobDoubleClickResetsToWet();
    testPlatformDoubleClickFlagResets();
    testSinglePressStillDrags();
    testContextMenuOffersReplace();
    testContextMenuDeleteAndBypassStillFire();
    testEmptySlotOpensNoMenu();
    testEmptyInsertsAreFilledWithHoverBounds();

    if (failures != 0) {
        std::cout << failures << " insert-rack check(s) failed\n";
        return 1;
    }
    std::cout << "All insert-rack replace and reset checks passed\n";
    return 0;
}
