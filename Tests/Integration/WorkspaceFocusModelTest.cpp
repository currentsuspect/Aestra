// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "WorkspaceFocus.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << "\n";
        std::exit(1);
    }
}

void testSegmentMapping() {
    // Every segment index maps to the canonical focus, and every focus with a
    // segment round-trips back to the same index. RoutingMap owns no segment;
    // the piano roll is a contextual editor, not a workspace, so it does not
    // own an index here either.
    require(WorkspaceFocusModel::focusForSegmentIndex(0) == ViewFocus::Arsenal, "segment 0 must be Arsenal");
    require(WorkspaceFocusModel::focusForSegmentIndex(1) == ViewFocus::Timeline, "segment 1 must be Timeline");
    require(WorkspaceFocusModel::focusForSegmentIndex(2) == ViewFocus::Audition, "segment 2 must be Audition");
    require(WorkspaceFocusModel::focusForSegmentIndex(3) == ViewFocus::Timeline,
            "segment 3 must NOT exist (fall back to Timeline)");
    require(WorkspaceFocusModel::focusForSegmentIndex(99) == ViewFocus::Timeline,
            "out-of-range segment must fall back to Timeline");

    const ViewFocus kSegmentFoci[] = {ViewFocus::Arsenal, ViewFocus::Timeline, ViewFocus::Audition};
    for (size_t index = 0; index < WorkspaceFocusModel::kSegmentCount; ++index) {
        size_t back = 99;
        require(WorkspaceFocusModel::segmentIndexForFocus(kSegmentFoci[index], back),
                "segment focus must own an index");
        require(back == index, "focus -> segment index must round-trip");
    }

    size_t unused = 99;
    require(!WorkspaceFocusModel::segmentIndexForFocus(ViewFocus::RoutingMap, unused),
            "RoutingMap must not own a segment");
    require(unused == 99, "failed lookup must leave the output untouched");
}

void testTransitionClassification() {
    const ViewFocus kAllFoci[] = {ViewFocus::Arsenal, ViewFocus::Timeline, ViewFocus::Audition,
                                  ViewFocus::RoutingMap};

    for (ViewFocus current : kAllFoci) {
        for (ViewFocus previous : kAllFoci) {
            const auto kind = WorkspaceFocusModel::classifyTransition(current, previous);

            const bool anyAudition = (current == ViewFocus::Audition || previous == ViewFocus::Audition);
            const bool anyRoutingMap = (current == ViewFocus::RoutingMap || previous == ViewFocus::RoutingMap);
            const bool bothDaw = (current == ViewFocus::Arsenal || current == ViewFocus::Timeline) &&
                                 (previous == ViewFocus::Arsenal || previous == ViewFocus::Timeline);
            const bool distinctDawSwap = bothDaw && current != previous;

            if (anyAudition) {
                require(kind == WorkspaceFocusModel::WorkspaceTransitionKind::Audition,
                        "any Audition pair must classify as Audition");
            } else if (anyRoutingMap) {
                require(kind == WorkspaceFocusModel::WorkspaceTransitionKind::RoutingMap,
                        "any RoutingMap pair must classify as RoutingMap");
            } else if (distinctDawSwap) {
                require(kind == WorkspaceFocusModel::WorkspaceTransitionKind::PlaybackHotSwap,
                        "distinct Arsenal/Timeline pairs must classify as PlaybackHotSwap");
            } else if (bothDaw) {
                require(kind == WorkspaceFocusModel::WorkspaceTransitionKind::Ordinary,
                        "Arsenal/Timeline self-switches must stay ordinary (no hot-swap)");
            } else {
                require(kind == WorkspaceFocusModel::WorkspaceTransitionKind::Ordinary,
                        "remaining pairs must classify as Ordinary");
            }
        }
    }

    // DAW self-switches are ordinary: they must never re-arm the transport.
    require(WorkspaceFocusModel::isOrdinaryWorkspaceTransition(ViewFocus::Arsenal, ViewFocus::Arsenal),
            "Arsenal self-switch must be ordinary (no hot-swap)");
    require(WorkspaceFocusModel::isOrdinaryWorkspaceTransition(ViewFocus::Timeline, ViewFocus::Timeline),
            "Timeline self-switch must be ordinary (no hot-swap)");
    require(!WorkspaceFocusModel::isOrdinaryWorkspaceTransition(ViewFocus::Arsenal, ViewFocus::Timeline),
            "Arsenal <-> Timeline must NOT be ordinary (hot-swap)");
}

