// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// QA (adversarial pass, Dec 2026): showing a channel in the mixer inspector is not an edit.
//
// Found by opening an unchanged project with the mixer visible: the title bar said "1 unsaved", undo was live, and
// closing asked to save. gdb put the push here:
//   UIMixerInspector::onUpdate -> NUIDropdown::setSelectedIndex -> (selection callback)
//   -> MixerViewModel::setMainOutputDestination -> CommandHistory::pushAndExecute(SetMainOutputCommand)
// The per-frame sync that makes the Output dropdown show the channel's current output goes through the same
// setter a user's pick does, so the display catching up records a routing edit and marks the project modified.
//
// Real TrackManager, MixerViewModel and UIMixerInspector, wired to the history the app uses; no pixels.

#include "MixerViewModel.h"
#include "UIMixerInspector.h"

#include "Core/ChannelSlotMap.h"
#include "Models/TrackManager.h"

#include <iostream>
#include <string>

using namespace Aestra;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

} // namespace

int main() {
    Audio::TrackManager tm;
    auto* kick = tm.addChannel("Kick");
    auto* bus = tm.addChannel("Drum Bus");
    auto* keys = tm.addChannel("Keys"); // stays on Master
    kick->setMainOutputId(bus->getChannelId());
    tm.buildAndShareSlotMap();

    MixerViewModel vm;
    vm.setTrackManager(&tm);
    vm.setCommandHistory(&tm.getCommandHistory());
    vm.syncFromEngine(tm, *tm.getChannelSlotMapShared());
    int modifiedSignals = 0;
    auto sub = vm.projectModified.subscribe([&]() { ++modifiedSignals; });

    AestraUI::UIMixerInspector inspector(&vm);
    inspector.setBounds({1000, 100, 236, 700});
    inspector.onResize(236, 700);

    const auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) inspector.onUpdate(1.0 / 60.0);
    };
    const auto& history = tm.getCommandHistory();
    const uint64_t before = history.mutationCount();

    std::cout << "[1] a track routed to a bus, shown for a few frames\n";
    vm.setSelectedChannelId(static_cast<int32_t>(kick->getChannelId()));
    frames(5);
    check(!history.canUndo(), "showing it leaves nothing to undo");
    check(history.mutationCount() == before, "the history did not move");
    check(modifiedSignals == 0, "the project is not marked modified");
    check(kick->getMainOutputId() == bus->getChannelId(), "it still goes to the bus");

    std::cout << "[2] a track on Master\n";
    vm.setSelectedChannelId(static_cast<int32_t>(keys->getChannelId()));
    frames(5);
    check(!history.canUndo(), "showing it leaves nothing to undo");
    check(modifiedSignals == 0, "the project is not marked modified");

    std::cout << "[3] switching back and forth between channels\n";
    for (int i = 0; i < 4; ++i) {
        vm.setSelectedChannelId(static_cast<int32_t>((i % 2 ? keys : kick)->getChannelId()));
        frames(2);
    }
    check(!history.canUndo(), "selection changes leave nothing to undo");
    check(modifiedSignals == 0, "the project is not marked modified");
    check(kick->getMainOutputId() == bus->getChannelId(), "the kick still goes to the bus");

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES: " + std::to_string(g_failures) + "\n");
    return g_failures == 0 ? 0 : 1;
}
