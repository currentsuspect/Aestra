// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// When the Arsenal's selected unit goes away and nothing is left to select, the panel says so. It used to stay quiet
// whenever the selection fell to "no unit", so the piano roll, hardware MIDI input and musical typing kept the id of a
// unit that no longer existed, and notes drawn next were saved under it ("MIDI note references missing Arsenal unit").

#include "ArsenalPanel.h"

#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cout << "[FAIL] " << what << "\n";
        ++g_failures;
    }
}
} // namespace

int main() {
    using namespace Aestra::Audio;

    {
        // The last unit deleted from the Arsenal.
        auto tm = std::make_shared<TrackManager>();
        const UnitID only = tm->getUnitManager().createUnit("Keys", UnitType::Sampler);
        auto arsenal = std::make_shared<ArsenalPanel>(tm);
        arsenal->setBounds({260.0f, 90.0f, 1100.0f, 670.0f});
        arsenal->setVisible(true);
        std::vector<UnitID> told;
        arsenal->setOnSelectedUnitChanged([&](UnitID id) { told.push_back(id); });
        arsenal->refreshUnits();
        arsenal->setSelectedUnit(only);
        check(!told.empty() && told.back() == only, "control: selecting the unit is passed on");

        arsenal->setOnConfirmDelete([](const std::string&, const std::string&, const std::string&,
                                       std::function<void(bool)> answer) { answer(true); });
        AestraUI::NUIKeyEvent del;
        del.keyCode = AestraUI::NUIKeyCode::Delete;
        del.pressed = true;
        arsenal->onKeyEvent(del); // Delete, then Delete in the confirm dialog
        check(tm->getUnitManager().getAllUnitIDs().empty(), "control: the only unit deletes");
        check(!told.empty() && told.back() == 0, "deleting the last unit tells the editors there is no unit to write to");
    }

    {
        // The selected unit gone from under the panel (a new or other project without it), then a refresh.
        auto tm = std::make_shared<TrackManager>();
        auto& units = tm->getUnitManager();
        units.createUnit("Kick", UnitType::Sampler);
        const UnitID chords = units.createUnit("Chords", UnitType::Sampler);
        auto arsenal = std::make_shared<ArsenalPanel>(tm);
        arsenal->setBounds({260.0f, 90.0f, 1100.0f, 670.0f});
        arsenal->setVisible(true);
        std::vector<UnitID> told;
        arsenal->setOnSelectedUnitChanged([&](UnitID id) { told.push_back(id); });
        arsenal->refreshUnits();
        arsenal->setSelectedUnit(chords);

        units.clear();
        arsenal->refreshUnits();
        check(!told.empty() && told.back() == 0, "a refresh that finds no unit left passes on no unit");

        told.clear();
        arsenal->refreshUnits();
        check(told.empty(), "with nothing selected before or after, a refresh stays quiet");
    }

    {
        // The panel's selection lives in the shared model when one is injected: one select app-wide.
        using namespace Aestra;
        auto tm = std::make_shared<TrackManager>();
        const UnitID a = tm->getUnitManager().createUnit("Kick", UnitType::Sampler);
        tm->getUnitManager().createUnit("Snare", UnitType::Sampler);
        SelectionModel model;
        auto arsenal = std::make_shared<ArsenalPanel>(tm);
        arsenal->setBounds({260.0f, 90.0f, 1100.0f, 670.0f});
        arsenal->setVisible(true);
        arsenal->setSelectionModel(&model);
        std::vector<UnitID> told;
        arsenal->setOnSelectedUnitChanged([&](UnitID id) { told.push_back(id); });
        arsenal->refreshUnits();
        arsenal->setSelectedUnit(a);
        check(model.active() && model.active()->surface == SelectionSurface::ArsenalUnits &&
                  model.active()->ids == std::vector<uint64_t>{a},
              "an Arsenal unit selection lives in the shared model");

        model.select(SelectionSurface::TimelineClips, {77}, SelectMode::Replace, Reason::Click);
        check(!model.isSelected({SelectionSurface::ArsenalUnits, a}),
              "one select: a timeline clip selection replaces the Arsenal's unit");
        check(arsenal->getSelectedUnitId() == 0, "another surface's selection leaves the Arsenal with no editing unit");

        arsenal->setSelectedUnit(a);
        check(model.active() && model.active()->surface == SelectionSurface::ArsenalUnits,
              "clicking a unit again replaces the clip selection");
        check(arsenal->getSelectedUnitId() == a, "the selected unit is the editing unit again");

        model.clear(Reason::Command);
        check(!model.active(), "clearing the model clears the selection");
        check(!told.empty() && told.back() == 0, "a shared clear tells editors there is no unit to write to");
    }

    if (g_failures == 0) std::cout << "ArsenalSelectionClearTest passed\n";
    return g_failures == 0 ? 0 : 1;
}
