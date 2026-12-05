// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// A segmented control's selection callback is the user's click. Code that only mirrors a state change into the
// control (AestraContent::setViewFocus syncing the workspace tabs) must not fire it, or the click handler's side
// effects run for every programmatic switch: Muse "play in arsenal" and a project restore opened the Arsenal rack.

#include "NUISegmentedControl.h"
#include "NUITypes.h"

#include <iostream>
#include <string>
#include <vector>

using namespace AestraUI;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok) ++failures;
}

NUIMouseEvent leftPress(float x, float y) {
    NUIMouseEvent e;
    e.type = NUIMouseEventType::Down;
    e.position = NUIPoint(x, y);
    e.button = NUIMouseButton::Left;
    e.pressed = true;
    return e;
}
} // namespace

int main() {
    NUISegmentedControl tabs(std::vector<std::string>{"Arsenal", "Timeline", "Audition"});
    tabs.setBounds(NUIRect(0.0f, 0.0f, 300.0f, 30.0f)); // three 100px segments
    std::vector<size_t> fired;
    tabs.setOnSelectionChanged([&fired](size_t index) { fired.push_back(index); });

    tabs.syncSelectedIndex(1);
    check(tabs.getSelectedIndex() == 1, "sync moves the selection");
    check(fired.empty(), "sync does not fire the click callback");

    tabs.syncSelectedIndex(1);
    check(fired.empty(), "a repeated sync does not fire either");

    tabs.onMouseEvent(leftPress(50.0f, 15.0f)); // the Arsenal segment
    check(tabs.getSelectedIndex() == 0, "a click selects the clicked segment");
    check(fired.size() == 1 && fired.back() == 0, "a click fires the callback once with its index");

    tabs.syncSelectedIndex(2);
    tabs.onMouseEvent(leftPress(150.0f, 15.0f)); // Timeline, after a silent move to Audition
    check(tabs.getSelectedIndex() == 1 && fired.size() == 2 && fired.back() == 1,
          "a click after a sync still fires for the segment the user picked");

    tabs.setSelectedIndex(0);
    check(fired.size() == 3 && fired.back() == 0, "setSelectedIndex keeps its notifying contract for other callers");

    // A press on the segment already chosen is still the user picking it: the handler must run even though the
    // selection does not move (the workspace tabs open the Arsenal rack from the tab you are already on).
    tabs.onMouseEvent(leftPress(50.0f, 15.0f)); // Arsenal again
    check(tabs.getSelectedIndex() == 0 && fired.size() == 4 && fired.back() == 0,
          "a press on the selected segment fires the callback again");

    tabs.syncSelectedIndex(0);
    check(fired.size() == 4, "a sync onto the selected segment still fires nothing");

    std::cout << (failures == 0 ? "SegmentedControlSyncTest: all passed\n" : "SegmentedControlSyncTest: FAILURES\n");
    return failures == 0 ? 0 : 1;
}
