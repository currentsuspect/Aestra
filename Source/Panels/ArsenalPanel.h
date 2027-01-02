// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "ArsenalGridScroll.h"
#include "ArsenalRackLayout.h"
#include "ArsenalKit.h"
#include "ArsenalArrivals.h"
#include "AestraFileDialog.h"
#include "../Core/SelectionModel.h"
#include "../Settings/InAppFilePicker.h"
#include "../AestraUI/Widgets/NUIPianoRollWidgets.h"
#include "ArsenalRowLanes.h"
#include "ArsenalSceneStrip.h"
#include "ArsenalSceneMenu.h"
#include "WindowPanel.h"
#include "NUISlidingIndicator.h"
#include "NUISegmentedControl.h"
#include "TrackManager.h"
#include <chrono>
#include "../AestraUI/Widgets/UnitRow.h"
#include "NUIComponent.h"
#include "../AestraUI/Core/NUIDragDrop.h"
#include <optional>
#include <set>
#include <utility>

namespace Aestra {
namespace Audio {

/**
 * @brief The Arsenal: Unit-Based Sequencer Window
 * Standardized as a WindowPanel (v3.1)
 */
class ArsenalPanel : public WindowPanel, public AestraUI::IDropTarget {
public:
    /** @brief Create the Arsenal sequencer panel. */
    ArsenalPanel(std::shared_ptr<TrackManager> trackManager);
    /** @brief Destroy the Arsenal sequencer panel. */
    ~ArsenalPanel() override;

    /** @brief Render the Arsenal panel and unit rows. */
    void renderContent(AestraUI::NUIRenderer& renderer) override; // inside the panel motion (WindowPanel::onRender)
    /** @brief Drag-hover ghost: dashed "new unit" outline while dragging a
     *  sample over empty Arsenal space. */
    void renderDragPreview(AestraUI::NUIRenderer& renderer);
    /// A sound is on its way into @p unitId, and how that ended (the row shows it while it loads and as it lands).
    void noteUnitLoading(UnitID unitId) { m_arrivals.loading(unitId); repaint(); }
    void noteUnitLoaded(UnitID unitId, bool ok) { m_arrivals.loaded(unitId, ok); repaint(); }
    /** @brief Relayout the panel after a resize. */
    void onResize(int width, int height) override;
    /** @brief Advance Arsenal playback state and UI sync. */
    void onUpdate(double dt) override;
    /** @brief Handle mouse input routed to the Arsenal panel. */
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    bool onKeyEvent(const AestraUI::NUIKeyEvent& event) override;
    using ConfirmDialogRequest = std::function<void(const std::string&, const std::string&, const std::string&,
                                                     std::function<void(bool)>)>;
    void setOnConfirmDelete(ConfirmDialogRequest callback) { m_onConfirmDelete = std::move(callback); }
    /** @brief Handle drag-enter for plugin/sample drops. */
    AestraUI::DropFeedback onDragEnter(const AestraUI::DragData& data, const AestraUI::NUIPoint& position) override;
    /** @brief Handle drag-over for plugin/sample drops. */
    AestraUI::DropFeedback onDragOver(const AestraUI::DragData& data, const AestraUI::NUIPoint& position) override;
    /** @brief Clear drag state when the cursor leaves the panel. */
    void onDragLeave() override;
    /** @brief Commit a drop operation onto the Arsenal panel. */
    AestraUI::DropResult onDrop(const AestraUI::DragData& data, const AestraUI::NUIPoint& position) override;
    /// Over no row: every further sound gets a row of its own, never the place of the one before it.
    std::optional<AestraUI::DropResult> onDropAnother(const AestraUI::DragData& data, const AestraUI::NUIPoint&, int) override { return onDrop(data, {-1.0f, -1.0f}); }
    /** @brief Get the drop target bounds for the Arsenal panel. */
    AestraUI::NUIRect getDropBounds() const override;
    /** @brief Register the panel and current rows for lifecycle-scoped drag/drop. */
    void registerDropTargets(bool reorder = false);
    /** @brief Unregister the panel and current rows from drag/drop. */
    void unregisterDropTargets();

