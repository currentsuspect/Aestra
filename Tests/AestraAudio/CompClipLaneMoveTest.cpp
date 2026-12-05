// © 2026 Aestra Studios — All Rights Reserved.
//
// CompClipLaneMoveTest — moving a take clip into another lane of its own track keeps the comp playing it (SPEC-022,
// FD-70/FD-71).
//
// The regression: comp state is stored by LANE ID (ranges on the Track), so dragging a take from lane 3 to lane 2 left
// the range pointing at lane 3. The moved clip was no longer named by any range, so the comp overlay painted it as
// unused — "active" to faded in one gesture — while the master kept playing a copy of it, and the next rebuild
// everywhere would have turned that span into a gap.
//
// Pins: the range follows the clip inside its span (and only its span), the master is re-derived from the new lane,
// identity wins over position (a lane reorder cannot re-point a comp), and the gesture undoes as one step that puts the
// master's own clip ids back.

#include "Commands/CompStateCommand.h"
#include "Commands/CompSync.h"
#include "Commands/CreateLaneCommand.h"
#include "Commands/MacroCommand.h"
#include "Commands/MoveClipCommand.h"
#include "Commands/SetCompRangeCommand.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <vector>

using namespace Aestra::Audio;

namespace {

int g_failures = 0;

void check(bool ok, const char* name) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok)
        ++g_failures;
}

ClipInstance makeClip(double startBeat, double durationBeats, uint64_t sourceId) {
    ClipInstance c;
    c.id = ClipInstanceID::generate();
    c.startBeat = startBeat;
    c.durationBeats = durationBeats;
    c.durationSeconds = durationBeats * 0.5; // 120 BPM
    c.sourceId = sourceId;
    return c;
}

std::vector<ClipInstanceID> masterClipIds(PlaylistModel& pl, const Track& track) {
    std::vector<ClipInstanceID> ids;
    if (const PlaylistLane* master = track.compLaneId.isValid() ? pl.getLane(track.compLaneId) : nullptr)
        for (const ClipInstance& c : master->clips) ids.push_back(c.id);
    return ids;
}

/** Three take lanes on one track: take 1 plays [0,4), take 3 plays [4,8), take 2 is the empty slot between them. */
struct Rig {
    std::unique_ptr<TrackManager> owner = std::make_unique<TrackManager>();
    TrackManager& tm = *owner;
    PlaylistLaneID take1, take2, take3;
    ClipInstanceID clip3;
    uint64_t trackId = 0;

    Rig() {
        auto& pl = tm.getPlaylistModel();
        PlaylistLaneID* ids[3] = {&take1, &take2, &take3};
        for (int i = 0; i < 3; ++i) {
            CreateLaneCommand lane(pl, "Take " + std::to_string(i + 1));
            lane.execute();
            *ids[i] = lane.getLaneId();
            if (i == 0)
                trackId = tm.createTrack(*ids[0], "Vox");
            else
                tm.attachLaneToTrack(trackId, *ids[i]);
        }
        pl.addClip(take1, makeClip(0.0, 4.0, 101));
        const ClipInstance c3 = makeClip(4.0, 4.0, 303);
        clip3 = c3.id;
        pl.addClip(take3, c3);

        SetCompRangeCommand(tm, trackId, 0.0, 4.0, take1).execute();
        SetCompRangeCommand(tm, trackId, 4.0, 8.0, take3).execute(); // comp: take1 | take3
    }

    PlaylistModel& pl() { return tm.getPlaylistModel(); }
    Track& track() { return *tm.getTrack(trackId); }
    const PlaylistLane* lane(PlaylistLaneID id) { return pl().getLane(id); }
};