void testPanelVisibility() {
    // Ordinary workspaces (Arsenal/Timeline) restore every overlay from
    // remembered-open, including the piano-roll editor flag; Audition hides
    // everything; RoutingMap shows only the mixer over its own map.
    for (ViewFocus focus : {ViewFocus::Arsenal, ViewFocus::Timeline}) {
        const auto vis = WorkspaceFocusModel::derivePanelVisibility(focus, true, true, true);
        require(vis.mixer && vis.pianoRoll && vis.sequencer,
                "ordinary workspace must restore all remembered-open overlays");
    }

    const auto audition = WorkspaceFocusModel::derivePanelVisibility(ViewFocus::Audition, true, true, true);
    require(!audition.mixer && !audition.pianoRoll && !audition.sequencer,
            "Audition must hide all overlays regardless of remembered-open");

    const auto routing = WorkspaceFocusModel::derivePanelVisibility(ViewFocus::RoutingMap, true, true, true);
    require(routing.mixer && !routing.pianoRoll && !routing.sequencer, "RoutingMap must show only the mixer");

    // The piano-roll editor only appears when remembered-open.
    const auto prClosed = WorkspaceFocusModel::derivePanelVisibility(ViewFocus::Timeline, true, false, true);
    require(prClosed.mixer && !prClosed.pianoRoll && prClosed.sequencer,
            "piano-roll editor shows iff pianoRollOpen");
}

void testNames() {
    require(std::string(WorkspaceFocusModel::workspaceFocusName(ViewFocus::Arsenal)) == "arsenal",
            "Arsenal protocol name");
    require(std::string(WorkspaceFocusModel::workspaceFocusName(ViewFocus::Timeline)) == "timeline",
            "Timeline protocol name");
    require(std::string(WorkspaceFocusModel::workspaceFocusName(ViewFocus::Audition)) == "audition",
            "Audition protocol name");
    require(std::string(WorkspaceFocusModel::workspaceFocusName(ViewFocus::RoutingMap)) == "routingMap",
            "RoutingMap protocol name");

    const ViewFocus kAllFoci[] = {ViewFocus::Arsenal, ViewFocus::Timeline, ViewFocus::Audition,
                                  ViewFocus::RoutingMap};
    for (ViewFocus focus : kAllFoci) {
        ViewFocus parsed = ViewFocus::Timeline;
        require(WorkspaceFocusModel::parseWorkspaceFocus(WorkspaceFocusModel::workspaceFocusName(focus), parsed),
                "parse must accept every focus name");
        require(parsed == focus, "focus name must round-trip");
    }

    ViewFocus parsed = ViewFocus::Timeline;
    require(!WorkspaceFocusModel::parseWorkspaceFocus("timelime", parsed), "typo'd focus name must not parse");
    require(!WorkspaceFocusModel::parseWorkspaceFocus("", parsed), "empty focus name must not parse");
    // Phase-3 builds persisted "pianoRoll" as a workspace focus. The piano roll
    // is now a contextual editor, not a workspace, so that legacy value must be
    // rejected (callers fall back to Timeline) rather than resurrected.
    require(!WorkspaceFocusModel::parseWorkspaceFocus("pianoRoll", parsed),
            "legacy pianoRoll focus must not parse (editor, not workspace)");
}