    /** @brief Rebuild the UI rows from the current UnitManager state. */
    void refreshUnits();
    /// File > New Project: the project was emptied; recreate Pattern 1 and Sampler 1 and drop selections.
    void resetToDefault();
    /// The one selection model (Selection System Spec 2.1). Null restores the panel's own model.
    void setSelectionModel(SelectionModel* model);
    
    /** @brief Bind the pattern browser used for bidirectional pattern sync. */
    void setPatternBrowser(class PatternBrowserPanel* browser) { m_patternBrowser = browser; }
    
    /** @brief Set the active pattern edited by Arsenal. */
    void setActivePattern(PatternID patternId);
    /** @brief Select the Arsenal unit used for editing and clipboard actions. */
    void setSelectedUnit(UnitID unitId);
    
    /** @brief Get the active pattern edited by Arsenal. */
    PatternID getActivePatternID() const { return m_activePatternID; }
    
    /** @brief Set the visible step count for Arsenal rows. */
    void setStepCount(int count);
    /** @brief Get the visible step count for Arsenal rows. */
    int getStepCount() const { return m_stepCount; }
    
    /** @brief Copy the selected unit's pads in the open pattern. */
    void copySelectedPattern();
    /** @brief Give the selected unit the copied pads. Pads it already has are replaced, and asked about first. */
    void pastePattern();
    void setOnConfirmPaste(ConfirmDialogRequest callback) { m_onConfirmPaste = std::move(callback); }
    /// The Ctrl keys the panel answers when no text field is being typed in.
    static bool takesCtrlKey(::AestraUI::NUIKeyCode key) {
        return key == ::AestraUI::NUIKeyCode::A || key == ::AestraUI::NUIKeyCode::C || key == ::AestraUI::NUIKeyCode::V ||
               key == ::AestraUI::NUIKeyCode::D;
    }
    
    /** @brief Set the callback used to open a unit editor. */
    void setOnRequestEditor(std::function<void(UnitID)> cb) { m_onRequestEditor = cb; }
    /** @brief Set the callback used to open a pattern in the Piano Roll. */
    void setOnRequestPatternEditor(std::function<void(PatternID, UnitID)> cb) { m_onRequestPatternEditor = cb; }
    /** @brief Set the callback used to request sample loading. */
    void setOnRequestLoadSample(std::function<void(UnitID)> cb) { m_onRequestLoadSample = cb; }
    /// A pad on this row was pressed and released (the "no sound yet" notice asks whether the unit is silent).
    void setOnStepGestureEnd(std::function<void(UnitID)> cb) { m_onStepGestureEnd = std::move(cb); }
    /// "Restart" was pressed on a unit whose plugin crashed.
    void setOnRestartPlugin(std::function<void(UnitID)> cb) { m_onRestartPlugin = std::move(cb); }
    /// A unit was just added with "+ Add a sound" (the app hands the keys to the Arsenal so F2 and Delete act on it).
    void setOnUnitAdded(std::function<void(UnitID)> cb) { m_onUnitAdded = std::move(cb); }
    /// True when the unit makes no sound yet (ArsenalEmptyNotice.h defines "empty" per unit type).
    bool isUnitEmpty(UnitID id) const;
    /// Empty units; with @p withStepsOnly, only those that have a step in the active pattern (they are the ones that play silence).
    std::vector<UnitID> emptyUnits(bool withStepsOnly) const;
    /// The same action as the row's Load Sample menu item.
    void requestLoadSample(UnitID id) { if (m_onRequestLoadSample) m_onRequestLoadSample(id); }
    /// Opens the type list under "+ Add a sound" (the only instrument/plugin choice the Arsenal offers).
    void openSoundTypePicker();
    /// A window-space rectangle (a toast) the list must not run under: the list's bottom edge rises above it and the
    /// list scrolls to stay clear. An empty rectangle releases it.
    void setKeepClear(const AestraUI::NUIRect& rect);
    /// Every frame: redraws the panel while the playhead moves, and once more when it stops. Redrawing always kept the
    /// whole window drawing at full speed for as long as the Arsenal was open.
    void followTransport();
    float bottomInset() const { return m_bottomInset; }
    /** @brief Set the callback used to open the sample editor. */
    void setOnRequestSampleEditor(std::function<void(UnitID)> cb) { m_onRequestSampleEditor = cb; }
    /** @brief Set the callback used for generic plugin drops. */
    void setOnPluginDropped(std::function<AestraUI::PluginLoadResult(const std::string&)> cb) { m_onPluginDropped = cb; }
    /** @brief Set the callback used for plugin drops onto a specific unit. */
    void setOnPluginDroppedToUnit(std::function<AestraUI::PluginLoadResult(UnitID, const std::string&)> cb) { m_onPluginDroppedToUnit = cb; }
    /** @brief Set the callback used when an audio sample is dropped onto a unit. */
    /// While a sound drawer is open the app routes typing here first, before global shortcuts and musical typing.
    /// Typing the sound drawer or a pattern rename owns: the app asks here before its global shortcuts (Space plays!).
    bool handleDrawerKey(const AestraUI::NUIKeyEvent& event) { return m_sceneMenu.key(event) || (m_lanes.drawerOpen() && onKeyEvent(event)); }
    /// Sound sets (V81-AR2): the collections a row's drawer can walk, a collection's members, and a unit's choice.
    void setSoundSetProviders(std::function<std::vector<std::string>()> names, std::function<std::vector<std::string>(const std::string&)> members,
                              std::function<void(UnitID, const std::string&)> chosen) { m_lanes.setSoundSetProviders(std::move(names), std::move(members), std::move(chosen)); }
    /// Also handed a MIDI file: its notes go to that unit, or with unit 0 (dropped on the floor) to the one being edited.
    void setOnSampleDroppedToUnit(std::function<void(UnitID, const std::string&)> cb) { m_onSampleDroppedToUnit = cb; }
    /** @brief Open a selected kit folder in the File Browser without creating Arsenal state. */
    /// Browse a folder chose a folder of sounds (@p folder true) or one sound to load into @p unit (ArsenalPanelKit.cpp).
    void setOnLoadIntoUnit(std::function<void(UnitID, const std::string&, bool folder)> cb) { m_onLoadIntoUnit = std::move(cb); }
    /// A short line for the user after an action (a bus created): the app shows it as a toast.
    void setOnNotify(std::function<void(const std::string&)> cb) { m_onNotify = std::move(cb); }
    /** @brief Set the callback fired when unit selection changes. */
    void setOnSelectedUnitChanged(std::function<void(UnitID)> cb) { m_onSelectedUnitChanged = std::move(cb); }

