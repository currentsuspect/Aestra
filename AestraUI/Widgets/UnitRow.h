// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../Graphics/ButtonShape.h"
#include "NUIComponent.h"
#include "NUIDragDrop.h"
#include "UnitManager.h"
#include "PatternSource.h" // For PatternID (value type, can't forward-declare)
#include "UnitNameLabel.h"
#include "UnitRowLook.h"
#include "NUIContextMenu.h"
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace Aestra { 
    namespace Audio { 
        class TrackManager;
    } 
}

namespace AestraUI {

/// What loading a dropped plugin came to. A refused drop carries the reason for the person.
struct PluginLoadResult {
    bool ok = true;
    std::string message;
};

class UnitRow : public NUIComponent, public IDropTarget {
public:
    /**
     * @brief Create a sequencer row for an Arsenal unit.
     * @param trackManager Shared track manager backing the current project.
     * @param manager Unit manager that owns the row's unit state.
     * @param unitId Unit identifier rendered by this row.
     * @param patternId Active pattern identifier edited through this row.
     */
    UnitRow(std::shared_ptr<Aestra::Audio::TrackManager> trackManager, Aestra::Audio::UnitManager& manager, Aestra::Audio::UnitID unitId, Aestra::Audio::PatternID patternId);
    ~UnitRow() override;

    // Structural 4-step group gap shared by rows and the Arsenal header ruler
    // (ArsenalPanel's kGroupGap is defined as this constant).
    static constexpr float kStepGroupGap = 2.0f;
    /// The gap between pads: 3px, closing to 1px when pads are narrow so the pads, not the gaps, carry the beat shading.
    static float padGap(float stepWidth) { return stepWidth < 8.0f ? 1.0f : 3.0f; }

