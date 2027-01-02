// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <algorithm>
#include "ClipStack.h"
#include "ClipJobUi.h"

#include "MixerChannel.h"
#include "ClipInstance.h"
#include "PlaylistModel.h"
#include "TimelineInteractionPolicy.h"
#include "TrackHeaderLayout.h"
#include "WaveformCache.h"
#include "AutomationClipLayer.h"

#include "../../AestraUI/Graphics/ButtonShape.h"
#include "NUIComponent.h"
#include "NUIContextMenu.h"
#include "../../AestraUI/Core/NUIDoubleClick.h"
#include "MusicHelpers.h"
#include "NUILabel.h"
#include "NUIButton.h"
#include "NUISlider.h"
#include "NUIDragDrop.h"
#include "Core/AutomationRef.h"
#include "Models/AutomationPlaces.h"
#include <memory>
#include <map>
#include <unordered_map>

namespace AestraUI {
class NUIPlatformBridge;
}

namespace Aestra {
namespace Audio {

// Forward declaration
class TrackManager;
 
/**
 * @brief View modes for the playlist
 */
enum class PlaylistMode {
    Clips,        // Regular clip view
    Automation    // Automation envelope view
};

/**
 * @brief UI wrapper for Track class
 *
 * Provides UI interface for a Track, including controls for
 * volume, pan, mute, solo, and record functionality.
 */
class TrackUIComponent : public AestraUI::NUIComponent {
    friend class TrackManagerUI; // Allow parent to access protected event handlers for global drag routing
public:
    TrackUIComponent(PlaylistLaneID laneId, std::shared_ptr<MixerChannel> channel, TrackManager* trackManager = nullptr);
    ~TrackUIComponent() override;

    /// Rows alive right now, across every manager (#673: a rebuild must leave no orphaned generation behind).
    /// Rows are built and freed on the UI thread only.
    static int liveInstanceCount() { return s_liveRows; }

    PlaylistLaneID getLaneId() const { return m_laneId; }
    /// Where the header draws the track's name (the timeline lays its rename field there).
    AestraUI::NUIRect getNameBounds() const { return m_nameLabel ? m_nameLabel->getBounds() : AestraUI::NUIRect{}; }
    /// Where the row's first header button (M, S or R) starts: a rename field stops before it (owner, 13 Dec 2026).
    float getControlsLeftEdge() const {
        if (m_headerLayout.console) return getBounds().x + m_headerLayout.labelX + m_headerLayout.labelW;
        float edge = getBounds().right();
        for (const auto* b : {m_muteButton.get(), m_soloButton.get(), m_recordButton.get()})
            if (b && b->isVisible() && b->getBounds().width > 0.0f) edge = std::min(edge, b->getBounds().x);
        return edge;
    }
    /// Show @p name (a rename, or its undo). Empty shows "Track", as a new row does.
    void syncName(const std::string& name); ///< a lane under a track shows which take it is
    std::shared_ptr<MixerChannel> getMixerChannel() const { return m_channel; }
    
    // Legacy mapping (for easier refactoring transition)
    std::shared_ptr<MixerChannel> getTrack() const { return m_channel; }


    
    // Primary/Secondary lane status - primary draws controls, secondary only draws clip
    void setIsPrimaryForLane(bool isPrimary) { m_isPrimaryForLane = isPrimary; }
    bool isPrimaryForLane() const { return m_isPrimaryForLane; }
    void setIsNestedLane(bool nested) { m_isNestedLane = nested; }
    size_t trackNumberForLane() const; // place among tracks, not lanes
    bool isNestedLane() const { return m_isNestedLane; }
    void setTrackCollapsed(bool collapsed) { m_trackCollapsed = collapsed; }
    /// Where this row's header pieces were last laid out (TrackHeaderLayout.h): the chevron's own slot, the
    /// name band and the counter. Paint reads it, and the headless test pins it.
    const Aestra::Audio::TrackHeader::HeaderRowLayout& headerLayout() const { return m_headerLayout; }

    // V82-T1 (FD-50 board 8): a row of its own under the track that shows one automation curve, instead of the
    // old view that drew every curve over every track's clips. Same lane as the track row above it; it draws no
    // clips, and its header names the parameter (▾ switches it), shows its value at the playhead, and × hides it.
    void setOnAutomationPlacePicked(std::function<void(const AutomationPlace&, AutomationTarget, bool)> picked) {
        m_onAutomationPlacePicked = std::move(picked);
    }
    void setAutomationRow(const AutomationRef& target, std::function<void(const AutomationRef&)> onSwitch,
                          std::function<void()> onHide);
    bool isAutomationRow() const { return m_isAutomationRow; }
    // Prompt 1 B/H: the point selection and selected automation clip of this
    // lane, for the Delete/Escape keys TrackManagerUI routes here. Implementations
    // in TrackUIComponentAutomationRow.cpp.
    bool hasSelectedAutomationPoints() const;
    /// Deletes the selected points (one undo step), else the selected
    /// automation clip (one step). Selected points win over a selected clip.
    bool deleteSelectedAutomation();
    /// Clears the lane's point selection; true when anything was selected.
    bool clearSelectedAutomationPoints();
    /// Called when the curve this lane edits changes (picked in the header, or a press on another curve's point).
    void setOnEditedAutomationTargetChanged(std::function<void(const AutomationRef&)> callback) {
        m_onEditedAutomationTargetChanged = std::move(callback);
    }
    /// The track row marks a lane whose automation lane is hidden but still holds points (board 8).
    void setHasHiddenAutomation(bool hidden) { m_hasHiddenAutomation = hidden; }
    bool hasHiddenAutomation() const { return m_hasHiddenAutomation; }
    void setOnShowAutomationRequested(std::function<void()> callback) { m_onShowAutomation = std::move(callback); }
    /// Where the header's × and the track's hidden-automation mark were last drawn (hit areas; tests point at them).
    const AestraUI::NUIRect& automationHideRect() const { return m_automationHideRect; }
    const AestraUI::NUIRect& hiddenAutomationMarkRect() const { return m_hiddenAutomationMarkRect; }
    void setOnExpandToggled(std::function<void()> callback) { m_onExpandToggled = std::move(callback); }
    
