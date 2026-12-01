// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// RenameCommandTest — rename tracks, lanes and mixer channels: one undo step; each is independent.
// forTrack -> Track.name only, forLane -> Lane.name only, forChannel -> Channel.name only.

#include "Commands/RenameCommand.h"
#include "Models/TrackManager.h"

#include <iostream>
#include <memory>
#include <string>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& label) {
    std::cout << (ok ? "  PASS: " : "FAIL: ") << label << "\n";
    if (!ok) ++g_failures;
}
} // namespace

int main() {
    TrackManager tm;
    auto& pl = tm.getPlaylistModel();
    const auto vox = pl.createLane("Vox");
    auto* voxCh = tm.addChannel("Vox");
    const uint64_t voxTrack = tm.createTrack(vox, "Vox", voxCh->getChannelId());
    const auto bass = pl.createLane("Bass");
    auto* bassCh = tm.addChannel("Low end bus"); // named on its own
    tm.createTrack(bass, "Bass", bassCh->getChannelId());

    std::cout << "[1] names are cleaned\n";
    check(RenameCommand::cleaned("  Lead vox \n") == "Lead vox", "trimmed");
    check(RenameCommand::cleaned("   ").empty(), "blank is empty");
    check(RenameCommand::cleaned(std::string(100, 'a')).size() == RenameCommand::kMaxNameBytes, "capped");

    std::cout << "[2] renaming a track renames ONLY the track\n";
    tm.getCommandHistory().pushAndExecute(RenameCommand::forTrack(tm, vox, " Lead Vox "));
    check(tm.getTrack(voxTrack)->name == "Lead Vox", "track renamed");
    check(pl.getLane(vox)->name == "Vox", "lane name unchanged");
    check(voxCh->getName() == "Vox", "channel name unchanged");
    tm.getCommandHistory().undo();
    check(tm.getTrack(voxTrack)->name == "Vox", "one undo puts the track back");
    tm.getCommandHistory().redo();
    check(tm.getTrack(voxTrack)->name == "Lead Vox", "redo renames the track again");

    std::cout << "[3] renaming a lane renames ONLY the lane\n";
    tm.getCommandHistory().pushAndExecute(RenameCommand::forLane(tm, vox, "Lead Vox Lane"));
    check(pl.getLane(vox)->name == "Lead Vox Lane", "lane renamed");
    check(tm.getTrack(voxTrack)->name == "Lead Vox", "track name unchanged");
    check(voxCh->getName() == "Vox", "channel name unchanged");
    tm.getCommandHistory().undo();
    check(pl.getLane(vox)->name == "Vox", "one undo puts the lane back");

    std::cout << "[4] renaming a channel renames ONLY the channel\n";
    tm.getCommandHistory().pushAndExecute(RenameCommand::forChannel(tm, voxCh->getChannelId(), "Hook"));
    check(voxCh->getName() == "Hook", "channel renamed");
    check(pl.getLane(vox)->name == "Vox" && tm.getTrack(voxTrack)->name == "Lead Vox", "lane and track unchanged");
    tm.getCommandHistory().pushAndExecute(RenameCommand::forChannel(tm, bassCh->getChannelId(), "808 bus"));
    check(bassCh->getName() == "808 bus" && pl.getLane(bass)->name == "Bass", "a separately-named channel keeps its own name");

    std::cout << "[5] no-ops\n";
    check(RenameCommand::forTrack(tm, vox, "Lead Vox")->empty(), "same track name: nothing to do");
    check(RenameCommand::forTrack(tm, vox, "  ")->empty(), "blank track name: nothing to do");
    check(RenameCommand::forLane(tm, vox, "Vox")->empty(), "same lane name: nothing to do");
    check(RenameCommand::forLane(tm, vox, " ")->empty(), "blank lane name: nothing to do");
    check(RenameCommand::forChannel(tm, 0, "Main")->empty(), "the master is not renamed");

    if (g_failures) {
        std::cerr << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "All rename checks passed\n";
    return 0;
}