void testPreviewAddFollowsTheMode() {
    using WorkspaceFocusModel::PreviewAddTarget;
    require(WorkspaceFocusModel::previewAddTarget(ViewFocus::Arsenal) == PreviewAddTarget::Arsenal, "in the Arsenal a sound is added to the Arsenal");
    require(WorkspaceFocusModel::previewAddTarget(ViewFocus::Timeline) == PreviewAddTarget::Timeline, "in the Timeline it is added to the Timeline");
    require(WorkspaceFocusModel::previewAddTarget(ViewFocus::RoutingMap) == PreviewAddTarget::Arsenal, "elsewhere the Arsenal is the home");
    require(std::string(WorkspaceFocusModel::previewAddLabel(PreviewAddTarget::Timeline)) == "Add to Timeline", "the button says where it goes (Timeline)");
    require(std::string(WorkspaceFocusModel::previewAddLabel(PreviewAddTarget::Arsenal)) == "Add to Arsenal", "the button says where it goes (Arsenal)");
}

void testSelectionKeysFollowTheSurfaceLastPressed() {
    using WorkspaceFocusModel::arsenalOwnsSelectionKeys;
    using WorkspaceFocusModel::KeySurface;
    // The bug: with the Arsenal as the view and the piano roll in use, Delete removed Arsenal units.
    require(!arsenalOwnsSelectionKeys(ViewFocus::Arsenal, true, KeySurface::PianoRoll),
            "after a press in the piano roll, Delete/Backspace/Esc/F2/Ctrl+A must not reach the Arsenal");
    // Pressing back in the Arsenal hands the keys back, even with the piano roll still open.
    require(arsenalOwnsSelectionKeys(ViewFocus::Arsenal, true, KeySurface::Workspace),
            "a press outside the piano roll returns the keys to the Arsenal");
    // No piano roll on screen: a stale PianoRoll marker must not strand the keys.
    require(arsenalOwnsSelectionKeys(ViewFocus::Arsenal, false, KeySurface::PianoRoll),
            "a hidden piano roll cannot hold the keys");
    require(arsenalOwnsSelectionKeys(ViewFocus::Arsenal, false, KeySurface::Workspace),
            "plain Arsenal keeps its keys");
    // Other workspaces never give the Arsenal these keys.
    require(!arsenalOwnsSelectionKeys(ViewFocus::Timeline, false, KeySurface::Workspace),
            "Timeline does not route selection keys to the Arsenal");
    require(!arsenalOwnsSelectionKeys(ViewFocus::Audition, false, KeySurface::Workspace),
            "Audition does not route selection keys to the Arsenal");
    require(!arsenalOwnsSelectionKeys(ViewFocus::RoutingMap, false, KeySurface::Workspace),
            "RoutingMap does not route selection keys to the Arsenal");
}

// Ctrl+A (and Delete) follow the key surface, not widget focus. Owner report: the piano
// roll opened by a double-click on a timeline clip never took Ctrl+A — the timeline (focused
// before the double-click) selected all its clips instead. Opening the piano roll hands it
// the keys at once (PianoRollOpened), so it owns Ctrl+A even though the timeline widget is
// still the focused component; a later press in the timeline hands Ctrl+A back.
void testPianoRollOwnsCtrlAWhenOpenedFromTheTimeline() {
    using namespace WorkspaceFocusModel;
    KeySurface surface = nextKeySurface(KeySurface::Workspace, KeySurfaceEvent::PianoRollOpened);
    require(pianoRollOwnsSelectionKeys(true, surface),
            "opened from a timeline double-click, the piano roll owns Ctrl+A/Delete");
    require(keyOwner(ViewFocus::Timeline, true, surface) == KeyOwner::PianoRoll,
            "over the Timeline focus the piano roll is still the key owner once opened");
    require(!arsenalOwnsSelectionKeys(ViewFocus::Timeline, true, surface), "and the Arsenal does not take them either");

    surface = nextKeySurface(surface, KeySurfaceEvent::PressElsewhere);
    require(!pianoRollOwnsSelectionKeys(true, surface), "a press back in the timeline returns Ctrl+A to the timeline");
    require(keyOwner(ViewFocus::Timeline, true, surface) == KeyOwner::None,
            "the timeline keeps its keys with no tick on either panel");

    require(!pianoRollOwnsSelectionKeys(false, KeySurface::PianoRoll), "a hidden piano roll cannot own Ctrl+A");

    // The predicate agrees with keyOwner everywhere: PianoRoll owner iff it owns these keys.
    const ViewFocus foci[] = {ViewFocus::Arsenal, ViewFocus::Timeline, ViewFocus::Audition, ViewFocus::RoutingMap};
    for (const ViewFocus f : foci)
        for (const bool shown : {false, true})
            for (const KeySurface s : {KeySurface::Workspace, KeySurface::PianoRoll})
                require(pianoRollOwnsSelectionKeys(shown, s) == (keyOwner(f, shown, s) == KeyOwner::PianoRoll),
                        "pianoRollOwnsSelectionKeys matches the published key owner");
}