    // Callback for when solo is toggled (so parent can update all track UIs)
    void setOnSoloToggled(std::function<void(TrackUIComponent*)> callback) { m_onSoloToggledCallback = callback; }

    // Zebra Striping Support
    void setRowIndex(int index) { m_rowIndex = index; }
    
    // Callback for when UI needs cache invalidation (button hover, etc.)
    void setOnCacheInvalidationNeeded(std::function<void()> callback) { m_onCacheInvalidationCallback = callback; }
    
    // Callback for clip deletion (clip identity and ripple position for animation)
    void setOnClipDeleted(std::function<void(TrackUIComponent*, ClipInstanceID, AestraUI::NUIPoint)> callback) { m_onClipDeletedCallback = callback; }

    
    // Callback to check if split tool is active
    void setIsSplitToolActive(std::function<bool()> callback) { m_isSplitToolActiveCallback = callback; }
    
    // Callback for split action at a position
    void setOnSplitRequested(std::function<void(TrackUIComponent*, ClipInstanceID, double)> callback) { m_onSplitRequestedCallback = callback; }
    
    // Callback for clip selection
    void setOnClipSelected(std::function<void(TrackUIComponent*, ClipInstanceID)> callback) { m_onClipSelectedCallback = callback; }
    // The second argument is this clip's song start beat: the editor's song-mode mapping
    // lands a scrub in the clip it was opened from when the playhead is elsewhere.
    void setOnPatternClipOpenRequested(std::function<void(PatternID, double)> callback) {
        m_onPatternClipOpenRequested = std::move(callback);
    }
    void setOnAudioClipOpenRequested(std::function<void(ClipInstanceID)> callback) {
        m_onAudioClipOpenRequested = std::move(callback);
    }

    /// FD-106: what each clip's long job (Denoise, Bounce) is doing, drawn as a thin fill along the clip's bottom edge.
    void setClipJobStatus(std::function<ClipJobStatus(ClipInstanceID)> status) { m_clipJobStatus = std::move(status); }
    void drawClipJobFills(AestraUI::NUIRenderer& renderer);

    // Callback for track selection
    void setOnTrackSelected(std::function<void(TrackUIComponent*, TrackSelectionIntent)> callback) {
        m_onTrackSelectedCallback = std::move(callback);
    }

    // Audition integration
    void setOnSendToAudition(std::function<void()> callback) { m_onSendToAuditionCallback = callback; }

    // Platform bridge for cursor capture (volume knob)
    /// The header's insert button: the channel, and the insert to open (-1 to add one).
    void setOnInsertPressed(std::function<void(uint32_t channelId, int slot)> pressed) { m_onInsertPressed = std::move(pressed); }
    void setPlatformBridge(AestraUI::NUIPlatformBridge* bridge) { m_platformBridge = bridge; }

    
    // Selection state
    void setSelected(bool selected) { m_selected = selected; }
    /// Draws inside `rect`, never outside the visible rows, and gives the rows' own clip back afterwards. The renderer
    /// keeps one clip, not a stack: just clearing it let the rest of a half-scrolled row paint over the ruler.
    struct RowsClip {
        RowsClip(const TrackUIComponent& row, AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& rect);
        ~RowsClip();
        RowsClip(const RowsClip&) = delete;
        RowsClip& operator=(const RowsClip&) = delete;
        AestraUI::NUIRenderer& renderer;
        AestraUI::NUIRect rows{}; ///< empty when the row stands alone (no timeline around it)
    };
    bool isSelected() const { return m_selected; }
    /// The S and O keys: flip the header button and run what its click runs, so the undo step is the same one.
    bool isSoloToggled() const { return m_soloButton && m_soloButton->isToggled(); }
    bool isArmToggled() const { return m_recordButton && m_recordButton->isToggled(); }
    void toggleSoloFromKey() { if (m_soloButton) { m_soloButton->setToggled(!m_soloButton->isToggled()); onSoloToggled(); } }
    void toggleArmFromKey() { if (m_recordButton) { m_recordButton->setToggled(!m_recordButton->isToggled()); onRecordToggled(); } }
    void setSelectedClipId(ClipInstanceID clipId) {
        if (m_selectedClipId != clipId) {
            m_selectedClipId = clipId;
            setDirty(true);
        }
    }
    ClipInstanceID getSelectedClipId() const { return m_selectedClipId; }
    /** @brief Shift+click additive pick (#848): fired instead of the replace callback. */
    void setOnClipSelectionAdd(std::function<void(TrackUIComponent*, ClipInstanceID)> callback) {
        m_onClipSelectionAddCallback = std::move(callback);
    }
    /**
     * @brief Non-owning view of the parent's multi-clip selection (#848).
     *
     * When set, every clip in the selection renders highlighted (marquee/box
     * select); when null, only the single anchor id does.
     */
    void setSelectedClips(const TimelineClipSelection* selected) {
        if (m_selectedClips != selected) {
            m_selectedClips = selected;
            setDirty(true);
        }
    }
    /** @brief True when the clip should render as selected (multi-set or anchor). */
    bool isClipHighlighted(const ClipInstanceID& clipId) const {
        return (m_selectedClips && m_selectedClips->contains(clipId)) || clipId == m_selectedClipId;
    }
    /** @brief The parent's count of clips per pattern for this redraw. */
    void setLinkedClips(const LinkedClips* linked) { m_linkedClips = linked; }
    /** @brief Where each number on this row was last drawn, by the clip that carries it. */
    const std::map<size_t, AestraUI::NUIRect>& getStackNumberRects() const { return m_stackNumberRects; }
    /** @brief Supply the parent-computed Playlist solo aggregate for this render pass. */
    void setAnyPlaylistLaneSoloed(bool anySoloed) { m_anyPlaylistLaneSoloed = anySoloed; }
    
