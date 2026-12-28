// QA-013 regression: re-selecting a channel's current output must not record an undo step.
//
// The mixer inspector's refresh calls NUIDropdown::setSelectedIndex, which fires the Output
// callback, which calls MixerViewModel::setMainOutputDestination with the route the channel
// already has. That pushed a "Reroute Track" step, which cleared the redo history, so undoing a
// new track left nothing to redo (and a fresh project started with one unsaved change, QA-015).

#include "MixerViewModel.h"

#include "Commands/CommandHistory.h"
#include "Core/ChannelSlotMap.h"
#include "Models/TrackManager.h"

#include <cstdint>
#include <iostream>
#include <memory>
#include <string>

namespace {

using namespace Aestra;

int g_failures = 0;

void expect(bool condition, const std::string& what) {
    std::cout << (condition ? "  ok   " : "  FAIL ") << what << "\n";
    if (!condition)
        ++g_failures;
}

} // namespace

int main() {
    Audio::TrackManager tm;
    Audio::MixerChannel* ch = tm.addChannel("qa013-src");
    expect(ch != nullptr, "channel created");
    if (!ch)
        return 1;
    const uint32_t channelId = ch->getChannelId();

    auto slotMap = tm.getChannelSlotMapShared();
    expect(slotMap != nullptr, "slot map available");
    if (!slotMap)
        return 1;

    MixerViewModel vm;
    vm.setTrackManager(&tm);
    auto& history = tm.getCommandHistory();
    vm.setCommandHistory(&history);
    vm.syncFromEngine(tm, *slotMap);

    const auto* vmChannel = vm.getChannelById(channelId);
    expect(vmChannel != nullptr, "view model has the channel");
    if (!vmChannel)
        return 1;
    const uint32_t current = vmChannel->mainOutputId;
    const size_t undoBefore = history.getUndoStack().size();

    // What the inspector's refresh does: select the route the channel already has.
    vm.setMainOutputDestination(channelId, current);
    expect(history.getUndoStack().size() == undoBefore,
           "re-selecting the current output records no undo step");
    expect(vm.getChannelById(channelId)->mainOutputId == current, "the route is unchanged");

    // A real change is still one undoable step.
    Audio::MixerChannel* bus = tm.addChannel("qa013-bus");
    vm.syncFromEngine(tm, *slotMap);
    expect(bus != nullptr && bus->getChannelId() != current, "a second channel to route to");
    if (bus && bus->getChannelId() != current) {
        const size_t undoBeforeReroute = history.getUndoStack().size();
        vm.setMainOutputDestination(channelId, bus->getChannelId());
        expect(history.getUndoStack().size() == undoBeforeReroute + 1, "a real reroute records one undo step");
        expect(vm.getChannelById(channelId)->mainOutputId == bus->getChannelId(), "the real reroute took effect");
    }

    std::cout << (g_failures ? "FAILED" : "PASSED") << "\n";
    return g_failures ? 1 : 0;
}
