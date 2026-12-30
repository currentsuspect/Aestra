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
    check(marks.size() == 1 && marks.count(two[1].id) == 1, "of two clips on top of each other only the top one carries it");
    check(marks[two[1].id].clips.size() == 2 && !marks[two[1].id].partial && marks[two[1].id].endBeat == 4.0, "it says 2, at the clip's end");

    const std::vector<ClipInstance> three{clip(0, 4), clip(0, 4), clip(0, 4)};
    marks = ClipStack::marks(order(three), 0.5);
    check(marks.size() == 1 && marks.begin()->second.clips.size() == 3, "three say 3, once");

    // Placed in the wrong order on purpose: the lane keeps clips as they were added.
    const std::vector<ClipInstance> partly{clip(3, 4), clip(0, 4)};
    marks = ClipStack::marks(order(partly), 0.5);
    check(marks.size() == 1 && marks.count(partly[1].id) == 1, "a part overlap: the earlier clip carries the number");
    check(marks[partly[1].id].partial && marks[partly[1].id].endBeat == 3.0, "it sits where the overlap starts");

    marks = ClipStack::marks(order(partly), 3.5);
    check(marks.size() == 1 && marks.count(partly[0].id) == 1, "with no room before the overlap the clip on top carries it");

    std::vector<ClipInstance> faded{clip(0, 4), clip(3, 4)};
    faded[1].edits.crossfadeFrom = faded[0].id;
    check(ClipStack::marks(order(faded), 0.5).empty(), "a crossfade carries no number");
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

void copies() {
    std::vector<ClipInstance> two{clip(0, 4), clip(0, 4)};
    check(ClipStack::copyUnder(order(two)) == two[0].id, "the same clip twice: the one under is the copy");
    two[0].edits.gainLinear = 0.5f;
    check(!ClipStack::copyUnder(order(two)).isValid(), "another level is not a copy");
    two[0].edits.gainLinear = 1.0f;
    two[0].patternId = PatternID(2);
    check(!ClipStack::copyUnder(order(two)).isValid(), "another pattern is not a copy");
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
    onTop();
    copies();
    chains();
    std::cout << (failures ? "[FAIL]" : "[PASS]") << " ClipStackTest\n";
    return failures ? 1 : 0;
}