    // View mode support (v3.1)
    void setPlaylistMode(PlaylistMode mode) {
        if (m_playlistMode != mode) {
            m_playlistMode = mode;
            setDirty(true); // Invalidate cache
        }
    }
    PlaylistMode getPlaylistMode() const { return m_playlistMode; }

    // V8-A2: the curve automation edits on this lane. A press on another curve's
    // point makes that curve the edited one; the target picker (V8-A3) sets it.
    void setEditedAutomationTarget(const AutomationRef& target) {
        m_automationTargetChosen = true;
        if (m_editedAutomationTarget != target || m_editedAutomationTarget.channel != target.channel) {
            m_editedAutomationTarget = target;
            setDirty(true);
            if (m_onEditedAutomationTargetChanged) m_onEditedAutomationTargetChanged(target);
        }
    }
    const AutomationRef& getEditedAutomationTarget() const { return m_editedAutomationTarget; }
    bool hasChosenAutomationTarget() const { return m_automationTargetChosen; }
    
    // Timeline zoom settings
    // Timeline zoom settings
    void setPixelsPerBeat(float ppb) { m_pixelsPerBeat = ppb; }
    void setBeatsPerBar(int bpb) { m_beatsPerBar = bpb; }
    void setTimelineScrollOffset(float offset) { m_timelineScrollOffset = offset; }
    void setMaxTimelineExtent(double extent) { m_maxTimelineExtent = extent; }
    void setSnapSetting(AestraUI::SnapGrid snap) { m_snapSetting = snap; }
    void setSnapEnabled(bool enabled) { m_snapEnabled = enabled; }
    
    // Loop state for visual rendering
    void setLoopEnabled(bool enabled) { m_loopEnabled = enabled; }
    void setLoopRegion(double startBeat, double endBeat) { m_loopStartBeat = startBeat; m_loopEndBeat = endBeat; }
    
    // Automation State Query for Parent (Global Drag Handling)
    bool isDraggingFade() const { return m_fadeDragHandle != FadeHandle::None; }
    bool isDraggingAutomation() const { return m_isDraggingPoint || m_clipLayer.isDragging(); }
    
    // Trim Edge Hover Query (for cursor icon)
    bool isHoveringTrimEdge() const { return m_hoverTrimEdge != TrimEdge::None; }
    bool isTrimming() const { return m_isTrimming; }

    // Move Hover Query (for the hand cursor): the pointer is where a drag would move a clip, or a move is live.
    bool isHoveringMoveZone() const { return m_hoverMoveZone; }
    bool isDraggingClip() const { return m_isDraggingClip; }
    /** @brief The timeline ended this row's clip move (release it heard first, Escape): forget the drag here too. */
    void endClipDrag() {
        m_isDraggingClip = false;
        m_clipDragPotential = false;
    }

    // Accessors
    std::shared_ptr<MixerChannel> getChannel() const { return m_channel; }
    const std::map<ClipInstanceID, AestraUI::NUIRect>& getAllClipBounds() const { return m_allClipBounds; }
    /// The sounds split out of a pattern, drawn as the one clip they were on the track's own row (TrackUIComponentSplit.cpp).
    struct SplitClip {
        AestraUI::NUIRect bounds;
        std::vector<ClipInstanceID> clips;
    };
    const std::vector<SplitClip>& splitClips() const { return m_splitClips; }
    /// The split clip that shows at a point: none where a clip of the row itself lies on it.
    const SplitClip* splitClipAt(const AestraUI::NUIPoint& point) const;
    void openSplitLanes(); ///< rebuilds the rows, this one too
    /**
     * @brief The clip a Split-tool press at @p point would cut: its waveform body only.
     *
     * The header band (grab to move), the trim strips (resize) and the menu glyph are not split targets, so
     * with Split active those still move, resize and open the menu (owner 2026-11-07). The press handler and
     * the blade preview line both use this, so what is drawn is what a click does.
     */
    ClipInstanceID splitTargetAt(const AestraUI::NUIPoint& point) const;
    /// True in the body of a clip that has a header to be moved by: a drag from here highlights time. A clip too small
    /// for a header is moved from anywhere, as before.
    bool dragHighlightsAt(const AestraUI::NUIPoint& point) const;
    /** @brief The colour this row paints @p clip in (its routed channel's colour, or its own). */
    AestraUI::NUIColor resolveClipDisplayColor(const ClipInstance& clip) const;

    // UI state update (public so parent can refresh after clearing solos)
    void updateUI();
    void renderControlOverlay(AestraUI::NUIRenderer& renderer);

