// © 2025 Aestra Studios All Rights Reserved. Licensed for personal & educational use only.
// TrackManagerUI — mouse and keyboard event handling.
// Split out of the former monolithic TrackManagerUI.cpp — bodies moved verbatim.
#include "TrackManagerUI.h"

#include "../AestraCore/include/AestraLog.h"
#include "../AestraCore/include/AestraUnifiedProfiler.h"
#include "../AestraUI/Core/NUIDragDrop.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Base/NUITextInput.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Platform/NUIPlatformBridge.h"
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
#include <tuple>
#include <utility>

#include "TrackManagerUIInternal.h"

namespace Aestra {
namespace Audio {

// =============================================================================
// SECTION: Event Handling
// =============================================================================

bool TrackManagerUI::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    // Track mouse position for tool cursors (Split/Paint)
    m_lastMousePos = event.position;

    // Handle hovering state updates for toolbar icons
    AestraUI::NUIRect bounds = getBounds();
    AestraUI::NUIPoint localPos(event.position.x - bounds.x, event.position.y - bounds.y);

    // Active marquee owns every mouse event until release (#847), and routes
    // before EVERY other gesture handler: the minimap consumes in-bounds
    // releases even when idle, and a loop-handle press during a foreign-button
    // marquee would start a loop drag whose release the marquee then eats —
    // both strand a gesture.
    if (m_marquee.active()) {
        return handleSelectionBoxMouse(event, localPos);
    }
    if (m_stroke.active) { // Stretch, Brush, Slip or Erase under way: the same rule
        continueClipToolStroke(event);
        return true;
    }
    // An open track rename takes its own clicks; a press elsewhere commits it and goes on as usual.
    if (m_trackRename.onMouseEvent(event)) {
        repaint();
        return true;
    }
    // One double-click detector for the header: the platform's flag is not always set.
    const bool headerDoubleClick = event.pressed && event.button == AestraUI::NUIMouseButton::Left &&
                                   (onHeaderEdge(event.position) || event.position.x <= getBounds().x + AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth) &&
                                   m_headerDoubleClick.press(event.position, event.doubleClick);
    // Drag a header's bottom edge to resize that track (double-click the edge: back to the shared height).
    if (handleHeaderEdgeMouse(event, headerDoubleClick) || handleTrackResizeMouse(event, headerDoubleClick)) {
        repaint();
        return true;
    }
    // Double-click a track's name in its header: rename it in place.
    if (headerDoubleClick) {
        for (auto& row : m_trackUIComponents) {
            if (row && row->isVisible() && row->getNameBounds().contains(event.position)) {
                beginTrackRename(row.get());
                return true;
            }
        }
    }
    if (handleFoldedRowMouse(event))
        return true; // V82-T2: "show" / "hide" on the folded empty tracks

    // Fix for "Sticky Drag": Route events to any track that is currently dragging automation or a fade
    // regardless of whether the mouse is inside its bounds.
    for (auto& track : m_trackUIComponents) {
        if (!track || !track->isVisible())
            continue;

        // If track is in the middle of such a drag, force-feed it the event
        if (track->isDraggingAutomation() || track->isDraggingFade()) {
            // Pass event with global coordinates since TrackUIComponent expects global coords
            if (track->onMouseEvent(event))
                return true;
        }
    }

    // Claim keyboard focus on click so keyboard routing moves off the file browser.
    // A press inside the marker rename box is the box's: stealing focus here
    // would blur it mid-edit (focus loss commits), so the click that places the
    // caret would also end the rename.
    const bool pressInMarkerRenameBox =
        m_markerRenameInput && m_markerRenameInput->getBounds().contains(event.position);
    if (event.pressed && !pressInMarkerRenameBox &&
        (event.button == AestraUI::NUIMouseButton::Left || event.button == AestraUI::NUIMouseButton::Right) &&
        bounds.contains(event.position)) {
        setFocused(true);
    }

    // A press anywhere but the inline box commits it, the way every other
    // rename box in the app behaves. It runs before the press is interpreted, so
    // the click that ends a rename is one gesture, not two.
    if (m_markerRenameInput && event.pressed && !pressInMarkerRenameBox) {
        finishMarkerRename(true);
    }
    // The box sits over the ruler, which would otherwise treat a click on it as a
    // scrub or a marker press and never let the caret be placed.
    if (pressInMarkerRenameBox && m_markerRenameInput->onMouseEvent(event)) {
        return true;
    }

    // Update toolbar bounds before checking hover (critical!)
    updateToolbarBounds();

    updateToolbarHover(event);
    updateLoopHandleHover(localPos, timelineGridStartX(
        0.0f, AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth));

    if (m_addTrackBtn && m_addTrackBtn->onMouseEvent(event)) {
        return true;
    }

    if (handleContextMenuMouse(event)) {
        return true;
    }

    if (handleClipToolMouse(event)) {
        return true;
    }

    // === DROPDOWNS removed (now via Context Menu) ===

    // Handle toolbar clicks (icons only, not dropdowns - they handled themselves above)
    if (event.pressed && event.button == AestraUI::NUIMouseButton::Left) {
        // Loop markers outrank toolbar icons (their grab zones can overlap a
        // button when a handle is scrolled over the corner column).
        if (tryBeginLoopHandleDrag(event, localPos)) {
            return true;
        }
        if (handleToolbarClick(event.position)) {
            return true;
        }
    }

    // In v3.1, overlays are handled by OverlayLayer::onMouseEvent.
    // TrackManagerUI only handles clicks that reach the workspace.

    // Give the vertical scrollbar priority so it stays usable even with complex track interactions.
    if (m_playlistVisible && m_scrollbar && m_scrollbar->isVisible()) {
        if (m_scrollbar->onMouseEvent(event)) {
            return true;
        }
    }

    // Give horizontal scrollbar (minimap) priority too
    if (m_timelineMinimap && m_timelineMinimap->isVisible()) {
        if (m_timelineMinimap->onMouseEvent(event)) {
            return true;
        }
    }

    // If playlist is hidden, still allow toolbar toggles and panel interaction.
    // The playlist content itself should not consume events in this mode.
    if (!m_playlistVisible) {
        return AestraUI::NUIComponent::onMouseEvent(event);
    }

    // Handle instant clip dragging
    if (m_isDraggingClipInstant) {
        if (event.released && event.button == AestraUI::NUIMouseButton::Left) {
            finishInstantClipDrag(&event.position);
            return true;
        }
        updateInstantClipDrag(event.position);
        return true;
    }

    // Inside the ruler's stripes a right-click is about the time, whatever it lands on. On the grid it is about what is
    // under it: a clip or the grid.
    if (event.pressed && event.button == AestraUI::NUIMouseButton::Right && localPos.y >= kTimelineTimeBandHeight &&
        ((!isGridHighlight() && openTimeMenu(event.position)) || handleGridRightClick(event))) {
        return true;
    }

    if (beginDrawSelectBox(event) || beginClipToolStroke(event)) {
        return true;
    }

    // In the explicit Multi-Select tool, either mouse button owns the marquee.
    // In every other tool, right-click remains a context-menu gesture.
    if (event.pressed && event.button == AestraUI::NUIMouseButton::Right &&
        m_currentTool != PlaylistTool::MultiSelect) {
        if (AestraUI::NUIComponent::onMouseEvent(event)) {
            return true;
        }
    }

    if (handleSelectionBoxMouse(event, localPos)) {
        return true;
    }

    // Layout constants — the time band is minimap row + ruler row.
    float rulerHeight = kTimelineRulerHeight;
    AestraUI::NUIRect rulerRect(0, kTimelineRulerTop, bounds.width, rulerHeight);

    // Track area (below ruler)
    float trackAreaTop = kTimelineTimeBandHeight;
    AestraUI::NUIRect trackArea(0, trackAreaTop, bounds.width, bounds.height - trackAreaTop);

    // The toolbar dock occupies the ruler row's left corner; presses there are
    // button hits, never ruler scrub/loop gestures. The corner cell's empty
    // remainder is dead space too: ruler gestures start at the plane edge, so
    // a click between the last button and the grid cannot scrub the playhead.
    const float rulerContentStartX = timelineGridStartX(
        0.0f, AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth);
    const bool isInRuler = rulerRect.contains(localPos) && localPos.x >= rulerContentStartX &&
                           !m_toolbarCornerBounds.contains(event.position);
    bool isInTrackArea = trackArea.contains(localPos);

