// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// When the Arsenal's selected unit goes away and nothing is left to select, the panel says so. It used to stay quiet
// whenever the selection fell to "no unit", so the piano roll, hardware MIDI input and musical typing kept the id of a
// unit that no longer existed, and notes drawn next were saved under it ("MIDI note references missing Arsenal unit").

#include "ArsenalPanel.h"
#include "PatternBrowserPanel.h"
#include "../../Source/Core/SelectionModel.h"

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

namespace {
using namespace Aestra::Audio;
AestraUI::NUIKeyEvent ctrl(AestraUI::NUIKeyCode key) {
    AestraUI::NUIKeyEvent e;
    e.keyCode = key;
    e.modifiers = AestraUI::NUIModifiers::Ctrl;
    e.pressed = true;
    return e;
}
size_t pads(TrackManager& tm, PatternID pattern, UnitID unit) {
    size_t n = 0;
    for (const auto& note : std::get<MidiPayload>(tm.getPatternManager().getPattern(pattern)->payload).notes)
        n += note.unitId == unit ? 1 : 0;
    return n;
}

// An open Arsenal asked for a redraw on every frame, so the app never rested while it was open (28 Dec 2026).
void testRestsWhenStopped() {
    auto tm = std::make_shared<TrackManager>();
    auto arsenal = std::make_shared<ArsenalPanel>(tm);
    arsenal->setBounds({260.0f, 90.0f, 1100.0f, 670.0f});
    arsenal->setVisible(true);
    const auto asksToRedraw = [&] {
        arsenal->setDirty(false);
        arsenal->followTransport();
        return arsenal->isDirty();
    };
    asksToRedraw(); // the first look at the transport
    check(!asksToRedraw(), "nothing plays: no redraw");
    tm->setPosition(2.0);
    check(asksToRedraw(), "the playhead was moved while stopped: a redraw");
    check(!asksToRedraw(), "and then none");
    tm->play();
    check(tm->isPlaying() && asksToRedraw() && asksToRedraw(), "playing: a redraw every frame");
    tm->stop();
    check(asksToRedraw(), "stopped: one more, so no lit step stays behind");
    check(!asksToRedraw(), "and then it rests");
}

// Ctrl+C on one unit, Ctrl+V on another (owner, 22 Dec 2026).
void testPastePads() {
    auto tm = std::make_shared<TrackManager>();
    const UnitID kick = tm->getUnitManager().createUnit("Kick", UnitType::Sampler);
    const UnitID snare = tm->getUnitManager().createUnit("Snare", UnitType::Sampler);
    const UnitID hat = tm->getUnitManager().createUnit("Hat", UnitType::Sampler);
    const auto note = [](UnitID unit, double beat) {
        MidiNote n;
        n.pitch = 60;
        n.startBeat = beat;
        n.durationBeats = 0.25;
        n.velocity = 0.8f;
        n.unitId = unit;
        return n;
    };
    MidiPayload payload;
    payload.notes = {note(kick, 0.0), note(kick, 1.0), note(kick, 2.0), note(hat, 0.5)};
    const PatternID pattern = tm->getPatternManager().createMidiPattern("Beat", 4.0, payload);
    auto arsenal = std::make_shared<ArsenalPanel>(tm);
    arsenal->setBounds({260.0f, 90.0f, 1100.0f, 670.0f});
    arsenal->setVisible(true);
    arsenal->setActivePattern(pattern);
    arsenal->refreshUnits();
    int asked = 0;
    bool answer = false;
    arsenal->setOnConfirmPaste([&](const std::string&, const std::string&, const std::string&,
                                   std::function<void(bool)> reply) { ++asked; reply(answer); });
    using K = AestraUI::NUIKeyCode;
    check(ArsenalPanel::takesCtrlKey(K::C) && ArsenalPanel::takesCtrlKey(K::V), "the app hands the panel Ctrl+C and Ctrl+V");

    arsenal->setSelectedUnit(kick);
    arsenal->onKeyEvent(ctrl(K::C));
    arsenal->setSelectedUnit(snare);
    arsenal->onKeyEvent(ctrl(K::V));
    check(pads(*tm, pattern, snare) == 3 && asked == 0, "an empty unit gets the pads without a question");
    arsenal->onKeyEvent(ctrl(K::V));
    check(pads(*tm, pattern, snare) == 3 && asked == 0, "pasting the same pads again changes and asks nothing");

    arsenal->setSelectedUnit(hat);
    arsenal->onKeyEvent(ctrl(K::V));
    check(asked == 1 && pads(*tm, pattern, hat) == 1, "a unit with pads asks, and Cancel keeps them");
    answer = true;
    arsenal->onKeyEvent(ctrl(K::V));
    check(asked == 2 && pads(*tm, pattern, hat) == 3, "OK replaces them, it does not add to them");
    check(pads(*tm, pattern, kick) == 3, "the copied unit keeps its own");
    tm->getCommandHistory().undo();
    check(pads(*tm, pattern, hat) == 1, "one undo brings the old pads back");

    const UnitID empty = tm->getUnitManager().createUnit("Empty", UnitType::Sampler);
    arsenal->refreshUnits();
    arsenal->setSelectedUnit(empty);
    arsenal->onKeyEvent(ctrl(K::C));
    arsenal->setSelectedUnit(kick);
    arsenal->onKeyEvent(ctrl(K::V));
    check(pads(*tm, pattern, kick) == 3 && asked == 2, "a copy of an empty unit wipes nothing");
}

// Owner, 2026-12-27: Ctrl+D in the Arsenal duplicates the selected sound, or every selected sound.
void testDuplicateKey() {
    using namespace Aestra::Audio;
    using K = AestraUI::NUIKeyCode;
    auto tm = std::make_shared<TrackManager>();
    auto& units = tm->getUnitManager();
    units.createUnit("Kick", UnitType::Sampler);
    const UnitID snare = units.createUnit("Snare", UnitType::Sampler);
    units.createUnit("Hat", UnitType::Sampler);
    auto arsenal = std::make_shared<ArsenalPanel>(tm);
    arsenal->setBounds({260.0f, 90.0f, 1100.0f, 670.0f});
    arsenal->setVisible(true);
    arsenal->refreshUnits();
    const auto count = [&] { return units.getAllUnitIDs().size(); };
    check(ArsenalPanel::takesCtrlKey(K::D), "the app hands the panel Ctrl+D");
    check(!arsenal->onKeyEvent(ctrl(K::D)) && count() == 3, "with nothing selected Ctrl+D is left for the timeline");

    arsenal->setSelectedUnit(snare);
    check(arsenal->onKeyEvent(ctrl(K::D)) && count() == 4, "Ctrl+D copies the selected sound");
    const UnitID copy = arsenal->getSelectedUnitId();
    check(copy != snare && units.getUnit(copy) != nullptr, "and the copy is selected");
    auto held = ctrl(K::D);
    held.repeat = true;
    check(arsenal->onKeyEvent(held) && count() == 4, "holding the key does not fill the rack");
    tm->getCommandHistory().undo();
    arsenal->refreshUnits();
    check(count() == 3, "one undo takes the copy away");

    arsenal->onKeyEvent(ctrl(K::A));
    check(arsenal->onKeyEvent(ctrl(K::D)) && count() == 6, "with three selected it copies all three");
    tm->getCommandHistory().undo();
    check(count() == 3, "in one undo step");
}
} // namespace