    // Split rendering for optimization (Static = Cached, Dynamic = Real-time)
    void renderStatic(AestraUI::NUIRenderer& renderer);
    void renderDynamic(AestraUI::NUIRenderer& renderer);

protected:
    void onRender(AestraUI::NUIRenderer& renderer) override;
    void onResize(int width, int height) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    void onMouseEnter();
    void onMouseLeave();
    void onUpdate(double deltaTime);

private:
    TrackManager* m_trackManager; // For coordinating solo exclusivity
    /// Places the header's pieces (chevron, counter, name, buttons) from TrackHeaderLayout.h. Called on resize and
    /// whenever a piece becomes visible or hidden — visibility decides which slots are claimed, so it is part of
    /// the geometry, not a paint-time detail.
    void layoutHeaderControls();
    bool m_selected = false; // Track selection state
    ClipInstanceID m_selectedClipId; // Persistent clip selection supplied by TrackManagerUI
    const TimelineClipSelection* m_selectedClips{nullptr}; // Multi-select view (#848)
    ClipInstanceID m_hoveredClipId; // Clip under the pointer (hamburger affordance)
    bool m_isPrimaryForLane = true; // Primary draws control area, secondary only draws clip
    bool m_isNestedLane = false; // Owned non-primary lane row (FD-14 §10 nesting)
    bool m_isAutomationRow = false; // V82-T1: the automation lane under a track (setAutomationRow)
    bool m_hasHiddenAutomation = false;
    std::function<void(const AutomationRef&)> m_onAutomationRowSwitch;
    std::function<void(const AutomationPlace&, AutomationTarget, bool)> m_onAutomationPlacePicked; ///< true = all the sounds
    std::function<void()> m_onAutomationRowHide;
    std::function<void(const AutomationRef&)> m_onEditedAutomationTargetChanged;
    std::function<void()> m_onShowAutomation;
    AestraUI::NUIRect m_automationTargetRect; // header hit areas, set when the header is drawn
    AestraUI::NUIRect m_automationHideRect;
    AestraUI::NUIRect m_hiddenAutomationMarkRect;
    std::shared_ptr<AestraUI::NUIContextMenu> m_automationTargetMenu;
    bool m_trackCollapsed = false; // Owning track's collapse state (chevron glyph)
    Aestra::Audio::TrackHeader::HeaderRowLayout m_headerLayout; // last computed header geometry
    std::function<void()> m_onExpandToggled;
    bool m_anyPlaylistLaneSoloed = false;

    
    // Callbacks
    std::function<void(TrackUIComponent*)> m_onSoloToggledCallback;
    std::function<void()> m_onCacheInvalidationCallback;
    std::function<void(TrackUIComponent*, ClipInstanceID, AestraUI::NUIPoint)> m_onClipDeletedCallback;

    std::function<bool()> m_isSplitToolActiveCallback;
    std::function<void(TrackUIComponent*, ClipInstanceID, double)> m_onSplitRequestedCallback;
    std::function<void(TrackUIComponent*, ClipInstanceID)> m_onClipSelectedCallback;
    std::function<void(TrackUIComponent*, ClipInstanceID)> m_onClipSelectionAddCallback;
    std::function<void(PatternID, double)> m_onPatternClipOpenRequested;
    std::function<void(ClipInstanceID)> m_onAudioClipOpenRequested;
    std::function<ClipJobStatus(ClipInstanceID)> m_clipJobStatus;
    std::function<void(TrackUIComponent*, TrackSelectionIntent)> m_onTrackSelectedCallback;
    std::function<void()> m_onSendToAuditionCallback;
    static inline int s_liveRows = 0; // #673 counter, see liveInstanceCount()

    
    
    // Timeline settings (synced from TrackManagerUI)
    float m_pixelsPerBeat = 50.0f;
    int m_beatsPerBar = 4;
    int m_rowIndex = 0; // For zebra striping
    float m_timelineScrollOffset = 0.0f;
    double m_maxTimelineExtent = 0.0; // Maximum timeline extent in seconds
    
    // Snap Setting
    AestraUI::SnapGrid m_snapSetting = AestraUI::SnapGrid::Bar;
    // Mirrors TrackManagerUI's master snap toggle. Trim/resize must honor the
    // same switch move/drag does, or clips "have a mind of their own".
    bool m_snapEnabled = true;
    
    // Loop state for visual rendering
    bool m_loopEnabled = false;
    double m_loopStartBeat = 0.0;
    double m_loopEndBeat = 4.0;
    
    // Clip dragging state
    bool m_clipDragPotential = false;     // Potential drag detected (mousedown on clip)
    bool m_isDraggingClip = false;        // Active drag in progress
    AestraUI::NUIPoint m_clipDragStartPos; // Where drag started
    AestraUI::NUIRect m_clipBounds;        // Cached clip bounds for hit testing (primary track)
    