void testMovingACompedTakeKeepsItComped() {
    Rig r;
    PlaylistModel& pl = r.pl();
    const CompSnapshot before = captureComp(pl, r.track());
    const std::vector<ClipInstanceID> masterBefore = masterClipIds(pl, r.track());
    check(r.track().comp.laneAt(5.0) == r.take3, "the comp plays take 3 over [4,8)");

    // lane 3 -> lane 2, the drag the UI performs live.
    check(r.tm.moveClipWithComp(r.clip3, 4.0, r.take2), "the move reports the comp changed");
    check(pl.findClipLane(r.clip3) == r.take2, "the clip is on lane 2");

    // Identity, not position: the range names the lane the clip went to.
    check(r.track().comp.laneAt(5.0) == r.take2, "the range followed the clip to lane 2");
    check(r.track().comp.laneAt(1.0) == r.take1, "the untouched range still plays take 1");
    check(compUsesLane(r.track(), r.take2), "the moved clip is comped — not faded");

    // The master plays the take from its new lane, with the same audio.
    const PlaylistLane* master = r.lane(r.track().compLaneId);
    bool playsTheMovedClip = false;
    for (const ClipInstance& piece : master->clips) {
        if (piece.startBeat >= 3.999 && piece.startBeat < 4.001 && piece.sourceId == 303) playsTheMovedClip = true;
    }
    check(playsTheMovedClip, "the master re-derived [4,8) from lane 2");
    check(r.lane(r.take2)->muted, "a take the comp plays stays silent on its own lane");

    // One undo step for the gesture, as the UI builds it: the move, then the comp state it changed.
    const CompSnapshot after = captureComp(pl, r.track());
    auto macro = std::make_shared<MacroCommand>("Move Clip");
    macro->addCommand(std::make_shared<MoveClipCommand>(pl, r.clip3, 4.0, r.take3, 4.0, r.take2));
    macro->addCommand(std::make_shared<CompStateCommand>(pl, r.tm, r.trackId, before, after));
    r.tm.getCommandHistory().pushAndExecute(macro);

    r.tm.getCommandHistory().undo();
    check(pl.findClipLane(r.clip3) == r.take3, "undo puts the clip back on lane 3");
    check(r.track().comp.laneAt(5.0) == r.take3, "undo puts the range back on lane 3");
    check(masterClipIds(pl, r.track()) == masterBefore, "undo restores the master's own clip ids");
    check(compUsesLane(r.track(), r.take3), "undo re-comped take 3");

    r.tm.getCommandHistory().redo();
    check(pl.findClipLane(r.clip3) == r.take2, "redo moves the clip to lane 2 again");
    check(r.track().comp.laneAt(5.0) == r.take2, "redo re-points the range at lane 2");
}

void testOnlyTheClipsSpanFollows() {
    Rig r;
    PlaylistModel& pl = r.pl();
    // One range on take 3 wider than the clip that moves: only the clip's own span may change lane.
    SetCompRangeCommand(r.tm, r.trackId, 0.0, 8.0, r.take3).execute();
    check(r.track().comp.ranges().size() == 1 && r.track().comp.laneAt(1.0) == r.take3,
          "the comp plays take 3 across [0,8)");

    check(r.tm.moveClipWithComp(r.clip3, 4.0, r.take2), "the move follows the comp");
    check(r.track().comp.laneAt(5.0) == r.take2, "the clip's own span now plays lane 2");
    check(r.track().comp.laneAt(1.0) == r.take3, "the rest of the range stays on the lane that still has audio");
    check(r.track().comp.ranges().size() == 2, "the range was split, not swallowed");
}

void testUnusedClipChangesNothing() {
    Rig r;
    PlaylistModel& pl = r.pl();
    const CompSnapshot before = captureComp(pl, r.track());
    // A clip the comp never plays (take 3 outside every range) changes lane: nothing to follow.
    const ClipInstance dark = makeClip(20.0, 4.0, 505);
    const ClipInstanceID darkId = dark.id;
    pl.addClip(r.take3, dark);
    const CompSnapshot afterAdd = captureComp(pl, r.track());

    check(!r.tm.moveClipWithComp(darkId, 20.0, r.take2), "a move off the comp reports no change");
    check(pl.findClipLane(darkId) == r.take2, "the clip still moved");
    check(compStatesEqual(afterAdd, captureComp(pl, r.track())), "the comp is untouched");
    (void)before;
}