void testKeySurfaceTransitions() {
    using namespace WorkspaceFocusModel;
    const KeySurface all[] = {KeySurface::Workspace, KeySurface::PianoRoll};
    for (const KeySurface from : all) {
        // (i) opening the piano roll, by any path, makes it the key surface at once.
        require(nextKeySurface(from, KeySurfaceEvent::PianoRollOpened) == KeySurface::PianoRoll,
                "opening the piano roll hands it the keys");
        // (iii) closing or hiding it hands the keys back to the Arsenal (the workspace).
        require(nextKeySurface(from, KeySurfaceEvent::PianoRollClosed) == KeySurface::Workspace,
                "closing the piano roll hands the keys back");
        // (ii) a left press inside a panel makes that panel the owner.
        require(nextKeySurface(from, KeySurfaceEvent::PressInPianoRoll) == KeySurface::PianoRoll,
                "a press inside the piano roll makes it the owner");
        require(nextKeySurface(from, KeySurfaceEvent::PressElsewhere) == KeySurface::Workspace,
                "a press outside it hands the keys to the workspace");
        // (iv) pointer hover never changes ownership.
        require(nextKeySurface(from, KeySurfaceEvent::PointerHover) == from, "hover never changes who owns the keys");
        // A unit added with '+ Add a sound' is an Arsenal action: F2 and Delete then act on the new row.
        require(nextKeySurface(from, KeySurfaceEvent::UnitAdded) == KeySurface::Workspace,
                "adding a unit gives the keys to the Arsenal");
    }
}

void testKeyOwnerForTheTick() {
    using namespace WorkspaceFocusModel;
    // Exactly one owner at a time; the tick is drawn on that panel only.
    require(keyOwner(ViewFocus::Arsenal, false, KeySurface::Workspace) == KeyOwner::Arsenal, "plain Arsenal owns the keys");
    require(keyOwner(ViewFocus::Arsenal, true, KeySurface::Workspace) == KeyOwner::Arsenal, "Arsenal keeps them with the piano roll open behind a press");
    require(keyOwner(ViewFocus::Arsenal, true, KeySurface::PianoRoll) == KeyOwner::PianoRoll, "the piano roll owns them once opened or pressed");
    require(keyOwner(ViewFocus::Arsenal, false, KeySurface::PianoRoll) == KeyOwner::Arsenal, "a hidden piano roll cannot hold the keys");
    require(keyOwner(ViewFocus::Timeline, true, KeySurface::PianoRoll) == KeyOwner::PianoRoll, "the piano roll can own them over the Timeline");
    require(keyOwner(ViewFocus::Timeline, false, KeySurface::Workspace) == KeyOwner::None, "the Timeline alone shows no tick");
    require(keyOwner(ViewFocus::Audition, false, KeySurface::Workspace) == KeyOwner::None, "Audition shows no tick");
    require(keyOwner(ViewFocus::Timeline, false, KeySurface::Workspace, true) == KeyOwner::Browser,
            "a focused browser owns the keys (its tick shows)");
    require(keyOwner(ViewFocus::Timeline, true, KeySurface::PianoRoll, true) == KeyOwner::PianoRoll,
            "the piano roll still wins over a focused browser (it takes Ctrl+A wherever focus sits)");
    require(keyOwner(ViewFocus::Timeline, false, KeySurface::Workspace, false) == KeyOwner::None,
            "no browser focus, no browser tick");
    require(keyOwner(ViewFocus::RoutingMap, false, KeySurface::Workspace) == KeyOwner::None, "the routing map shows no tick");
    // It agrees with the routing rule: the Arsenal tick shows exactly when the Arsenal interprets the keys.
    const ViewFocus foci[] = {ViewFocus::Arsenal, ViewFocus::Timeline, ViewFocus::Audition, ViewFocus::RoutingMap};
    for (const ViewFocus f : foci)
        for (const bool shown : {false, true})
            for (const KeySurface surface : {KeySurface::Workspace, KeySurface::PianoRoll})
                require((keyOwner(f, shown, surface) == KeyOwner::Arsenal) == arsenalOwnsSelectionKeys(f, shown, surface),
                        "the Arsenal tick shows exactly when the Arsenal owns the selection keys");
}

