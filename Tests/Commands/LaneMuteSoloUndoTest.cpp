// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Mute and solo from a timeline track header are undoable (owner, 21 Nov 2026: "mute/solo missing from undo").
// The mixer and the Arsenal already went through commands; the track header wrote lane->muted / lane->solo
// directly, so Ctrl+Z skipped them. Each step must also ask for a graph rebuild, or the change is not heard.

#include "Commands/SetLaneMuteSoloCommand.h"
#include "Models/TrackManager.h"

#include <iostream>

using namespace Aestra::Audio;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        std::cerr << "[FAIL] " << what << '\n';
        ++failures;
    }
}
} // namespace

int main() {
    TrackManager tm;
    const PlaylistLaneID id = tm.getPlaylistModel().createLane("Vox");
    auto lane = [&]() { return tm.getPlaylistModel().getLane(id); };
    auto& history = tm.getCommandHistory();
    tm.consumePendingGraphRebuild();

    history.pushAndExecute(std::make_shared<SetLaneMuteSoloCommand>(tm, id, LaneFlag::Mute, true));
    check(lane()->muted, "mute sets the lane muted");
    check(tm.consumePendingGraphRebuild(), "mute asks for a graph rebuild");
    check(history.canUndo(), "mute is on the undo stack");

    history.undo();
    check(!lane()->muted, "undo unmutes the lane");
    check(tm.consumePendingGraphRebuild(), "undo asks for a graph rebuild");

    history.redo();
    check(lane()->muted, "redo mutes it again");

    history.pushAndExecute(std::make_shared<SetLaneMuteSoloCommand>(tm, id, LaneFlag::Solo, true));
    check(lane()->solo && lane()->muted, "solo sets solo and leaves mute alone");
    history.undo();
    check(!lane()->solo && lane()->muted, "undo of solo restores only solo");

    if (failures == 0) std::cout << "Lane mute/solo undo tests passed\n";
    return failures == 0 ? 0 : 1;
}