    // Multi-clip bounds for hit testing (maps ClipInstanceID to its rendered bounds)
    std::map<ClipInstanceID, AestraUI::NUIRect> m_allClipBounds;
    // The clip-menu (hamburger) glyph as painted, per clip. Press AND hover hit-test this one
    // rect, so the affordance answers where it is drawn (SPEC 3 §3.3).
    std::map<ClipInstanceID, AestraUI::NUIRect> m_clipMenuGlyphRects;
    const LinkedClips* m_linkedClips{nullptr};
    std::vector<ClipInstanceID> m_clipOrder;
    std::vector<StackMark> m_stackMarks;
    std::map<size_t, AestraUI::NUIRect> m_stackNumberRects; ///< by place in m_stackMarks
    ClipInstanceID m_hoveredClipMenuId;  // the clip whose menu glyph is under the pointer
    bool m_clipMenuCursorClaimed = false; // hand the pointing-hand cursor back once on leaving
    /** The clip-menu hit zone: the glyph's slot, reaching 2 px right and 3 px down into the clip (never outside it). */
    static AestraUI::NUIRect clipMenuHitRect(const AestraUI::NUIRect& glyph) {
        return {glyph.x, glyph.y, glyph.width + 2.0f, glyph.height + 3.0f};
    }
    /** The clip whose menu glyph contains @p point, or an invalid id. */
    ClipInstanceID clipMenuAt(const AestraUI::NUIPoint& point) const;
    /** Drop the menu-glyph hover and hand the cursor back if this row claimed it. */
    void releaseClipMenuHover();
    ClipInstanceID m_activeClipId;  // Currently clicked/dragged clip id
    ClipInstanceID m_lastClickedClipId;
    long long m_lastClipClickTimeMs = 0;

    
    // Clip trimming state (edge resize)
    enum class TrimEdge { None, Left, Right };
    TrimEdge m_trimEdge = TrimEdge::None;     // Which edge is being dragged
    TrimEdge m_hoverTrimEdge = TrimEdge::None; // Which edge is being hovered (for cursor)
    void clearPointerHover(); // drop the trim-edge/move-zone hovers: the pointer is known to be off this row
    bool m_hoverMoveZone = false;               // Pointer is where a press would move a clip (hand cursor)
    bool m_isTrimming = false;                // True during trim operation
    double m_trimOriginalStart = 0.0;         // Original trim start before drag
    double m_trimOriginalDuration = 0.0;      // Original trim duration before drag
    double m_trimOriginalEnd = 0.0;           // Original trim end before drag
    double m_trimOriginalSourceOffsetSeconds = 0.0; // Original source offset (audio) before drag
    double m_trimOriginalDurationSeconds = 0.0;     // Original duration (seconds, audio) before drag
    float m_trimDragStartX = 0.0f;            // Mouse X when trim started
    static constexpr float TRIM_EDGE_WIDTH = 8.0f;  // Pixels for edge hit detection
    // The menu glyph outranks the trim strip it overlaps on the left, except for this outermost sliver:
    // owner 2026-11-07 wanted the left edge resizable at the top too, and the glyph sits flush on it.
    static constexpr float TRIM_EDGE_UNDER_GLYPH = 4.0f;

    // V8-W3 — timeline fade handles. The model, serialization, offline render,
    // live playback (ClipRenderKernel) and the AudioClipEditorPanel sliders all
    // already handle fades; this is only the timeline gesture.
    //
    // Handles live in the WAVEFORM BODY, not at the clip's top corners.
    //
    // The top-left carries the burger menu — a 21x18 hit box whose handler runs
    // before any fade check, so a handle up there is unreachable however the
    // hit-test is ordered (confirmed by driving, not assumed). Owner's call:
    // put them where the waveform is. That also makes them a bigger grab
    // target, and it yields one explainable rule:
    //
    //     clip HEADER = menu and trim   ·   clip BODY = fades
    //
    // FADE_BODY_TOP_INSET clears the burger box (17px) with a pixel to spare.
    static constexpr float FADE_BODY_TOP_INSET = 18.0f;  // Where the fade band begins
    static constexpr float FADE_HANDLE_GRAB = 9.0f;      // Tolerance once a fade is visible
    // An unset fade has no drawn handle to aim at, so its corner claims a
    // wider inward zone. Without this the gesture only landed by luck.
    static constexpr float FADE_CORNER_REACH = 26.0f;
    // Owner 2026-11-07 ("when I hover over that top grid ... I want to resize"): an unset fade used to claim
    // the whole body height, so it swallowed the edge strip. It now claims only the top corner of the body,
    // from the trim strip (TRIM_EDGE_WIDTH) out to FADE_CORNER_REACH, this tall:
    static constexpr float FADE_CORNER_HEIGHT = 16.0f;
    static constexpr float FADE_HANDLE_SIZE = 6.0f;      // Drawn marker size

    enum class FadeHandle { None, In, Out };
    
    // Snap helper for trimming
    double snapBeatToGrid(double beat) const;
    /**
     * @brief Push one undo step for an automation gesture, or nothing if it changed nothing.
     *
     * Mirrors UnitRow::pushNotesEditCommand: the model is mutated live, the
     * before/after snapshots are compared, and a no-op gesture (a click that
     * selected without moving) pushes no command.
     */
    void pushAutomationEditCommand(std::vector<AutomationCurve> before, const char* name);
    /**
     * @brief Which trim edge (if any) the point is on for a clip: the TRIM_EDGE_WIDTH strip inside either
     *        edge, at any height. Hover and press both ask this, so the cursor matches the click.
     */
    TrimEdge trimEdgeAt(const AestraUI::NUIRect& clipBounds, const AestraUI::NUIPoint& position) const;
    /** @brief Which fade handle (if any) the pointer is over for this clip. */
    FadeHandle fadeHandleAt(const AestraUI::NUIRect& clipBounds, const ClipInstance& clip,
                            const AestraUI::NUIPoint& position) const;

    /**
     * @brief Draw the fade ramps and their handles for one audio clip.
     *
     * @param clipBounds    the clip's FULL extent — fade geometry must sit at the
     *                      clip's true edges, which may lie outside the viewport.
     * @param visibleBounds the on-screen portion, used as a clip rect. Without it
     *                      a partly-scrolled clip draws its ramp across the track
     *                      header, because the full extent starts off-grid.
     */
    void drawClipFades(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& clipBounds,
                       const AestraUI::NUIRect& waveformRect, const ClipInstance& clip);

    double getSnapGridSizeBeats() const;
 
