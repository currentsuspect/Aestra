// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Recording-take allocation (SPEC-022): a finished take first lands on the armed lane if the span is free; otherwise
// it REUSES an existing empty/valid take slot rather than minting a new lane while an earlier slot is empty; it never
// overwrites, never reuses a comp master, and preserves lane ordering. Pins recordTakeInPlace / recordTakeOnLane /
// findReusableTakeLane and the one-undoable-step contract.

#include "Commands/RecordTakeInPlace.h"
#include "Commands/CreateLaneCommand.h"
#include "Commands/SetCompRangeCommand.h"
#include "Models/TrackManager.h"

#include <cstdio>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const char* name) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok)
        ++g_failures;
}

ClipInstance makeClip(double startBeat, double durationBeats) {
    ClipInstance c;
    c.id = ClipInstanceID::generate();
    c.startBeat = startBeat;
    c.durationBeats = durationBeats;
    c.durationSeconds = durationBeats;
    return c;
}

struct Rig {
    TrackManager tm;
    PlaylistLaneID take1, take2, take3;
    uint64_t trackId = 0;

    Rig() {
        auto& pl = tm.getPlaylistModel();
        PlaylistLaneID* ids[3] = {&take1, &take2, &take3};
        for (int i = 0; i < 3; ++i) {
            CreateLaneCommand c(pl, "Take " + std::to_string(i + 1));
            c.execute();
            *ids[i] = c.getLaneId();
            if (i == 0)
                trackId = tm.createTrack(*ids[i], "Vox");
            else
                tm.attachLaneToTrack(trackId, *ids[i]);
        }
    }
    const Track* track() const { return tm.getTrack(trackId); }
};
} // namespace

int main() {
    // Armed lane wins when its span is free.
    {
        Rig r;
        auto clip = makeClip(0.0, 4.0);
        check(recordTakeInPlace(r.tm.getPlaylistModel(), r.tm.getCommandHistory(), *r.track(), clip), "armed lane free");
        check(r.tm.getPlaylistModel().findClipLane(clip.id) == r.take1, "take on armed lane");
        check(r.tm.getPlaylistModel().getLaneCount() == 3, "no new lane when armed lane free");
    }

    // Armed lane span taken: reuse an existing EMPTY later take lane, not mint a new lane while a slot is empty.
    {
        Rig r;
        auto& pl = r.tm.getPlaylistModel();
        pl.addClip(r.take1, makeClip(0.0, 4.0)); // armed lane occupied at the span
        const size_t lanesBefore = pl.getLaneCount();
        const uint64_t takeLaneCountBefore = r.track()->laneIds.size();
        auto clip = makeClip(0.0, 4.0);

        check(!recordTakeInPlace(pl, r.tm.getCommandHistory(), *r.track(), clip), "armed lane refuses (span taken)");

        const PlaylistLaneID reusable = findReusableTakeLane(pl, *r.track(), clip, r.track()->activeLaneId);
        check(reusable.isValid(), "an earlier/empty take slot is found");
        check(reusable != r.track()->activeLaneId, "not the taken armed lane");
        check(reusable == r.take2, "first empty owned take lane in order");

        check(recordTakeOnLane(pl, r.tm.getCommandHistory(), r.trackId, reusable, clip), "reuse places take");
        check(pl.findClipLane(clip.id) == reusable, "take placed on reused slot");
        check(pl.getLaneCount() == lanesBefore, "no new lane minted while a slot is empty");
        check(r.track()->laneIds.size() == takeLaneCountBefore, "track lane ordering unchanged");

        // one undo removes it again
        r.tm.getCommandHistory().undo();
        check(pl.findClipLane(clip.id) == PlaylistLaneID{}, "one undo removes the reused take");
    }

    // Reuse a slot whose span is free even if the lane already holds a clip elsewhere; skip occupied spans.
    {
        Rig r;
        auto& pl = r.tm.getPlaylistModel();
        pl.addClip(r.take1, makeClip(0.0, 4.0)); // armed taken at span
        pl.addClip(r.take2, makeClip(8.0, 4.0)); // take2 has a clip elsewhere; span 0..4 still free
        auto clip = makeClip(0.0, 4.0);
        const PlaylistLaneID reusable = findReusableTakeLane(pl, *r.track(), clip, r.take1);
        check(reusable == r.take2, "empty span on a non-empty lane is reusable");
    }

    // Never reuse when every owned take slot at the span is taken; never reuse the comp master.
    {
        Rig r;
        auto& pl = r.tm.getPlaylistModel();
        pl.addClip(r.take1, makeClip(0.0, 4.0));
        pl.addClip(r.take2, makeClip(0.0, 4.0));
        pl.addClip(r.take3, makeClip(0.0, 4.0));
        auto clip = makeClip(0.0, 4.0);
        check(!findReusableTakeLane(pl, *r.track(), clip, r.take1).isValid(), "no slot when all spans taken");

        // with a comp master present, it is skipped
        SetCompRangeCommand(r.tm, r.trackId, 0, 4, r.take1).execute();
        ClipInstance c = makeClip(100.0, 4.0); // a fresh empty span
        // comp master (created by comping) must not be chosen as a recording slot
        PlaylistLaneID compLane = r.track()->compLaneId;
        check(compLane.isValid(), "comp master exists");
        PlaylistLaneID chosen = findReusableTakeLane(pl, *r.track(), c, r.take1);
        check(chosen != compLane, "comp master is never a reusable take slot");
        // A comped track shows its takes newest first under the master, so the top free slot is the newest lane.
        check(chosen == r.take3, "comped track: top (newest) free take slot first");
    }

    std::printf(g_failures == 0 ? "[PASS] RecordTakeInPlaceTest\n" : "[FAIL] RecordTakeInPlaceTest\n");
    return g_failures == 0 ? 0 : 1;
}