void testKeyOwnerIsPublishedToThePanels() {
    using namespace WorkspaceFocusModel;
    require(currentKeyOwner() == KeyOwner::None, "nothing is published before the app sets it");
    setCurrentKeyOwner(KeyOwner::PianoRoll);
    require(currentKeyOwner() == KeyOwner::PianoRoll, "a panel reads what the app set");
    setCurrentKeyOwner(KeyOwner::Arsenal);
    require(currentKeyOwner() == KeyOwner::Arsenal, "and the latest value wins");
    setCurrentKeyOwner(KeyOwner::None);
}

} // namespace

void testTabClickPanelRequest() {
    using WorkspaceFocusModel::TabPanelRequest;
    using WorkspaceFocusModel::panelRequestForTabClick;
    // Owner ruling 2026-12-01: the Arsenal tab opens (or raises) the rack, unless the piano roll is
    // open: then the producer is editing notes and only wants the engine in pattern mode.
    require(panelRequestForTabClick(ViewFocus::Arsenal, false, false) == TabPanelRequest::ShowArsenal,
            "Arsenal tab with no piano roll shows the rack");
    require(panelRequestForTabClick(ViewFocus::Arsenal, false, true) == TabPanelRequest::ShowArsenal,
            "Arsenal tab raises an already-open rack too");
    require(panelRequestForTabClick(ViewFocus::Arsenal, true, false) == TabPanelRequest::None,
            "Arsenal tab over an open piano roll switches the mode only");
    require(panelRequestForTabClick(ViewFocus::Arsenal, true, true) == TabPanelRequest::None,
            "Arsenal tab over an open piano roll leaves the rack alone");
    // The Timeline tab is the way back to the arrangement: it clears what Arsenal mode puts on screen, whichever
    // way that is stacked, or the panel covers the timeline and the tab looks like it did nothing.
    require(panelRequestForTabClick(ViewFocus::Timeline, false, true) == TabPanelRequest::HideArsenalPanels,
            "Timeline tab clears an open rack");
    require(panelRequestForTabClick(ViewFocus::Timeline, true, false) == TabPanelRequest::HideArsenalPanels,
            "Timeline tab clears an open piano roll");
    require(panelRequestForTabClick(ViewFocus::Timeline, true, true) == TabPanelRequest::HideArsenalPanels,
            "Timeline tab clears both");
    require(panelRequestForTabClick(ViewFocus::Timeline, false, false) == TabPanelRequest::None,
            "Timeline tab with nothing open asks nothing");
    require(panelRequestForTabClick(ViewFocus::Audition, true, true) == TabPanelRequest::None,
            "Audition tab asks nothing of the rack (Audition hides overlays itself)");
    require(panelRequestForTabClick(ViewFocus::RoutingMap, true, true) == TabPanelRequest::None,
            "RoutingMap has no tab and asks nothing");

    // Audition hides the panels but remembers them. Arsenal, Audition, Timeline must end on the timeline.
    using WorkspaceFocusModel::panelOpenForTabClick;
    require(panelRequestForTabClick(ViewFocus::Timeline, false,
                                    panelOpenForTabClick(ViewFocus::Timeline, false, true)) ==
                TabPanelRequest::HideArsenalPanels,
            "Timeline tab from Audition clears a remembered rack");
    require(panelRequestForTabClick(ViewFocus::Arsenal, panelOpenForTabClick(ViewFocus::Arsenal, false, true),
                                    false) == TabPanelRequest::ShowArsenal,
            "Arsenal tab from Audition shows the rack even with a remembered piano roll");
    require(panelOpenForTabClick(ViewFocus::Timeline, true, false) && panelOpenForTabClick(ViewFocus::Arsenal, true, false),
            "a panel on screen always counts");
}