    /** @brief Fired while the user clicks/drags the progress header to cue the playhead (#831). */
    /// True when positions are pattern beats before the first Play too (PlaybackContextController::onPatternClock).
    void setPatternClock(std::function<bool()> on) { m_onPatternClock = std::move(on); }
    void setOnPositionScrubbed(std::function<void(double beat, bool active)> cb) {
        m_onPositionScrubbed = std::move(cb);
    }
    /** @brief Set the callback used to activate playback before editing. */
    void setOnRequestPlaybackActivation(std::function<void()> cb) { m_onRequestPlaybackActivation = std::move(cb); }
    /** @brief Set the callback fired when the active pattern is edited. */
    void setOnPatternEdited(std::function<void(PatternID)> cb) { m_onPatternEdited = std::move(cb); }
    /** @brief Set the callback fired when the active pattern changes. */
    /// Set the callback fired by the header's "Place in timeline" button (the pattern to place).
    void setOnPlaceInTimeline(std::function<void(PatternID)> cb) { m_onPlaceInTimeline = std::move(cb); }
    void setOnActivePatternChanged(std::function<void(PatternID)> cb) { m_onActivePatternChanged = std::move(cb); }
    /** @brief Get the currently selected unit identifier. */
    UnitID getSelectedUnitId() const;

    void setOnPreferredHeightChanged(std::function<void(float)> callback) {
        m_onPreferredHeightChanged = std::move(callback);
    }

private:
    std::shared_ptr<TrackManager> m_trackManager;
    
