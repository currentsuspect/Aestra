// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Owner report (2026-10-11): "when I have loaded a one-shot into the Arsenal unit, right-clicking it
// should have the option Open in Piano Roll." The item was offered only for Instrument units, and
// the row menu opened only from the name label. A loaded one-shot is a Sampler unit.
//
// Pins: Sampler and 808 units offer "Open in piano roll" and it calls the open-pattern callback with
// the unit's pattern; an Audio unit does not; a right-press on the step grid is still the erase gesture
// and opens no menu; the menu opens from the row outside the grid, not only from the name label.

#include "NUIContextMenu.h"
#include "PatternSource.h"
#include "TrackManager.h"
#include "UnitRow.h"
#include "../../Tests/Support/NullRenderer.h"

#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace AestraUI;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

NUIMouseEvent rightPress(float x, float y) {
    NUIMouseEvent e;
    e.type = NUIMouseEventType::Down;
    e.position = {x, y};
    e.button = NUIMouseButton::Right;
    e.pressed = true;
    return e;
}

struct Rig {
    std::shared_ptr<Aestra::Audio::TrackManager> tm{std::make_shared<Aestra::Audio::TrackManager>()};
    std::shared_ptr<NUIComponent> root{std::make_shared<NUIComponent>()};
    std::shared_ptr<UnitRow> row;
    Aestra::Audio::PatternID patternId{};
    Aestra::Audio::PatternID opened{};
    Aestra::Audio::UnitID openedUnit = 0;
    bool openedCalled = false;

    explicit Rig(Aestra::Audio::UnitType type) {
        auto& units = tm->getUnitManager();
        const auto id = units.createUnit("One-shot", type);
        patternId = tm->getPatternManager().createPattern();
        tm->getPatternManager().applyPatch(patternId, [](Aestra::Audio::PatternSource& p) {
            p.type = Aestra::Audio::PatternSource::Type::Midi;
            p.lengthBeats = 4.0;
            p.payload = Aestra::Audio::MidiPayload{};
        });
        if (auto* u = units.getUnit(id)) u->defaultPatternId = patternId;
        row = std::make_shared<UnitRow>(tm, units, id, patternId);
        row->setStepCount(16);
        row->setOnOpenPatternEditor([this](Aestra::Audio::PatternID pid, Aestra::Audio::UnitID uid) { opened = pid; openedUnit = uid; openedCalled = true; });
        row->updateState();
        root->setBounds({0, 0, 700, 400});
        root->addChild(row);
        row->setBounds({0, 0, 700, 56});
    }

    std::shared_ptr<NUIContextMenu> visibleMenu() const {
        for (const auto& c : root->getChildren())
            if (auto m = std::dynamic_pointer_cast<NUIContextMenu>(c))
                if (m->isVisible()) return m;
        return nullptr;
    }
    static int indexOf(const std::shared_ptr<NUIContextMenu>& m, const std::string& label) {
        for (int i = 0; i < m->getItemCount(); ++i)
            if (auto it = m->getItem(i); it && it->getText() == label) return i;
        return -1;
    }
};

// Geometry of the 700x56 row: control width 330, separator 330, step grid from x ~345 onwards.
constexpr float kRowY = 28.0f;
constexpr float kNameX = 60.0f;   // inside the control area, left of the pills
constexpr float kGridX = 450.0f;  // on the step grid (the control block is 330 px wide at this width)

// Owner, 22 Dec 2026: the last row's name was written below the Arsenal panel. A row half scrolled out of the list draws
// no text outside it: each drawText must be under a clip that ends inside the list.
struct ClipSpy : Aestra::Testing::NullRenderer {
    NUIRect list;
    float dy = 0.0f;
    bool clipped = false;
    NUIRect clip;
    std::string spilled;
    int drawn = 0;
    void pushTransform(float, float y, float = 1.0f) override { dy += y; stack.push_back(y); }
    void popTransform() override { if (!stack.empty()) { dy -= stack.back(); stack.pop_back(); } }
    void setClipRect(const NUIRect& r) override { clipped = true; clip = NUIRect(r.x, r.y + dy, r.width, r.height); }
    void clearClipRect() override { clipped = false; }
    void drawText(const std::string& text, const NUIPoint&, float, const NUIColor&) override {
        ++drawn;
        if (!clipped || clip.bottom() > list.bottom() + 0.5f || clip.y < list.y - 0.5f) spilled += "[" + text + "]";
    }
    std::vector<float> stack;
};

void testAHalfScrolledRowStaysInTheList() {
    for (const float y : {380.0f, 60.0f}) { // cut at the bottom, cut at the top
        Rig rig(Aestra::Audio::UnitType::Sampler);
        rig.row->setBounds({0, y, 700, 44});
        rig.row->setViewport({0, 80, 700, 320});
        ClipSpy spy;
        spy.list = {0, 80, 700, 320};
        rig.row->onRender(spy);
        check(spy.drawn > 0 && spy.spilled.empty(), "a row cut by the list's edge writes nothing past it " + spy.spilled);
    }
}

} // namespace

