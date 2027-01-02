// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The chain and the number on a clip's name strip (ClipStack.h): when they show, where, and which clip is on top.
#include "ClipStack.h"

#include <cmath>
#include <iostream>
#include <string>

using namespace Aestra::Audio;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "  FAIL: " << what << "\n";
    ++failures;
}

ClipInstance clip(double start, double length, uint64_t pattern = 1) {
    ClipInstance c;
    c.id = ClipInstanceID::generate();
    c.startBeat = start;
    c.durationBeats = length;
    c.patternId = PatternID(pattern);
    return c;
}

std::vector<const ClipInstance*> order(const std::vector<ClipInstance>& clips, ClipInstanceID picked = {}) {
    return ClipStack::drawOrder(clips, [&](const ClipInstanceID& id) { return picked.isValid() && id == picked; });
}

void numbers() {
    const std::vector<ClipInstance> apart{clip(0, 4), clip(4, 4)};
    check(ClipStack::marks(order(apart), 0.5).empty(), "clips that only touch carry no number");

    const std::vector<ClipInstance> two{clip(0, 4), clip(0, 4)};
    auto marks = ClipStack::marks(order(two), 0.5);
    check(marks.size() == 1 && marks[0].carrier == two[1].id, "of two clips on top of each other only the top one carries it");
    check(marks[0].clips.size() == 2 && !marks[0].partial && marks[0].endBeat == 4.0, "it says 2, at the clip's end");

    const std::vector<ClipInstance> three{clip(0, 4), clip(0, 4), clip(0, 4)};
    marks = ClipStack::marks(order(three), 0.5);
    check(marks.size() == 1 && marks[0].clips.size() == 3, "three say 3, once");

    // Placed in the wrong order on purpose: the lane keeps clips as they were added.
    const std::vector<ClipInstance> partly{clip(3, 4), clip(0, 4)};
    marks = ClipStack::marks(order(partly), 0.5);
    check(marks.size() == 1 && marks[0].carrier == partly[1].id, "a part overlap: the earlier clip carries the number");
    check(marks[0].partial && marks[0].endBeat == 3.0, "it sits where the overlap starts");

    marks = ClipStack::marks(order(partly), 3.5);
    check(marks.size() == 1 && marks[0].carrier == partly[0].id, "with no room before the overlap the clip on top carries it");

    std::vector<ClipInstance> faded{clip(0, 4), clip(3, 4)};
    faded[1].edits.crossfadeFrom = faded[0].id;
    check(ClipStack::marks(order(faded), 0.5).empty(), "a crossfade carries no number");
    faded[1].startBeat = 0.0;
    check(ClipStack::marks(order(faded), 0.5).size() == 1, "a crossfade link that no longer fades is an overlap like any other");
}

void everyOverlap() {
    const std::vector<ClipInstance> apart{clip(0, 16), clip(2, 2), clip(8, 2)};
    auto marks = ClipStack::marks(order(apart), 0.5);
    check(marks.size() == 2 && marks[0].carrier == apart[0].id && marks[1].carrier == apart[0].id, "a long clip carries a number for each clip on it");
    check(marks.size() == 2 && marks[0].endBeat == 2.0 && marks[1].endBeat == 8.0, "each sits before its own overlap");
    check(marks.size() == 2 && marks[1].clips == std::vector<ClipInstanceID>({apart[0].id, apart[2].id}), "and counts only the clips there");

    const std::vector<ClipInstance> close{clip(0, 16), clip(2, 6), clip(8, 2)};
    marks = ClipStack::marks(order(close), 0.5);
    check(marks.size() == 2 && marks[1].carrier == close[2].id && !marks[1].partial, "where the long clip is covered up to the overlap, the one on top carries it");

    // The one on top of a pair already has its number where the third clip starts, so the third carries its own.
    const std::vector<ClipInstance> pair{clip(0, 16), clip(0, 8), clip(4, 2)};
    marks = ClipStack::marks(order(pair), 0.5);
    check(marks.size() == 2 && marks[0].clips.size() == 2 && marks[1].clips.size() == 3, "a pair with a third on it says 2, then 3");
    check(marks.size() == 2 && !(marks[0].carrier == marks[1].carrier && marks[0].endBeat == marks[1].endBeat), "never two numbers in one place");
}

