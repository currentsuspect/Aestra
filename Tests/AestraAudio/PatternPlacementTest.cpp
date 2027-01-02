// © 2026 Aestra Studios — All Rights Reserved.
// PatternPlacementTest: where "Place in timeline" puts a pattern.

#include "Models/PatternPlacement.h"

#include <iostream>
#include <string>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok)
        ++g_failures;
}
} // namespace

int main() {
    constexpr uint64_t A = 1, B = 2;
    std::cout << "[1] the first copy goes to the first bar\n";
    auto t = planPlacement({}, 0, {}, A, 8.0, 4.0);
    check(t.startBeat == 0.0, "an empty song: from the start");
    check(t.lane == -1, "no lanes at all: make one");
    t = planPlacement({}, 3, {true, true, true}, A, 8.0, 4.0);
    check(t.startBeat == 0.0 && t.lane == 0, "an empty arrangement: first eligible lane, from the start");

    std::cout << "[2] a repeat press stacks after the last copy\n";
    std::vector<PlacedClip> clips{{0, 0.0, 8.0, A}};
    t = planPlacement(clips, 1, {true}, A, 8.0, 4.0);
    check(t.startBeat == 8.0 && t.lane == 0, "the next copy follows the last on the same lane");
    // Same pattern on lane 0 (eligible) -> stacks after it on lane 0.
    check(t.lane == 0, "same pattern on lane 0, eligible: stacks after it on lane 0");
    clips.push_back({0, 8.0, 16.0, A});
    t = planPlacement(clips, 1, {true}, A, 8.0, 4.0);
    check(t.startBeat == 16.0, "and again after that");

    std::cout << "[3] a clip is never placed over another; no gaps on lanes that hold other content\n";
    // Lane 0 holds a DIFFERENT pattern with a free gap; lane 1 empty and eligible -> lane 1.
    std::vector<PlacedClip> gap{{0, 4.0, 8.0, B}};
    t = planPlacement(gap, 2, {true, true}, A, 4.0, 4.0);
    check(t.lane == 1, "a free gap on a busy lane is not used; an empty lane is");
    // Lane 0 holds a different pattern, no other lanes -> new track (-1), never the gap on lane 0.
    t = planPlacement(gap, 1, {true}, A, 4.0, 4.0);
    check(t.lane == -1, "a lane holding other patterns is never a target, gaps included; a new track instead");
    // Never placed over another clip.
    std::vector<PlacedClip> busy{{0, 0.0, 8.0, A}, {0, 8.0, 12.0, B}};
    t = planPlacement(busy, 1, {true}, A, 8.0, 4.0);
    check(t.lane == -1, "same pattern in the way of its own stack: no room, a new track");
    // A clip that only touches the edge does not overlap (same-pattern stacking case).
    std::vector<PlacedClip> touching{{0, 0.0, 4.0, A}, {0, 8.0, 12.0, B}};
    t = planPlacement(touching, 1, {true}, A, 4.0, 4.0);
    check(t.lane == 0 && t.startBeat == 4.0, "a clip that only touches the edge does not overlap");

    std::cout << "[4] only COMPLETELY EMPTY eligible lanes take a new pattern\n";
    // Lane 0 empty but NOT eligible (take/comp/audio); lane 1 empty eligible -> lane 1.
    t = planPlacement({}, 2, {false, true}, A, 8.0, 4.0);
    check(t.lane == 1, "an empty lane that is not eligible is skipped; first empty eligible lane wins");
    t = planPlacement({}, 3, {true, false, true}, A, 8.0, 4.0);
    check(t.lane == 0, "the first eligible empty lane in order wins");
    // Only non-eligible empty lanes -> new track (-1).
    t = planPlacement({}, 3, {false, false, false}, A, 8.0, 4.0);
    check(t.lane == -1, "only non-eligible empty lanes: a new track");
    // A lane holding other patterns is not empty, even when it is eligible.
    std::vector<PlacedClip> other{{0, 0.0, 4.0, B}};
    t = planPlacement(other, 2, {true, true}, A, 8.0, 4.0);
    check(t.lane == 1, "an eligible lane that holds other patterns is not empty");
    // A lane index outside the vector is not eligible.
    t = planPlacement({}, 2, {true}, A, 8.0, 4.0);
    check(t.lane == 0, "a lane index outside laneEligible... first eligible still wins");
    t = planPlacement({}, 2, {}, A, 8.0, 4.0);
    check(t.lane == -1, "a lane index outside the laneEligible vector is not eligible");

    std::cout << "[5] copies on non-eligible lanes\n";
    // Same pattern's last copy sits on a non-eligible lane -> it is ignored for stacking.
    std::vector<PlacedClip> off{{0, 0.0, 4.0, A}}; // lane 0 not eligible
    t = planPlacement(off, 2, {false, true}, A, 4.0, 4.0);
    check(t.lane == 1 && t.startBeat == 4.0, "a copy on a non-eligible lane does not stack; lane1 takes it");
    check(t.lane != 0, "a copy on a non-eligible lane is not extended");
    std::vector<PlacedClip> later{{0, 0.0, 12.0, A}}; // non-eligible lane holds it longest
    t = planPlacement(later, 2, {false, true}, A, 4.0, 4.0);
    check(t.startBeat == 12.0, "a copy on a non-eligible lane is never doubled: it starts after it");
    // An eligible copy stacks on itself; a later copy on a non-eligible lane does not hijack.
    std::vector<PlacedClip> mixed{{1, 0.0, 4.0, A}, {0, 0.0, 8.0, A}}; // lane0 non-eligible, lane1 eligible
    t = planPlacement(mixed, 2, {false, true}, A, 4.0, 4.0);
    check(t.lane == 1 && t.startBeat == 4.0, "stacking uses the last copy on an ELIGIBLE lane");

    std::cout << "[6] a new pattern is tried against the song: the first bar, on a track of its own\n";
    std::vector<PlacedClip> song{{0, 0.0, 8.0, B}};
    t = planPlacement(song, 2, {true, true}, A, 8.0, 4.0);
    check(t.startBeat == 0.0 && t.lane == 1, "track 1 is taken: track 2, from the first bar, not after track 1's clip");
    t = planPlacement(song, 1, {true}, A, 8.0, 4.0);
    check(t.startBeat == 0.0 && t.lane == -1, "no empty track: a new one, still from the first bar");
    std::vector<PlacedClip> blocked{{0, 0.0, 9.0, A}, {0, 9.0, 16.0, B}};
    t = planPlacement(blocked, 2, {true, true}, A, 4.0, 4.0);
    check(t.startBeat == 12.0 && t.lane == 1, "a copy with no room behind it: the bar after it, never on top of it");

    std::cout << "[7] a new version goes right after the one in the song\n";
    PlacementHints hints;
    hints.versions = {A};
    constexpr uint64_t A2 = 3;
    std::vector<PlacedClip> first{{0, 0.0, 8.0, A}, {1, 0.0, 32.0, B}};
    t = planPlacement(first, 3, {true, true, true}, A2, 8.0, 4.0, hints);
    check(t.startBeat == 8.0 && t.lane == 0, "on the same track, straight after it");
    first.push_back({0, 8.0, 16.0, A2});
    PlacementHints back;
    back.versions = {A2};
    t = planPlacement(first, 3, {true, true, true}, A, 8.0, 4.0, back);
    check(t.startBeat == 16.0 && t.lane == 0, "and the first version again goes after the second, not into a new track");

    std::cout << "[8] a highlight on the grid wins\n";
    PlacementHints high;
    high.highlightStart = 16.0;
    high.highlightLanes = {1};
    t = planPlacement(song, 3, {true, true, true}, A, 8.0, 4.0, high);
    check(t.startBeat == 16.0 && t.lane == 1, "the pattern starts where the highlight does, on its track");
    high.highlightLanes = {0};
    t = planPlacement(song, 3, {true, true, true}, A, 8.0, 4.0, high);
    check(t.startBeat == 16.0 && t.lane == 0, "a track with other clips is fine when there is room");
    std::vector<PlacedClip> full{{0, 20.0, 24.0, B}};
    t = planPlacement(full, 2, {true, true}, A, 8.0, 4.0, high);
    check(t.startBeat == 16.0 && t.lane == 1, "no room there: the same bar on an empty track, never over a clip");
    t = planPlacement(full, 1, {true}, A, 8.0, 4.0, high);
    check(t.startBeat == 16.0 && t.lane == -1, "and with no empty track, on a new one");
    std::vector<PlacedClip> placed{{0, 16.0, 24.0, A}};
    t = planPlacement(placed, 2, {true, true}, A, 8.0, 4.0, high);
    check(t.startBeat == 24.0 && t.lane == 0, "pressed again, the next one follows the one placed there");

    std::cout << (g_failures == 0 ? "ALL PASSED\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}
