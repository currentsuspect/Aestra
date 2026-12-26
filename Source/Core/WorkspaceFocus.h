// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
/**
 * @file WorkspaceFocus.h
 * @brief Pure, headless-constructible workspace-focus model.
 *
 * Phase-3 "workspace panel ownership": the segmented control, ViewFocus
 * transitions, and overlay-panel visibility all key off this single model so
 * the segment index<->focus mapping, transition classification, and
 * remembered-open derivation are table-testable without constructing
 * AestraContent (which cannot be built headlessly; see
 * Tests/AestraAudio/ProjectDirtyStateTest.cpp).
 *
 * The model owns no state; all functions are pure. ViewFocus stays an
 * app-level, global-scope enum so existing protocol/file users keep compiling
 * unchanged (the protocol strings live here too, next to the enum).
 */

#pragma once

#include <array>
#include <cstddef>
#include <string>

/**
 * @brief View focus - which workspace is emphasized.
 * Arsenal, Timeline, and Audition are the three main workspaces; RoutingMap is
 * a full-panel overlay. The piano roll is NOT a workspace: it is a contextual
 * editor for musical data inside an owning workspace, opened by pattern-level
 * navigation (see AestraContent::openPatternInPianoRoll), and it retains that
 * owning focus while open. Keeping it out of ViewFocus means later editors
 * (clip editor, automation lane) extend the model without pretending each one
 * is a new application mode.
 */
enum class ViewFocus {
    Arsenal,    // Pattern construction/sound design
    Timeline,   // Arrangement/composition
    Audition,   // Album listening/reference/DSP preview
    RoutingMap  // Full-panel routing visualization
};