    // Automation Interaction State (v3.1)
    // Fade-handle gesture state. m_fadeOriginalEdits is the undo "before",
    // captured at press like m_trimOriginal* is for trimming.
    FadeHandle m_hoverFadeHandle = FadeHandle::None;
    FadeHandle m_fadeDragHandle = FadeHandle::None;
    ClipInstanceID m_fadeDragClipId{};
    ClipEdits m_fadeOriginalEdits{};

    // Fade geometry the waveform draw applies per column (screen x). Set just
    // for the duration of one clip's drawWaveformForClip call, then cleared, so
    // no other caller can inherit a stale fade.
    struct WaveformFade {
        bool active = false;
        float gain = 1.0f; // the clip's own gain (edits.gainLinear): the waveform is drawn at the level it sounds at (#827)
        float clipLeft = 0.0f;
        float clipRight = 0.0f;
        float fadeInPx = 0.0f;
        float fadeOutPx = 0.0f;
        bool inEqualPower = false;  // Smooth crossfade ramp (FD-94)
        bool outEqualPower = false;
    };
    WaveformFade m_waveformFade{};

    AutomationRef m_editedAutomationTarget;
    bool m_automationTargetChosen = false; // until then, a lane edits the curve it already has
    bool m_isDraggingPoint = false;
    bool m_pressAddedPoint = false; ///< the last single press added a point, so its pair is not a reset
    int m_draggedPointIndex = -1;
    int m_draggedCurveIndex = -1;
    // Point position at drag start; a release that never moved the point
    // (simple click-select) must not dirty the project or rebuild the graph.
    double m_dragStartBeat = -1.0;
    float m_dragStartValue = -1.0f;
    // Prompt 1 C/D: last pointer position (snapped) of the current point drag,
    // so a group drag applies each move as a delta from it; and the Ctrl+drag
    // marquee state (piano-roll rules: Ctrl+Shift extends the selection).
    double m_dragLastBeat = -1.0;
    float m_dragLastValue = -1.0f;
    bool m_isMarqueeSelecting = false;
    bool m_marqueeExtend = false;
    AestraUI::NUIPoint m_marqueeStart;
    AestraUI::NUIRect m_marqueeRect;
    /** @brief Lane's curves as they were when the current gesture began (V8-A1). */
    std::vector<AutomationCurve> m_automationCurvesBefore;
    AestraUI::NUIPoint m_lastAutomationMousePos;

    // Optimization
    uint32_t m_backgroundTexture = 0;
    bool m_backgroundValid = false;
    AestraUI::NUIRect m_lastRenderBounds;
    uint64_t m_lastModelModId = 0;
    void invalidateCache() { m_backgroundValid = false; }

    PlaylistMode m_playlistMode = PlaylistMode::Clips;

    // UI Components
    std::shared_ptr<AestraUI::NUILabel> m_nameLabel;
    std::shared_ptr<AestraUI::NUILabel> m_laneCountLabel;
    std::shared_ptr<AestraUI::NUIIcon> m_laneCountIcon;
    std::shared_ptr<AestraUI::NUIButton> m_muteButton;
    std::shared_ptr<AestraUI::NUIButton> m_soloButton;
    std::shared_ptr<AestraUI::NUIButton> m_recordButton;
    std::shared_ptr<AestraUI::NUIButton> m_expandButton;
    std::shared_ptr<AestraUI::NUIContextMenu> m_recordModeMenu;
    std::shared_ptr<AestraUI::NUIContextMenu> m_clipRoutingMenu;

    // Cursor capture state for drag interactions (hidden cursor + lock-on).
    AestraUI::NUIPlatformBridge* m_platformBridge = nullptr;
    AestraUI::NUIPoint m_volumeWarpOrigin;
    float m_volumeLastDragY = 0.0f;

    // UI callbacks
    void onVolumeChanged(float volume);
    void onPanChanged(float pan);
    void onMuteToggled();
    void onSoloToggled();
    void onRecordToggled();
    void showRecordModeMenu(const AestraUI::NUIPoint& position);
    void updateRecordTooltip();
    std::string recordButtonTooltipText() const;
    MixerChannel* resolveMonitorChannel() const;

    void drawWaveform(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& bounds,
                     float offsetRatio = 0.0f, float visibleRatio = 1.0f);
    void drawWaveformForClip(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& bounds,
                              const ClipInstance& clip, float offsetRatio = 0.0f, float visibleRatio = 1.0f);

    /// CE-2: a sliced clip drawn piece by piece (TrackUIComponentPieces.cpp). False when it is not sliced.
    bool drawPiecesForClip(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& bounds, const ClipInstance& clip,
                           const ClipSource& source, const AudioPieceList& pieces, const AestraUI::NUIColor& tint,
                           float offsetRatio, float visibleRatio);
    void generateWaveformCache(int width, int height);

    // Zoom-aware waveform drawing helpers
    void drawChannelWaveform(AestraUI::NUIRenderer& renderer, float x, float y, float w, float h,
                             const std::vector<Aestra::Audio::WaveformPeak>& peaks,
                             const AestraUI::NUIColor& tint, bool selected, ///< the ink goes with the body it is on
                             const std::vector<Aestra::Audio::WaveformPeak>* peaksR = nullptr);

    // Deep-zoom helper: render finer than the peak cache's base mip level using the
    // same fractional source-frame bins as the cached path.
    static void computeDirectPeaks(const Aestra::Audio::AudioBufferData& buffer, uint32_t channel,
                                   double startFrame, double endFrame, int numColumns,
                                   std::vector<Aestra::Audio::WaveformPeak>& outPeaks);