/// Clips that start a hair apart share a place in the drawing order, yet zoomed far in the hair is wider than a number.
void hairApart() {
    const std::vector<ClipInstance> above{clip(0, 16), clip(0, 8), clip(4.004, 4), clip(3.996, 1)};
    auto marks = ClipStack::marks(order(above), 0.005);
    check(!marks.empty() && marks[0].carrier == above[1].id && marks[0].endBeat == 3.996, "the number sits before the first clip that covers it");
    const std::vector<ClipInstance> below{clip(0, 16), clip(3.996, 4), clip(4.004, 1)};
    marks = ClipStack::marks(order(below), 0.005);
    check(marks.size() == 1 && marks[0].carrier == below[0].id && marks[0].endBeat == 3.996, "and on the clip underneath too");

    uint32_t seed = 7;
    const auto next = [&](uint32_t n) { return (seed = seed * 1664525u + 1013904223u) / 65536u % n; };
    int seen = 0, covered = 0;
    for (int lane = 0; lane < 4000; ++lane) {
        std::vector<ClipInstance> clips;
        for (uint32_t n = 2 + next(7); n > 0; --n) clips.push_back(clip(next(6) + next(5) * 0.004, 1 + next(6)));
        const auto painted = order(clips);
        const double room = 0.003 + next(4) * 0.2;
        for (const auto& mark : ClipStack::marks(painted, room)) {
            ++seen;
            size_t at = 0;
            while (painted[at]->id != mark.carrier) ++at;
            const double left = std::max(painted[at]->startBeat, mark.endBeat - room);
            for (size_t j = at + 1; j < painted.size(); ++j)
                if (painted[j]->startBeat < mark.endBeat - 1.0e-9 && painted[j]->endBeat() > left + 1.0e-9) ++covered;
        }
    }
    check(seen > 4000 && covered == 0, "no number is ever covered: " + std::to_string(covered) + " of " + std::to_string(seen));
}

void onTop() {
    const std::vector<ClipInstance> two{clip(0, 4), clip(0, 4)};
    check(order(two).back()->id == two[1].id, "the clip placed last is on top");
    check(order(two, two[0].id).back()->id == two[0].id, "picking the one under brings it to the front");
    const std::vector<ClipInstance> sizes{clip(0, 2), clip(0, 8)};
    check(order(sizes).back()->id == sizes[0].id, "a short clip lies on the long one, so both can be seen");
    const std::vector<ClipInstance> partly{clip(3, 4), clip(0, 4)};
    check(order(partly, partly[1].id).back()->id == partly[0].id, "picking never hides the start of a later clip");
}

ClipInstanceID copyIn(const std::vector<ClipInstance>& clips) { return ClipStack::copyUnder(order(clips), clips); }

void copies() {
    std::vector<ClipInstance> two{clip(0, 4), clip(0, 4)};
    check(copyIn(two) == two[0].id, "the same clip twice: the one under is the copy");
    two[0].edits.gainLinear = 0.5f;
    check(!copyIn(two).isValid(), "another level is not a copy");
    two[0].edits.gainLinear = 1.0f;
    two[0].patternId = PatternID(2);
    check(!copyIn(two).isValid(), "another pattern is not a copy");
    two[0].patternId = two[1].patternId;
    two[0].startBeat = 0.009;
    check(!copyIn(two).isValid(), "a hair later looks the same but is heard: not a copy");
    two[0].startBeat = 0.0;
    std::vector<ClipInstance> lane = two;
    lane.push_back(clip(3, 4, 3));
    lane[2].edits.crossfadeFrom = lane[0].id;
    check(!ClipStack::copyUnder({&lane[0], &lane[1]}, lane).isValid(), "one that crossfades into another clip is not a copy");
}

void chains() {
    LinkedClips linked;
    linked.uses = {{1, 2}, {2, 1}};
    linked.picked = {1, 2};
    check(linked.linked(clip(0, 4, 1)), "a pattern played twice shows the chain");
    check(!linked.linked(clip(0, 4, 2)), "a pattern played once does not");
    check(!linked.linked(clip(0, 4, 0)), "a clip without a pattern does not");
    check(linked.changesWithPicked(clip(0, 4, 1)) && !linked.changesWithPicked(clip(0, 4, 2)), "only clips that share the picked pattern light up");
}
} // namespace

int main() {
    numbers();
    everyOverlap();
    hairApart();
    onTop();
    copies();
    chains();
    std::cout << (failures ? "[FAIL]" : "[PASS]") << " ClipStackTest\n";
    return failures ? 1 : 0;
}