    // Container for the scrollable list of units
    std::shared_ptr<AestraUI::NUIComponent> m_listContainer;
    std::vector<std::shared_ptr<AestraUI::UnitRow>> m_unitRows;
    Aestra::ArsenalKitCard m_kitCard; ///< the empty state (FD-27 point 6)
    Aestra::Audio::UnitGroup m_dropGroup{Aestra::Audio::UnitGroup::Unknown}; ///< the group under a dragged row (groupAtY)
    size_t m_lastRowCount{0}; ///< rows at the last refresh: more now means a unit was added, so scroll to it
    Aestra::ArsenalRowLanes m_lanes; ///< which rows are open into step lanes (FD-27 point 4)
    Aestra::ArsenalSceneStrip m_scenes; ///< pattern chips under the command header (FD-27 point 1)
    AestraUI::NUIRect m_sceneRect{};
    Aestra::ArsenalSceneMenu m_sceneMenu; ///< right-click a pattern: Rename, Duplicate, Delete (V82-AR1, FD-52)
    void showSceneMenu(uint64_t patternId, const AestraUI::NUIPoint& at); ///< ArsenalPanelScenes.cpp
    void sceneMenuChanged(uint64_t active, const std::vector<uint64_t>& selected); ///< ArsenalPanelScenes.cpp
    void reconcilePatterns();                                              ///< ArsenalPanelScenes.cpp: after undo/redo, a vanished active pattern and a stale browser
    size_t m_patternSignature{0};                                          ///< ids + names the browser was last refreshed for
    Aestra::ArsenalRackLayout m_rack; ///< groups, headers and row positions (one answer for layout, scroll and drop)
    
    // Header controls
    std::shared_ptr<AestraUI::NUIButton> m_addUnitBtn;
    
    // Color picker popup
    
    // Drag-drop state
    bool m_isDragging = false;
    UnitID m_draggedUnitId = 0;
    int m_dropTargetIndex = -1;
    float m_dropLineY = 0.0f; ///< the insert line under a dragged row, from the rack's top
    Aestra::ArsenalArrivals m_arrivals; ///< rows loading a sound or just given one
    
    double m_drawnPosition = -1.0; ///< followTransport: where the playhead was, and whether it was playing
    bool m_drawnPlaying = false;

    // Layout & Scrolling
    float m_scrollY = 0.0f;
    float m_targetScrollY = 0.0f;
    float m_gridScrollX = 0.0f; // Shared horizontal step-grid scroll (header + all rows)
    float m_gridScrollTarget = 0.0f; ///< where the offset is gliding to
    float m_gridBarGrab = -1.0f;     ///< the scroll bar is held this far into its thumb; under 0, not held
    int m_gridBarEnd = 0;            ///< which part is held: -1 its left end, 1 its right end (both zoom), 0 its middle
    float m_gridBarFromX = 0.0f, m_gridBarFromWidth = 1.0f, m_gridBarFromBars = 1.0f; ///< where an end was picked up
    bool m_gridBarHover = false;
    bool m_gridFollowSuspended = false; // User scrolled away while playing; stop chasing them
    // A sample held over open Arsenal floor: the row it would make
    bool m_dragPreviewActive = false;
    std::string m_dragPreviewName;
    static constexpr float kZoomOpening = 0.0f, kZoomFit = -1.0f;
    float m_zoomBars = kZoomOpening; ///< the bars the user asked for; opening = a size you can press, fit = all of them
    float m_shownBars = 0.0f;        ///< on screen now, on its way there; 0 before the first layout
    float m_zoomAnchorX = 0.0f, m_zoomAnchorBeat = 0.0f; ///< the place in the pattern that stays put while the zoom moves
    int m_stepCount = 16; // Default step count
    void layoutUnits();
    void revealRowsFrom(size_t firstNewRow); // Scroll just far enough that the added row is in the viewport
    void scrollGridBy(float deltaPx); ///< from the wheel: moves the target, the grid glides after it
    float computeGridMaxScrollX() const;
    ArsenalGridScroll::Loop gridLoop() const;
    float gridStepWidth() const; // One step's width in the grid at the bars on screen now
    float zoomTarget() const;
    void zoomGrid(float bars, float anchorX, bool atOnce = false); ///< @p anchorX: px into the pads that stays put
    void rememberZoom();
    bool handleZoom(const AestraUI::NUIMouseEvent& event); ///< its buttons, and Ctrl with the wheel over the pads
    void layoutZoom(float panelWidth);
    float gridBarRoom() const; ///< what the bar's lane adds between the ruler and the rows
    float rackTopY() const { return m_progressHeaderRect.bottom() + 8.0f + gridBarRoom(); } ///< where the first group starts, unscrolled
    void placeGrid(float offset); ///< now, ruler and rows together
    void glideGrid(double dt);
    AestraUI::NUIRect gridBarRect() const;
    void drawGridBar(AestraUI::NUIRenderer& renderer);
    bool handleGridBar(const AestraUI::NUIMouseEvent& event);
    void followGridPlayhead(); // Keep the playing bar in view unless the user scrolled away
    