void testMasterLaneIsNeverAFollowSourceOrTarget() {
    Rig r;
    PlaylistModel& pl = r.pl();
    const PlaylistLaneID master = r.track().compLaneId;
    const CompRanges rangesBefore = r.track().comp;
    const std::vector<ClipInstanceID> piecesBefore = masterClipIds(pl, r.track());

    // Into the master: no follow. The master's clips are DERIVED from the comp, so a take dropped on it is not a
    // comp source and must not become a range. (Dropping onto the derived row at all is its own hazard — the next
    // rebuild replaces that lane's clips — and is not what this contract is about.)
    check(!r.tm.moveClipWithComp(r.clip3, 4.0, master), "a move into the master does not follow");
    check(r.track().comp == rangesBefore, "the ranges are untouched by a move into the master");
    check(r.track().comp.laneAt(5.0) == r.take3, "the range still names lane 3");
    check(r.lane(r.take3) && r.lane(r.take3)->clips.empty(), "the take left its lane (the model did move it)");

    // The derived pieces are still the ones the comp rebuilt — the moved clip is not one of them.
    const std::vector<ClipInstanceID> piecesAfter = masterClipIds(pl, r.track());
    bool keptEveryPiece = true;
    for (const ClipInstanceID& id : piecesBefore) {
        if (std::find(piecesAfter.begin(), piecesAfter.end(), id) == piecesAfter.end()) keptEveryPiece = false;
    }
    check(keptEveryPiece, "the comp's own pieces survive a move into the master");
}

void testIdentityBeatsPosition() {
    Rig r;
    PlaylistModel& pl = r.pl();
    r.tm.moveClipWithComp(r.clip3, 4.0, r.take2);
    const int numberBefore = r.track().laneNumber(r.take2);

    // Reorder the track's lanes: the comp must resolve by lane id, so the played lane cannot change.
    r.tm.moveLaneWithinTrack(r.trackId, r.take2, 0);
    check(r.track().laneNumber(r.take2) != numberBefore, "the lane's position really changed");
    check(r.track().comp.laneAt(5.0) == r.take2, "the comp still plays the same lane after a reorder");
    check(compUsesLane(r.track(), r.take2), "still comped after the reorder");
}

void testCrossTrackMoveDoesNotFollow() {
    Rig r;
    PlaylistModel& pl = r.pl();
    // A second track's lane: a take moved to another track is no longer this comp's take.
    CreateLaneCommand other(pl, "Other");
    other.execute();
    const PlaylistLaneID otherLane = other.getLaneId();
    const uint64_t otherTrack = r.tm.createTrack(otherLane, "Bv");
    check(otherTrack != 0, "second track created");

    const CompSnapshot before = captureComp(pl, r.track());
    check(!r.tm.moveClipWithComp(r.clip3, 4.0, otherLane), "a cross-track move reports no change");
    check(compStatesEqual(before, captureComp(pl, r.track())), "the comp is untouched by a cross-track move");
}

} // namespace

int main() {
    std::printf("CompClipLaneMoveTest\n");
    testMovingACompedTakeKeepsItComped();
    testOnlyTheClipsSpanFollows();
    testUnusedClipChangesNothing();
    testMasterLaneIsNeverAFollowSourceOrTarget();
    testIdentityBeatsPosition();
    testCrossTrackMoveDoesNotFollow();

    if (g_failures == 0) {
        std::printf("[PASS] CompClipLaneMoveTest\n");
        return 0;
    }
    std::printf("[FAIL] CompClipLaneMoveTest (%d failures)\n", g_failures);
    return 1;
}