    // Sample clip container
    void drawSampleClip(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& clipBounds);
    void drawSampleClipForClip(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& clipBounds,
                                const AestraUI::NUIRect& fullClipBounds, const ClipInstance& clip,
                                bool seamLeft, bool seamRight);
    // Header scrim + label, drawn AFTER the waveform so it stays readable over it.
    /// Where a clip's name must end (window x): its own end, or where a clip that overlaps it begins.
    float clipLabelRight(const ClipInstance& clip, const AestraUI::NUIRect& visible) const;
    // Shared patterns and clips on top of each other (TrackUIComponentStack.cpp, ClipStack.h).
    /// Drawn bright: selected, or an edit to the selected clip changes this one too.
    bool isClipLit(const ClipInstance& clip) const;
    /// The lane's clips bottom to top; also works out this redraw's numbers.
    std::vector<const ClipInstance*> orderClips(const std::vector<ClipInstance>& clips);
    /// Every clip on screen, the one you see first: what a press or the pointer meets.
    std::vector<std::pair<ClipInstanceID, AestraUI::NUIRect>> clipsTopDown() const;
    AestraUI::NUIRect stackNumberRect(const AestraUI::NUIRect& visible, const ClipInstance& clip, const StackMark& mark) const;
    void drawClipMarks(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& visible, const ClipInstance& clip);
    const StackMark* stackNumberAt(const AestraUI::NUIPoint& point) const;
    std::string clipDisplayName(const ClipInstance& clip) const;
    std::vector<const ClipInstance*> stackedClips(const StackMark& mark) const;
    std::string stackHint(const StackMark& mark, bool names) const;
    bool pressStackNumber(const AestraUI::NUIPoint& point);
    void drawSampleClipHeader(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& clipBounds,
                              const ClipInstance& clip, bool seamLeft, bool seamRight);

    // Pattern clip rendering
    void drawPatternClipForClip(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& clipBounds,
                                 const AestraUI::NUIRect& fullClipBounds, const ClipInstance& clip);

    // Reusable peak buffers to avoid per-frame allocations
    std::vector<Aestra::Audio::WaveformPeak> m_waveformPeaksL;
    std::vector<Aestra::Audio::WaveformPeak> m_waveformPeaksR;
    std::vector<AestraUI::NUIPoint> m_waveformTopPts;
    std::vector<AestraUI::NUIPoint> m_waveformBottomPts;
    std::vector<float> m_waveformRmsVals;

    // Per-source memo of the last waveform query. Repaints that don't change a
    // clip's (revision, source range, pixel width, path) skip the cache lock +
    // per-pixel merge entirely — hover/selection/playhead frames reuse columns.
    // Keyed by live source pointer; hits re-validate against the LIVE source's
    // revision/frame count, so stale entries are never dereferenced.
    struct WaveQueryMemo {
        bool valid = false;
        uint64_t revision = 0;
        uint64_t totalFrames = 0;
        size_t numChannels = 0;
        double start = 0.0;
        double end = 0.0;
        int width = 0;
        int pathId = -1;
        uint64_t lastSeenFrame = 0;
        std::vector<Aestra::Audio::WaveformPeak> l;
        std::vector<Aestra::Audio::WaveformPeak> r;
    };
    std::unordered_map<const void*, WaveQueryMemo> m_waveQueryMemo;
    uint64_t m_paintFrame = 0;
    
    PlaylistLaneID m_laneId;
    std::shared_ptr<MixerChannel> m_channel;

    void showClipRoutingMenu(const ClipInstanceID& clipId, const AestraUI::NUIPoint& position);
    // Helper to draw a single clip (waveform + container) at calculated position
    void drawClipAtPosition(AestraUI::NUIRenderer& renderer, const ClipInstance& clip,
                           const AestraUI::NUIRect& bounds, float controlAreaWidth);

    // Live Waveform (v3.0.2)
    void drawLiveWaveform(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& bounds, float controlAreaWidth);

    // Automation Layer (v3.1)
    void renderAutomationLayer(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& bounds, float gridStartX);
    // V82-T1, in TrackUIComponentAutomationRow.cpp.
    void renderAutomationRowHeader(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& controlArea);
    bool handleAutomationRowHeaderMouse(const AestraUI::NUIMouseEvent& event);
    void hideTrackControlsForAutomationRow();
    void showAutomationTargetMenu(const AestraUI::NUIPoint& anchor);
    // Prompt 1 A: right-click on a point. Delete / Select All / Straight /
    // Smooth over the lane's selection, each edit one undo step. No "Set
    // Value…": the codebase has no reusable numeric-entry popup for a point
    // (faders/knobs double-click to their default; text inputs live in
    // dialogs), so the item is left out rather than growing a bespoke field.
    void showAutomationPointMenu(const AestraUI::NUIPoint& at, int curveIndex);
    // Prompt 1 C/D, in TrackUIComponentAutomationRow.cpp (this cpp is at its
    // file-size pin): the Ctrl+drag marquee and the group point drag.
    bool handleAutomationMarqueeMouse(const AestraUI::NUIMouseEvent& event, PlaylistLane& lane,
                                      const AestraUI::NUIRect& bounds, float gridStartX, bool pointHit);
    bool dragAutomationPoint(AutomationCurve& curve, double snappedBeat, float value);
    /// Double-click on a point: back to its target's neutral level (0 dB, centre pan), one undo step. False when the
    /// first press of the pair is what made the point.
    bool resetAutomationPoint(PlaylistLane& lane, int curveIndex, int pointIndex);
    /// Ends any in-flight point drag/marquee without committing it (CR round
    /// 1: a Delete mid-drag must not let the next move edit a shifted index).
    void cancelAutomationPointDrag();
    std::shared_ptr<AestraUI::NUIContextMenu> m_automationPointMenu;
    // Automation clips (V8-A7): glue to AutomationClipLayer, in TrackUIComponentAutomationClips.cpp.
    void renderAutomationClips(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& bounds, float gridStartX,
                               int editedIndex);
    bool handleAutomationClipMouse(const AestraUI::NUIMouseEvent& event, const AestraUI::NUIRect& bounds,
                                   float gridStartX);
    AutomationClipLayer m_clipLayer{*this};