    // Pattern Progress Visualization
    static constexpr float COMMAND_HEADER_HEIGHT = 52.0f;
    static constexpr float PROGRESS_HEADER_HEIGHT = 34.0f;
    void drawProgressHeader(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& bounds);
    void drawCommandHeader(AestraUI::NUIRenderer& renderer);
    int calculateCurrentStep(); // Calculate step from TrackManager clock

    // Progress-header scrubbing helpers (#831).
    double headerLengthBeats() const;
    std::pair<float, float> gridSpan() const; ///< the pads' left edge and width, from the rows
    double calculatePlayheadBeat(); ///< pattern-local playhead beat; -1 when none applies (see ArsenalPlayhead.h)
    int computeLoopStepCount() const; // Steps spanning the full active-pattern loop (4/beat)
    int beatsPerBar() const; // Time-signature numerator from the timeline clock
    void adjustPatternBars(int deltaBars);
    void adjustPatternSteps(int deltaBars);
    void createUnitOfType(UnitType type, const std::string& nameOverride = {});
    void openKitPicker();                              ///< Browse a folder: Aestra's picker, saying which sampler it loads into
    void loadKitFromFolder(const std::string& picked); ///< the picker's answer: a folder or one sound, into a sampler (asks before replacing)
    Aestra::KitFolderLoad::Target kitTarget() const;   ///< which sampler Browse a folder loads into now
    Aestra::PendingFileDialog m_kitPicker; ///< "Choose a folder" runs off the UI thread, so the app never stops responding

    // Pattern Management (driven by Pattern Browser)
    PatternID m_activePatternID{}; // The pattern being edited
    class PatternBrowserPanel* m_patternBrowser = nullptr; // For refresh
    void ensureDefaultPattern(); // Auto-create Pattern 1 if needed
    void ensureDefaultUnit();    // Sampler 1 when the rack is empty (needs m_trackManager)
    
    // Copy/paste clipboard
    struct PatternClipboard {
        std::vector<MidiNote> notes;
        UnitID sourceUnitId;
    };
    std::optional<PatternClipboard> m_clipboard;
    UnitID m_unitSelectionAnchor = 0;
    uint64_t m_patternSelectionAnchor = 0;
    enum class SelectionKind { None, Units, Patterns };
    ConfirmDialogRequest m_onConfirmDelete;
    ConfirmDialogRequest m_onConfirmPaste;
    void replaceUnitNotes(PatternID patternId, UnitID unitId, const std::vector<MidiNote>& notes);

    // Selection System: the model owns what is selected; rows and scenes only mirror it.
    SelectionModel m_localSelection;
    SelectionModel* m_selectionModel{&m_localSelection};
    Subscription m_selectionSub;
    UnitID m_notifiedUnit{0};
    void onSelectionChanged(const SelectionChange& change);
    bool ownsSelectionSurface(SelectionSurface surface) const;
    const std::vector<uint64_t>& selectedUnitIds() const;
    const std::vector<uint64_t>& selectedPatternIds() const;
    UnitID primaryUnit() const;
    UnitID stepOwner() const;
    UnitID editingUnitId() const;
    std::vector<int> selectedSteps(UnitID unitId) const;
    SelectionKind selectionKind() const;
    void selectUnits(const std::vector<uint64_t>& ids, Reason reason);
    void selectPatterns(const std::vector<uint64_t>& ids, Reason reason);
    void recordStepSelection(UnitID unitId, const std::vector<int>& steps);
    void pruneSelection();
    void syncFromSelection();
    std::vector<UnitID> selectionContextUnits() const;
    static uint64_t stepSelectionId(UnitID unitId, int step);
    static bool decodeStepSelectionId(uint64_t id, UnitID& unitId, int& step);

