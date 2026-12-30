// © 2025 Aestra Studios All Rights Reserved. Licensed for personal & educational use only.
// TrackManagerUI — toolbar, tools, and tool cursors.
// Split out of the former monolithic TrackManagerUI.cpp — bodies moved verbatim.
#include "../AestraUI/Core/NUISkin.h"
#include "../AestraUI/Widgets/DrawnMarks.h"
#include "../AestraUI/Graphics/NUIDepth.h"
#include "../../AestraUI/Core/NUIAppIcons.h"
#include "TrackManagerUI.h"

#include "../AestraCore/include/AestraLog.h"
#include "../AestraCore/include/AestraUnifiedProfiler.h"
#include "../AestraUI/Core/NUIDragDrop.h"
#include "../AestraUI/Core/NUICursorRegistry.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Platform/NUIPlatformBridge.h"
#include "../AestraUI/Base/NUIButton.h"
#include "AudioFileValidator.h"
#include "ClipSource.h"
#include "Commands/AddChannelCommand.h"
#include "Commands/AddClipCommand.h"
#include "Commands/CommandTransaction.h"
#include "Commands/CreateLaneCommand.h"
#include "Commands/DuplicateClipCommand.h"
#include "Commands/MoveClipCommand.h"
#include "Commands/RemoveClipCommand.h"
#include "Commands/SplitClipCommand.h"
#include "MiniAudioDecoder.h"
#include "MixerChannel.h"
#include "PluginManager.h"
#include "TrackManager.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

#include "TrackManagerUIInternal.h"
#include "../AestraUI/Core/NUICursorInk.h"