int main() {
    testAHalfScrolledRowStaysInTheList();
    { // the palette at the foot of a sound's menu: its own colour and its channel's, one undo step
        Rig r(Aestra::Audio::UnitType::Sampler);
        auto& units = r.tm->getUnitManager();
        auto* bus = r.tm->addChannel("Bus");
        const uint32_t busId = bus->getChannelId();
        bus->setTrackColorIndex(3);
        units.setUnitMixerChannel(r.row->getUnitId(), busId);
        r.row->updateState();
        const uint32_t before = units.getUnit(r.row->getUnitId())->color;
        r.row->onMouseEvent(rightPress(kNameX, kRowY));
        auto menu = r.visibleMenu();
        const auto last = menu ? menu->getItem(menu->getItemCount() - 1) : nullptr;
        check(last && last->getColors().size() == 8 && last->getChosen() == 2, "the menu ends in eight colours, the one it wears ringed");
        if (last) last->choose(3); // the fourth square: Sky Blue, palette 4
        check(r.tm->getChannelById(busId)->getTrackColorIndex() == 4 && units.getUnit(r.row->getUnitId())->color == 0xFF10B6F3u,
              "picking one colours the sound and the channel it wears the colour of");
        r.tm->getCommandHistory().undo();
        check(r.tm->getChannelById(busId)->getTrackColorIndex() == 3 && units.getUnit(r.row->getUnitId())->color == before,
              "and one undo takes both back");
    }
    {
        Rig r(Aestra::Audio::UnitType::Sampler);
        r.row->onMouseEvent(rightPress(kNameX, kRowY));
        auto menu = r.visibleMenu();
        check(menu != nullptr, "a right-click on a loaded one-shot's row opens the row menu");
        const int idx = menu ? Rig::indexOf(menu, "Open in piano roll") : -1;
        check(idx >= 0, "a Sampler unit offers 'Open in Piano Roll'");
        if (menu && idx >= 0) {
            if (auto cb = menu->getItem(idx)->getOnClick()) cb();
            check(r.openedCalled && r.opened == r.patternId, "choosing it opens the unit's own pattern in the piano roll");
            check(r.openedUnit == r.row->getUnitId(), "and names the row's unit, so the piano roll edits that unit's notes");
        }
    }
    {
        // The output reads by name and colour, not by a channel number (V81-AR1, FD-27 point 2).
        Rig r(Aestra::Audio::UnitType::Sampler);
        check(r.row->outputName() == "Master" && r.row->outputColorIndex() == -1, "a unit on the master says Master");
        auto* bus = r.tm->addChannel("Drum Bus");
        bus->setTrackColorIndex(3);
        auto& units = r.tm->getUnitManager();
        units.setUnitMixerChannel(r.row->getUnitId(), bus->getChannelId());
        r.row->updateState();
        check(r.row->outputName() == "Drum Bus", "routed to a channel it names that channel, not its number");
        check(r.row->outputColorIndex() == 3, "and carries that channel's colour");
        r.row->setBounds({0, 0, 700, 44});
        check(r.row->getBounds().height == 44.0f, "the row is 44 px in the grouped rack");
    }
    {
        Rig r(Aestra::Audio::UnitType::PitchedSampler);
        r.row->onMouseEvent(rightPress(kNameX, kRowY));
        auto menu = r.visibleMenu();
        check(menu && Rig::indexOf(menu, "Open in piano roll") >= 0, "an 808 (pitched sampler) unit offers it too");
    }
    {
        Rig r(Aestra::Audio::UnitType::Audio);
        r.row->onMouseEvent(rightPress(kNameX, kRowY));
        auto menu = r.visibleMenu();
        check(!menu || Rig::indexOf(menu, "Open in piano roll") < 0, "an Audio unit has no pattern to open, so no item");
    }
    {
        Rig r(Aestra::Audio::UnitType::Sampler);
        r.row->onMouseEvent(rightPress(kGridX, kRowY));
        check(r.visibleMenu() == nullptr, "a right-press on the step grid is still the erase gesture and opens no menu");
    }
    {
        // "+ Add Channel" in the Arsenal router: create a mixer channel and route this unit to it, one undoable step.
        Rig r(Aestra::Audio::UnitType::Sampler);
        auto& units = r.tm->getUnitManager();
        const size_t channelsBefore = r.tm->getChannelCount();
        const Aestra::Audio::UnitID unitId = r.row->getUnitId();
        const uint32_t originalRoute = units.getUnitMixerChannel(unitId);

        r.row->showMixerRoutingMenu({0.0f, 0.0f});
        auto menu = r.visibleMenu();
        const int idx = menu ? Rig::indexOf(menu, "+ Add Channel") : -1;
        check(menu != nullptr, "routing menu opens");
        check(idx >= 0, "Arsenal router offers '+ Add Channel'");
        if (menu && idx >= 0) {
            if (auto cb = menu->getItem(idx)->getOnClick()) cb();
            check(r.tm->getChannelCount() == channelsBefore + 1, "+ Add Channel creates a mixer channel");
            const uint32_t routed = units.getUnitMixerChannel(unitId);
            check(routed != originalRoute, "unit re-routed off its previous channel");
            check(r.tm->getChannelById(routed) != nullptr, "unit routed to the newly created channel");
            check(r.row->outputName() != "Master", "output selection updates to the new channel");

            r.tm->getCommandHistory().undo();
            check(r.tm->getChannelCount() == channelsBefore, "undo removes the created channel");
            check(units.getUnitMixerChannel(unitId) == originalRoute, "undo restores routing");
        }
    }
    std::cout << (g_failures == 0 ? "[PASS] UnitRowContextMenuTest\n" : "[FAIL] UnitRowContextMenuTest\n");
    return g_failures == 0 ? 0 : 1;
}