namespace WorkspaceFocusModel {

/**
 * @brief Canonical segmented-control segments, in displayed order.
 * The array is captured by-value at NUISegmentedControl construction, so every
 * segment must be present here up front.
 */
inline constexpr size_t kSegmentCount = 3;
inline constexpr std::array<const char*, kSegmentCount> kSegmentLabels = {"Arsenal", "Timeline", "Audition"};

/** @brief True when the focus owns a segmented-control segment. */
inline constexpr bool hasSegment(ViewFocus focus) {
    return focus != ViewFocus::RoutingMap;
}

/**
 * @brief Segment index -> focus.
 * Out-of-range indices fall back to Timeline, matching the pre-existing toggle
 * default behavior.
 */
inline ViewFocus focusForSegmentIndex(size_t index) {
    switch (index) {
    case 0:
        return ViewFocus::Arsenal;
    case 1:
        return ViewFocus::Timeline;
    case 2:
        return ViewFocus::Audition;
    default:
        return ViewFocus::Timeline;
    }
}

/**
 * @brief Focus -> segment index.
 * @return True when the focus owns a segment (outIndex is written). False for
 * foci without one (RoutingMap) — callers leave the prior selection untouched.
 */
/// Whether a stop sends the playhead back to the top (zero) instead of to the last play start (the cue).
/// A hard stop always does. In the Arsenal every stop does: it is a loop sketchpad, Stop means stop and
/// back to beat 1, so the next Play starts the idea from the top (a stop after switching patterns used to
/// resume from the switch point).
inline constexpr bool stopReturnsToTop(ViewFocus focus, bool hardStop) {
    return hardStop || focus == ViewFocus::Arsenal;
}

inline bool segmentIndexForFocus(ViewFocus focus, size_t& outIndex) {
    switch (focus) {
    case ViewFocus::Arsenal:
        outIndex = 0;
        return true;
    case ViewFocus::Timeline:
        outIndex = 1;
        return true;
    case ViewFocus::Audition:
        outIndex = 2;
        return true;
    case ViewFocus::RoutingMap:
        return false;
    }
    return false;
}

/**
 * @brief What a focus switch is allowed to mutate.
 * This is the single source of truth used by the transport paths in
 * AestraContent. Ordinary transitions are pure visibility changes: no playback,
 * pause, position, scheduled-instance, or engine-mode mutation. The piano roll
 * editor never participates here — it is a contextual editor, not a focus.
 */
enum class WorkspaceTransitionKind {
    PlaybackHotSwap, // Arsenal<->Timeline: re-arm pattern/arrangement transport (stop + play)
    Audition,        // enters or exits Audition: full teardown + audition engine
    RoutingMap,      // enters or exits RoutingMap: overlay only
    Ordinary         // everything else: pure visibility, zero transport/engine mutation
};

/** @brief Classify a current<->previous focus pair. */
inline WorkspaceTransitionKind classifyTransition(ViewFocus current, ViewFocus previous) {
    if (current == ViewFocus::Audition || previous == ViewFocus::Audition) {
        return WorkspaceTransitionKind::Audition;
    }
    if (current == ViewFocus::RoutingMap || previous == ViewFocus::RoutingMap) {
        return WorkspaceTransitionKind::RoutingMap;
    }
    const bool currentIsDaw = (current == ViewFocus::Arsenal || current == ViewFocus::Timeline);
    const bool previousIsDaw = (previous == ViewFocus::Arsenal || previous == ViewFocus::Timeline);
    if (current != previous && currentIsDaw && previousIsDaw) {
        return WorkspaceTransitionKind::PlaybackHotSwap;
    }
    return WorkspaceTransitionKind::Ordinary;
}

/** @brief True when either side of the transition is Audition. */
inline bool isAuditionTransition(ViewFocus current, ViewFocus previous) {
    return classifyTransition(current, previous) == WorkspaceTransitionKind::Audition;
}

/** @brief True when either side of the transition is RoutingMap. */
inline bool isRoutingMapTransition(ViewFocus current, ViewFocus previous) {
    return classifyTransition(current, previous) == WorkspaceTransitionKind::RoutingMap;
}

/** @brief True for ordinary (pure-visibility) transitions. */
inline bool isOrdinaryWorkspaceTransition(ViewFocus current, ViewFocus previous) {
    return classifyTransition(current, previous) == WorkspaceTransitionKind::Ordinary;
}

/**
 * @brief Effective overlay-panel visibility for a focus, derived from the
 *        remembered-open state. Ordinary workspaces (Timeline/Arsenal) restore
 *        overlays from remembered-open; Audition hides everything; RoutingMap
 *        shows only the mixer over its own map panel.
 */
struct WorkspacePanelVisibility {
    bool mixer = false;
    bool pianoRoll = false;
    bool sequencer = false;
};

inline WorkspacePanelVisibility derivePanelVisibility(ViewFocus focus, bool mixerOpen, bool pianoRollOpen,
                                                      bool sequencerOpen) {
    if (focus == ViewFocus::Audition) {
        return {false, false, false};
    }
    if (focus == ViewFocus::RoutingMap) {
        return {mixerOpen, false, false};
    }
    // The piano roll editor is a remembered-open overlay inside the owning
    // workspace; its flag applies here without PianoRoll being a focus.
    return {mixerOpen, pianoRollOpen, sequencerOpen};
}

/**
 * @brief Stable protocol/persistence name for a focus. Agents and project files
 *        hardcode these strings; renaming one is a breaking change.
 */
inline const char* workspaceFocusName(ViewFocus focus) {
    switch (focus) {
    case ViewFocus::Arsenal:
        return "arsenal";
    case ViewFocus::Timeline:
        return "timeline";
    case ViewFocus::Audition:
        return "audition";
    case ViewFocus::RoutingMap:
        return "routingMap";
    }
    return "unknown";
}

/** @brief Parse a persisted/protocol focus name (case-sensitive, matching workspaceFocusName). */
inline bool parseWorkspaceFocus(const std::string& name, ViewFocus& out) {
    if (name == "arsenal") {
        out = ViewFocus::Arsenal;
        return true;
    }
    if (name == "timeline") {
        out = ViewFocus::Timeline;
        return true;
    }
    if (name == "audition") {
        out = ViewFocus::Audition;
        return true;
    }
    if (name == "routingMap") {
        out = ViewFocus::RoutingMap;
        return true;
    }
    // Legacy "pianoRoll" persisted by phase-3 builds is deliberately NOT
    // accepted: the piano roll is a contextual editor, not a workspace. Files
    // saved with it fall back to Timeline (parse failure -> caller default).
    return false;
}

/**
 * @brief Where the file browser's preview-dock button sends a sound: it follows the mode the user is listening in.
 *
 * In the Arsenal the sound becomes a sampler row; in the Timeline it is placed on the arrangement. Anywhere else
 * (the routing map; Audition hides the dock) the Arsenal is the sensible home for a new sound.
 */
enum class PreviewAddTarget { Arsenal, Timeline };

inline constexpr PreviewAddTarget previewAddTarget(ViewFocus focus) {
    return focus == ViewFocus::Timeline ? PreviewAddTarget::Timeline : PreviewAddTarget::Arsenal;
}

inline constexpr const char* previewAddLabel(PreviewAddTarget target) {
    return target == PreviewAddTarget::Timeline ? "Add to Timeline" : "Add to Arsenal";
}

/**
 * @brief The surface the user last pressed in. Focus decides where Delete, Backspace, Escape, F2 and Ctrl+A go.
 *
 * The piano roll is an overlay that never takes widget focus and leaves the owning ViewFocus untouched, so the
 * view focus alone cannot say which surface the user is working in. A press inside the piano roll makes it the
 * key surface; a press anywhere else hands the keys back to the workspace.
 */
enum class KeySurface { Workspace, PianoRoll };

/** @brief True when the Arsenal should interpret the selection-level keys (Delete, Backspace, Escape, F2, Ctrl+A). */
inline constexpr bool arsenalOwnsSelectionKeys(ViewFocus focus, bool pianoRollVisible, KeySurface lastPressed) {
    return focus == ViewFocus::Arsenal && !(pianoRollVisible && lastPressed == KeySurface::PianoRoll);
}

/**
 * @brief True when the piano roll should interpret Ctrl+A (and Delete).
 *
 * The key-owner state decides, not widget focus: the piano roll never takes widget focus, so
 * after a timeline double-click opened it the timeline widget was still "focused" and the old
 * Ctrl+A branch yielded to it, selecting every clip. Opening (or pressing in) the piano roll
 * makes it the key surface at once; a press elsewhere hands the keys back to the workspace.
 */
inline constexpr bool pianoRollOwnsSelectionKeys(bool pianoRollVisible, KeySurface lastPressed) {
    return pianoRollVisible && lastPressed == KeySurface::PianoRoll;
}

/**
 * @brief What can change which surface owns the keys. One reducer, so every path through the app obeys the same rules.
 *
 *  - the piano roll becoming visible (button, F7, a double-click on a pattern, a workspace switch that restores it) makes it
 *    the key surface at once; becoming hidden hands the keys back to the workspace (the Arsenal);
 *  - a left press inside a panel makes that panel the owner;
 *  - the pointer merely moving over a panel never does;
 *  - a unit added with "+ Add a sound" is an Arsenal action, so the keys go to the Arsenal (F2 renames the new row).
 */
enum class KeySurfaceEvent { PianoRollOpened, PianoRollClosed, PressInPianoRoll, PressElsewhere, PointerHover, UnitAdded };

inline constexpr KeySurface nextKeySurface(KeySurface current, KeySurfaceEvent event) {
    switch (event) {
    case KeySurfaceEvent::PianoRollOpened:
    case KeySurfaceEvent::PressInPianoRoll:
        return KeySurface::PianoRoll;
    case KeySurfaceEvent::PianoRollClosed:
    case KeySurfaceEvent::PressElsewhere:
    case KeySurfaceEvent::UnitAdded:
        return KeySurface::Workspace;
    case KeySurfaceEvent::PointerHover:
        return current;
    }
    return current;
}

/// The panel that owns the keys, for the key-owner tick. At most one: the tick is drawn on that panel's title only.
enum class KeyOwner { None, Arsenal, PianoRoll, Browser };

inline constexpr KeyOwner keyOwner(ViewFocus focus, bool pianoRollVisible, KeySurface lastPressed,
                                   bool browserFocused = false) {
    if (pianoRollOwnsSelectionKeys(pianoRollVisible, lastPressed))
        return KeyOwner::PianoRoll;
    // A focused browser owns the navigation keys (Down/Enter reach its handlers); the piano roll still wins
    // above because it takes selection keys wherever focus sits.
    if (browserFocused)
        return KeyOwner::Browser;
    return arsenalOwnsSelectionKeys(focus, pianoRollVisible, lastPressed) ? KeyOwner::Arsenal : KeyOwner::None;
}

/// The app publishes the owner here once per frame so a panel can ask "do I own the keys?" while drawing its title,
/// without knowing about AestraContent. UI thread only.
inline KeyOwner& publishedKeyOwner() {
    static KeyOwner owner = KeyOwner::None;
    return owner;
}
inline KeyOwner currentKeyOwner() { return publishedKeyOwner(); }
inline void setCurrentKeyOwner(KeyOwner owner) { publishedKeyOwner() = owner; }

/**
 * @brief What a user's click on a workspace tab asks of the Arsenal's panels.
 *
 * Mode and panel visibility are separate states. Only a click on a tab asks anything of a panel; a programmatic
 * focus change (Muse "play in arsenal", a project restore, leaving the routing map) changes the mode and nothing
 * else. Owner ruling 2026-12-01: the Arsenal tab shows the rack (opens it, or raises it when covered) unless the
 * piano roll is open, where the producer is editing notes and only wants the engine in pattern mode. The Timeline
 * tab is the way back to the arrangement, so it clears both Arsenal panels — the piano roll is part of Arsenal mode,
 * and a rack left open (floating as much as maximized) covers the timeline and makes the tab look like it did nothing.
 */
enum class TabPanelRequest { None, ShowArsenal, HideArsenalPanels };

inline constexpr TabPanelRequest panelRequestForTabClick(ViewFocus target, bool pianoRollOpen, bool arsenalOpen) {
    if (target == ViewFocus::Arsenal)
        return pianoRollOpen ? TabPanelRequest::None : TabPanelRequest::ShowArsenal;
    if (target == ViewFocus::Timeline && (pianoRollOpen || arsenalOpen))
        return TabPanelRequest::HideArsenalPanels;
    return TabPanelRequest::None;
}

/**
 * @brief Whether a tab click counts an Arsenal panel as open.
 *
 * Audition hides the panels but remembers them. A click on the Timeline tab counts a remembered panel, or it would
 * come straight back and cover the arrangement the click asked for. A click on the Arsenal tab counts only what is
 * on screen: a remembered piano roll must not stop the rack from opening.
 */
inline constexpr bool panelOpenForTabClick(ViewFocus target, bool visible, bool remembered) {
    return visible || (target == ViewFocus::Timeline && remembered);
}

/// The workspaces that put the mixer, the piano roll and the Arsenal away while they are shown.
inline constexpr bool hidesPanels(ViewFocus focus) {
    return focus == ViewFocus::Audition || focus == ViewFocus::RoutingMap;
}

/// Where a panel picked from the View menu is shown when the open workspace hides panels.
inline constexpr ViewFocus homeOfPanel(bool isArsenal) { return isArsenal ? ViewFocus::Arsenal : ViewFocus::Timeline; }

/**
 * @brief How a panel's switch shows it: closed, open under another panel, or open in front.
 *
 * Front is an action over the open state (raise), not a third open flag, so a closed panel is Closed however the
 * layer is stacked. A panel nothing overlaps from above counts as in front (see AestraContent::isCovered).
 */
enum class PanelPresence { Closed, Covered, Front };

inline constexpr PanelPresence panelPresence(bool open, bool covered) {
    if (!open)
        return PanelPresence::Closed;
    return covered ? PanelPresence::Covered : PanelPresence::Front;
}

} // namespace WorkspaceFocusModel