namespace Aestra {
namespace Audio {

// The tools that draw their own glyph beside the pointer while it is over the grid.
// Draw only shows its pencil when it has a clip to stamp; with nothing to stamp it behaves like Select and keeps the arrow.
inline bool toolOwnsCursor(PlaylistTool t, bool canPaint) {
    return t == PlaylistTool::Split || t == PlaylistTool::Mute || (t == PlaylistTool::Paint && canPaint) ||
           t == PlaylistTool::Stretch || t == PlaylistTool::Brush || t == PlaylistTool::Slip || t == PlaylistTool::Erase;
}

// =============================================================================
// SECTION: Toolbar & Tools
// =============================================================================

// These icons are all tinted via NUIIcon::setColor at render time, and the tint
// is a flat RGB overwrite of every opaque pixel — so any colour baked into the
// SVG is discarded. The old hard-coded palette here (#AAAAAA / #FF6B6B /
// #4FC3F7 / #BB86FC) was never visible; it only made the source misleading.
// Everything is currentColor now, and shapes carry the meaning instead.
void TrackManagerUI::createToolIcons() {
    // === POINTER/SELECT TOOL ICON ===
    // Solid arrow. The old one filled grey and outlined it in a 0.5px darker
    // grey that could never resolve at toolbar size.
    const char* selectSvg =
        AestraUI::Icons::kSelect;
    m_selectToolIcon = std::make_shared<AestraUI::NUIIcon>(selectSvg);

    // === SPLIT TOOL ICON ===
    // A clip parted by the cut, with the blade line through the gap. The old
    // glyph was two rings and a grey X that read as scissors at best and as
    // nothing at 16px.
    const char* splitSvg =
        AestraUI::Icons::kSplit;
    m_splitToolIcon = std::make_shared<AestraUI::NUIIcon>(splitSvg);

    // === MULTI-SELECT TOOL ICON ===
    // Corner brackets rather than a dashed outline: a 3,2 dash pattern turns to
    // mush once the icon is scaled down to toolbar size.
    const char* multiSelectSvg =
        AestraUI::Icons::kSelectBox;
    m_multiSelectToolIcon = std::make_shared<AestraUI::NUIIcon>(multiSelectSvg);

    // === PAINT/DRAW TOOL ICON ===
    // A pencil: you draw clips in with it. The Material paintbrush it replaces
    // was the stock glyph every web app ships, and read as "styling", not "draw".
    const char* paintSvg =
        AestraUI::Icons::kDraw;
    m_paintToolIcon = std::make_shared<AestraUI::NUIIcon>(paintSvg);

    // === MUTE TOOL ICON ===
    // A speaker with a cross: the clip goes quiet. Solid, like the other tool glyphs.
    const char* muteSvg =
        AestraUI::Icons::kMute;
    m_muteToolIcon = std::make_shared<AestraUI::NUIIcon>(muteSvg);

    // === MENU ICON (Hamburger) ===
    const char* menuSvg =
        AestraUI::Icons::kList;
    m_menuIcon = std::make_shared<AestraUI::NUIIcon>(menuSvg);

    if (!m_addTrackBtn) {
        m_addTrackBtn = std::make_shared<AestraUI::NUIButton>("");
        m_addTrackBtn->setBackgroundColor(AestraUI::NUIColor::transparent());
        m_addTrackBtn->setBorderEnabled(false);
        m_addTrackBtn->setTooltip("Add track");
        m_addTrackBtn->setOnClick([this]() {
            addTrack();
        });
        addChild(m_addTrackBtn);
    }

    Log::info("Tool icons created");
}

void TrackManagerUI::setCurrentTool(PlaylistTool tool) {
    if (m_currentTool != tool || m_rubberHeld) { // held, Erase is only borrowed: choosing it is still a choice
        if (m_stroke.active) endClipToolStroke(false); // a tool key mid-drag: the drag was the old tool's
        m_rubberShown = 0.0;
        m_currentTool = tool;
        // Split AND Paint tools manage their own cursor visibility
        m_showSplitCursor = toolOwnsCursor(tool, true);

        // If switching to Paint tool and clipboard is empty, try to pick selected clip
        if (tool == PlaylistTool::Paint && !m_clipboardClip.id.isValid() && m_selectedClipId.isValid()) {
            copySelectedClip();
        }

        invalidateCache(); // Redraw toolbar with new selection

        // Note: System cursor is now always hidden by Main.cpp custom cursor system

        const char* toolNames[] = {"Select", "Split", "MultiSelect", "Paint", "Loop", "Draw", "Erase", "Mute", "Slip", "Stretch", "Brush"};
        Log::info("Active tool changed to: " + std::string(toolNames[static_cast<int>(tool)]));
    }
}

bool TrackManagerUI::ownsGridCursor() const {
    return m_rubberShown > 0.0 || toolOwnsCursor(m_currentTool, canPaintClip());
}

bool TrackManagerUI::isMinimapResizeCursorActive() const {
    return m_timelineMinimap && m_timelineMinimap->isVisible() &&
           m_timelineMinimap->getCursorHint() == AestraUI::TimelineMinimapCursorHint::ResizeHorizontal;
}

bool TrackManagerUI::isTrimCursorShown() const {
    // One answer for the claim and for the paint. A row's trim hover only clears when the row hears the pointer
    // move or leave, and the transport bar or a panel over the timeline takes those moves: the hover goes stale
    // and the arrow rode the pointer along the whole transport (28 Nov 2026). The window reports every move, so
    // a hover is only honoured from a current pointer position. An active trim owns the pointer wherever it goes.
    // With Stretch, Brush, Slip or Erase a press on an edge is the tool's, not a trim.
    const bool hoverCurrent = isHoverPointerCurrent() && clipToolIndexOf(m_currentTool) < 0 && m_rubberShown <= 0.0;
    for (const auto& trackUI : m_trackUIComponents) {
        if (trackUI && (trackUI->isTrimming() || (hoverCurrent && trackUI->isHoveringTrimEdge()))) {
            return true;
        }
    }
    return false;
}

bool TrackManagerUI::isRulerPointerActive() const {
    // A hidden timeline receives no mouse events, so m_lastMousePos freezes at
    // whatever position it had when the view switched — gating on visibility
    // keeps a frozen ruler hit from suppressing the cursor in other views.
    if (!isVisible()) {
        return false;
    }
    // While scrubbing/loop/selection-dragging the grab stays even if the
    // pointer leaves the ruler row (selection drags extend below the ruler).
    if (m_isDraggingPlayhead || m_isDraggingLoopStart || m_isDraggingLoopEnd || m_isDraggingRulerSelection || m_loopMove) {
        return true;
    }
    const AestraUI::NUIRect bounds = getBounds();
    // Hovering a loop handle claims the grab hand anywhere in the ruler row —
    // handles may sit over the toolbar corner's dead zone when scrolled.
    if ((m_hoveringLoopStart || m_hoveringLoopEnd) && m_lastMousePos.y >= bounds.y + kTimelineRulerTop &&
        m_lastMousePos.y < bounds.y + kTimelineTimeBandHeight) {
        return true;
    }
    // Same geometry as the events file's ruler row, but starting after the
    // control-area column: the grab hand belongs over scrubbable ruler only.
    auto& themeManager = AestraUI::NUIThemeManager::getInstance();
    const auto& layout = themeManager.getLayoutDimensions();
    const float rulerStartX = bounds.x + layout.trackControlsWidth + kTimelineGridInsetX;
    const AestraUI::NUIRect ruler(rulerStartX,
                                  bounds.y + kTimelineRulerTop,
                                  std::max(0.0f, bounds.width - layout.trackControlsWidth - kTimelineGridInsetX),
                                  kTimelineRulerHeight);
    return ruler.contains(m_lastMousePos);
}

bool TrackManagerUI::isCustomCursorActive() const {
    // Check if any custom cursor should be displayed (for exclusive cursor rendering)
    // A hidden timeline receives no events, so every hover state below is frozen
    // — never claim the cursor from a view that isn't on screen.
    if (!isVisible()) {
        return false;
    }

    // Hover claims below are made from m_lastMousePos, which only moves when a
    // mouse event reaches the timeline. A popup above it (a clip context menu, a
    // dialog) consumes those events and freezes that position where the pointer
    // left from. Honouring a claim from a frozen position hid the real pointer
    // and drew a stale tool glyph instead: the invisible cursor over context
    // menus. Active drags own the pointer and are exempt.
    const bool hoverCurrent = isHoverPointerCurrent();

    // 1. Trim edge active, or hovered from a current pointer position
    if (isTrimCursorShown()) {
        return true;
    }

    // 1b. A clip being moved, or hovered where a drag would move it → hand.
    for (const auto& trackUI : m_trackUIComponents) {
        if (trackUI && (trackUI->isDraggingClip() || (hoverCurrent && trackUI->isHoveringMoveZone()))) {
            return true;
        }
    }

    // 2. Split or Paint tool in grid area.
    // Use getBounds() (not getGlobalBounds()) so this suppression region shares
    // the exact coordinate basis renderToolCursor()/renderMinimapResizeCursor()
    // draw in. m_lastMousePos is window-space and this component's bounds are
    // already window-absolute, so getGlobalBounds() (gone since V8-X2b 6b) double-counted the parent
    // offset and shifts the region down, leaving a top strip where the arrow is
    // not suppressed while the tool cursor still draws (both cursors visible).
    if (hoverCurrent && ownsGridCursor()) {
        AestraUI::NUIRect bounds = getBounds();
        auto& themeManager = AestraUI::NUIThemeManager::getInstance();
        const auto& layout = themeManager.getLayoutDimensions();
        const float controlAreaWidth = layout.trackControlsWidth;
        const float gridStartX = bounds.x + controlAreaWidth + kTimelineGridInsetX;
        const float trackAreaTop = bounds.y + kTimelineTimeBandHeight;

        AestraUI::NUIRect gridBounds(gridStartX, trackAreaTop, bounds.width - controlAreaWidth - 20.0f,
                                     bounds.height - kTimelineTimeBandHeight);
        if (gridBounds.contains(m_lastMousePos)) {
            return true;
        }
    }

    // Track resize: a header's bottom edge, or a resize in progress.
    if (m_resizingRow >= 0 || m_headerDragX >= 0.0f || (hoverCurrent && (onHeaderEdge(m_lastMousePos) || trackResizeEdgeAt(m_lastMousePos) >= 0))) {
        return true;
    }

    // 3. Minimap resize cursor
    if (hoverCurrent && m_timelineMinimap && m_timelineMinimap->isVisible()) {
        AestraUI::NUIRect minimapBounds = m_timelineMinimap->getBounds();
        if (minimapBounds.contains(m_lastMousePos) &&
            m_timelineMinimap->getCursorHint() == AestraUI::TimelineMinimapCursorHint::ResizeHorizontal) {
            return true;
        }
    }

    // 4. Minimap viewport bar body (pan) → grab hand.
    if (minimapClaimsGrab()) {
        return true;
    }

    // 5. Ruler scrub/loop/selection zone → grab hand.
    if (hoverCurrent && isRulerPointerActive()) {
        return true;
    }

    return false;
}

bool TrackManagerUI::minimapClaimsGrab() const {
    if (!m_timelineMinimap || !m_timelineMinimap->isVisible()) {
        return false;
    }
    // A drag of the viewport bar owns the pointer until release, wherever it goes.
    if (m_timelineMinimap->isViewportDragActive()) {
        return true;
    }
    // Hover is only as good as the last move the timeline received. The minimap clears its hover when it hears
    // the pointer leave, and it hears only through the timeline: leave the bar upward into the transport bar (or
    // onto a panel over the timeline) and that move never arrives. Honouring the stale hover kept the native
    // cursor hidden and the arrow skipped, with the hand frozen on the minimap: the pointer vanished (6 Nov 2026).
    return m_timelineMinimap->isViewportPanActive() && isHoverPointerCurrent();
}

void TrackManagerUI::onWindowMouseReleased(float x, float y, AestraUI::NUIMouseButton button) {
    // Released over a panel: the timeline is never sent it. The rubber is Draw's right button, the other tools' the left.
    const bool right = button == AestraUI::NUIMouseButton::Right;
    if (m_stroke.active && right == m_rubberHeld) endClipToolStroke(true);
    if (right) return;
    // A minimap drag released over the transport bar never hears the release: on Linux and macOS nothing else
    // ends it (the minimap's own button poll is Windows-only), so the drag, its claim and a closed hand stuck.
    if (m_timelineMinimap && m_timelineMinimap->isViewportDragActive()) {
        m_timelineMinimap->endDragFromOutside();
    }
    // Likewise a clip move. The dispatcher hands the row its release; this covers one the tree is never sent.
    // Pass the release position through so an empty-area drop can create a track, and use the window hook's
    // position-aware form BEFORE the timeline dispatch (which then no-ops on an already-ended drag).
    if (m_isDraggingClipInstant) {
        setWindowPointerPosition(x, y);
        finishInstantClipDrag(m_hasWindowPointerPos ? &m_windowPointerPos : nullptr);
    } else {
        finishInstantClipDrag();
    }
}

void TrackManagerUI::setWindowPointerPosition(float x, float y) {
    m_windowPointerPos = AestraUI::NUIPoint(x, y);
    m_hasWindowPointerPos = true;
}

bool TrackManagerUI::isHoverPointerCurrent() const {
    return isTimelineHoverPointerCurrent(m_lastMousePos.x, m_lastMousePos.y, m_windowPointerPos.x,
                                         m_windowPointerPos.y, m_hasWindowPointerPos);
}

void TrackManagerUI::setSnapSetting(AestraUI::SnapGrid snap) {
    if (m_snapSetting == snap)
        return;

    m_snapSetting = snap;

    // Propagate to tracks
    for (auto& track : m_trackUIComponents) {
        if (track)
            track->setSnapSetting(snap);
    }

    // Request redraw of grid
    m_backgroundNeedsUpdate = true;
    invalidateCache();

    Log::info("TrackManager Snap set to: " + AestraUI::MusicTheory::getSnapName(snap));
}

// FD-50 board 7: the toolbar is the band's own first row, across the timeline:
//   [ Select  Draw  Split  Erase ]  SNAP 1/4 ▾   (follow)          ☰   Fit song   + Track
// Tools are words, not bare icons; the snap value is always visible and opens the snap menu.
namespace {
constexpr float kToolbarControlHeight = 22.0f;
constexpr float kToolButtonWidth = 30.0f; // a 16 px glyph each; the active one is named beside the group
constexpr float kToolGroupGap = 9.0f; // between Mute and Stretch, with a hairline in it
constexpr float kKeepPitchWidth = 104.0f;
constexpr float kToolNameSlot = 52.0f;
} // namespace

void TrackManagerUI::updateToolbarBounds() {
    const AestraUI::NUIRect bounds = getBounds();
    const float rowY = bounds.y;
    const float y = rowY + std::round((kTimelineToolbarHeight - kToolbarControlHeight) * 0.5f);
    const float h = kToolbarControlHeight;

    float x = bounds.x + 10.0f;
    const float groupLeft = x;
    AestraUI::NUIRect* tools[] = {&m_selectToolBounds,   &m_paintToolBounds,    &m_splitToolBounds,    &m_muteToolBounds,
                                  &m_clipToolBounds[0], &m_clipToolBounds[1], &m_clipToolBounds[2], &m_clipToolBounds[3]};
    for (int i = 0; i < 8; ++i) {
        if (i == 4) x += kToolGroupGap;
        *tools[i] = AestraUI::NUIRect(x + 2.0f, y + 2.0f, kToolButtonWidth, h - 4.0f);
        x += kToolButtonWidth;
    }
    m_toolbarBounds = AestraUI::NUIRect(groupLeft, y, x + 4.0f - groupLeft, h);
    x += 4.0f + 8.0f;
    m_multiSelectToolBounds = AestraUI::NUIRect(); // not on the board; empty-grid drag marquees (ruling 2026-09-23)

    // Wide enough for the widest snap name (measured at first paint, m_snapValueMaxW), so a long value like
    // "1/16 Beat" never runs into the follow arrow and the button never changes width as the value changes.
    float snapW = m_snapValueMaxW > 0.0f ? 40.0f + m_snapValueMaxW + 7.0f + 5.0f + 8.0f : 78.0f;
    // A narrow timeline gives things up one at a time instead of stacking them (the row must fit 420 px): the tool's
    // name first (its button is lit), then Fit song and + Track, which the menu then offers, and last the snap's width.
    float right = bounds.right() - kTimelineScrollbarWidth - 10.0f;
    float spare = right - (64.0f + 8.0f + 66.0f + 8.0f + h) - 8.0f - (x + kToolNameSlot + 10.0f + snapW + 10.0f + h);
    const auto keep = [&spare](float width) {
        const bool fits = spare >= 0.0f;
        if (!fits) spare += width;
        return fits;
    };
    m_toolNameShown = keep(kToolNameSlot);
    const bool fitSongShown = keep(66.0f + 8.0f);
    const bool addTrackShown = keep(64.0f + 8.0f);
    snapW = std::max(32.0f, snapW + std::min(0.0f, spare));
    x += (m_toolNameShown ? kToolNameSlot : 0.0f) + 10.0f; // the name's slot is always there, so nothing shifts when the tool changes
    m_snapBounds = AestraUI::NUIRect(x, y, snapW, h);
    x += snapW + 10.0f;
    m_followPlayheadBounds = AestraUI::NUIRect(x, y, h, h);

    m_addTrackBounds = addTrackShown ? AestraUI::NUIRect(right - 64.0f, y, 64.0f, h) : AestraUI::NUIRect();
    if (addTrackShown) right -= 64.0f + 8.0f;
    m_fitSongBounds = fitSongShown ? AestraUI::NUIRect(right - 66.0f, y, 66.0f, h) : AestraUI::NUIRect();
    if (fitSongShown) right -= 66.0f + 8.0f;
    m_menuIconBounds = AestraUI::NUIRect(right - h, y, h, h);

    m_keepPitchBounds = AestraUI::NUIRect(m_followPlayheadBounds.right() + 18.0f, y, kKeepPitchWidth, h);
    if (m_currentTool != PlaylistTool::Stretch || m_keepPitchBounds.right() + 8.0f > m_menuIconBounds.x)
        m_keepPitchBounds = AestraUI::NUIRect();

    // Hit testing for "is this press on the toolbar" covers the whole row.
    m_toolbarCornerBounds = AestraUI::NUIRect(bounds.x, rowY, bounds.width - kTimelineScrollbarWidth,
                                              kTimelineToolbarHeight);
    if (m_addTrackBtn) {
        m_addTrackBtn->setBounds(m_addTrackBounds);
        m_addTrackBtn->setVisible(addTrackShown);
    }
}

std::array<AestraUI::NUIRect, 14> TrackManagerUI::toolbarControls() const {
    return {m_selectToolBounds,  m_paintToolBounds,   m_splitToolBounds, m_muteToolBounds,       m_clipToolBounds[0],
            m_clipToolBounds[1], m_clipToolBounds[2], m_clipToolBounds[3], m_keepPitchBounds,    m_snapBounds,
            m_followPlayheadBounds, m_menuIconBounds, m_fitSongBounds,   m_addTrackBounds};
}

/// What the row had no room for, first in the timeline menu.
void TrackManagerUI::addToolbarOverflow(AestraUI::NUIContextMenu& menu) {
    const bool keepPitch = m_currentTool == PlaylistTool::Stretch && m_keepPitchBounds.width <= 0.0f;
    const bool fit = m_fitSongBounds.width <= 0.0f, add = m_addTrackBounds.width <= 0.0f;
    if (keepPitch) menu.addCheckbox("Keep pitch", m_stretchKeepsPitch, [this](bool on) { m_stretchKeepsPitch = on; });
    if (fit) menu.addItem("Fit song", [this]() { fitSong(); });
    if (add) menu.addItem("Add track", [this]() { addTrack(); });
    if (keepPitch || fit || add) menu.addSeparator();
}

void TrackManagerUI::fitSong() {
    const float gridWidth = getTimelineGridWidthPixels();
    if (gridWidth <= 0.0f || !m_trackManager) return;
    double endBeat = m_trackManager->getPlaylistModel().getTotalDurationBeats();
    if (!(endBeat > 0.001)) endBeat = 4.0 * m_beatsPerBar; // an empty song fits four bars
    setHorizontalZoom(static_cast<float>(gridWidth / (endBeat * 1.04))); // a little air after the last clip
    setHorizontalScroll(0.0f);
    setDirty(true);
}

void TrackManagerUI::showStartOfNewProject() {
    // Not the last project's zoom and scroll: a new song starts at bar 1 with the empty project's 16 bars in view.
    // A request, applied when the timeline is visible at its real width: at launch the layout is not done yet, and
    // from Audition the hidden timeline is laid out wider than it will be (CodeRabbit, #1571).
    m_pendingStartView = true;
    applyPendingStartView();
    restoreLoop(timelineLoopPresetId(TimelineLoopPreset::Project), 0.0, 0.0); // nor its loop
}

void TrackManagerUI::applyPendingStartView() {
    if (!m_pendingStartView || !isVisible()) return;
    const float gridWidth = getTimelineGridWidthPixels();
    if (gridWidth <= 0.0f) return;
    m_pendingStartView = false;
    setHorizontalZoom(static_cast<float>(gridWidth / (16.0 * std::max(1, m_beatsPerBar))));
    setHorizontalScroll(0.0f);
    setVerticalScroll(0.0f);
    setDirty(true);
}

void TrackManagerUI::showSnapMenuAt(const AestraUI::NUIPoint& anchor) {
    if (m_activeContextMenu) {
        detachContextMenu(m_activeContextMenu);
        m_activeContextMenu = nullptr;
    }
    m_activeContextMenu = std::make_shared<AestraUI::NUIContextMenu>();
    for (auto snap : AestraUI::MusicTheory::getSnapOptions()) {
        m_activeContextMenu->addRadioItem(AestraUI::MusicTheory::getSnapName(snap), "SnapGroup", snap == m_snapSetting,
                                          [this, snap]() { setSnapSetting(snap); });
    }
    attachAndShowContextMenu(this, m_activeContextMenu, anchor);
}

// =============================================================================
// SECTION: Rendering
// =============================================================================

void TrackManagerUI::renderToolbar(AestraUI::NUIRenderer& renderer) {
    updateToolbarBounds();
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const AestraUI::NUIRect bounds = getBounds();
    const auto text = theme.getColor("textPrimary");
    const auto border = theme.getColor("border");
    const float fontSize = theme.getFontSize("s");
    const float smallSize = theme.getFontSize("xs");

    // The row: the bed with a hairline under it, so the band reads as toolbar, minimap, ruler. (It was a raised-surface
    // wash, which came out as a grey that is neither the bed nor a card: the slab the 21 Nov sweep removed.)
    const AestraUI::NUIRect row(bounds.x, bounds.y, bounds.width, kTimelineToolbarHeight);
    if (AestraUI::Skin::dark()) {
        renderer.fillRect(row, theme.getColor("backgroundPrimary"));
        AestraUI::Depth::panel(renderer, {row.x + 2.0f, row.y + 2.0f, row.width - 6.0f, row.height - 3.0f}, 6.0f);
    } else {
        renderer.fillRect(row, theme.getColor("backgroundPrimary"));
        renderer.fillRect({row.x, row.bottom() - 1.0f, row.width, 1.0f}, border.withAlpha(0.35f));
    }

    // Design Spec: buttons in a toolbar are soft squircles with the quiet hover (one step lighter, no outline).
    const bool dark = AestraUI::Skin::dark();
    const auto outlined = [&](const AestraUI::NUIRect& r, bool hovered) {
        if (dark) return AestraUI::Depth::key(renderer, {r.x, r.y + 1.0f, r.width, r.height - 2.0f}, 6.0f, hovered);
        renderer.fillRoundedRect(r, AestraUI::buttonRadius(r.height), theme.getColor(hovered ? "surfaceRaised" : "surfaceTertiary"));
    };
    // Icon buttons (Design Spec): no fill at rest, one step lighter on hover, sunk with an accent glyph when latched.
    const auto iconKey = [&](const AestraUI::NUIRect& r, bool latched, bool hovered) {
        if (latched) AestraUI::Depth::bed(renderer, r, AestraUI::buttonRadius(r.height), AestraUI::Depth::Cut::Shallow);
        else if (hovered) renderer.fillRoundedRect(r, AestraUI::buttonRadius(r.height), theme.getColor("surfaceTertiary"));
    };

    // Tools: a segment switch of glyphs (Design Spec): a sunk track, the active tool on a lit thumb, named beside it.
    AestraUI::Depth::bed(renderer, m_toolbarBounds, AestraUI::buttonRadius(m_toolbarBounds.height), AestraUI::Depth::Cut::Shallow);
    struct Tool { const AestraUI::NUIRect* r; PlaylistTool tool; const char* label; bool hovered; };
    const Tool tools[] = {
        {&m_selectToolBounds, PlaylistTool::Select, "Select", m_selectToolHovered},
        {&m_paintToolBounds, PlaylistTool::Paint, "Draw", m_paintToolHovered},
        {&m_splitToolBounds, PlaylistTool::Split, "Split", m_splitToolHovered},
        {&m_muteToolBounds, PlaylistTool::Mute, "Mute", m_muteToolHovered},
    };
    constexpr float kGlyph = 16.0f; // the size the tools are drawn for
    {
        const float at = m_toolIndicator.position();
        const float thumbX = m_toolbarBounds.x + 3.0f + at * kToolButtonWidth + std::clamp(at - 3.0f, 0.0f, 1.0f) * kToolGroupGap;
        const AestraUI::NUIRect thumb(thumbX, m_toolbarBounds.y + 3.0f, kToolButtonWidth - 2.0f, m_toolbarBounds.height - 6.0f);
        AestraUI::Depth::object(renderer, thumb, AestraUI::buttonRadius(thumb.height));
        if (!dark) renderer.fillRect({std::round(m_muteToolBounds.right() + kToolGroupGap * 0.5f), m_toolbarBounds.y + 5.0f, 1.0f,
                           m_toolbarBounds.height - 10.0f}, border.withAlpha(0.6f));
    }
    const char* name = clipToolName(m_currentTool);
    for (const auto& t : tools) {
        const bool active = m_currentTool == t.tool;
        const auto& glyph = t.tool == PlaylistTool::Select ? m_selectToolIcon
                            : t.tool == PlaylistTool::Paint ? m_paintToolIcon
                            : t.tool == PlaylistTool::Split ? m_splitToolIcon
                                                            : m_muteToolIcon;
        if (glyph) {
            glyph->setIconSize(kGlyph, kGlyph);
            glyph->setBounds({std::round(t.r->x + (t.r->width - kGlyph) * 0.5f), std::round(t.r->y + (t.r->height - kGlyph) * 0.5f), kGlyph, kGlyph});
            glyph->setColor(theme.getColor(active || t.hovered ? "textPrimary" : "textMuted"));
            glyph->onRender(renderer);
        }
        if (active) name = t.label;
    }
    renderClipToolButtons(renderer);
    const AestraUI::NUIRect slot(m_toolbarBounds.right() + 8.0f, m_toolbarBounds.y, kToolNameSlot, m_toolbarBounds.height);
    if (m_toolNameShown) renderer.drawText(name, {slot.x, renderer.calculateTextY(slot, fontSize)}, fontSize, text.withAlpha(dark ? 1.0f : 0.8f));

    // SNAP value: small caps label, then the current value and a caret.
    if (m_snapValueMaxW <= 0.0f) {
        // Measure every name once; the button is laid out for the widest (owner, 13 Dec 2026: "1/16 Beat" overran).
        float widest = renderer.measureText("Off", fontSize).width;
        for (const auto snap : AestraUI::MusicTheory::getSnapOptions())
            widest = std::max(widest, renderer.measureText(AestraUI::MusicTheory::getSnapName(snap), fontSize).width);
        m_snapValueMaxW = std::ceil(widest);
        updateToolbarBounds();
    }
    {
        const AestraUI::NUIRect& r = m_snapBounds;
        if (m_snapHovered) renderer.fillRoundedRect(r, AestraUI::buttonRadius(r.height), theme.getColor("surfaceTertiary"));
        const float ty = renderer.calculateTextY(r, smallSize);
        const bool labelled = r.width >= 40.0f + m_snapValueMaxW; // squeezed: the value alone, not the value over its neighbour
        const float valueX = r.x + (labelled ? 40.0f : 6.0f);
        if (labelled) renderer.drawText(AestraUI::Skin::label("SNAP"), {r.x + 6.0f, ty}, smallSize, text.withAlpha(dark ? 0.68f : 0.45f));
        const std::string value = (m_snapEnabled && m_snapSetting != AestraUI::SnapGrid::None)
                                      ? AestraUI::MusicTheory::getSnapName(m_snapSetting)
                                      : std::string("Off");
        renderer.drawText(value, {valueX, renderer.calculateTextY(r, fontSize)}, fontSize,
                          text.withAlpha(m_snapHovered || dark ? 1.0f : 0.85f));
        // Caret drawn, not typed: the UI font has no down-triangle glyph.
        const float cx = valueX + renderer.measureText(value, fontSize).width + 7.0f;
        const float cy = std::round(r.y + r.height * 0.5f);
        if (dark) {
            const AestraUI::NUIPoint chevron[] = {{cx - 1.0f, cy - 1.5f}, {cx + 2.0f, cy + 1.5f}, {cx + 5.0f, cy - 1.5f}};
            renderer.drawPolyline(chevron, 3, 1.2f, text.withAlpha(0.68f));
        } else for (int i = 0; i < 3; ++i) {
            renderer.fillRect({cx - 2.0f + static_cast<float>(i), cy - 1.0f + static_cast<float>(i),
                               5.0f - 2.0f * static_cast<float>(i), 1.0f},
                              text.withAlpha(0.6f));
        }
    }

    // The ruler row's left corner (the old toolbar home) names the track count, as board 7 does.
    {
        // A track is its own entity; nested lanes are not tracks. Count them separately.
        size_t tracks = 0;
        size_t lanes = 0;
        for (const auto& row : m_trackUIComponents) {
            if (!row || row->isAutomationRow()) continue;
            if (row->isNestedLane()) ++lanes;
            else ++tracks;
        }
        const AestraUI::NUIRect corner(bounds.x + 10.0f, bounds.y + kTimelineRulerTop, 160.0f, kTimelineRulerHeight);
        std::string count = std::to_string(tracks) + (tracks == 1 ? " track" : " tracks");
        if (lanes > 0) count += ", " + std::to_string(lanes) + (lanes == 1 ? " lane" : " lanes");
        if (m_foldedEmptyTracks > 0)
            count += " \xc2\xb7 " + std::to_string(m_foldedEmptyTracks) + " empty";
        count = AestraUI::Skin::label(count);
        renderer.drawText(count, {corner.x, renderer.calculateTextY(corner, smallSize)}, smallSize,
                          AestraUI::NUIThemeManager::getInstance().getColor("textMuted")); // 6:1; the ink at 40% was 3.5:1
    }

    // Follow playhead: the existing icon toggle, filled while on.
    iconKey(m_followPlayheadBounds, m_followPlayhead, m_followPlayheadHovered);
    if (m_followPlayheadIcon) {
        const float iconSz = theme.getLayoutDimension("standardIconSize");
        m_followPlayheadIcon->setBounds({std::round(m_followPlayheadBounds.x + (m_followPlayheadBounds.width - iconSz) * 0.5f),
                                         std::round(m_followPlayheadBounds.y + (m_followPlayheadBounds.height - iconSz) * 0.5f),
                                         iconSz, iconSz});
        m_followPlayheadIcon->setColor(theme.getColor(m_followPlayhead ? "secondary"
                                                      : (m_followPlayheadHovered ? "textPrimary" : "textSecondary")));
        m_followPlayheadIcon->onRender(renderer);
    }

    // Right side: the timeline menu (loop presets, send to Audition), Fit song, + Track.
    {
        const bool menuActive = m_activeContextMenu != nullptr && !m_snapHovered;
        iconKey(m_menuIconBounds, menuActive, m_menuHovered);
        if (m_menuIcon) {
            const float iconSz = theme.getLayoutDimension("standardIconSize");
            m_menuIcon->setBounds({std::round(m_menuIconBounds.x + (m_menuIconBounds.width - iconSz) * 0.5f),
                                   std::round(m_menuIconBounds.y + (m_menuIconBounds.height - iconSz) * 0.5f), iconSz,
                                   iconSz});
            m_menuIcon->setColor(text.withAlpha(m_menuHovered ? 0.85f : 0.55f));
            m_menuIcon->onRender(renderer);
        }
    }
    if (m_fitSongBounds.width > 0.0f) {
        outlined(m_fitSongBounds, m_fitSongHovered);
        renderer.drawTextCentered("Fit song", m_fitSongBounds, fontSize, text.withAlpha(m_fitSongHovered || dark ? 1.0f : 0.8f));
    }
    if (m_addTrackBounds.width <= 0.0f) return;
    const bool addHovered = m_addTrackBtn && m_addTrackBtn->isHovered();
    outlined(m_addTrackBounds, addHovered);
    AestraUI::Marks::centredLabel(renderer, "+ Track", m_addTrackBounds, fontSize, text.withAlpha(addHovered || dark ? 1.0f : 0.85f));
}

bool TrackManagerUI::handleToolbarClick(const AestraUI::NUIPoint& position) {
    // Log click attempt
    // Log::info("TrackManagerUI::handleToolbarClick at " + std::to_string(position.x) + ", " +
    // std::to_string(position.y));

    if (m_menuIconBounds.contains(position)) {
        Log::info("TrackManagerUI: Menu Icon Clicked! Bounds: " + std::to_string(m_menuIconBounds.x) + "," +
                  std::to_string(m_menuIconBounds.y));

        // Defensive only — NOT the toggle. handleContextMenuMouse runs before this
        // handler (see onMouseEvent) and always clears m_activeContextMenu when a
        // click lands outside the menu, so by the time a mouse click reaches here the
        // pointer is already null. The toggle lives there, where the dismissal
        // happens. This branch stays because "button clicked while its own menu is
        // open" should close rather than rebuild for any caller that does reach it.
        //
        // What this block DID replace was a genuine artifact: an else-branch that
        // constructed a menu, followed by an `if (!m_activeContextMenu)` that
        // constructed another, under a comment reading "RE-ADDING MISSING LOGIC
        // because I am replacing the block".
        if (m_activeContextMenu) {
            Log::info("TrackManagerUI: Closing existing menu");
            detachContextMenu(m_activeContextMenu);
            m_activeContextMenu = nullptr;
            setDirty(true);
            return true;
        }

        Log::info("TrackManagerUI: Creating new context menu");
        m_activeContextMenu = std::make_shared<AestraUI::NUIContextMenu>();
        auto menu = m_activeContextMenu;
        addToolbarOverflow(*menu);

        // === SNAP SUBMENU ===
        auto snapMenu = std::make_shared<AestraUI::NUIContextMenu>();
        auto snaps = AestraUI::MusicTheory::getSnapOptions();
        for (auto snap : snaps) {
            bool isSelected = (snap == m_snapSetting);
            snapMenu->addRadioItem(AestraUI::MusicTheory::getSnapName(snap), "SnapGroup", isSelected,
                                   [this, snap]() { setSnapSetting(snap); });
        }
        menu->addSubmenu("Snap", snapMenu);

        // === LOOP SUBMENU ===
        auto loopMenu = std::make_shared<AestraUI::NUIContextMenu>();
        auto addLoopItem = [&](const std::string& name, int id) {
            bool isSelected = (timelineLoopPresetId(m_loopPreset) == id);
            loopMenu->addRadioItem(name, "LoopGroup", isSelected, [this, id, name]() {
                // m_loopPreset is assigned AFTER the branches below, not here. Two of
                // them can decline to apply — "Selection" with no selection, "Project"
                // with no resolvable extent — and assigning up front left the radio
                // item checked for a preset that had not taken effect, so the menu
                // showed "Selection" while looping was actually off.
                bool loopEnabled = (id != 0);
                double loopStartBeat = 0.0;
                double loopEndBeat = 4.0;

                if (id >= 1 && id <= 4) {
                    double loopBars = (id == 1) ? 1.0 : (id == 2) ? 2.0 : (id == 3) ? 4.0 : 8.0;
                    loopEndBeat = loopBars * m_beatsPerBar;
                } else if (id == 5) {
                    auto selection = getSelectionBeatRange();
                    if (selection.second > selection.first) {
                        loopStartBeat = selection.first;
                        loopEndBeat = selection.second;
                        loopEnabled = true;
                    } else {
                        loopEnabled = false;
                        Log::warning("Loop Selection: No valid selection found");
                    }
                } else if (id == 6) {
                    // Project: loop to arrangement end when clips exist, otherwise fall back
                    // to a sane empty-project extent instead of leaving the preset in limbo.
                    double projectEnd = 0.0;
                    if (m_trackManager) {
                        projectEnd = m_trackManager->getPlaylistModel().getTotalDurationBeats();
                    }

                    if (projectEnd <= 0.001) {
                        projectEnd = resolveProjectLoopEndBeat(projectEnd, m_beatsPerBar);
                        Log::info("Loop Project: Empty arrangement fallback -> " + std::to_string(projectEnd) +
                                  " beats");
                    }

                    if (projectEnd > 0.001) {
                        loopStartBeat = 0.0;
                        loopEndBeat = projectEnd;
                        loopEnabled = true;
                    } else {
                        loopEnabled = false;
                        Log::warning("Loop Project: Could not resolve a valid project extent");
                    }
                }

                // What is recorded is what actually happened. A preset that meant to
                // enable looping but could not falls back to Off (0), because that is
                // the state the project is now in.
                const bool intendedToEnable = (id != 0);
                const int appliedPreset = (intendedToEnable && !loopEnabled) ? 0 : id;
                m_loopPreset = timelineLoopPresetFromId(appliedPreset);

                if (m_loopPreset != TimelineLoopPreset::Selection) {
                    m_hasRulerSelection = false;
                    m_hoveringLoopStart = false;
                    m_hoveringLoopEnd = false;
                }

                if (m_loopPreset == TimelineLoopPreset::Selection && loopEnabled) {
                    updateSelectionLoopRegion(loopStartBeat, loopEndBeat);
                } else {
                    setLoopRegion(loopStartBeat, loopEndBeat, loopEnabled);
                }

                if (m_loopPreset != TimelineLoopPreset::Selection && m_onLoopRegionUpdate) {
                    if (loopEnabled) {
                        m_onLoopRegionUpdate(loopStartBeat, loopEndBeat);
                    } else {
                        m_onLoopRegionUpdate(0.0, 0.0);
                    }
                }

                if (m_onLoopPresetChanged)
                    m_onLoopPresetChanged(appliedPreset);
                invalidateCache();
                if (appliedPreset == id) {
                    Log::info("Loop preset changed to: " + name);
                } else {
                    Log::info("Loop preset '" + name + "' could not be applied; loop is Off");
                }
            });
        };

        addLoopItem("Off", timelineLoopPresetId(TimelineLoopPreset::Off));
        addLoopItem("1 Bar", timelineLoopPresetId(TimelineLoopPreset::OneBar));
        addLoopItem("2 Bars", timelineLoopPresetId(TimelineLoopPreset::TwoBars));
        addLoopItem("4 Bars", timelineLoopPresetId(TimelineLoopPreset::FourBars));
        addLoopItem("8 Bars", timelineLoopPresetId(TimelineLoopPreset::EightBars));
        addLoopItem("Selection", timelineLoopPresetId(TimelineLoopPreset::Selection));
        addLoopItem("Project", timelineLoopPresetId(TimelineLoopPreset::Project));
        menu->addSubmenu("Loop", loopMenu);

        // === AUDITION MODE ===
        menu->addSeparator();
        menu->addItem("Send track to Audition", [this]() {
            // Get selected track or first track
            if (m_onSendToAudition && m_trackManager) {
                auto& playlist = m_trackManager->getPlaylistModel();
                int trackIndex = 0;

                // If we have a selected track, use it
                if (!m_selectedTracks.empty()) {
                    auto* selectedTrack = *m_selectedTracks.begin();
                    for (size_t i = 0; i < m_trackUIComponents.size(); ++i) {
                        if (m_trackUIComponents[i].get() == selectedTrack) {
                            trackIndex = static_cast<int>(i);
                            break;
                        }
                    }
                }

                // Display-row index, not playlist index: rows are track-grouped
                // (FD-14 §10), so the lane must come from the row widget itself.
                if (trackIndex < static_cast<int>(m_trackUIComponents.size())) {
                    PlaylistLaneID laneId = m_trackUIComponents[trackIndex]->getLaneId();
                    if (laneId.isValid()) {
                        const PlaylistLane* lane = playlist.getLane(laneId);
                        std::string trackName = lane ? lane->name : ("Track " + std::to_string(trackIndex + 1));
                        // Display rows are not mixer channels after lane grouping;
                        // resolve like the per-track audition button does.
                        const uint32_t channelIndex = resolveLaneToChannelIndex(lane, static_cast<uint32_t>(trackIndex));
                        m_onSendToAudition(channelIndex, trackName);
                        Log::info("Sending track to Audition: " + trackName);
                    }
                }
            }
        });
        addSendSelectionToAudition(*menu);

        // Show menu below the icon
        menu->showAt(m_menuIconBounds.x, m_menuIconBounds.y + m_menuIconBounds.height);

        // Add to parent for rendering (NUIContextMenu handles internal popup management,
        // but typically needs to be added to a root or managed by a popup manager.
        // Assuming showAt handles standard NUI popup logic, but usually we need to retain reference
        // or add it to a layer. If NUIContextMenu destroys itself on close, we are good.
        // For safety in this codebase, adding to children is often required unless using global overlay).
        attachAndShowContextMenu(this, menu,
                                 AestraUI::NUIPoint(m_menuIconBounds.x, m_menuIconBounds.y + m_menuIconBounds.height));

        return true;
    }

    if (m_addTrackBounds.contains(position)) {
        onAddTrackClicked();
        return true;
    }
    if (m_selectToolBounds.contains(position)) {
        setCurrentTool(PlaylistTool::Select);
        return true;
    }
    if (m_splitToolBounds.contains(position)) {
        setCurrentTool(PlaylistTool::Split);
        return true;
    }
    if (m_muteToolBounds.contains(position)) {
        setCurrentTool(PlaylistTool::Mute);
        return true;
    }
    if (m_snapBounds.contains(position)) {
        showSnapMenuAt(AestraUI::NUIPoint(m_snapBounds.x, m_snapBounds.bottom()));
        return true;
    }
    if (m_fitSongBounds.contains(position)) {
        fitSong();
        return true;
    }
    if (m_paintToolBounds.contains(position)) {
        setCurrentTool(PlaylistTool::Paint);
        return true;
    }

    if (m_followPlayheadBounds.contains(position)) {
        setFollowPlayhead(!isFollowPlayhead());
        Log::info("Follow Playhead toggled: " + std::string(isFollowPlayhead() ? "ON" : "OFF"));
        setDirty(true);
        return true;
    }

    // Dropdowns handled via menu now

    return false;
}

void TrackManagerUI::renderToolCursor(AestraUI::NUIRenderer& renderer, const AestraUI::NUIPoint& position) {
    // Check if any track is hovering a trim edge - render horizontal resize cursor
    if (isTrimCursorShown()) {
        // Hover and an active trim share it; the clip edge itself shows the trim in progress.
        AestraUI::drawNuiCursor(renderer, AestraUI::NUICursorStyle::ResizeEW, position);
        return; // Skip other tool cursors when resize cursor is active
    }

    // Clip move → hand (owner 2026-11-07): open where a drag would move the clip, closed while it moves.
    // Outranks the tool glyph, so with Split the header shows the hand and only the body shows the blade.
    for (auto& trackUI : m_trackUIComponents) {
        if (!trackUI) continue;
        const bool moving = trackUI->isDraggingClip();
        if (moving || (isHoverPointerCurrent() && trackUI->isHoveringMoveZone())) {
            // Drawn like the ruler's hand, so every grab in the timeline is the same glyph.
            AestraUI::drawNuiCursor(renderer, moving ? AestraUI::NUICursorStyle::Grabbing : AestraUI::NUICursorStyle::Grab, position);
            return;
        }
    }

    // Ruler scrub/loop zone and minimap viewport-pan → grab hand (the draggable
    // navigation surfaces). Trim (above), split/paint tools and minimap-edge
    // resize all take precedence over this.
    if (isRulerPointerActive() || minimapClaimsGrab()) {
        // Open hand while hovering a draggable surface, closed hand while the
        // drag is live: the cursor should say what the pointer is doing.
        const bool dragging = m_isDraggingPlayhead || m_isDraggingLoopStart || m_isDraggingLoopEnd ||
                              m_isDraggingRulerSelection || m_loopMove ||
                              (m_timelineMinimap && m_timelineMinimap->isViewportDragActive());
        AestraUI::drawNuiCursor(renderer, dragging ? AestraUI::NUICursorStyle::Grabbing : AestraUI::NUICursorStyle::Grab, position);
        return;
    }

    // Only render if tool requires custom cursor
    if (!ownsGridCursor()) {
        // No tool cursor needed - Main.cpp renders default arrow
        return;
    }

    // Calculate grid bounds
    AestraUI::NUIRect bounds = getBounds();
    auto& themeManager = AestraUI::NUIThemeManager::getInstance();
    const auto& layout = themeManager.getLayoutDimensions();
    float controlAreaWidth = layout.trackControlsWidth;
    float gridStartX = bounds.x + controlAreaWidth + kTimelineGridInsetX;
    float trackAreaTop = bounds.y + kTimelineTimeBandHeight;

    AestraUI::NUIRect gridBounds(gridStartX, trackAreaTop, bounds.width - controlAreaWidth - 20.0f,
                                 bounds.height - kTimelineTimeBandHeight);

    // If mouse is outside grid, don't render tool cursor (Main.cpp renders default arrow)
    if (!gridBounds.contains(position)) {
        return;
    }

    // Mouse is inside grid - render tool-specific cursor
    // Note: System cursor is always hidden by Main.cpp custom cursor system

    // === SPLIT TOOL LOGIC ===
    if (m_currentTool == PlaylistTool::Split) {
        // The blade follows the pointer exactly; only the dashed line is snapped, because that line is where the cut will
        // land. (The glyph used to sit ON the snapped line, so the cursor itself jumped from grid line to grid line.)
        AestraUI::drawNuiCursorSvg(renderer, AestraUI::kNuiSplitCursorSvg, position);
        return;
    }

    // === PAINT TOOL LOGIC ===
    if (m_currentTool == PlaylistTool::Paint && m_rubberShown <= 0.0) {
        // Check if hovering over any clip
        bool hoveringClip = false;
        for (auto& trackUI : m_trackUIComponents) {
            if (!trackUI)
                continue;
            const auto& allClipBounds = trackUI->getAllClipBounds();
            for (auto it = allClipBounds.begin(); it != allClipBounds.end(); ++it) {
                if (it->second.contains(position)) {
                    hoveringClip = true;
                    break;
                }
            }
            if (hoveringClip)
                break;
        }

        if (hoveringClip) {
            // Render MOVE cursor
            AestraUI::drawNuiCursorSvg(renderer, AestraUI::kNuiMoveCursorSvg, position);
        } else {
            // Render PAINT cursor
            AestraUI::drawNuiCursor(renderer, AestraUI::NUICursorStyle::Pencil, position); // its tip is on the pointer
        }
        return;
    }

    if (m_currentTool == PlaylistTool::Stretch || m_currentTool == PlaylistTool::Slip || m_currentTool == PlaylistTool::Brush) {
        AestraUI::drawNuiCursor(renderer,
                                m_currentTool == PlaylistTool::Stretch ? AestraUI::NUICursorStyle::ResizeEW
                                : m_currentTool == PlaylistTool::Brush ? AestraUI::NUICursorStyle::Pencil
                                : m_stroke.active                      ? AestraUI::NUICursorStyle::Grabbing
                                                                       : AestraUI::NUICursorStyle::Grab,
                                position);
        return;
    }
    if (m_currentTool == PlaylistTool::Erase || m_currentTool == PlaylistTool::Paint) {
        AestraUI::drawNuiCursorSvg(renderer, AestraUI::kNuiEraseCursorSvg, position);
        return;
    }

    // === MUTE TOOL LOGIC ===
    // The speaker-with-a-cross, centred on the pointer: the click lands on the clip under it.
    AestraUI::drawNuiCursorSvg(renderer, AestraUI::kNuiMuteCursorSvg, position);
}

void TrackManagerUI::renderSplitGuide(AestraUI::NUIRenderer& renderer, const AestraUI::NUIPoint& position) {
    // Where the cut will land: part of the timeline, so it is painted with it (panels cover it). The blade glyph is
    // the cursor and is painted last, over everything, by renderCursorOverlay.
    if (m_currentTool != PlaylistTool::Split || !ownsGridCursor()) {
        return;
    }
    const AestraUI::NUIRect bounds = getBounds();
    const float controlAreaWidth = AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth;
    const float gridStartX = bounds.x + controlAreaWidth + kTimelineGridInsetX;
    const AestraUI::NUIRect gridBounds(gridStartX, bounds.y + kTimelineTimeBandHeight,
                                       bounds.width - controlAreaWidth - 20.0f, bounds.height - kTimelineTimeBandHeight);
    if (!gridBounds.contains(position)) {
        return;
    }
    float mouseRelX = position.x - gridStartX + m_timelineScrollOffset;
    double mouseBeat = mouseRelX / m_pixelsPerBeat;
    double snappedBeat = snapBeatToGrid(mouseBeat);
    float snappedX = gridStartX + static_cast<float>(snappedBeat * m_pixelsPerBeat - m_timelineScrollOffset);

    // A hairline: the rest of the app draws its guides one pixel wide, and a 2 px dashed line read as heavy beside them.
    // Centred on a pixel so it stays crisp instead of smearing across two.
    float lineX = std::floor(snappedX) + 0.5f;
    float lineY = position.y;
    AestraUI::NUIColor splitColor(255, 107, 107, 170);
    float dashLength = 5.0f;
    float gapLength = 4.0f;

    for (auto& trackUI : m_trackUIComponents) {
        if (!trackUI)
            continue;
        const auto& allClipBounds = trackUI->getAllClipBounds();
        for (auto it = allClipBounds.begin(); it != allClipBounds.end(); ++it) {
            const auto& clipBounds = it->second;
            // Only where a click would cut: the header and the trim edges move and resize instead.
            if (trackUI->splitTargetAt(AestraUI::NUIPoint(position.x, lineY)) == it->first) {
                float lineTop = clipBounds.y;
                float lineBottom = clipBounds.y + clipBounds.height;
                float y = lineTop;
                while (y < lineBottom) {
                    float dashEnd = std::min(y + dashLength, lineBottom);
                    renderer.drawLine(AestraUI::NUIPoint(lineX, y), AestraUI::NUIPoint(lineX, dashEnd), 1.0f,
                                      splitColor);
                    y = dashEnd + gapLength;
                }
                break;
            }
        }
    }
}

void TrackManagerUI::renderCursorOverlay(AestraUI::NUIRenderer& renderer) {
    // Painted by the window after everything else (owner, 2026-11-08: dragging the minimap bar up, the hand went
    // BEHIND the transport bar). Drawn inside the timeline's own pass, anything painted later covered it: the
    // transport bar, a floating panel. The arrow already draws last; the timeline's glyphs now do too.
    if (m_window && m_window->getCursorStyle() == AestraUI::NUICursorStyle::Hidden) {
        return;
    }
    // Drawn where the pointer really is. m_lastMousePos is only what the timeline last heard (the title bar takes
    // moves over it, so the hand froze at its edge) and a clip drag clamps it to the grid.
    const AestraUI::NUIPoint at = m_hasWindowPointerPos ? m_windowPointerPos : m_lastMousePos;
    if (onHeaderEdge(at)) {
        AestraUI::drawNuiCursor(renderer, AestraUI::NUICursorStyle::ResizeEW, at);
        return;
    }
    if (m_resizingRow >= 0 || trackResizeEdgeAt(at) >= 0) {
        AestraUI::drawNuiCursor(renderer, AestraUI::NUICursorStyle::ResizeNS, at);
        return;
    }
    renderToolCursor(renderer, at);
    renderMinimapResizeCursor(renderer, at);
}

void TrackManagerUI::renderMinimapResizeCursor(AestraUI::NUIRenderer& renderer, const AestraUI::NUIPoint& position) {
    // === EXCLUSION: Don't render minimap resize cursor if any other custom cursor is active ===

    // 1. Check if trim cursor is active (hovering or actively trimming clip edges)
    if (isTrimCursorShown()) {
        return; // Trim cursor takes priority
    }

    // 2. Split and Paint tools own the cursor while we're over the clip grid.
    if (ownsGridCursor()) {
        AestraUI::NUIRect bounds = getBounds();
        auto& themeManager = AestraUI::NUIThemeManager::getInstance();
        const auto& layout = themeManager.getLayoutDimensions();
        const float controlAreaWidth = layout.trackControlsWidth;
        const float gridStartX = bounds.x + controlAreaWidth + kTimelineGridInsetX;
        const float trackAreaTop = bounds.y + kTimelineTimeBandHeight;

        AestraUI::NUIRect gridBounds(gridStartX, trackAreaTop, bounds.width - controlAreaWidth - 20.0f,
                                     bounds.height - kTimelineTimeBandHeight);
        if (gridBounds.contains(position)) {
            return; // Tool cursor takes priority in grid area
        }
    }

    // 3. Only show minimap resize cursor if mouse is actually OVER the minimap
    if (!m_timelineMinimap || !m_timelineMinimap->isVisible()) {
        return;
    }

    // Check if mouse is within minimap bounds
    AestraUI::NUIRect minimapBounds = m_timelineMinimap->getBounds();
    if (!minimapBounds.contains(position)) {
        return; // Mouse not over minimap - no minimap cursor
    }

    const bool wantsResizeCursor =
        (m_timelineMinimap->getCursorHint() == AestraUI::TimelineMinimapCursorHint::ResizeHorizontal);

    if (!wantsResizeCursor) {
        // No resize cursor needed, Main.cpp renders default arrow
        return;
    }

    // Render custom resize cursor — the canonical ResizeEW registry glyph
    // (system cursor always hidden by Main.cpp). Same asset the custom-cursor
    // overlay uses for horizontal resize everywhere.
    AestraUI::drawNuiCursor(renderer, AestraUI::NUICursorStyle::ResizeEW, position);
}

void TrackManagerUI::performSplitAtPosition(int laneIndex, double timeSeconds) {
    auto& playlist = m_trackManager->getPlaylistModel();
    // Display-row index, not playlist index: rows are track-grouped
    // (FD-14 §10), so the lane must come from the row widget itself.
    if (laneIndex < 0 || laneIndex >= static_cast<int>(m_trackUIComponents.size()))
        return;
    PlaylistLaneID laneId = m_trackUIComponents[laneIndex]->getLaneId();
    if (!laneId.isValid())
        return;

    double bpm = playlist.getBPM();
    double splitBeat = timeSeconds * (bpm / 60.0);

    // Snap split position to grid
    splitBeat = snapBeatToGrid(splitBeat);

    auto* lane = playlist.getLane(laneId);
    if (!lane)
        return;

    ClipInstanceID targetClipId;
    for (const auto& clip : lane->clips) {
        if (splitBeat >= clip.startBeat && splitBeat < clip.startBeat + clip.durationBeats) {
            targetClipId = clip.id;
            break;
        }
    }

    if (targetClipId.isValid()) {
        auto cmd = std::make_shared<Aestra::Audio::SplitClipCommand>(playlist, targetClipId, splitBeat);
        m_trackManager->getCommandHistory().pushAndExecute(cmd);

        m_trackManager->markModified();
        refreshTracks();
        invalidateCache();
        Log::info("Successfully split clip at " + std::to_string(timeSeconds) + "s (via Command)");
    }
}

} // namespace Audio
} // namespace Aestra