int main() {
    testDuplicateKey();
    testRestsWhenStopped();
    testPastePads();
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
        // Decision 7: the editors' target is not a selection. It outlives the clip selection, and reading it does not
        // put an Arsenal selection back.
        check(arsenal->getSelectedUnitId() == a && model.active() && model.active()->surface == SelectionSurface::TimelineClips,
              "another surface's selection keeps the editing target (unit A) without restoring an Arsenal selection");

        arsenal->setSelectedUnit(a);
        check(model.active() && model.active()->surface == SelectionSurface::ArsenalUnits,
              "clicking a unit again replaces the clip selection");
        check(arsenal->getSelectedUnitId() == a, "the selected unit is the editing unit again");

        // Spec decision 7: the editing target outlives another surface's selection and that selection's clear.
        model.select(SelectionSurface::TimelineClips, {77}, SelectMode::Replace, Reason::Click);
        const size_t toldBefore = told.size();
        model.clear(Reason::Key);  // Escape on the clip, or a click on empty timeline
        check(told.size() == toldBefore, "clearing a clip selection does not take the editors' unit away");
        arsenal->setSelectedUnit(a);

        model.clear(Reason::Command);
        check(!model.active(), "clearing the model clears the selection");
        check(!told.empty() && told.back() == 0, "a shared clear tells editors there is no unit to write to");
    }

    {
        // Selection System Spec slice 3: the patterns panel is one surface of the one selection.
        auto tm = std::make_shared<TrackManager>();
        const PatternID a = tm->getPatternManager().createMidiPattern("A", 4.0, MidiPayload{});
        const PatternID b = tm->getPatternManager().createMidiPattern("B", 4.0, MidiPayload{});
        PatternBrowserPanel patterns(tm.get());
        patterns.refreshPatterns();
        Aestra::SelectionModel model;
        patterns.setSelectionModel(&model);

        patterns.setSelectedPatternId(a, /*notify*/ true);
        check(model.active() && model.active()->surface == Aestra::SelectionSurface::PatternsPanel &&
                  model.active()->primary == PatternBrowserPanel::patternSelectionKey(a),
              "a pattern picked in the panel is the one selection");
        model.select(Aestra::SelectionSurface::ArsenalUnits, {9}, Aestra::SelectMode::Replace, Aestra::Reason::Click);
        check(!patterns.getSelectedPatternId().isValid(), "selecting in the Arsenal clears the panel's pattern");
        patterns.setSelectedPatternId(b, /*notify*/ false);
        check(!patterns.getSelectedPatternId().isValid() && model.active()->surface == Aestra::SelectionSurface::ArsenalUnits,
              "a mirror of the edited pattern does not show beside the Arsenal's selection (no linked selection)");
        model.clear(Aestra::Reason::Key);
        patterns.setSelectedPatternId(b, /*notify*/ false);
        check(patterns.getSelectedPatternId() == b && !model.active(), "with nothing selected the mirror shows, and selects nothing");
        check(PatternBrowserPanel::clipSelectionKey(ClipSourceID(a.value)) != PatternBrowserPanel::patternSelectionKey(a),
              "a clip and a pattern with the same number are different selections");
    }

    if (g_failures == 0) std::cout << "ArsenalSelectionClearTest passed\n";
    return g_failures == 0 ? 0 : 1;
}
