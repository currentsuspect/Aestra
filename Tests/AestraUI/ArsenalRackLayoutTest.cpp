// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// FD-27 point 2, "a grouped rack": units sit under Drums, Synth and Audio headers with their counts, in unit
// order inside a group, and the positions drive layout, scrolling and drag-and-drop from one answer.

#include "ArsenalGridScroll.h"
#include "ArsenalRackLayout.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

using namespace Aestra;
using Audio::UnitGroup;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok)
        ++g_failures;
}

} // namespace

int main() {
    std::cout << "[1] rows group under headers, in unit order inside a group\n";
    // Units made in this order: Kick(D) Bass(S) Snare(D) Vox(A) Pluck(S) Hat(D)
    const std::vector<UnitGroup> groups{UnitGroup::Drums, UnitGroup::Synth, UnitGroup::Drums,
                                        UnitGroup::Audio, UnitGroup::Synth, UnitGroup::Drums};
    const auto layout = ArsenalRackLayout::compute(groups);
    {
        const std::vector<size_t> want{0, 2, 5, 1, 4, 3};
        check(layout.displayOrder == want, "Drums (Kick, Snare, Hat), Synth (Bass, Pluck), Audio (Vox)");
        int headers = 0;
        for (const auto& it : layout.items)
            headers += it.kind == ArsenalRackItem::Kind::Header;
        check(headers == 3, "three headers");
        check(layout.items.front().kind == ArsenalRackItem::Kind::Header && layout.items.front().group == UnitGroup::Drums &&
                  layout.items.front().count == 3,
              "the first is Drums, counting 3");
    }

    std::cout << "[2] positions stack with no overlap\n";
    {
        bool ordered = true;
        float lastBottom = 0.0f;
        for (const auto& it : layout.items) {
            ordered = ordered && it.y >= lastBottom - 0.01f;
            lastBottom = it.y + it.h;
        }
        check(ordered, "every item starts at or below the one above");
        check(layout.contentHeight >= 3 * ArsenalRackLayout::kHeaderH + 6 * ArsenalRackLayout::kRowH,
              "the content height holds 3 headers and 6 rows");
        check(layout.rowY(0) < layout.rowY(1), "Kick (Drums) sits above Bass (Synth)");
    }

    std::cout << "[3] a group with no units has no header\n";
    {
        const auto only = ArsenalRackLayout::compute({UnitGroup::Synth, UnitGroup::Synth});
        check(only.items.size() == 3 && only.items.front().group == UnitGroup::Synth, "just Synth: one header and two rows");
        check(ArsenalRackLayout::compute({}).items.empty() && ArsenalRackLayout::compute({}).contentHeight == 0.0f, "an empty rack is empty");
    }

    std::cout << "[4] unknown groups land under Other, last\n";
    {
        const auto mixed = ArsenalRackLayout::compute({UnitGroup::Unknown, UnitGroup::Drums});
        check(mixed.displayOrder.size() == 2 && mixed.displayOrder[0] == 1 && mixed.displayOrder[1] == 0, "Drums first, then the unknown unit");
        check(std::string(ArsenalRackLayout::groupLabel(UnitGroup::Unknown)) == "Other", "labelled Other");
    }

    std::cout << "[5] drag-and-drop maps a position to a unit index\n";
    {
        check(layout.dropSlotForY(0.0f) == 0, "above everything is slot 0");
        check(layout.dropSlotForY(layout.contentHeight + 50.0f) == 6, "below everything is the end");
        // Just above Snare (display slot 1) = before the 2nd row in display order.
        const size_t slot = layout.dropSlotForY(layout.rowY(2) + 1.0f);
        check(slot == 1, "a drop on Snare's upper half goes before it (slot " + std::to_string(slot) + ")");
        check(layout.insertIndexForSlot(1, 6) == 2, "and that inserts before unit index 2 (Snare)");
        check(layout.insertIndexForSlot(6, 6) == 6, "the end inserts at the end");
    }

    std::cout << "[6] an open row pushes the rows under it down by its lanes\n";
    {
        const auto open = ArsenalRackLayout::compute(groups, {0, 0, 100.0f, 0, 0, 0}); // Snare (index 2) is open
        check(open.contentHeight == layout.contentHeight + 100.0f, "content grows by the lanes' height");
        check(open.rowY(5) == layout.rowY(5) + 100.0f, "a later row in the same group moves down");
        check(open.rowY(0) == layout.rowY(0), "a row above does not move");
    }

    std::cout << "[7] moving a unit lands where the drop says (no off-by-one)\n";
    {
        const std::vector<Audio::UnitID> order{10, 20, 30, 40};
        // Drop unit 10 "before unit 30" (slot index 2): after it leaves the front it must sit between 20 and 30, at index 1.
        check(ArsenalRackLayout::finalIndexAfterMove(order, 10, 2) == 1, "dragged down: one earlier than the slot index (it left its old place first)");
        check(ArsenalRackLayout::finalIndexAfterMove(order, 40, 1) == 1, "dragged up: the slot index as it is");
        check(ArsenalRackLayout::finalIndexAfterMove(order, 20, 4) == 3, "dragged to the very end: the last place");
        check(ArsenalRackLayout::finalIndexAfterMove(order, 30, 2) == 2 && ArsenalRackLayout::finalIndexAfterMove(order, 30, 3) == 2, "dropped on or just after itself: it stays");
    }

    {   // #1400: a row dragged under another group's header lands in that group
        const auto two = ArsenalRackLayout::compute({UnitGroup::Drums, UnitGroup::Drums, UnitGroup::Synth});
        float synthHeaderY = -1.0f;
        for (const auto& item : two.items) if (item.kind == ArsenalRackItem::Kind::Header && item.group == UnitGroup::Synth) synthHeaderY = item.y;
        check(two.groupAtY(-20.0f) == UnitGroup::Drums, "above the first header: the first group");
        check(two.groupAtY(40.0f) == UnitGroup::Drums, "among the drum rows: Drums");
        check(synthHeaderY > 0.0f && two.groupAtY(synthHeaderY + 1.0f) == UnitGroup::Synth, "under the Synth header: Synth");
        check(two.groupAtY(two.contentHeight + 200.0f) == UnitGroup::Synth, "below the last row: the last group");
        check(ArsenalRackLayout::compute({}).groupAtY(10.0f) == UnitGroup::Unknown, "an empty rack has no group");
        // The insert line sits where the row will: inside the group it joins, never across the next group's header.
        const float first = two.rowY(0), second = two.rowY(1);
        check(two.dropLineY(first + 1.0f) < first, "top half of a row: the line is above it");
        check(two.dropLineY(first + ArsenalRackLayout::kRowH - 1.0f) > first + ArsenalRackLayout::kRowH - 0.01f &&
              two.dropLineY(first + ArsenalRackLayout::kRowH - 1.0f) < second, "bottom half: in the gap under it");
        const float drumsEnd = two.dropLineY(synthHeaderY - 1.0f);
        check(drumsEnd > second + ArsenalRackLayout::kRowH - 0.01f && drumsEnd <= synthHeaderY, "end of the drums: above the Synth header");
        check(two.dropLineY(synthHeaderY + 1.0f) > synthHeaderY, "under the Synth header: below it");
        check(two.dropLineY(two.contentHeight + 200.0f) <= two.contentHeight, "far below: under the last row");
    }

    std::cout << "[8] the grid glides to where the wheel sent it, and stops there\n";
    {
        using namespace Audio::ArsenalGridScroll;
        float at = 0.0f, last = 0.0f;
        bool forward = true;
        int frames = 0;
        for (; at != 80.0f && frames < 200; ++frames) {
            at = glide(at, 80.0f, 1.0 / 60.0);
            forward = forward && at > last && at <= 80.0f;
            last = at;
        }
        check(frames > 5 && frames < 40, "a notch takes several frames, and under two thirds of a second");
        check(forward, "never back, never past the end");
        check(glide(0.0f, 80.0f, 0.0) == 0.0f, "no time, no movement");
    }

    std::cout << "[9] the bar's thumb: its size, its place, and back to an offset\n";
    {
        using namespace Audio::ArsenalGridScroll;
        const Thumb start = thumbFor(600.0f, 0.0f, 600.0f), end = thumbFor(600.0f, 600.0f, 600.0f);
        check(start.width == 300.0f && start.x == 0.0f, "half the loop on screen: half the lane, at its left");
        check(end.x + end.width == 600.0f, "scrolled to the end: the thumb touches the right");
        check(thumbFor(600.0f, 0.0f, 60000.0f).width == 36.0f, "a very long loop still has a thumb to grab");
        check(std::abs(offsetFor(thumbFor(600.0f, 210.0f, 600.0f).x, 600.0f, 600.0f) - 210.0f) < 0.01f, "place and offset agree both ways");
        check(offsetFor(-50.0f, 600.0f, 600.0f) == 0.0f && offsetFor(9999.0f, 600.0f, 600.0f) == 600.0f, "pulled past an end: the end");
        check(offsetFor(10.0f, 600.0f, 0.0f) == 0.0f, "nothing to scroll: no offset");
    }

    std::cout << "[10] the zoom: what a pattern opens with, plus and minus, and the words\n";
    {
        using namespace Audio::ArsenalGridScroll;
        const Loop eight{660.0f, 128, 4, 2.0f}, four{660.0f, 64, 4, 2.0f}, one{660.0f, 16, 4, 2.0f}, six{660.0f, 96, 4, 2.0f};
        check(stepWidthFor(eight, 8.0f) < 5.0f, "(why) eight bars in full are under 5 px a pad on a laptop");
        check(openingBars(eight) == 4.0f && stepWidthFor(eight, 4.0f) >= kPressablePad, "eight bars open at four, wide enough to press");
        check(openingBars(four) == 4.0f && openingBars(one) == 1.0f, "a pattern that already fits opens whole");
        check(overflowFor(eight, stepWidthFor(eight, 8.0f)) == 0.0f, "all of it on screen: nothing to scroll");
        check(std::abs(overflowFor(eight, stepWidthFor(eight, 4.0f)) - 660.0f) < 0.5f, "half of it on screen: the other half to scroll");
        check(nextBars(eight, 4.0f, true) == 2.0f && nextBars(eight, 1.0f, true) == 1.0f, "plus: closer, and stops at one bar");
        check(nextBars(eight, 4.0f, false) == 8.0f && nextBars(eight, 8.0f, false) == 8.0f, "minus: more bars, and stops at the whole pattern");
        check(nextBars(eight, 3.3f, true) == 2.0f && nextBars(eight, 3.3f, false) == 4.0f, "from between two sizes: the nearest that way");
        check(nextBars(six, 4.0f, false) == 6.0f && nextBars(six, 6.0f, true) == 4.0f, "six bars: 4, then all 6");
        check(zoomText(eight, 4.0f) == "4 of 8 bars" && zoomText(eight, 3.3f) == "3.3 of 8 bars", "the words count the bars");
        check(zoomText(eight, 8.0f) == "All 8 bars" && zoomText(one, 1.0f) == "1 bar", "all of them, and one");
        check(!canZoom(one) && canZoom(four), "one bar has nothing to zoom");
        float at = 8.0f;
        int frames = 0;
        bool closer = true;
        for (float last = at; at != 4.0f && frames < 200; ++frames, last = at) {
            at = glideBars(at, 4.0f, 1.0 / 60.0);
            closer = closer && at < last && at >= 4.0f;
        }
        check(closer && frames > 5 && frames < 40, "the zoom glides there and stops");
    }

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}