    void onRender(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    bool onKeyEvent(const NUIKeyEvent& event) override;
    void onResize(int width, int height) override;

    // IDropTarget interface
    DropFeedback onDragEnter(const DragData& data, const NUIPoint& position) override;
    DropFeedback onDragOver(const DragData& data, const NUIPoint& position) override;
    void onDragLeave() override;
    DropResult onDrop(const DragData& data, const NUIPoint& position) override;
    NUIRect getDropBounds() const override;

    /**
     * @brief Refresh cached unit state from the backing managers.
     */
    void updateState();
    /** @brief Mute and solo also change elsewhere (the piano roll's Solo, undo, Muse): the keys show what is so now. */
    void onUpdate(double deltaTime) override {
        NUIComponent::onUpdate(deltaTime);
        const auto* const unit = m_manager.getUnit(m_unitId);
        if (!unit || (unit->isSolo == m_isSolo && unit->isMuted == m_isMuted)) return;
        updateState();
        invalidateVisuals();
    }
    /** @brief Create a new mixer channel and route this unit to it in one undoable step. */
    void routeToNewMixerChannel();
    void addMixerRouteItems(NUIContextMenu& menu); ///< Master, the sounds' channels, the groups; tracks in a submenu
    /** @brief Open the mixer-routing menu for this unit at a screen position. */
    void showMixerRoutingMenu(const NUIPoint& pos);
    /** @brief Route this unit to the first unused mixer insert, creating one when needed. */
    bool routeToFirstFreeMixerChannel();

    /** @brief Callback fired when row dragging begins. */
    std::function<void(Aestra::Audio::UnitID)> m_onDragStart;
    /** @brief Callback fired when the row is dropped at a new index. */
    std::function<void(Aestra::Audio::UnitID, int)> m_onDrop;
    /** @brief Callback that requests a color picker for the unit. */
    std::function<void()> m_onRequestColorPicker;
    /** @brief Callback used to open the unit editor. */
    std::function<void(Aestra::Audio::UnitID)> m_onEditUnit;
    std::function<void(Aestra::Audio::UnitID)> m_onRequestSampleEditor;
    /** @brief Callback used to trigger sample loading for the unit. */
    std::function<void(Aestra::Audio::UnitID)> m_onLoadUnitSample;
    /** @brief Callback fired when a sample path is dropped directly onto the unit. */
    std::function<void(Aestra::Audio::UnitID, const std::string&)> m_onSampleDropped; // Direct sample path
    /** @brief Callback fired when a plugin identifier is dropped onto the unit. */
    std::function<PluginLoadResult(Aestra::Audio::UnitID, const std::string&)> m_onPluginDropped;
    /** @brief Provides the currently discovered instruments for the row context menu. */
    std::function<std::vector<std::pair<std::string, std::string>>()> m_instrumentPluginProvider;
    /** @brief Callback fired after the shared pattern backing this row is edited. */
    std::function<void(Aestra::Audio::PatternID)> m_onPatternEdited;
    std::function<void(Aestra::Audio::UnitID)> m_onStepGestureEnd;
    std::function<void(Aestra::Audio::UnitID)> m_onRestartPlugin;
    void showPluginStopped() { // read each frame: a plugin crashes on its own time
        const auto plugin = m_manager.getUnitPlugin(m_unitId);
        m_nameLabel->setStopped(plugin && plugin->isCrashed(), m_isSelected);
    }
    /** @brief Callback used to open the full Piano Roll editor. */
    std::function<void(Aestra::Audio::PatternID, Aestra::Audio::UnitID)> m_onOpenPatternEditor;
    /** @brief Callback fired when the unit name is renamed. */
    std::function<void(Aestra::Audio::UnitID, const std::string&)> m_onRenameUnit;
    /** @brief Callback fired when the unit is deleted via context menu. */
    std::function<void(Aestra::Audio::UnitID, NUIModifiers)> m_onSelectUnit;
    std::function<void(Aestra::Audio::UnitID)> m_onDeleteUnit;
    std::function<void(const std::string&)> m_onNotify;
    /** @brief Callback fired when the unit is duplicated via context menu. */
    std::function<void(Aestra::Audio::UnitID, bool withNotes)> m_onDuplicateUnit;
    std::function<bool()> m_hasMultipleSelection;
    std::function<std::vector<Aestra::Audio::UnitID>()> m_getSelectedUnitIds;
    std::function<void(Aestra::Audio::UnitID, Aestra::Audio::UnitGroup)> m_onMoveSelectedToGroup;
    std::function<void(Aestra::Audio::UnitID)> m_onGroupChanged;

    void setOnDragStart(std::function<void(Aestra::Audio::UnitID)> cb) { m_onDragStart = cb; }
    void setOnDrop(std::function<void(Aestra::Audio::UnitID, int)> cb) { m_onDrop = cb; }
    void setOnRequestColorPicker(std::function<void()> cb) { m_onRequestColorPicker = cb; }
    void setOnEditUnit(std::function<void(Aestra::Audio::UnitID)> cb) { m_onEditUnit = cb; }
    void setOnRequestSampleEditor(std::function<void(Aestra::Audio::UnitID)> cb) { m_onRequestSampleEditor = cb; }
    void setOnLoadUnitSample(std::function<void(Aestra::Audio::UnitID)> cb) { m_onLoadUnitSample = cb; }
    void setOnSampleDropped(std::function<void(Aestra::Audio::UnitID, const std::string&)> cb) { m_onSampleDropped = cb; }
    void setOnPluginDropped(std::function<PluginLoadResult(Aestra::Audio::UnitID, const std::string&)> cb) { m_onPluginDropped = cb; }
    void setInstrumentPluginProvider(std::function<std::vector<std::pair<std::string, std::string>>()> cb) { m_instrumentPluginProvider = std::move(cb); }
    void setOnPatternEdited(std::function<void(Aestra::Audio::PatternID)> cb) { m_onPatternEdited = cb; }
    /** @brief Called when a press on the step grid is released (a pad was pressed and let go on this row). */
    void setOnStepGestureEnd(std::function<void(Aestra::Audio::UnitID)> cb) { m_onStepGestureEnd = cb; }
    /** @brief Called when "Restart" is pressed on a row whose plugin crashed. */
    void setOnRestartPlugin(std::function<void(Aestra::Audio::UnitID)> cb) { m_onRestartPlugin = std::move(cb); }
    // The pattern and the unit whose row asked: the piano roll opens on that unit's notes, not the pattern's first unit.
    void setOnOpenPatternEditor(std::function<void(Aestra::Audio::PatternID, Aestra::Audio::UnitID)> cb) { m_onOpenPatternEditor = cb; }
    void setOnRenameUnit(std::function<void(Aestra::Audio::UnitID, const std::string&)> cb) { m_onRenameUnit = cb; }
    void setOnDeleteUnit(std::function<void(Aestra::Audio::UnitID)> cb) { m_onDeleteUnit = cb; }
    /// A short line to tell the user what an action just did ("Created Drum Bus with 3 sounds"): the app shows it as a toast.
    void setOnNotify(std::function<void(const std::string&)> cb) { m_onNotify = std::move(cb); }
    void setOnDuplicateUnit(std::function<void(Aestra::Audio::UnitID, bool withNotes)> cb) { m_onDuplicateUnit = cb; }
    void setHasMultipleSelection(std::function<bool()> cb) { m_hasMultipleSelection = std::move(cb); }
    void setGetSelectedUnitIds(std::function<std::vector<Aestra::Audio::UnitID>()> cb) {
        m_getSelectedUnitIds = std::move(cb);
    }
    void setOnMoveSelectedToGroup(std::function<void(Aestra::Audio::UnitID, Aestra::Audio::UnitGroup)> cb) {
        m_onMoveSelectedToGroup = std::move(cb);
    }
    void setOnGroupChanged(std::function<void(Aestra::Audio::UnitID)> cb) { m_onGroupChanged = std::move(cb); } ///< moved to Synth / Drums
    
    /**
     * @brief Set the visible step count for the sequencer section.
     * @param count Number of step pads to render.
     */
    void setStepCount(int count);

    /**
     * @brief Choose whether the grid fits the whole loop to width or keeps a
     *        readable minimum pad size and scrolls. Owned by the panel so all
     *        rows + the header agree.
     * @param fit True to fit the entire loop (pads shrink, no scroll).
     */
    void setFitToWidth(bool fit);
    /**
     * @brief Get the visible step count for the sequencer section.
     * @return Number of rendered steps.
     */
    int getStepCount() const { return m_stepCount; }
    
    /**
     * @brief Set the horizontal grid scroll offset (shared across rows by the panel).
     * @param x Scroll offset in pixels (>= 0).
     */
    void setScrollX(float x) {
        x = x < 0.0f ? 0.0f : x;
        if (x != m_scrollX) { m_scrollX = x; invalidateVisuals(); }
    }
    /**
     * @brief Get the horizontal grid scroll offset.
     * @return Scroll offset in pixels.
     */
    float getScrollX() const { return m_scrollX; }
    /// Where the step pads sit inside the row (the same inset the pads are drawn and hit-tested with).
    /// The output chip's column at the row's right end (the chip, its 16 px margin, a gap): the grid stops before it.
    /// Where the head (stripe, name, M S and the open-lanes key) ends, from the row's left edge.
    float headRight() const { return m_controlWidth; }
    /// After setBounds: the ruler lines up with the first row, which may be scrolled away and never drawn at this width.
    void layoutHead() { m_controlWidth = controlFloorForDensity(getBounds().width); }
    float routeColumn() const { return UnitRowLook::routeColumnWidth(m_density == Density::Minimal ? 24.0f : m_density == Density::Compact ? 64.0f : 96.0f); }
    NUIRect stepStrip() const {
        const auto b = getBounds();
        const float sepX = m_controlWidth; // refreshed on every render and pointer event
        return {b.x + sepX + 14.0f, b.y + 12.0f, std::max(0.0f, b.width - (sepX + 2.0f) - routeColumn() - 12.0f), std::max(0.0f, b.height - 24.0f)};
    }
    /// Width of one step pad at the current fit/scroll mode, and the 4-step group gap, so lanes line up with the pads.
    /// The colour this row reads as (its output channel's), for the lanes and strips drawn under it.
    NUIColor channelColor() const { return identityColor(); }
    float stepPadWidth() const { return gridStepWidth(stepStrip().width); }
    static constexpr float stepGroupGap() { return kStepGroupGap; }
    /**
     * @brief Set the callback fired when the user wheel-scrolls the step grid.
     * When set, the panel owns the scroll offset and pushes it back via setScrollX
     * so every row (and the progress header) stays in lockstep.
     * @param cb Callback receiving the requested scroll delta in pixels.
     */
    void setOnGridScroll(std::function<void(float)> cb) { m_onGridScroll = std::move(cb); }
    /**
     * @brief Restrict rendering and hit-testing to the panel's list viewport.
     * Rows partially outside are clipped; rows fully outside skip rendering and
     * ignore pointer events. An empty rect disables the restriction.
     * @param viewport Viewport rect in window-absolute coordinates.
     */
    void setViewport(const NUIRect& viewport) { m_viewport = viewport; }
    /**
     * @brief Get the unit identifier represented by this row.
     * @return Backing unit identifier.
     */
    Aestra::Audio::UnitID getUnitId() const { return m_unitId; }
    void beginRename() { if (m_nameLabel) m_nameLabel->beginRename(); }
    /** @brief The output by name ("Master", "Drum Bus"), as the row's pill reads it. */
    const std::string& outputName() const { return m_mixerRouteName; }
    int outputColorIndex() const { return m_mixerRouteColorIndex; }
    /**
     * @brief Update the row's selected-state styling.
     * @param selected True when the row is currently selected.
     */
    void setSelected(bool selected) { m_isSelected = selected; invalidateVisuals(); }
    /** @brief Callback fired when the row becomes the current selection target. */
    void setOnSelectUnit(std::function<void(Aestra::Audio::UnitID, NUIModifiers)> callback) { m_onSelectUnit = std::move(callback); }
    /**
     * @brief Check whether the row is selected.
     * @return True when the row is selected.
     */
    bool isSelected() const { return m_isSelected; }

    /**
     * @brief Set the selected step indices for this row. The panel owns the
     *        source of truth (it survives row rebuilds) and pushes it back
     *        here; rows only draw and edit against it.
     * @param steps Sorted step indices to mark as selected.
     */
    void setStepSelection(const std::vector<int>& steps) {
        m_selectedSteps = steps;
        invalidateVisuals();
    }
    /**
     * @brief Callback fired whenever this row's step selection changes.
     * @param unitId The unit owning the selection.
     * @param steps The new sorted selection.
     */
    std::function<void(Aestra::Audio::UnitID, const std::vector<int>&)> m_onStepSelectionChanged;
    void setOnStepSelectionChanged(std::function<void(Aestra::Audio::UnitID, const std::vector<int>&)> cb) {
        m_onStepSelectionChanged = std::move(cb);
    }

private:
    std::shared_ptr<Aestra::Audio::TrackManager> m_trackManager;
    Aestra::Audio::UnitManager& m_manager;
    Aestra::Audio::UnitID m_unitId;
    Aestra::Audio::PatternID m_patternId; // The active pattern being edited

    // Cached state
    std::string m_name;
    uint32_t m_color;
    Aestra::Audio::UnitGroup m_group;
    Aestra::Audio::UnitType m_type{Aestra::Audio::UnitType::Sampler};
    int m_rootMidiNote = 60; // Pitch that plays the unit's sample untransposed
    bool m_isEnabled = true;
    bool m_isArmed = false;
    bool m_isMuted = false;
    bool m_isSolo = false;
    std::string m_audioClip; // Audio clip filename
    std::string m_pluginId;
    std::string m_sourceSummary;
    std::string m_groupLabel;
    double m_audioDurationSeconds = 0.0;
    std::vector<float> m_audioPreviewWaveform;
    uint32_t m_mixerChannelId = Aestra::Audio::MASTER_MIXER_CHANNEL_ID;
    std::string m_mixerRouteShortLabel{"M"};
    std::string m_mixerRouteName{"Master"}; ///< the output by name (FD-27), shown in the pill
    int m_mixerRouteColorIndex{-1};        ///< that channel's track colour, -1 for the master

    // === Internal State ===
    void layoutNameLabel();
    void showRowContextMenu(const NUIPoint& pos);
    void routeToMixerChannel(uint32_t channelId);
    void showDeleteConfirmation(const NUIPoint& pos);

    // === Layout Constants (Premium v2) ===
    static constexpr float ROW_HEIGHT = 56.0f;
    static constexpr float CONTROL_WIDTH = 312.0f;
    static constexpr float DRAG_HANDLE_WIDTH = 16.0f; // Grip area
    static constexpr float COLOR_STRIP_WIDTH = 5.0f;  // Wider strip
    static constexpr float BUTTON_SIZE = 20.0f;
    static constexpr float BUTTON_SPACING = 6.0f;     // More breathing room
    static constexpr float PAD_MIN_SIZE = 20.0f;      // Minimum step pad size
    static constexpr float PAD_SPACING = 3.0f;        // Space between pads
    
    float m_controlWidth = CONTROL_WIDTH;
    // Responsive density (0.7.0 triage): derived from row width, never
    // hardcoded per-state. Full keeps the pill band + type line; Compact
    // compresses pills and drops the type line; Minimal collapses to a
    // letter-only route chip and icon mute/solo.
    enum class Density { Full, Compact, Minimal };
    Density m_density = Density::Full;
    
    // Step sequencer
    int m_stepCount = 16;
    bool m_fitToWidth = true; // Fit whole loop vs readable-min + scroll
    float m_scrollX = 0.0f;

    // Pad width for the current fit mode: fit shrinks to show every step,
    // scroll mode keeps a readable minimum and lets m_scrollX page the grid.
    // The 4-step group gap is carved out of the available width so fit mode
    // still shows the whole loop exactly (content = stepWidth * N + gaps).
    float gridStepWidth(float availWidth) const {
        const float groupTotal = static_cast<float>((m_stepCount + 3) / 4) * kStepGroupGap;
        const float w = std::max(0.0f, availWidth - groupTotal) / static_cast<float>(std::max(1, m_stepCount));
        return m_fitToWidth ? std::max(w, 4.0f) : std::max(w, PAD_MIN_SIZE);
    }
    std::function<void(float)> m_onGridScroll; // Panel-owned shared scroll (see setOnGridScroll)
    NUIRect m_viewport{}; // Panel list viewport; empty = unrestricted
    int m_hoveredStep = -1;
    // Step selection (selection-based editing): sorted step indices. The
    // panel mirrors this per active unit so it survives row rebuilds.
    std::vector<int> m_selectedSteps;
    std::vector<int> m_pickBase;         // pads picked before a Shift/Ctrl drag began
    bool m_stepGestureWasActive = false; // pressed step already had a note at press
    
    // Minimap pitch scroll
    float m_minimapPitchOffset = 0.0f; // Scroll offset for pitch viewport
    
    // === Interaction States ===
    bool m_isHovered = false;
    bool m_isDragging = false;
    bool m_isSelected = false;
    bool m_isDropHighlighted = false;
    UnitRowLook::Row m_look; ///< this frame's row colours (UnitRowLook.h), set at the top of drawContent
    NUIPoint m_dragStartPos;

    // Step gesture session. A vertical drag edits velocity; a horizontal drag
    // paints from an empty starting pad or erases from an active one. Right
    // drag always erases. A click without movement keeps toggle semantics.
    enum class StepGestureMode { None, Pending, Velocity, Paint, Erase, Pick };
    static constexpr float kDefaultStepVelocity = 100.0f / 127.0f;
    static constexpr float kMinStepVelocity = 0.05f;
    static constexpr float kVelocityNudgeStep = 0.05f; // Up/Down arrow velocity nudge
    StepGestureMode m_stepGestureMode = StepGestureMode::None;
    int m_velEditStep = -1; // initial step; -1 = no session
    int m_stepGestureLastStep = -1;
    float m_stepGestureStartX = 0.0f;
    float m_velEditStartY = 0.0f;
    float m_velEditBaseVelocity = kDefaultStepVelocity;
    bool m_stepGestureChanged = false;
    // Notes snapshot taken when the gesture starts; on release the whole drag
    // becomes one EditPatternNotesCommand (single undo step per gesture).
    std::vector<Aestra::Audio::MidiNote> m_gestureNotesBefore;

    long long m_lastClipClickTimeMs = 0; // For double-click on clip/waveform area
    int m_lastClipClickStep = -1;        // Step of the last grid press; -1 = miss / non-grid

    // === Helpers ===
    NUIColor identityColor() const; // the output channel's colour, else the unit's own
    void drawContent(NUIRenderer& renderer); // Main drawing logic (cached)
    void drawDragHandle(NUIRenderer& renderer, const NUIRect& bounds);
    void drawControlBlock(NUIRenderer& renderer, const NUIRect& bounds);
    void drawContextBlock(NUIRenderer& renderer, const NUIRect& bounds);
    bool shouldUseNoteRoll() const;
    // Current playhead position within the active pattern (looped), in beats.
    // Returns -1 when the transport is not driving the Arsenal (not pattern
    // mode) so callers can skip the live-step highlight. Mirrors the Arsenal
    // progress-header playhead so the row highlight stays in sync with it.
    double playheadBeatInPattern() const;

    void handleControlClick(const NUIMouseEvent& event, const NUIRect& bounds);
    void handleContextClick(const NUIMouseEvent& event, const NUIRect& bounds);

    // Sampler step-grid note helpers (root pitch, single step). Each returns
    // true if the pattern changed.
    bool stepHasNote(int step, float& velocityOut) const; // true if a note exists at step
    bool placeStepNote(int step);                          // place at root + default velocity
    bool removeStepNote(int step);                         // remove note at step
    void setStepNoteVelocity(int step, float velocity);    // set velocity of note at step

    // Snapshot of the pattern's MIDI notes for undo bookkeeping (#822).
    std::vector<Aestra::Audio::MidiNote> currentPatternNotes() const;
    // Wrap a completed gesture's before/after snapshots into one undoable command.
    void pushNotesEditCommand(std::vector<Aestra::Audio::MidiNote> before, const char* name);

    // Selection-based editing helpers.
    bool isStepSelected(int step) const;
    void applyClickSelection(int step);                    // a plain click picks this pad alone
    void setPickedPads(std::vector<int> steps);            // stores, reports and repaints a changed pick
    bool beginPadPick(int step, NUIModifiers modifiers);   // Shift adds a pad, Ctrl adds or removes it; false = not a pick
    void dragPadPick(int step);                            // every note from the pressed pad to this one, plus the earlier pick
    void notifyStepSelectionChanged();
    void showControlHints(const NUIMouseEvent& event); // UnitRowRouting.cpp
    void duplicateSelection(); // Ctrl+D: copy selection just after its occupied span
    void deleteSelection();    // Delete/Backspace: remove every selected step
    void moveSelection(int stepDelta);         // Left/Right: move selected notes (per-step, cascading)
    void nudgeSelectionVelocity(float delta);  // Up/Down: velocity nudge on selected notes
    void selectAllNotes();                     // Ctrl+A: select every step that has a note

    // Icon drawing helpers
    void drawMuteIcon(NUIRenderer& renderer, const NUIRect& bounds, bool active, bool engaged = true);
    void drawSoloIcon(NUIRenderer& renderer, const NUIRect& bounds, bool active, bool engaged = true);

    // Internal components
    std::shared_ptr<UnitNameLabel> m_nameLabel;
    Density densityForWidth(float width);
    float controlFloorForDensity(float width);
    // Tier-aware pill geometry shared by rendering and hit-testing (CR review:
    // the hit-test used fixed Full-density rects in Compact/Minimal tiers).
    std::array<NUIRect, 3> controlPillRects(const NUIRect& controlBounds) const;
    std::shared_ptr<NUIContextMenu> m_rowContextMenu;
    std::shared_ptr<NUIContextMenu> m_mixerRoutingMenu;

    // Cache management
    bool m_needsCacheUpdate = true;
    void invalidateVisuals() { m_needsCacheUpdate = true; repaint(); }
};

} // namespace AestraUI