    /// Copy the selected units, or only @p clicked when it is not one of them. One undo step; the copies are selected.
    void duplicateUnits(UnitID clicked, bool withNotes = false);
    void showControlHints(const ::AestraUI::NUIMouseEvent& event); ///< ArsenalPanelScenes.cpp
    /// Ctrl+D: the selected steps when a row has some, else the selected units.
    bool duplicateSelection(const ::AestraUI::NUIKeyEvent& event);
    bool removeSelectedUnit();
    bool removeSelectedUnits();
    bool removeSelectedPatterns();
    bool confirmDeleteSelection();
    bool beginRenameSelectedPattern();
    void handleUnitSelection(UnitID unitId, AestraUI::NUIModifiers modifiers);
    void handlePatternSelection(uint64_t patternId, AestraUI::NUIModifiers modifiers);
    void syncRowSelection();

    void removeUnitNotes(UnitID unitId);
    
    // Drag-drop callbacks
    void onUnitDragStart(UnitID unitId);
    void onUnitDrop(UnitID unitId, int dropIndex);
    
    
    std::function<void(UnitID)> m_onRequestEditor;
    std::function<void(PatternID, UnitID)> m_onRequestPatternEditor;
    std::function<void(UnitID)> m_onRequestLoadSample;
    std::function<void(UnitID)> m_onStepGestureEnd;
    std::function<void(UnitID)> m_onRestartPlugin;
    std::function<void(UnitID)> m_onUnitAdded;
    float m_bottomInset = 0.0f;
    AestraUI::NUIRect m_keepClear{};
    void scrollUnitIntoView(UnitID id);
    float maxScrollY() const; // how far the list can scroll: the one limit for the wheel and the per-frame clamp
    std::function<void(UnitID)> m_onRequestSampleEditor;
    std::function<AestraUI::PluginLoadResult(const std::string&)> m_onPluginDropped;
    std::function<AestraUI::PluginLoadResult(UnitID, const std::string&)> m_onPluginDroppedToUnit;
    std::function<void(const std::string&)> m_onNotify;
    std::function<void(UnitID, const std::string&)> m_onSampleDroppedToUnit;
    AestraUI::DropResult dropMidiFile(const AestraUI::DragData& data) {
        AestraUI::DropResult result;
        result.accepted = m_onSampleDroppedToUnit && !data.filePath.empty();
        if (result.accepted) m_onSampleDroppedToUnit(0, data.filePath);
        return result;
    }
    std::function<void(UnitID, const std::string&, bool)> m_onLoadIntoUnit;
    std::function<void(UnitID)> m_onSelectedUnitChanged;
    std::function<void(double beat, bool active)> m_onPositionScrubbed;
    std::function<bool()> m_onPatternClock;
    std::shared_ptr<AestraUI::PianoRollRuler> m_ruler; ///< the bar ruler the piano roll uses (numbers, ticks, playhead marker, scrub)
    std::function<void(float)> m_onPreferredHeightChanged;
    std::function<void()> m_onRequestPlaybackActivation;
    std::function<void(PatternID)> m_onPatternEdited;
    std::function<void(PatternID)> m_onActivePatternChanged;
    std::function<void(PatternID)> m_onPlaceInTimeline;
    bool m_dropTargetRegistered = false;
    AestraUI::NUIRect m_addUnitButtonRect{};
    AestraUI::NUIRect m_zoomRect{}, m_zoomOutRect{}, m_zoomTextRect{}, m_zoomInRect{}, m_zoomFitRect{};
    int m_zoomHover = -1; ///< 0 minus, 1 plus, 2 Fit
    AestraUI::NUIRect m_commandHeaderRect{};
    AestraUI::NUIRect m_progressHeaderRect{};
    AestraUI::NUIRect m_listViewportRect{}; // Visible area for unit rows (scroll clip + hit-test)
    std::shared_ptr<AestraUI::NUIContextMenu> m_addSoundMenu; ///< "+ Add a sound": what kind
    AestraUI::NUIRect m_barsDecrementRect{};
    AestraUI::NUIRect m_barsValueRect{};
    AestraUI::NUIRect m_barsIncrementRect{};
    AestraUI::NUIRect m_stepsDecrementRect{};
    AestraUI::NUIRect m_stepsValueRect{};
    AestraUI::NUIRect m_stepsIncrementRect{};
};

} // namespace Audio
} // namespace Aestra