    if (handleTimelineWheel(event, localPos, isInRuler, isInTrackArea)) {
        return true;
    }
    // A marker chip is a target of its own: it wins over ruler scrub, ruler
    // selection and the loop handles, all of which sit in the same row.
    if (handleMarkerPress(event, localPos, isInRuler)) {
        return true;
    }
    if (handleRulerPress(event, localPos, isInRuler)) {
        return true;
    }
    if (handleMarkerDrag(event, localPos)) {
        return true;
    }
    if (handleRulerSelectionDrag(event, localPos)) {
        return true;
    }
    if (handleLoopMarkerDrag(event, localPos)) {
        return true;
    }
    if (handlePlayheadDrag(event, localPos)) {
        return true;
    }

    // (Vertical scroll handling moved to main wheel handler above)

    // First, let children handle the event
    bool handled = AestraUI::NUIComponent::onMouseEvent(event);
    if (handled)
        return true;

    if (handleSplitToolClick(event, localPos)) {
        return true;
    }

    // Close the inter-row seam: a left press between two rows reaches here
    // unhandled (it is inside no track's bounds). Split has its own gap-free
    // mapping above, so this only needs to cover ordinary selection.
    if (handleTrackSeamSelect(event, localPos)) {
        return true;
    }

    // Below the last track is grid too: the same press, the same highlight.
    const bool onOpenGrid = m_playlistVisible && isInTrackArea && localPos.x >= rulerContentStartX &&
                            localPos.x < bounds.width - kTimelineScrollbarWidth;
    return onOpenGrid && beginGridMarquee(event);
}

bool TrackManagerUI::handleTrackSeamSelect(const AestraUI::NUIMouseEvent& event,
                                           const AestraUI::NUIPoint& localPos) {
    if (!m_playlistVisible || !event.pressed || event.button != AestraUI::NUIMouseButton::Left) {
        return false;
    }
    // Split owns seam clicks in split mode (handleSplitToolClick already ran).
    if (m_currentTool == PlaylistTool::Split) {
        return false;
    }

    const TimelineLayout layout = currentTimelineLayout();
    if (localPos.y < layout.rows.y) {
        return false; // ruler / minimap band
    }

    const int idx = timelineRowSlotAt(layout, rowHeights(), static_cast<float>(m_trackSpacing), m_scrollOffset,
                                      localPos.y);
    if (idx < 0 || idx >= static_cast<int>(m_trackUIComponents.size())) {
        return false;
    }

    auto& trackUI = m_trackUIComponents[idx];
    if (!trackUI || !trackUI->isVisible()) {
        return false;
    }
    // Only genuine seam clicks reach here; inside the row the child consumes it.
    const AestraUI::NUIRect tb = trackUI->getBounds();
    if (tb.contains(event.position)) {
        return false;
    }
    // Stay within the row's horizontal extent (exclude the scrollbar gutter).
    if (event.position.x < tb.x || event.position.x > tb.x + tb.width) {
        return false;
    }

    const bool toggleModifier =
        (event.modifiers & AestraUI::NUIModifiers::Ctrl) || (event.modifiers & AestraUI::NUIModifiers::Super);
    const TrackSelectionIntent intent =
        trackSelectionIntentForModifierState(toggleModifier, event.modifiers & AestraUI::NUIModifiers::Shift);
    selectTrack(trackUI.get(), intent);
    invalidateCache();
    return true;
}

void TrackManagerUI::updateToolbarHover(const AestraUI::NUIMouseEvent& event) {
    if (!event.cursorCaptured) {
        // Update toolbar hover states
        bool oldMenuHovered = m_menuHovered;
        bool oldSelectHovered = m_selectToolHovered;
        bool oldSplitHovered = m_splitToolHovered;
        bool oldMultiSelectHovered = m_multiSelectToolHovered;
        bool oldPaintHovered = m_paintToolHovered;
        bool oldFollowHovered = m_followPlayheadHovered;
        const bool oldMuteHovered = m_muteToolHovered;
        const bool oldBoardHovered = m_muteToolHovered || m_snapHovered || m_fitSongHovered;
        const bool oldSnapHovered = m_snapHovered, oldFitHovered = m_fitSongHovered;
        m_muteToolHovered = m_muteToolBounds.contains(event.position);
        m_snapHovered = m_snapBounds.contains(event.position);
        m_fitSongHovered = m_fitSongBounds.contains(event.position);
        if (oldBoardHovered != (m_muteToolHovered || m_snapHovered || m_fitSongHovered)) setDirty(true);

        m_menuHovered = m_menuIconBounds.contains(event.position);
        m_selectToolHovered = m_selectToolBounds.contains(event.position);
        m_splitToolHovered = m_splitToolBounds.contains(event.position);
        m_multiSelectToolHovered = m_multiSelectToolBounds.contains(event.position);
        m_paintToolHovered = m_paintToolBounds.contains(event.position);
        m_followPlayheadHovered = m_followPlayheadBounds.contains(event.position);

        // Toolbar Tooltips
        bool anyToolbarHovered = m_menuHovered || m_selectToolHovered || m_splitToolHovered ||
                                 m_multiSelectToolHovered || m_paintToolHovered || m_followPlayheadHovered || m_muteToolHovered ||
                                 m_snapHovered || m_fitSongHovered;
        bool anyOldHovered = oldMenuHovered || oldSelectHovered || oldSplitHovered ||
                             oldMultiSelectHovered || oldPaintHovered || oldFollowHovered || oldMuteHovered ||
                             oldSnapHovered || oldFitHovered;

        if (anyToolbarHovered) {
            std::string tooltipText;
            if (m_menuHovered && !oldMenuHovered)
                tooltipText = "Timeline menu\nLoop, snap and Audition";
            else if (m_selectToolHovered && !oldSelectHovered)
                tooltipText = "Select (1)\nDrag to highlight; move a clip by its name; right-click for its menu";
            else if (m_splitToolHovered && !oldSplitHovered)
                tooltipText = "Split (3)\nClick a clip to cut it at the line";
            else if (m_muteToolHovered && !oldMuteHovered)
                tooltipText = "Mute (4)\nClick or sweep clips to silence them; Alt+Click with any tool";
            else if (m_multiSelectToolHovered && !oldMultiSelectHovered)
                tooltipText = "Multi-select tool";
            else if (m_paintToolHovered && !oldPaintHovered)
                tooltipText = "Draw (2)\nDrag moves a clip, Ctrl+drag selects several; click places the last one you touched, or the open pattern; right-click erases";
            else if (m_followPlayheadHovered && !oldFollowHovered)
                tooltipText = "Follow playhead\nThe view moves with the song; right-click to choose how";
            else if (m_snapHovered && !oldSnapHovered)
                tooltipText = "Snap\nThe grid that clips and edits line up to";
            else if (m_fitSongHovered && !oldFitHovered)
                tooltipText = "Fit song\nZoom so the whole song is in view";
            if (!tooltipText.empty()) {
                AestraUI::NUIComponent::showRemoteTooltip(tooltipText, event.position, this);
            }
        } else if (!anyToolbarHovered && anyOldHovered) {
            AestraUI::NUIComponent::hideRemoteTooltip(this);
        }

        // Toolbar is rendered outside the playlist cache; don't invalidate the cache on hover.
        if (m_menuHovered != oldMenuHovered ||
            m_selectToolHovered != oldSelectHovered || m_splitToolHovered != oldSplitHovered ||
            m_multiSelectToolHovered != oldMultiSelectHovered || m_paintToolHovered != oldPaintHovered ||
            m_followPlayheadHovered != oldFollowHovered) {
            setDirty(true);
        }
    }
}

bool TrackManagerUI::handleContextMenuMouse(const AestraUI::NUIMouseEvent& event) {
    // === CONTEXT MENU Handling ===
    // Special handling for Right-Click on Follow Button
    if (event.pressed && event.button == AestraUI::NUIMouseButton::Right &&
        m_followPlayheadBounds.contains(event.position)) {
        if (m_activeContextMenu) {
            detachContextMenu(m_activeContextMenu);
            m_activeContextMenu = nullptr;
        }

        m_activeContextMenu = std::make_shared<AestraUI::NUIContextMenu>();
        auto menu = m_activeContextMenu;

        // Add Modes
        menu->addRadioItem("Page", "FollowMode", m_followMode == FollowMode::Page, [this]() {
            setFollowMode(FollowMode::Page);
            setFollowPlayhead(true); // Auto-enable on selection
        });

        menu->addRadioItem("Continuous", "FollowMode", m_followMode == FollowMode::Continuous, [this]() {
            setFollowMode(FollowMode::Continuous);
            setFollowPlayhead(true);
        });

        attachAndShowContextMenu(
            this, menu,
            AestraUI::NUIPoint(m_followPlayheadBounds.x, m_followPlayheadBounds.y + m_followPlayheadBounds.height));
        return true;
    }

    // If context menu is active, give it priority.
    if (m_activeContextMenu) {
        // Forward event to menu (handles interactions in menu AND submenus)
        // onMouseEvent returns true if the event was handled (clicked inside menu/submenu)
        bool handled = m_activeContextMenu->onMouseEvent(event);

        // If click was NOT handled by the menu (i.e. clicked outside), close it.
        if (!handled && event.pressed) {
            detachContextMenu(m_activeContextMenu);
            m_activeContextMenu = nullptr;

            // Falling through lets the click also act on whatever is underneath
            // (Stop button, track header, ...), which is what we want everywhere
            // EXCEPT on the menu button itself: the control underneath there is the
            // one that opens this menu, so handleToolbarClick would see the pointer
            // we just cleared and immediately build a new menu. That is why the
            // button could only ever open — the dismissal was real, it was just
            // undone one handler later, in the same event.
            //
            // updateToolbarBounds() runs before this handler, so m_menuIconBounds is
            // current.
            if (m_menuIconBounds.contains(event.position)) {
                setDirty(true);
                return true;
            }
            // Let execution continue so the click can interact with whatever is underneath
            // (e.g. Stop button, Track header, etc.)
        } else if (handled) {
            // Menu handled the event, consume it.
            return true;
        }
    }
    return false;
}

bool TrackManagerUI::handleSelectionBoxMouse(const AestraUI::NUIMouseEvent& event, const AestraUI::NUIPoint& localPos) {
    // Marquee selection is owned by the visible Multi-Select tool. Supporting
    // both buttons preserves the timeline's established right-drag gesture;
    // outside this tool, right-click remains reserved for context menus.
    const bool selectionButton =
        event.button == AestraUI::NUIMouseButton::Left || event.button == AestraUI::NUIMouseButton::Right;
    const auto marqueeButton = static_cast<Aestra::Components::MarqueeButton>(event.button);

    // An active marquee owns every mouse event until the button that began it
    // releases (#847): moves, foreign buttons, and hover state cannot escape
    // or end someone else's drag. The machine filters endpoint changes to
    // pointer moves and the initiating button's release.
    if (m_marquee.ownsEvent()) {
        float targetX = event.position.x;
        float targetY = event.position.y;
        if (m_window) {
            // Calculate constrained cursor position
            auto& themeManager = AestraUI::NUIThemeManager::getInstance();
            const auto& layout = themeManager.getLayoutDimensions();

            float controlAreaWidth = layout.trackControlsWidth;
            float scrollbarWidth = kTimelineScrollbarWidth;

            AestraUI::NUIRect globalBounds = getBounds();

            float gridTopLocal = globalBounds.y + kTimelineTimeBandHeight;
            float gridLeftLocal = globalBounds.x + controlAreaWidth + kTimelineGridInsetX;
            float gridRightLocal = globalBounds.x + globalBounds.width - scrollbarWidth; // Corrected width calc
            float gridBottomLocal = globalBounds.y + globalBounds.height;                // Full height down

            // Clamp event position (window-local) to grid area. The selection
            // logic uses the clamped point; the physical cursor is left alone —
            // warping it every move made the pointer fight the synthetic
            // motion events it generated (felt like an app hang, #847).
            targetX = safeClampFloat(event.position.x, gridLeftLocal, gridRightLocal);
            targetY = safeClampFloat(event.position.y, gridTopLocal, gridBottomLocal);
        }

        // A bridge-generated event (focus-loss release, re-resolution) ends
        // the gesture WITHOUT applying a selection the user never made.
        if (event.synthetic) {
            if (m_bandHighlight) clearRulerSelection();
            m_bandHighlight.reset(); // or the next selection box would highlight
            m_selectBoxPress.reset();
            m_marquee.finalize();
            return true;
        }

        // The machine consumes every owned event; endpoint changes only on
        // Move kinds and the initiating button's Release. Wheel, enter/leave
        // and synthetic events map to Other and cannot move the band.
        Aestra::Components::MarqueeEventKind kind;
        switch (event.type) {
        case AestraUI::NUIMouseEventType::Move:
        case AestraUI::NUIMouseEventType::Drag:
            kind = Aestra::Components::MarqueeEventKind::Move;
            break;
        case AestraUI::NUIMouseEventType::Down:
        case AestraUI::NUIMouseEventType::DoubleClick:
            kind = Aestra::Components::MarqueeEventKind::Press;
            break;
        case AestraUI::NUIMouseEventType::Up:
            kind = Aestra::Components::MarqueeEventKind::Release;
            break;
        default:
            kind = Aestra::Components::MarqueeEventKind::Other; // Scroll, Enter, Leave, None
            break;
        }
        const bool finished = m_marquee.onEvent(kind, marqueeButton, targetX, targetY);
        if (kind == Aestra::Components::MarqueeEventKind::Move || finished) updateBandHighlight(targetX);
        if (finished) {
            const auto highlight = std::exchange(m_bandHighlight, std::nullopt);
            const auto boxPress = std::exchange(m_selectBoxPress, std::nullopt);
            const AestraUI::NUIRect selectionRect(m_marquee.rectMinX(), m_marquee.rectMinY(), m_marquee.rectWidth(),
                                                  m_marquee.rectHeight());
            const auto plan =
                Aestra::Components::marqueeReleasePlan(m_marqueeOrigin, m_marquee.rectWidth(), m_marquee.rectHeight());
            if (!plan.applySelection || highlight) {
                // A click on empty grid, not a band: the press already cleared the selection. Or a highlight.
                m_marquee.finalize();
                if (highlight) selectClipsInHighlight();
                else if (boxPress && boxPress->isValid()) selectClips({*boxPress}, TrackSelectionIntent::Toggle); // Ctrl+click
                else if (boxPress) clearClipSelection();
                invalidateCache();
                return true;
            }

            // Clip-level box selection (#848, "the future is now"): intersect
            // the band with every visible clip; fall back to track rows when
            // no clip was boxed.
            std::vector<ClipInstanceID> boxed;
            for (auto& trackUI : m_trackUIComponents) {
                if (!trackUI)
                    continue;
                for (const auto& [clipId, clipRect] : trackUI->getAllClipBounds()) {
                    if (selectionRect.intersects(clipRect)) {
                        boxed.push_back(clipId);
                    }
                }
            }

            // One modifier contract shared with clip/track/seam selection:
            // toggle wins over shift, and the platform toggle key applies.
            const bool toggleModifier = (event.modifiers & AestraUI::NUIModifiers::Ctrl) ||
                                        (event.modifiers & AestraUI::NUIModifiers::Super);
            const TrackSelectionIntent intent = trackSelectionIntentForModifierState(
                toggleModifier, event.modifiers & AestraUI::NUIModifiers::Shift);

            if (intent == TrackSelectionIntent::Replace) {
                // A grid marquee leaves the header rail's lane selection alone (see marqueeReleasePlan).
                if (plan.trackFallback) {
                    clearSelection();
                }
                clearClipSelection();
            }

            if (!boxed.empty()) {
                selectClips(boxed, intent);
            } else if (plan.trackFallback) {
                for (auto& trackUI : m_trackUIComponents) {
                    if (trackUI->getBounds().intersects(selectionRect)) {
                        selectTrack(trackUI.get(), intent != TrackSelectionIntent::Toggle);
                    }
                }
            }

            // Lane selection deliberately does NOT follow the clip selection
            // any more (owner direction 2026-09-19, reverses #853 round 1): a
            // marquee over the grid selects clips, and the track headers beside
            // it are left alone. The grid is the grid; the header rail is the
            // header rail.

            Log::info("Selection box completed: " +
                      std::string(m_clipSelection.empty()
                                      ? "0 clips"
                                      : std::to_string(m_clipSelection.size()) + " clips"));

            // Note: System cursor is always hidden by Main.cpp custom cursor system

            m_marquee.finalize();
            invalidateCache();
        }

        // The rubber band draws outside the playlist FBO cache; rebuilding the
        // whole timeline every move made multi-select drag a per-move full
        // re-render (#847). Finalize invalidates once above.
        return true;
    }

    // A marquee-button press in the track area starts a new drag.
    if (event.pressed && selectionButton && m_currentTool == PlaylistTool::MultiSelect) {
        const float trackAreaTop = kTimelineTimeBandHeight;
        if (m_marquee.begin(true, marqueeButton, event.position.x, event.position.y,
                            localPos.y > trackAreaTop)) {
            m_marqueeOrigin = Aestra::Components::MarqueeOrigin::Tool;
            // Note: System cursor is always hidden by Main.cpp custom cursor system
            return true;
        }
    }
    return false;
}

void TrackManagerUI::clearRulerSelection() {
    if (!m_hasRulerSelection && !m_isDraggingRulerSelection) {
        return;
    }
    // The loop region the zone set stays, as when the loop-preset menu drops the zone: clearing a
    // selection must not quietly change what plays.
    m_hasRulerSelection = false;
    m_isDraggingRulerSelection = false;
    m_highlightLanes.clear();
    invalidateCache();
}

bool TrackManagerUI::beginGridMarquee(const AestraUI::NUIMouseEvent& event) {
    // The Select tool's gesture, and Draw's too while Draw has nothing to stamp.
    const bool bandTool = m_currentTool == PlaylistTool::Select || (m_currentTool == PlaylistTool::Paint && !canPaintClip());
    if (!bandTool || !event.pressed || event.button != AestraUI::NUIMouseButton::Left) {
        return false;
    }
    if (newPatternOnDoubleClick(event)) return true;
    // Only a plain press replaces: Shift/Ctrl drag adds to or toggles what is already selected.
    const bool toggleModifier =
        (event.modifiers & AestraUI::NUIModifiers::Ctrl) || (event.modifiers & AestraUI::NUIModifiers::Super);
    const TrackSelectionIntent intent =
        trackSelectionIntentForModifierState(toggleModifier, event.modifiers & AestraUI::NUIModifiers::Shift);
    if (intent == TrackSelectionIntent::Replace) {
        clearClipSelection();
        selectClip(ClipInstanceID{});
        clearRulerSelection();
        selectMarker(0); // clicking the grid is the marker selection's exit, like the clip selection's
    }
    return beginBand(event.position, intent == TrackSelectionIntent::Replace);
}

bool TrackManagerUI::handleTimelineWheel(const AestraUI::NUIMouseEvent& event, const AestraUI::NUIPoint& localPos, bool isInRuler, bool isInTrackArea) {
    const AestraUI::NUIRect bounds = getBounds();
    // Mouse wheel handling
    if (event.wheelDelta != 0.0f && (isInRuler || isInTrackArea)) {
        const bool shiftHeld = (event.modifiers & AestraUI::NUIModifiers::Shift);
        const bool ctrlHeld = (event.modifiers & AestraUI::NUIModifiers::Ctrl);

        // Alt+wheel over the tracks: vertical zoom (every track taller or shorter together).
        if (isInTrackArea && !isInRuler && (event.modifiers & AestraUI::NUIModifiers::Alt)) {
            zoomTrackHeights(event.wheelDelta > 0 ? 1.12f : 1.0f / 1.12f);
            return true;
        }
        if (isInRuler || ctrlHeld) {
            // ZOOM: ruler wheel or Ctrl+wheel.
            m_lastMouseZoomX = localPos.x;

            // Calculate mouse position in "content space" BEFORE zoom
            auto& themeManager = AestraUI::NUIThemeManager::getInstance();
            float controlAreaWidth = themeManager.getLayoutDimensions().trackControlsWidth;
            float gridStartX = controlAreaWidth + kTimelineGridInsetX;
            float gridWidthPx = getTimelineGridWidthPixels();

            float mouseRelX = localPos.x - gridStartX;

            // Current beat at mouse position
            double mouseBeat = gridOffsetToBeat(mouseRelX);

            // Calculate min pixels/beat based on domain (can't zoom out beyond domain)
            const double domainWidth = std::max(1.0, m_minimapDomainEndBeat - m_minimapDomainStartBeat);
            float minPPB = std::max(1.0f, static_cast<float>(gridWidthPx / domainWidth));

            // Exponential zoom
            float zoomMultiplier = event.wheelDelta > 0 ? 1.15f : 0.87f;
            float newPixelsPerBeat =
                safeClampFloat(m_targetPixelsPerBeat * zoomMultiplier, minPPB, kMaxTimelinePixelsPerBeat);

            m_targetPixelsPerBeat = newPixelsPerBeat;
            // Update immediate for snappiness (smooth zoom interpolation can be added later if needed)
            m_pixelsPerBeat = newPixelsPerBeat;

            // Recalculate scroll offset to keep mouseBeat at the same screen position
            // (mouseBeat * newPixelsPerBeat) = newOffset + mouseRelX
            // newOffset = (mouseBeat * newPixelsPerBeat) - mouseRelX
            float newScrollOffset = static_cast<float>(mouseBeat * m_pixelsPerBeat) - mouseRelX;

            // Clamp scroll to domain bounds
            double maxStartBeat = std::max(0.0, m_minimapDomainEndBeat - (gridWidthPx / m_pixelsPerBeat));
            newScrollOffset = safeClampFloat(newScrollOffset, 0.0f, static_cast<float>(maxStartBeat * m_pixelsPerBeat));
            m_timelineScrollOffset = newScrollOffset;

            for (auto& trackUI : m_trackUIComponents) {
                trackUI->setBeatsPerBar(m_beatsPerBar);
                trackUI->setPixelsPerBeat(m_pixelsPerBeat);
                trackUI->setTimelineScrollOffset(m_timelineScrollOffset);
            }

            invalidateCache(); // Full cache invalidation for zoom changes
            return true;
        } else if (isInTrackArea && shiftHeld) {
            // HORIZONTAL SCROLL: Shift+wheel (and synthetic Shift from laptop horizontal wheel).
            auto& themeManager = AestraUI::NUIThemeManager::getInstance();
            const float controlAreaWidth = themeManager.getLayoutDimensions().trackControlsWidth;
            const float gridStartX = controlAreaWidth + kTimelineGridInsetX;
            const float gridWidthPx = getTimelineGridWidthPixels();
            const double maxStartBeat = std::max(0.0, m_minimapDomainEndBeat - (gridWidthPx / m_pixelsPerBeat));
            const float maxTimelineScroll = static_cast<float>(maxStartBeat * m_pixelsPerBeat);
            constexpr float horizontalSpeed = 64.0f;
            m_timelineScrollOffset =
                safeClampFloat(m_timelineScrollOffset - event.wheelDelta * horizontalSpeed, 0.0f, maxTimelineScroll);
            for (auto& trackUI : m_trackUIComponents) {
                trackUI->setTimelineScrollOffset(m_timelineScrollOffset);
            }
            invalidateCache();
            return true;
        } else {
            // VERTICAL SCROLL: Regular scroll in track area.
            float scrollSpeed = 60.0f;
            float scrollDelta = -event.wheelDelta * scrollSpeed; // Invert for natural scroll direction

            m_targetScrollOffset += scrollDelta;

            // Clamp scroll offset
            const TimelineLayout layout = currentTimelineLayout();
            const float viewportHeight = layout.rows.height;
            const float maxScroll = timelineMaxVerticalScroll(layout, rowHeights(), static_cast<float>(m_trackSpacing),
                                                              m_trackUIComponents.size());
            m_targetScrollOffset = std::max(0.0f, std::min(m_targetScrollOffset, maxScroll));

            if (m_scrollbar) {
                m_scrollbar->setCurrentRange(m_scrollOffset, viewportHeight);
            }

            setDirty(true);
            return true;
        }
    }
    return false;
}

bool TrackManagerUI::handleRulerPress(const AestraUI::NUIMouseEvent& event, const AestraUI::NUIPoint& localPos, bool isInRuler) {
    // === RULER INTERACTION: Loop markers, Playhead scrubbing OR timeline selection ===
    // Loop handles may sit left of the plane edge when scrolled (the range can
    // intersect the viewport while a handle renders over the toolbar corner's
    // dead zone). They stay hoverable/grabbable anywhere in the ruler row;
    // scrub, selection, and click-seek remain confined to right of that edge.
    const bool inRulerRow =
        localPos.y >= kTimelineRulerTop && localPos.y < kTimelineTimeBandHeight;
    if (isInRuler || (inRulerRow && m_loopEnabled)) {
        auto& themeManager = AestraUI::NUIThemeManager::getInstance();
        const auto& layout = themeManager.getLayoutDimensions();
        float controlAreaWidth = layout.trackControlsWidth;
        float gridStartX = controlAreaWidth + kTimelineGridInsetX;

        // === LOOP MARKER INTERACTION (highest priority) ===
        // Hover tracking lives in tryBeginLoopHandleDrag so the pre-toolbar
        // dispatch path and this path share one hit-test/grab contract.
        updateLoopHandleHover(localPos, gridStartX);
        if (tryBeginLoopHandleDrag(event, localPos)) {
            return true;
        }
        // Corner dead zone: only marker hover/grab (handled above) is allowed
        // here — a click in the toolbar cell's empty remainder must never seek.
        if (!isInRuler) {
            return false;
        }

        // The middle of the loop's bar takes the whole loop with it, and the selection too.
        if (m_hoveringLoopBody && event.pressed && event.button == AestraUI::NUIMouseButton::Left &&
            !(event.modifiers & AestraUI::NUIModifiers::Ctrl)) {
            m_loopMove = LoopMove{(localPos.x - gridStartX + m_timelineScrollOffset) / m_pixelsPerBeat, m_loopStartBeat, m_loopEndBeat};
            updateSelectionLoopRegion(m_loopStartBeat, m_loopEndBeat); // taken hold of: it is what is selected now
            invalidateCache();
            return true;
        }

        // Right-click or Ctrl+Left-click starts ruler selection for looping
        bool isSelectionClick = (event.pressed && event.button == AestraUI::NUIMouseButton::Right) ||
                                (event.pressed && event.button == AestraUI::NUIMouseButton::Left &&
                                 (event.modifiers & AestraUI::NUIModifiers::Ctrl));

        // Regular left-click (without Ctrl) starts playhead scrubbing
        // BUT NOT if we're hovering over a loop marker!
        bool isPlayheadClick = event.pressed && event.button == AestraUI::NUIMouseButton::Left &&
                               !(event.modifiers & AestraUI::NUIModifiers::Ctrl) && !m_hoveringLoopStart &&
                               !m_hoveringLoopEnd;

        if (isSelectionClick) {
            // Start ruler selection
            m_isDraggingRulerSelection = true;
            m_selectionBeforePress.reset();
            if (m_hasRulerSelection) m_selectionBeforePress = getSelectionBeatRange();

            float gridStartX = controlAreaWidth + kTimelineGridInsetX;

            // Convert mouse position to beat
            float mouseX = localPos.x - gridStartX + m_timelineScrollOffset;
            double positionInBeats = mouseX / m_pixelsPerBeat;

            // Snap to grid
            positionInBeats = snapBeatToGrid(positionInBeats);
            positionInBeats = std::max(0.0, positionInBeats);

            m_rulerSelectionStartBeat = positionInBeats;
            m_rulerSelectionEndBeat = positionInBeats;
            m_hasRulerSelection = false; // Not confirmed until mouse moves/releases
            m_lanesBeforePress = std::exchange(m_highlightLanes, {});

            invalidateCache(); // Selection started
            return true;
        } else if (isPlayheadClick && !m_isDraggingRulerSelection) {
            // Start dragging playhead (existing behavior)
            // Don't start if we're already doing a ruler selection!
            m_isDraggingPlayhead = true;
            selectMarker(0); // a scrub is not a marker gesture; nothing stays selected
            if (m_trackManager) {
                m_trackManager->setUserScrubbing(true);

                // IMMEDIATE CLICK: Move playhead to clicked position right away
                auto& themeManager = AestraUI::NUIThemeManager::getInstance();
                const auto& layout = themeManager.getLayoutDimensions();
                float controlAreaWidth = layout.trackControlsWidth;
                float gridStartX = controlAreaWidth + kTimelineGridInsetX;

                auto& playlist = m_trackManager->getPlaylistModel();
                float mouseX = localPos.x - gridStartX + m_timelineScrollOffset;

                double positionInBeats = mouseX / m_pixelsPerBeat;
                double positionInSeconds = playlist.beatToSeconds(positionInBeats);
                positionInSeconds = std::max(0.0, positionInSeconds);

                m_trackManager->setPosition(positionInSeconds);
                m_trackManager->setPlayStartPosition(positionInSeconds);
            }
            return true;
        }
    }
    return false;
}

// Shared loop-handle hit test. Returns true when localPos sits inside a
// handle's grab zone; hitStart reports which one. Pure — no state mutation.
// A handle is live exactly where and when it is drawn: in the loop lane, while a loop shows. It used to answer over the
// whole ruler, so a press on a bar number beside a loop end moved the loop, and to go dead once the ruler zone was
// cleared, though the loop still ran.
bool TrackManagerUI::hitLoopHandle(const AestraUI::NUIPoint& localPos, float gridStartX, bool& hitStart, bool& onBody) const {
    onBody = false;
    if (!m_loopEnabled || m_loopEndBeat <= m_loopStartBeat || localPos.y < kTimelineRulerTop ||
        localPos.y >= kTimelineRulerTop + kTimelineLoopLaneHeight) {
        return false;
    }
    const float loopStartX =
        gridStartX + (static_cast<float>(m_loopStartBeat) * m_pixelsPerBeat) - m_timelineScrollOffset;
    const float loopEndX =
        gridStartX + (static_cast<float>(m_loopEndBeat) * m_pixelsPerBeat) - m_timelineScrollOffset;

    const auto part = AestraUI::SpanTool::hit(localPos.x, loopStartX, loopEndX);
    hitStart = part == AestraUI::SpanTool::Part::Start;
    onBody = part == AestraUI::SpanTool::Part::Body;
    return hitStart || part == AestraUI::SpanTool::Part::End;
}

void TrackManagerUI::updateLoopHandleHover(const AestraUI::NUIPoint& localPos, float gridStartX) {
    bool hitStart = false, onBody = false;
    const bool hit = hitLoopHandle(localPos, gridStartX, hitStart, onBody);
    const bool wasHoveringBody = m_hoveringLoopBody;
    m_hoveringLoopBody = onBody && localPos.x >= gridStartX;
    const bool wasHoveringStart = m_hoveringLoopStart;
    const bool wasHoveringEnd = m_hoveringLoopEnd;
    m_hoveringLoopStart = hit && hitStart;
    m_hoveringLoopEnd = hit && !hitStart;
    if (wasHoveringStart != m_hoveringLoopStart || wasHoveringEnd != m_hoveringLoopEnd || wasHoveringBody != m_hoveringLoopBody) {
        invalidateCache(); // Hover state changed
    }
}

bool TrackManagerUI::tryBeginLoopHandleDrag(const AestraUI::NUIMouseEvent& event,
                                            const AestraUI::NUIPoint& localPos) {
    // Loop markers outrank toolbar icons: a handle scrolled over the corner
    // must stay draggable even where its grab zone overlaps a button.
    if (!event.pressed || event.button != AestraUI::NUIMouseButton::Left) {
        return false;
    }
    if (!m_playlistVisible) {
        return false;
    }

    auto& themeManager = AestraUI::NUIThemeManager::getInstance();
    float controlAreaWidth = themeManager.getLayoutDimensions().trackControlsWidth;
    float gridStartX = controlAreaWidth + kTimelineGridInsetX;

    updateLoopHandleHover(localPos, gridStartX);

    bool hitStart = false, onBody = false;
    if (!hitLoopHandle(localPos, gridStartX, hitStart, onBody)) {
        return false;
    }
    if (hitStart) {
        m_isDraggingLoopStart = true;
        m_loopDragStartBeat = m_loopStartBeat;
    } else {
        m_isDraggingLoopEnd = true;
        m_loopDragStartBeat = m_loopEndBeat;
    }
    return true;
}

bool TrackManagerUI::handleRulerSelectionDrag(const AestraUI::NUIMouseEvent& event, const AestraUI::NUIPoint& localPos) {
    if (m_isDraggingRulerSelection) {
        auto& themeManager = AestraUI::NUIThemeManager::getInstance();
        const auto& layout = themeManager.getLayoutDimensions();
        float controlAreaWidth = layout.trackControlsWidth;
        float gridStartX = controlAreaWidth + kTimelineGridInsetX;

        // Update selection end position
        float mouseX = localPos.x - gridStartX + m_timelineScrollOffset;
        double positionInBeats = mouseX / m_pixelsPerBeat;

        // Snap to grid
        positionInBeats = snapBeatToGrid(positionInBeats);
        positionInBeats = std::max(0.0, positionInBeats);

        m_rulerSelectionEndBeat = positionInBeats;

        // Mark selection as active if dragged at least one snap unit
        if (std::abs(m_rulerSelectionEndBeat - m_rulerSelectionStartBeat) > 0.001) {
            m_hasRulerSelection = true;
        }

        invalidateCache(); // Selection dragging

        // Stop dragging on mouse release
        if ((event.released && event.button == AestraUI::NUIMouseButton::Right) ||
            (event.released && event.button == AestraUI::NUIMouseButton::Left)) {
            m_isDraggingRulerSelection = false;

            // Only keep selection if it has a valid range
            if (m_hasRulerSelection) {
                // Get normalized selection range
                double selStartBeat = std::min(m_rulerSelectionStartBeat, m_rulerSelectionEndBeat);
                double selEndBeat = std::max(m_rulerSelectionStartBeat, m_rulerSelectionEndBeat);

                selectLoopRange(selStartBeat, selEndBeat);
                clearClipSelection(); // the stretch is what is selected now: Copy and Cut act on it
                selectClip(ClipInstanceID{});

                Log::info("[TrackManagerUI] Ruler selection: " + std::to_string(selStartBeat) + " to " +
                          std::to_string(selEndBeat) + " beats");
            } else if (event.button == AestraUI::NUIMouseButton::Left) {
                // Ctrl+click without a drag: only a right click or Esc clears (owner, 27 Dec 2026).
                if (const auto had = std::exchange(m_selectionBeforePress, std::nullopt)) {
                    std::tie(m_rulerSelectionStartBeat, m_rulerSelectionEndBeat) = *had;
                    m_hasRulerSelection = true;
                    m_highlightLanes = std::exchange(m_lanesBeforePress, {}); // on the tracks it was on, not on all of them
                }
            } else if (const auto had = std::exchange(m_selectionBeforePress, std::nullopt);
                       had && positionInBeats >= had->first && positionInBeats <= had->second) {
                // A right-click on the selection itself asks what to do with it.
                if (m_lanesBeforePress.empty()) updateSelectionLoopRegion(had->first, had->second);
                else highlightGrid(had->first, had->second, std::exchange(m_lanesBeforePress, {}));
                openTimeMenu(event.position);
            } else {
                // Right click without drag - clear selection and disable loop
                clearLoopRange();
            }

            return true;
        }

        return true;
    }
    return false;
}

bool TrackManagerUI::handleLoopMarkerDrag(const AestraUI::NUIMouseEvent& event, const AestraUI::NUIPoint& localPos) {
    if (m_loopMove) {
        const float gridStartX =
            AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth + kTimelineGridInsetX;
        moveLoopTo(localPos.x - gridStartX);
        if (event.released && event.button == AestraUI::NUIMouseButton::Left) {
            const bool moved = m_loopStartBeat != m_loopMove->startBeat;
            m_loopMove.reset();
            if (moved) {
                m_loopPreset = TimelineLoopPreset::Selection;
                if (m_onLoopPresetChanged) m_onLoopPresetChanged(timelineLoopPresetId(TimelineLoopPreset::Selection));
            }
            invalidateCache();
        }
        return true;
    }
    // Handle loop marker dragging
    if (m_isDraggingLoopStart || m_isDraggingLoopEnd) {
        auto& themeManager = AestraUI::NUIThemeManager::getInstance();
        const auto& layout = themeManager.getLayoutDimensions();
        float controlAreaWidth = layout.trackControlsWidth;
        float gridStartX = controlAreaWidth + kTimelineGridInsetX;

        // Stop dragging on mouse release
        if (event.released && event.button == AestraUI::NUIMouseButton::Left) {
            m_isDraggingLoopStart = false;
            m_isDraggingLoopEnd = false;
            m_loopPreset = TimelineLoopPreset::Selection;

            // Update audio engine loop region
            if (m_onLoopPresetChanged) {
                m_onLoopPresetChanged(timelineLoopPresetId(TimelineLoopPreset::Selection));
            }

            return true;
        }

        // Update marker position while dragging
        float mouseX = localPos.x - gridStartX + m_timelineScrollOffset;
        double positionInBeats = mouseX / m_pixelsPerBeat;

        // Snap to grid
        positionInBeats = snapBeatToGrid(positionInBeats);
        positionInBeats = std::max(0.0, positionInBeats);

        if (m_isDraggingLoopStart) {
            // Don't allow start to go past end
            if (positionInBeats < m_loopEndBeat) {
                updateSelectionLoopRegion(positionInBeats, m_loopEndBeat);
            }
        } else if (m_isDraggingLoopEnd) {
            // Don't allow end to go before start
            if (positionInBeats > m_loopStartBeat) {
                updateSelectionLoopRegion(m_loopStartBeat, positionInBeats);
            }
        }

        invalidateCache(); // Loop marker position changed
        return true;
    }
    return false;
}

bool TrackManagerUI::handlePlayheadDrag(const AestraUI::NUIMouseEvent& event, const AestraUI::NUIPoint& localPos) {
    // Handle playhead dragging (continuous scrub)
    // IMPORTANT: Don't handle playhead if we're doing ruler selection!
    if (m_isDraggingPlayhead && !m_isDraggingRulerSelection) {
        // Stop dragging on mouse release
        if (event.released && event.button == AestraUI::NUIMouseButton::Left) {
            m_isDraggingPlayhead = false;
            if (m_trackManager) {
                m_trackManager->setUserScrubbing(false);
            }
            return true;
        }

        // Update playhead position while dragging (even outside ruler bounds for smooth scrubbing)
        auto& themeManager = AestraUI::NUIThemeManager::getInstance();
        const auto& layout = themeManager.getLayoutDimensions();
        float controlAreaWidth = layout.trackControlsWidth;
        float gridStartX = controlAreaWidth + kTimelineGridInsetX;

        // Update playhead position while dragging
        auto& playlist = m_trackManager->getPlaylistModel();
        float mouseX = localPos.x - gridStartX + m_timelineScrollOffset;

        // Convert pixel position to time (seconds) using new temporal seams
        double positionInBeats = mouseX / m_pixelsPerBeat;
        double positionInSeconds = playlist.beatToSeconds(positionInBeats);

        // Clamp to valid range
        positionInSeconds = std::max(0.0, positionInSeconds);

        if (m_trackManager) {
            m_trackManager->setPosition(positionInSeconds);
            m_trackManager->setPlayStartPosition(positionInSeconds);
        }

        return true;
    }
    return false;
}

bool TrackManagerUI::handleSplitToolClick(const AestraUI::NUIMouseEvent& event, const AestraUI::NUIPoint& localPos) {
    const AestraUI::NUIRect bounds = getBounds();
    // === SPLIT TOOL: Click to split track at position ===
    if (m_currentTool == PlaylistTool::Split && event.pressed && event.button == AestraUI::NUIMouseButton::Left) {
        // Check if click is in track area
        auto& themeManager = AestraUI::NUIThemeManager::getInstance();
        const auto& layout = themeManager.getLayoutDimensions();
        float controlAreaWidth = layout.trackControlsWidth;
        float gridStartX = controlAreaWidth + kTimelineGridInsetX;

        float trackAreaTop = kTimelineTimeBandHeight;

        AestraUI::NUIRect gridBounds(bounds.x + gridStartX, bounds.y + trackAreaTop,
                                     bounds.width - controlAreaWidth - 20.0f, bounds.height - trackAreaTop);

        if (gridBounds.contains(event.position)) {
            // Find which track was clicked
            int trackIndex = timelineRowSlotAt(currentTimelineLayout(), rowHeights(),
                                               static_cast<float>(m_trackSpacing), m_scrollOffset, localPos.y);

            if (trackIndex >= 0 && trackIndex < static_cast<int>(m_trackUIComponents.size())) {
                // Calculate beat position from click X
                auto& playlist = m_trackManager->getPlaylistModel();
                float mouseX = localPos.x - gridStartX + m_timelineScrollOffset;
                double positionInBeats = mouseX / m_pixelsPerBeat;

                // Snap to grid if enabled (Canonical Beat-Space)
                if (m_snapEnabled) {
                    positionInBeats = snapBeatToGrid(positionInBeats);
                }

                // Perform the split (PlaylistModel now handles beat-space splits)
                performSplitAtPosition(trackIndex, playlist.beatToSeconds(positionInBeats));
                return true;
            }
        }
    }
    return false;
}
// Prompt 1 B: Delete for automation points / a selected automation clip.
// Every automation row (or a component in Automation playlist mode) whose
// lane holds a selection deletes it; each lane's deletion is one undo step
// (EditAutomationCurvesCommand is per-lane, as every automation edit is).
// A lane appears once here even when its track row is also in the list.
bool TrackManagerUI::deleteSelectedAutomation() {
    std::vector<PlaylistLaneID> handled;
    bool any = false;
    for (const auto& component : m_trackUIComponents) {
        if (!component || !(component->isAutomationRow() || component->getPlaylistMode() == PlaylistMode::Automation))
            continue;
        const PlaylistLaneID laneId = component->getLaneId();
        if (std::find(handled.begin(), handled.end(), laneId) != handled.end())
            continue;
        handled.push_back(laneId);
        any = component->deleteSelectedAutomation() || any;
    }
    return any;
}

// Prompt 1 H: Escape clears the automation point selection (nothing else;
// the clip-selection Escape below still owns its own press afterwards).
bool TrackManagerUI::clearSelectedAutomationPointSelection() {
    std::vector<PlaylistLaneID> handled;
    bool any = false;
    for (const auto& component : m_trackUIComponents) {
        if (!component || !(component->isAutomationRow() || component->getPlaylistMode() == PlaylistMode::Automation))
            continue;
        const PlaylistLaneID laneId = component->getLaneId();
        if (std::find(handled.begin(), handled.end(), laneId) != handled.end())
            continue;
        handled.push_back(laneId);
        any = component->clearSelectedAutomationPoints() || any;
    }
    return any;
}

bool TrackManagerUI::toggleSoloOrArmOfSelectedTracks(bool arm) {
    if (m_selectedTracks.empty())
        return false;
    // A solo can refresh the rows, so walk a copy and skip any row that is no longer selected. A track and its
    // automation row share one lane: touch each lane once, and take the first row's flip as the target so a mixed
    // selection ends up all the same.
    const std::vector<TrackUIComponent*> picked(m_selectedTracks.begin(), m_selectedTracks.end());
    std::unordered_set<std::string> doneLanes;
    std::optional<bool> target;
    for (TrackUIComponent* track : picked) {
        if (m_selectedTracks.count(track) == 0 || !doneLanes.insert(track->getLaneId().toString()).second)
            continue;
        const bool now = arm ? track->isArmToggled() : track->isSoloToggled();
        if (!target)
            target = !now;
        if (now != *target)
            arm ? track->toggleArmFromKey() : track->toggleSoloFromKey();
    }
    // A track row and its automation row share a lane, and either can be the selected one: bring every row on those
    // lanes to the state the model now holds, so the visible buttons agree with what the key just did.
    for (auto& row : m_trackUIComponents) {
        if (row && doneLanes.count(row->getLaneId().toString()) != 0)
            row->updateUI();
    }
    return true;
}

bool TrackManagerUI::openSelectedClipInEditor() {
    ClipInstanceID clipId = m_selectedClipId;
    if (!clipId.isValid() && m_clipSelection.size() == 1)
        clipId = m_clipSelection.anchor();
    if (!clipId.isValid() || !m_trackManager)
        return false;
    const ClipInstance* clip = m_trackManager->getPlaylistModel().getClip(clipId);
    const auto* pattern = clip ? m_trackManager->getPatternManager().getPattern(clip->patternId) : nullptr;
    if (!pattern)
        return false;
    if (pattern->isMidi() && m_onOpenPatternInPianoRoll) {
        m_onOpenPatternInPianoRoll(clip->patternId, clip->startBeat);
        return true;
    }
    if (pattern->isAudio() && m_onOpenAudioClipEditor) {
        m_onOpenAudioClipEditor(clipId);
        return true;
    }
    return false;
}

bool TrackManagerUI::onKeyEvent(const AestraUI::NUIKeyEvent& event) {
    if (event.pressed) {
        // Hotkey 'A' opens or closes the selected tracks' automation rows (V82-T1)
        if (event.keyCode == AestraUI::NUIKeyCode::A && !(event.modifiers & AestraUI::NUIModifiers::Ctrl)) {
            toggleAutomationForSelectedTracks();
            return true;
        }

        // M: a marker at the playhead. The marker model, its undo steps and the
        // project-file section shipped in slice 1 (#1337); until now nothing
        // could make one.
        if (event.keyCode == AestraUI::NUIKeyCode::M &&
            !(event.modifiers & (AestraUI::NUIModifiers::Ctrl | AestraUI::NUIModifiers::Alt))) {
            addMarkerAtPlayhead();
            return true;
        }

        // Alt+Left/Right: previous / next marker, which is how a section is
        // navigated while the transport keeps its place. Wraps at both ends.
        if (event.modifiers & AestraUI::NUIModifiers::Alt) {
            if (event.keyCode == AestraUI::NUIKeyCode::Left) {
                jumpToAdjacentMarker(-1);
                return true;
            }
            if (event.keyCode == AestraUI::NUIKeyCode::Right) {
                jumpToAdjacentMarker(1);
                return true;
            }
        }

        const bool deleteKey = event.keyCode == AestraUI::NUIKeyCode::Delete || event.keyCode == AestraUI::NUIKeyCode::Backspace;
        if (deleteKey && ((event.modifiers & AestraUI::NUIModifiers::Shift) || isGridHighlight()) && deleteKeyOnHighlight(event)) return true;

        // Delete on a selected marker: only when no clip owns the key, so the
        // clip delete stays the one that fires on a normal selection.
        if ((event.keyCode == AestraUI::NUIKeyCode::Delete || event.keyCode == AestraUI::NUIKeyCode::Backspace) &&
            m_selectedMarkerId != 0 && !m_selectedClipId.isValid() && m_clipSelection.empty()) {
            deleteMarker(m_selectedMarkerId);
            return true;
        }

        // S solos and O arms the selected tracks, as their header buttons do. Alone, and not while computer-keyboard
        // notes own the letters (S and O are notes then).
        const bool plainKey = !(event.modifiers & (AestraUI::NUIModifiers::Ctrl | AestraUI::NUIModifiers::Alt |
                                                   AestraUI::NUIModifiers::Shift | AestraUI::NUIModifiers::Super));
        const bool letterKey = event.keyCode == AestraUI::NUIKeyCode::S || event.keyCode == AestraUI::NUIKeyCode::O;
        if (plainKey && letterKey && !(m_letterKeysTaken && m_letterKeysTaken())) {
            // A held key repeats: the first press already flipped the selection, so a repeat is swallowed, not re-run.
            if (event.repeat)
                return !m_selectedTracks.empty();
            if (toggleSoloOrArmOfSelectedTracks(event.keyCode == AestraUI::NUIKeyCode::O))
                return true;
        }

        // Enter opens the selected clip in its editor (the clip menu's Enter row).
        if (plainKey && event.keyCode == AestraUI::NUIKeyCode::Enter && openSelectedClipInEditor()) {
            return true;
        }

        // Tool shortcuts
        if (event.keyCode == AestraUI::NUIKeyCode::Num1) {
            setCurrentTool(PlaylistTool::Select);
            return true;
        }
        if (event.keyCode == AestraUI::NUIKeyCode::Num2) {
            setCurrentTool(PlaylistTool::Paint);
            return true;
        }
        if (event.keyCode == AestraUI::NUIKeyCode::Num3) {
            setCurrentTool(PlaylistTool::Split);
            return true;
        }
        if (event.keyCode == AestraUI::NUIKeyCode::Num4) {
            setCurrentTool(PlaylistTool::Mute);
            return true;
        }
        // The strip's tools, left to right.
        if (event.keyCode == AestraUI::NUIKeyCode::Num5) {
            setCurrentTool(PlaylistTool::Stretch);
            return true;
        }
        if (event.keyCode == AestraUI::NUIKeyCode::Num6) {
            setCurrentTool(PlaylistTool::Brush);
            return true;
        }
        if (event.keyCode == AestraUI::NUIKeyCode::Num7) {
            setCurrentTool(PlaylistTool::Slip);
            return true;
        }
        if (event.keyCode == AestraUI::NUIKeyCode::Num8) {
            setCurrentTool(PlaylistTool::Erase);
            return true;
        }

        // Ctrl+Shift+X: Delete Silence on the selected audio clips, ripple on their own lane (founder request
        // 2026-11-07). Ahead of Ctrl+X (cut), which does not look at Shift.
        if (event.keyCode == AestraUI::NUIKeyCode::X && (event.modifiers & AestraUI::NUIModifiers::Ctrl) &&
            (event.modifiers & AestraUI::NUIModifiers::Shift) &&
            (m_selectedClipId.isValid() || !m_clipSelection.empty())) {
            deleteSilenceInSelection(SilenceRipple::ThisLane);
            return true;
        }

        if ((event.keyCode == AestraUI::NUIKeyCode::Delete || event.keyCode == AestraUI::NUIKeyCode::Backspace) &&
            (m_selectedClipId.isValid() || !m_clipSelection.empty())) {
            deleteSelectedClip();
            return true;
        }

        // Prompt 1 B: automation points, else a selected automation clip.
        // After the marker and timeline-clip branches above, whose behaviour
        // outside Automation mode this leaves exactly as it was; reaching
        // here means no clip or marker owns the key (a point click clears the
        // clip selection, so the automation selection is the live one).
        if ((event.keyCode == AestraUI::NUIKeyCode::Delete || event.keyCode == AestraUI::NUIKeyCode::Backspace) &&
            deleteSelectedAutomation()) {
            return true;
        }

        if (deleteKey && deleteKeyOnHighlight(event)) return true;

        // Last in line: the selected tracks. A held key must not run on from a clip delete into its track.
        if ((event.keyCode == AestraUI::NUIKeyCode::Delete || event.keyCode == AestraUI::NUIKeyCode::Backspace) &&
            !event.repeat && deleteSelectedTracks()) {
            return true;
        }

        // Esc drops a clip tool's gesture: nothing it was about to do is done.
        if (event.keyCode == AestraUI::NUIKeyCode::Escape && m_stroke.active) {
            endClipToolStroke(false);
            return true;
        }

        // Esc mid-drag cancels the marker's move: the chip goes back and nothing is committed.
        if (event.keyCode == AestraUI::NUIKeyCode::Escape && m_isDraggingMarker) {
            m_isDraggingMarker = false;
            m_draggingMarkerId = 0;
            m_markerDragMoved = false;
            invalidateCache();
            return true;
        }

        // Prompt 1 H: Escape clears the automation point selection first;
        // with no points selected, the selection exit below runs as before.
        if (event.keyCode == AestraUI::NUIKeyCode::Escape && clearSelectedAutomationPointSelection()) {
            return true;
        }

        // Esc while highlighting: the drag is over and nothing stays selected.
        // Draw's Ctrl+drag box ends too, and leaves what was there: the highlight, the selection and the loop.
        if (event.keyCode == AestraUI::NUIKeyCode::Escape && (m_bandHighlight || m_selectBoxPress)) {
            if (m_bandHighlight) clearRulerSelection();
            m_bandHighlight.reset();
            m_selectBoxPress.reset();
            m_marquee.finalize();
            return true;
        }

        // Esc is the selection exit, one step a press (owner, 27 Dec 2026): the highlight's stripes, then what is
        // selected, then the loop the highlight left behind.
        if (event.keyCode == AestraUI::NUIKeyCode::Escape && (m_hasRulerSelection || m_isDraggingRulerSelection)) {
            clearRulerSelection();
            return true;
        }
        if (event.keyCode == AestraUI::NUIKeyCode::Escape && event.repeat) return true; // a held key is one step
        if (event.keyCode == AestraUI::NUIKeyCode::Escape &&
            (m_selectedClipId.isValid() || !m_selectedTracks.empty() || !m_clipSelection.empty() ||
             m_selectedMarkerId != 0)) {
            clearClipSelection();
            selectClip(ClipInstanceID{});
            clearSelection();
            selectMarker(0);
            return true;
        }
        if (event.keyCode == AestraUI::NUIKeyCode::Escape && m_loopEnabled && m_loopPreset == TimelineLoopPreset::Selection) {
            clearLoopRange();
            invalidateCache();
            return true;
        }

        // Undo/Redo is handled globally by AestraContent — don't duplicate here

        // Arrow keys nudge the selected clips as one block: Left/Right by the grid step (Shift: a sixteenth),
        // Up/Down by a lane. Clamped as a whole, one undo step per press.
        if (!(event.modifiers & (AestraUI::NUIModifiers::Ctrl | AestraUI::NUIModifiers::Alt)) &&
            (m_selectedClipId.isValid() || !m_clipSelection.empty())) {
            const bool fine = (event.modifiers & AestraUI::NUIModifiers::Shift) != 0;
            const double grid = (m_snapEnabled && m_snapSetting != AestraUI::SnapGrid::None)
                                    ? AestraUI::MusicTheory::getSnapDuration(m_snapSetting)
                                    : 0.25;
            const double step = fine ? 0.25 : std::max(0.25, grid);
            if (event.keyCode == AestraUI::NUIKeyCode::Left)
                return nudgeSelectedClips(-step, 0);
            if (event.keyCode == AestraUI::NUIKeyCode::Right)
                return nudgeSelectedClips(step, 0);
            if (event.keyCode == AestraUI::NUIKeyCode::Up)
                return nudgeSelectedClips(0.0, -1);
            if (event.keyCode == AestraUI::NUIKeyCode::Down)
                return nudgeSelectedClips(0.0, 1);
        }

        // Clipboard (Ctrl+C/V/X/D)
        if (event.modifiers & AestraUI::NUIModifiers::Ctrl) {
            if (event.keyCode == AestraUI::NUIKeyCode::A) {
                // #848: Ctrl+A promotes to clip selection; tracks-only remains
                // the fallback for an empty timeline.
                selectAllClips();
                return true;
            }
            if (event.keyCode == AestraUI::NUIKeyCode::X &&
                (m_selectedClipId.isValid() || !m_clipSelection.empty() || m_hasRulerSelection)) {
                cutSelectedClip();
                return true;
            }
            if (event.keyCode == AestraUI::NUIKeyCode::C &&
                (m_selectedClipId.isValid() || !m_clipSelection.empty() || m_hasRulerSelection)) {
                copySelectedClip();
                return true;
            }
            if (event.keyCode == AestraUI::NUIKeyCode::V && (hasClipboardClip() || hasCopiedTime())) {
                pasteClipboardAtCursor();
                return true;
            }
            // Ctrl+D: duplicate the whole selection, one key in every editor (timeline, piano roll, Arsenal grid). It was
            // Ctrl+B here and in the Arsenal grid but Ctrl+D in the piano roll and in the clip menu's own label.
            if (event.keyCode == AestraUI::NUIKeyCode::D &&
                (m_selectedClipId.isValid() || !m_clipSelection.empty())) {
                duplicateSelectedClip();
                return true;
            }
        }
    }
    return false;
}

} // namespace Audio
} // namespace Aestra