void testPanelPresence() {
    using WorkspaceFocusModel::PanelPresence;
    using WorkspaceFocusModel::panelPresence;
    // Front is an action over Open, not a third open flag: a closed panel is Closed however it is stacked.
    require(panelPresence(false, false) == PanelPresence::Closed, "closed panel is Closed");
    require(panelPresence(false, true) == PanelPresence::Closed, "closed panel is Closed even if 'covered'");
    require(panelPresence(true, true) == PanelPresence::Covered, "open panel under another is Covered");
    require(panelPresence(true, false) == PanelPresence::Front, "open panel nothing overlaps is Front");
}

// The Arsenal is a loop sketchpad: Stop means stop and back to the top, so the next Play starts the
// idea from beat 1. A soft stop used to return to the last play start, and switching patterns while
// playing moved that start to the switch point, so Stop then Play resumed mid-loop on the old spot.
void testStopReturnsToLoopTop() {
    using WorkspaceFocusModel::stopReturnsToTop;
    require(stopReturnsToTop(ViewFocus::Arsenal, false), "an Arsenal stop goes back to the loop top");
    require(stopReturnsToTop(ViewFocus::Arsenal, true), "and so does an Arsenal hard stop");
    require(!stopReturnsToTop(ViewFocus::Timeline, false), "a timeline stop returns to its cue");
    require(stopReturnsToTop(ViewFocus::Timeline, true), "a timeline hard stop goes to zero");
}

// View > Panels. Audition remembers the panels it hides, so a toggle there closed one nobody could see.
void testPanelsPickedFromTheMenu() {
    using namespace WorkspaceFocusModel;
    require(hidesPanels(ViewFocus::Audition) && hidesPanels(ViewFocus::RoutingMap), "Audition and routing hide the panels");
    require(!hidesPanels(ViewFocus::Arsenal) && !hidesPanels(ViewFocus::Timeline), "Arsenal and Timeline show them");
    for (const ViewFocus from : {ViewFocus::Audition, ViewFocus::RoutingMap, ViewFocus::Timeline, ViewFocus::Arsenal})
        for (const bool arsenal : {false, true})
            require(!hidesPanels(from) || !hidesPanels(homeOfPanel(arsenal)), "a picked panel always lands where it can be seen");
    require(homeOfPanel(true) == ViewFocus::Arsenal && homeOfPanel(false) == ViewFocus::Timeline, "each to its own workspace");
}

int main() {
    testPanelsPickedFromTheMenu();
    testStopReturnsToLoopTop();
    testTabClickPanelRequest();
    testPanelPresence();
    testKeySurfaceTransitions();
    testPianoRollOwnsCtrlAWhenOpenedFromTheTimeline();
    testKeyOwnerForTheTick();
    testKeyOwnerIsPublishedToThePanels();
    testSelectionKeysFollowTheSurfaceLastPressed();
    testPreviewAddFollowsTheMode();
    testSegmentMapping();
    testTransitionClassification();
    testPanelVisibility();
    testNames();
    std::cout << "WorkspaceFocusModelTest: all checks passed\n";
    return 0;
}