    // Header identity (FD-50 board 8), in TrackUIComponentHeader.cpp: the colour bar, the 3 px level meter at the
    // header's right edge, and the "what plays it → where it goes" line under the name.
    void paintHeaderIdentity(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& controlAreaBounds);
    const std::string& headerSourceLine();
    std::string m_headerSourceLine;
    double m_headerSourceLineAt{-1.0};

    // Mute tool (TrackUIComponentMute.cpp): click mutes or unmutes a clip; holding the button sets every clip crossed to
    // the same state. Alt+click does the same once, whatever tool is active.
    bool handleMuteTool(const AestraUI::NUIMouseEvent& event);
    // Comping (TrackUIComponentComp.cpp, SPEC-022 CT-3): swipe a take onto the comp; the unused part of a take dims.
    bool isCompTakeLane() const;
    std::vector<SplitClip> m_splitClips;
    std::chrono::steady_clock::time_point m_splitClipPressed{};
    ClipInstanceID m_splitClipPressedId; ///< and which, and where: the second press of a double-click is on the same one
    AestraUI::NUIPoint m_splitClipPressedAt;
    void drawSplitClips(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& bounds, float controlAreaWidth);
    bool pressSplitClip(const AestraUI::NUIMouseEvent& event);
    void showSplitClipMenu(const AestraUI::NUIPoint& position);
    bool silencedByComp() const;
    bool handleCompSwipe(const AestraUI::NUIMouseEvent& event);
    /// A held fade grip hears every event first, until the button comes up, wherever the pointer is.
    bool handleFadeDrag(const AestraUI::NUIMouseEvent& event);
    /// A press on a fade handle: takes the drag, or on a double-click clears a set fade. False when no handle is there.
    bool pressFadeHandle(const ClipInstanceID& clipId, const AestraUI::NUIRect& clipBounds, const AestraUI::NUIMouseEvent& event);
    // The new look's header (TrackUIComponentHeader.cpp): volume, pan and the inserts of the channels this track plays into.
    enum class HeaderKnob { None, Volume, Pan };
    struct HeaderKnobStart { uint32_t channelId; float volume; float pan; };
    AestraUI::NUIRect headerKnobRect(HeaderKnob knob) const;
    AestraUI::NUIRect headerInsertRect() const;
    std::vector<MixerChannel*> headerChannels() const;
    void paintHeaderConsole(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& controls, const AestraUI::NUIColor& colour);
    bool handleHeaderConsole(const AestraUI::NUIMouseEvent& event);
    void turnHeaderKnob(float travel);   ///< from where the drag began, in turns of the whole knob
    void commitHeaderKnob();             ///< one undo step, whatever the number of channels
    std::string headerKnobText(HeaderKnob knob) const;
    std::string headerValueText(HeaderKnob knob) const; ///< "-3.2 dB", "Pan L20"
    void paintHeaderMeter(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& controls, const AestraUI::NUIColor& colour,
                          const std::vector<MixerChannel*>& channels);
    std::vector<uint32_t> m_headerChannelIds; ///< refreshed with the source line
    std::vector<HeaderKnobStart> m_headerKnobStart;
    HeaderKnob m_headerKnob = HeaderKnob::None;
    HeaderKnob m_headerKnobHover = HeaderKnob::None;
    bool m_headerInsertHover = false;
    float m_headerKnobTravel = 0.0f;
    AestraUI::NUIDoubleClickTracker m_headerKnobClicks;
    std::function<void(uint32_t, int)> m_onInsertPressed;
    static AestraUI::NUIRect headerCard(const AestraUI::NUIRect& controls); ///< the new look: the header's card inside its column
    AestraUI::NUIColor headerInk(float alpha) const; ///< text on a selected header (its fill is the primary)
    double beatAtX(float x) const;
    bool compSpanForClick(double beat, bool wholeTake, double& start, double& end) const;
    void commitCompSpan(double start, double end);
    void drawCompGaps(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& bounds, float gridStart, const Track& track);
    void drawCompOverlay(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& bounds, float controlAreaWidth);
    bool m_compPressed{false};
    bool m_compDragging{false};
    float m_compPressX{0.0f};
    double m_compAnchorBeat{0.0};
    double m_compEndBeat{0.0};
    bool m_compDouble{false};  // this press is the second click of a double-click
    bool m_compShift{false};
    long long m_compLastClickMs{0};
    double m_compHintStart{0.0}, m_compHintEnd{0.0}; // what a double-click here would replace, shown briefly after a single click
    long long m_compHintMs{0};
    float m_compLastClickX{0.0f};
    bool m_muteStroke{false};
    bool m_muteStrokeTarget{true};
    std::vector<ClipInstanceID> m_muteStrokeDone;
    uint32_t m_headerMeterChannelId{0}; // the channel every unit on the lane plays into; 0 = none to meter


    // UI state
    void updateTrackNameColors(); // Update track name with bright colors based on number
};

} // namespace Audio
} // namespace Aestra
