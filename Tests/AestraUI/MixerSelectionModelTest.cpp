// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Selection System Spec slice 3, mixer: a channel is one selection with its timeline track (decision 4). The mixer
// writes TracksAndChannels keyed by channel id, the key the timeline uses for a lane its channel owns, so both views
// name the same entry. Another surface clears the mixer's selection (decisions 1 and 2). A display default (the
// master shown when nothing is selected) never takes the selection from another surface.

#include "MixerViewModel.h"
#include "SelectionModel.h"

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
    auto* bass = tm.addChannel("Bass");
    tm.buildAndShareSlotMap();
    MixerViewModel vm;
    vm.syncFromEngine(tm, *tm.getChannelSlotMapShared());
    SelectionModel model;
    vm.setSelectionModel(&model);
    const auto kickId = static_cast<int32_t>(kick->getChannelId());
    const auto bassId = static_cast<int32_t>(bass->getChannelId());

    std::cout << "[0] the mixer opens with nothing selected, and a refresh does not pick for the user\n";
    check(vm.getSelectedChannelId() == -1 && !model.active().has_value(), "nothing is selected at the start");
    vm.setSelectedChannelId(kickId);
    vm.setSelectedChannelId(-1);
    vm.syncFromEngine(tm, *tm.getChannelSlotMapShared());
    check(vm.getSelectedChannelId() == -1, "a cleared selection stays clear through a refresh");

    std::cout << "[1] a mixer pick is the one selection, keyed by channel id\n";
    vm.setSelectedChannelId(kickId);
    check(model.active() && model.active()->surface == SelectionSurface::TracksAndChannels &&
              model.active()->primary == MixerViewModel::channelSelectionKey(kickId),
          "the model holds the channel on the tracks-and-channels surface");

    std::cout << "[2] another surface clears the mixer's selection\n";
    model.select(SelectionSurface::ArsenalUnits, {7}, SelectMode::Replace, Reason::Click);
    check(vm.getSelectedChannelId() == -1, "no channel stays selected");

    std::cout << "[3] the model drives the mixer (the timeline selecting that channel's track)\n";
    model.select(SelectionSurface::TracksAndChannels, {MixerViewModel::channelSelectionKey(bassId)}, SelectMode::Replace,
                 Reason::Click);
    check(vm.getSelectedChannelId() == bassId, "the mixer selects the same channel");

    std::cout << "[4] the master has its own key (0 is the model's 'no id')\n";
    check(MixerViewModel::channelSelectionKey(0) != 0 &&
              MixerViewModel::channelSelectionKey(0) != MixerViewModel::channelSelectionKey(kickId),
          "the master's key is non-zero and distinct");

    std::cout << "[5] a display default does not take the selection\n";
    model.select(SelectionSurface::ArsenalUnits, {7}, SelectMode::Replace, Reason::Click);
    vm.setSelectedChannelId(0, /*fromUser*/ false);
    check(model.active() && model.active()->surface == SelectionSurface::ArsenalUnits,
          "the Arsenal keeps the selection while the mixer shows its master");

    std::cout << "[6] clearing a pick clears the model\n";
    vm.setSelectedChannelId(kickId);
    vm.setSelectedChannelId(-1);
    check(!model.active().has_value(), "no active selection");

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES: " + std::to_string(g_failures) + "\n");
    return g_failures == 0 ? 0 : 1;
}
