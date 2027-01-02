// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "ClipJobUi.h"

#include "ClipInstance.h"
#include "Commands/CompStateCommand.h"
#include "Commands/DeleteSilenceCommand.h"
#include "Commands/PasteTimeCommand.h"
#include "Commands/TimeRangeCommand.h"
#include "MixerPanel.h"
#include "PianoRollPanel.h"
#include "PlaylistModel.h"
#include "TrackManager.h"
#include "TrackUIComponent.h"
// Sequencer panel include removed (replaced by Arsenal)
#include "../AestraUI/Graphics/OpenGL/NUIRenderCache.h"
#include "MusicHelpers.h"
#include "NUIButton.h"
#include "NUIComponent.h"
#include "NUISlidingIndicator.h"
#include "NUIContextMenu.h"
#include "NUIDragDrop.h"
#include "NUIDropdown.h" // Full type for shared_ptr usage
#include "NUIIcon.h"
#include "NUIScrollbar.h"
#include "TimelineMinimapBar.h"
#include "TimelineMinimapModel.h"
#include "TimelineSummaryCache.h"
#include "TimelineInteractionPolicy.h"
#include "TimelineFold.h"
#include "TimelineMarquee.h"
#include "../Core/SelectionId.h"
#include "../Core/SelectionModel.h"
#include "../AestraUI/Widgets/InlineRename.h"
#include "../AestraUI/Widgets/SpanTool.h"
#include "TrackManagerUILayout.h"
#include "TrackManagerUIMath.h"
#include "WaveformCache.h"

#include <chrono>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include "Events/Connection.h"
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace AestraUI {
class NUIPlatformBridge;
class NUITextInput;
}

namespace Aestra {
namespace Audio {
class ImportMidiPatternsCommand;

/**
 * @brief Tool modes for playlist editing
 */
enum class PlaylistTool {
    Select,      // Default - select/move clips
    Split,       // Blade tool - click to split clips
    MultiSelect, // Rectangle selection for multiple clips
    Paint,       // Paint tool - left-click to stamp clipboard clip
    Loop,        // Loop region tool
    Draw,        // Draw automation/MIDI
    Erase,       // Erase clips/notes
    Mute,        // Click to mute clips
    Slip,        // Move the sound inside a clip; the clip stays
    Stretch,     // Drag a clip's end: longer or shorter, same audio
    Brush        // Hold and drag: copies end to end
};

/**
 * @brief UI wrapper for TrackManager
 *
 * Provides visual track management interface with:
 * - Track layout and scrolling
 * - Add/remove track functionality
 * - Visual timeline integration
 * - Drag-and-drop support for files and clips
 */
class TrackManagerUI : public ::AestraUI::NUIComponent, public ::AestraUI::IDropTarget {
public:
    /**
     * @brief Skip drawing while an opaque panel fully covers the timeline (SPEC 3 §4).
     *
     * State work in onRender (lazy track refresh, solo propagation) still runs; only the
     * drawing, which nobody can see, is skipped. Measured: the timeline under an open piano
     * roll cost 5-7 ms of CPU plus its GPU fill every frame.
     */
    void setRenderOccluded(bool occluded) { m_renderOccluded = occluded; }
    TrackManagerUI(std::shared_ptr<TrackManager> trackManager);
    ~TrackManagerUI() override;
    void onThemeChanged(const ::AestraUI::NUIThemeProperties& theme) override {
        invalidateAllCaches();
        ::AestraUI::NUIComponent::onThemeChanged(theme);
    }

    void setPlatformWindow(::AestraUI::NUIPlatformBridge* window);
    ::AestraUI::NUIPlatformBridge* getPlatformWindow() const { return m_window; }

    std::shared_ptr<TrackManager> getTrackManager() const { return m_trackManager; }

    // Track Management
    void addTrack(const std::string& name = "");
    /** @brief The toolbar's controls as laid out (tests): the eight tools, Keep pitch, snap, follow, menu, Fit song, + Track. Empty = not in the row. */
    std::array<AestraUI::NUIRect, 14> toolbarControls() const;
    void refreshTracks();
    /// Full row rebuilds so far (#673/#994: the log shows how often the timeline rebuilds every row).
    uint64_t refreshCount() const { return m_refreshCount; }
    void invalidateAllCaches();

    void invalidateCache(); // Keep for compatibility
    void buildAllWaveformCaches();

    // Solo coordination (refreshes the additive Playlist solo set)
    void onTrackSoloToggled(TrackUIComponent* soloedTrack);

    void onClipDeleted(TrackUIComponent* trackComp, ClipInstanceID clipId, const ::AestraUI::NUIPoint& rippleCenter);

    // Clip splitting (split tool)
    void onSplitRequested(TrackUIComponent* trackComp, ClipInstanceID clipId, double splitBeat);

    // Clipboard & Paint Tool
    void copySelectedClip();
    void pasteClipboardAtCursor(); // Paste at playhead
    void pasteClipToRight();       // Paste at end of selected clip, select new clip (no key: Ctrl+D is Duplicate everywhere)
    void onPaintClip(TrackUIComponent* trackComp, double beat);
    const Audio::ClipInstance& getClipboardClip() const { return m_clipboardClip; }
    bool hasClipboardClip() const { return m_clipboardClip.id.isValid(); }

    // Playlist View
    void togglePlaylist() {
        if (m_onTogglePlaylist)
            m_onTogglePlaylist();
    }
    void setPlaylistVisible(bool visible);
    bool isPlaylistVisible() const { return m_playlistVisible; }

    // === TOOL SELECTION ===
    void setCurrentTool(PlaylistTool tool);
    void setActiveTool(PlaylistTool tool) { setCurrentTool(tool); } // Alias
    PlaylistTool getCurrentTool() const { return m_currentTool; }
    PlaylistTool getActiveTool() const { return m_currentTool; } // Alias
    /// Whether this clip is muted (silent on playback, drawn greyed).
    bool isClipMuted(ClipInstanceID clipId) const;
    /// Mute or unmute one clip as one undo step. @p target absent = flip it. Returns the state it is in afterwards.
    bool toggleClipMute(ClipInstanceID clipId, std::optional<bool> target = std::nullopt);
    bool isRubberShown() const { return m_rubberHeld || m_rubberShown > 0.0; }
    /// What Draw and Brush put down: the last clip touched or copied, and before that the pattern open in the Arsenal
    /// (the one "Place in timeline" places), so the pencil draws from its first click. Its id is invalid with neither.
    Audio::ClipInstance paintSource() const;
    bool canPaintClip() const { return paintSource().id.isValid(); }
    /// The pattern open in the Arsenal, asked for when nothing has been touched yet.
    void setOpenPatternReader(std::function<PatternID()> reader) { m_openPattern = std::move(reader); }

    // === VIEW MODES ===
    /// Automation shows every lane's automation row; Clips hides them all (V82-T1: rows of their own now, so
    /// this no longer dims every track's clips). Per lane: showAutomationLane / hideAutomationLane.
    void setPlaylistMode(PlaylistMode mode);
    PlaylistMode getPlaylistMode() const { return m_playlistMode; }

    // V82-T1 (FD-50 board 8): one automation row under a track's lane, opened by "Automate Volume/Pan", hidden by
    // its ×. Session-local, like lane collapse. @p deferred rebuilds the rows on the next paint, for requests that
    // come from inside a row (its own handler must not destroy it). TrackManagerUIAutomation.cpp.
    void showAutomationLane(PlaylistLaneID laneId, const AutomationRef& target, bool deferred = false);
    void hideAutomationLane(PlaylistLaneID laneId, bool deferred = false);
    bool isAutomationLaneShown(PlaylistLaneID laneId) const;
    /// The curve the lane's automation edits: the last one chosen, Volume until one is.
    AutomationRef automationLaneTarget(PlaylistLaneID laneId) const;
    /// "Automate Volume": the first sound of the track's patterns, or the track itself (AutomationPlaces.h).
    void automate(PlaylistLaneID laneId, AutomationTarget target);
    AutomationRef firstAutomationTarget(PlaylistLaneID laneId, AutomationTarget target) const;
    /// One of a track's places, or all of them through a bus. Makes the channel or bus it needs, and says so.
    void automatePlace(PlaylistLaneID laneId, const AutomationPlace& place, AutomationTarget target, bool all);

    // Pattern Playback Mode (Arsenal) - Hides playhead/playline
    void setPatternMode(bool enabled);
    bool isPatternMode() const { return m_patternMode; }

    // Cursor visibility callback (for custom cursor support)
    void setOnCursorVisibilityChanged(std::function<void(bool)> callback) { m_onCursorVisibilityChanged = callback; }
    bool isMinimapResizeCursorActive() const;
    /** @brief True while the timeline wants its trim-edge glyph (the white left-right arrow) drawn at the pointer. */
    bool isTrimCursorShown() const;
    bool isCustomCursorActive() const; // Returns true if any tool/resize cursor is active

    // --- Track heights (TrackManagerUIView.cpp) ---
    static constexpr float kMinTrackHeight = 30.0f;
    static constexpr float kDefaultTrackHeight = 46.0f; ///< m_trackHeight's starting value
    static constexpr float kMaxTrackHeight = 320.0f;
    /// Every row's height, top to bottom.
    TimelineRowHeights rowHeights() const;
    /// Set one row's height (clamped); the others keep theirs.
    void setRowHeight(PlaylistLaneID laneId, float height);
    /// Scale every row (vertical zoom): the shared height and each resized row together.
    void zoomTrackHeights(float factor);
    /// The shared height and the rows that differ from it, for the project's UI state; and back.
    float defaultTrackHeight() const { return static_cast<float>(m_trackHeight); }
    const std::unordered_map<std::string, float>& rowHeightOverrides() const { return m_rowHeightOverrides; }
    void restoreTrackHeights(float defaultHeight, const std::unordered_map<std::string, float>& overrides);
    /** @brief True while the timeline ruler row is the interaction (playhead
     *  scrub, loop markers, ruler selection) — grab-hand cursor territory. */
    bool isRulerPointerActive() const;
    /** @brief Latest pointer position the window saw, including moves a popup
     *  consumed before they reached the timeline. Hover cursor claims are only
     *  honoured while it matches the timeline's own last-seen position. */
    void setWindowPointerPosition(float x, float y);
    void onWindowMouseReleased(float x = 0.0f, float y = 0.0f, AestraUI::NUIMouseButton button = AestraUI::NUIMouseButton::Left);
    /** @brief The timeline's cursor glyph (hand, trim, tool), painted by the window last so nothing covers it. */
    void renderCursorOverlay(::AestraUI::NUIRenderer& renderer); // the window saw a left release, which may never have reached the timeline

    // View Toggle Callbacks (v3.1)
    /// The insert button in a track's header: open @p slot, add one (-1), or show the channel in the mixer (-2).
    std::function<void(uint32_t channelId, int slot)> onTrackInsertPressed;
    void setOnToggleMixer(std::function<void()> cb) { m_onToggleMixer = cb; }
    void setOnTogglePianoRoll(std::function<void()> cb) { m_onTogglePianoRoll = cb; }
    void setOnToggleSequencer(std::function<void()> cb) { m_onToggleSequencer = cb; }
    void setOnTogglePlaylist(std::function<void()> cb) { m_onTogglePlaylist = cb; }
    // The second argument is the opened-from clip's song beat, for the editor's song-mode mapping.
    void setOnOpenPatternInPianoRoll(std::function<void(PatternID, double)> cb) {
        m_onOpenPatternInPianoRoll = std::move(cb);
    }
    /// A double-click on empty grid with Select: make a pattern on this lane, at this beat, this many beats long.
    void setOnNewPattern(std::function<void(PlaylistLaneID, double, double)> cb) { m_onNewPattern = std::move(cb); }
    void setOnOpenAudioClipEditor(std::function<void(ClipInstanceID)> cb) {
        m_onOpenAudioClipEditor = std::move(cb);
    }
    /** @brief True while computer-keyboard notes own the letter keys (Caps Lock typing, or the piano roll open: S and O are notes then), so the track keys wait. */
    void setLetterKeysTaken(std::function<bool()> taken) { m_letterKeysTaken = std::move(taken); }
    /** @brief Enter: open the one selected clip in its editor, as its menu row and a double-click do. */
    bool openSelectedClipInEditor();
    /** @brief S / O: solo or arm every selected track, the same toggle and undo step as the header buttons. */
    bool toggleSoloOrArmOfSelectedTracks(bool arm);
    /** @brief V8-W5: the owner renders and replaces the clips, and tells the user if it refuses. */
    void setOnBounceInPlace(std::function<void(const std::vector<ClipInstanceID>&)> cb) {
        m_onBounceInPlace = std::move(cb);
    }
    /** @brief Bounce the selected clips in place (V8-W5). */
    void bounceSelectedClipsInPlace();
    /// FD-106: Denoise and Bounce in Place rows for a clip's right-click menu. Each row is its own progress bar: it
    /// keeps the menu open while its job runs, fills left to right, and the menu closes itself when the job is done.
    void addClipJobMenuItems(::AestraUI::NUIContextMenu& menu, ClipInstanceID clip, bool audio, bool bounceable);
    void setClipJobHooks(ClipJobUiHooks hooks);
    /// A clip job replaced or changed clips: drop the selection and redraw from the model.
    void afterClipJobApplied();
    const ClipJobUiHooks& clipJobHooks() const { return m_clipJobs; }
    /** @brief Delete Silence (founder request 2026-11-07) on the selected audio clips, or on @p fallback when none is selected. */
    void deleteSilenceInSelection(SilenceRipple ripple, ClipInstanceID fallback = ClipInstanceID{});
    /** @brief Adds "Delete Silence" with its ripple choice (This lane is the default) to a clip menu. */
    void addDeleteSilenceMenu(::AestraUI::NUIContextMenu& menu, ClipInstanceID clip);

    // Loop control callback (preset: 0=Off, 1=1Bar, 2=2Bars, 3=4Bars, 4=8Bars, 5=Selection, 6=Project)
    void setOnLoopPresetChanged(std::function<void(int preset)> cb) { m_onLoopPresetChanged = cb; }
    int getLoopPreset() const { return timelineLoopPresetId(m_loopPreset); }

    // Selection made callback - called when ruler selection is finalized (startBeat, endBeat)
    // This should jump playhead to start and set up the loop region
    void setOnSelectionMade(std::function<void(double startBeat, double endBeat)> cb) { m_onSelectionMade = cb; }

    // Loop region update callback - called when loop region needs to change (for Project auto-update)
    void setOnLoopRegionUpdate(std::function<void(double startBeat, double endBeat)> cb) { m_onLoopRegionUpdate = cb; }

    // Audition Mode integration - called when user wants to send track/clip to Audition
    void setOnSendToAudition(std::function<void(uint32_t trackId, const std::string& trackName)> cb) {
        m_onSendToAudition = cb;
    }

    // Destructive-action confirmation, routed to the app's ConfirmationDialog.
    // When unset, destructive actions proceed without confirmation.
    using ConfirmDialogRequest =
        std::function<void(const std::string& title, const std::string& message, const std::string& confirmLabel,
                           std::function<void(bool confirmed)> onResult)>;
    void setOnConfirmDialogRequest(ConfirmDialogRequest cb) { m_onConfirmDialogRequest = std::move(cb); }
    /// "Show in Routing Graph" from a track header's menu; the argument is the track's mixer channel.
    void setOnShowRoutingGraph(std::function<void(uint32_t channelId)> cb) { m_onShowRoutingGraph = std::move(cb); }
    void setOnSendSelectionToAudition(std::function<void(double startBeat, double endBeat)> cb) {
        m_onSendSelectionToAudition = cb;
    }
    /// Whether loops dropped on the timeline take the song's tempo (the preview's Follow tempo button).
    void setLoopsFollowTempo(bool follow) { m_loopsFollowTempo = follow; m_draggedLoopPath.clear(); }
    /// Reads the tempo a sound file states, 0 for none. Without it no loop follows the song.
    void setLoopTempoReader(std::function<double(const std::string&)> reader) { m_loopTempoOf = std::move(reader); }
    PlaylistLaneID firstFoldedEmptyLane() const; // the lane a drop on the folded row fills
    /// The file as a loop that would follow the tempo; nothing when it is not a loop or the button is off.
    std::optional<Aestra::Audio::TempoFollow::Loop> followingLoop(const std::string& path, double seconds) const;
    void setOnClipLibraryChanged(std::function<void()> cb) { m_onClipLibraryChanged = std::move(cb); }

    /** @brief Signal emitted when the audio graph needs rebuilding (e.g., after plugin insert/remove). */
    Aestra::Events::Signal<void> graphDirty;

    /// The one selection model (Selection System Spec 2.1). Null restores the timeline's own model.
    void setSelectionModel(Aestra::SelectionModel* model);
    /// Spec slice 4: push the lanes' selected automation points when they changed since the last push (every update;
    /// public for tests). Another surface's selection clears them.
    void syncAutomationSelection();
    static uint64_t automationPointSelectionKey(const PlaylistLaneID& laneId, int curve, double beat);

    // === MULTI-SELECTION ===
    void selectTrack(TrackUIComponent* track, bool addToSelection = false);
    void selectTrack(TrackUIComponent* track, TrackSelectionIntent intent);
    /// A click on a track's header. With Shift it takes every row from the last one clicked to this one, as in a file
    /// manager (owner, 22 Dec 2026); Ctrl still picks one at a time.
    void clickTrack(TrackUIComponent* track, TrackSelectionIntent intent);
    void deselectTrack(TrackUIComponent* track);
    void selectAllTracks();
    void clearSelection();
    const std::unordered_set<TrackUIComponent*>& getSelectedTracks() const { return m_selectedTracks; }
    bool isTrackSelected(TrackUIComponent* track) const;

    // Context Menu Helpers (v4.0)
    /// Open the lane context menu. Only ever opened from a lane's header — the
    /// grid does not activate lane actions (owner direction 2026-09-19).
    /// @param target Lane the menu acts on, named explicitly so the menu does
    ///        not depend on selection having already landed. Null falls back to
    ///        the current selection.
    void openTrackContextMenu(const ::AestraUI::NUIPoint& position, std::function<void()> onSendToAudition,
                              TrackUIComponent* target = nullptr);
    void deleteLane(PlaylistLaneID laneId);
    /// Delete the row's whole track (lanes, track, its own channel), asking first when it holds clips; one undo step.
    void deleteTrack(PlaylistLaneID rowLane);
    /// Delete every selected track the same way, as one undo step with one question. False when none is selected.
    bool deleteSelectedTracks();
    /// One lane for each selected track, top to bottom (a track with several lanes counts once).
    /// The palette at the foot of a track's menu; on one of several selected tracks it colours them all.
    void addTrackColors(AestraUI::NUIContextMenu& menu, PlaylistLaneID laneId);
    std::vector<PlaylistLaneID> selectedTrackRows() const;
    /// Rename the track on @p row in place (header double-click, or "Rename Track" in its menu); one undo step.
    void beginTrackRename(TrackUIComponent* row);
    bool isRenamingTrack() const { return m_trackRename.active(); }

    // Snap-to-Grid control
    // Choke point: propagates to every row so trim/resize honors the same
    // master switch as move/drag.
    void setSnapEnabled(bool enabled) {
        if (m_snapEnabled == enabled) return;
        m_snapEnabled = enabled;
        for (auto& track : m_trackUIComponents) {
            if (track) track->setSnapEnabled(enabled);
        }
        invalidateCache();
    }
    bool isSnapEnabled() const { return m_snapEnabled; }
    void setSnapDivision(int division) { m_snapDivision = division; } // 1=bar, 4=beat, 16=16th
    int getSnapDivision() const { return m_snapDivision; }

    // Follow Playhead
    enum class FollowMode {
        Page,      // Jump to next page when playhead reaches edge
        Continuous // Smooth scrolling keeping playhead centered
    };

    // Follow-playhead (SPEC 3 §3.1). setFollowPlayhead / setFollowMode are the USER's choice
    // (the toolbar toggle and the right-click mode menu) and notify the app so it can persist
    // them. Focus changes never touch that choice; they only suspend following. They used to
    // force it on at every Timeline entry and at startup, so turning it off never stuck.
    void setFollowPlayhead(bool enabled) {
        if (m_followPlayhead == enabled) return;
        m_followPlayhead = enabled;
        notifyFollowPreference();
    }
    bool isFollowPlayhead() const { return m_followPlayhead; }
    /// Arsenal/Audition focus freezes timeline scrolling without changing the user's choice.
    void setFollowSuspended(bool suspended) { m_followSuspended = suspended; }
    bool isFollowSuspended() const { return m_followSuspended; }
    /// What actually drives the viewport: the user's choice, unless focus has suspended it.
    bool isFollowActive() const { return m_followPlayhead && !m_followSuspended; }
    /// Apply a stored preference (startup) without echoing it back to the store.
    void applyFollowPreference(bool enabled, FollowMode mode) {
        m_followPlayhead = enabled;
        m_followMode = mode;
    }
    void setOnFollowPreferenceChanged(std::function<void(bool enabled, FollowMode mode)> callback) {
        m_onFollowPreferenceChanged = std::move(callback);
    }

    void setFollowMode(FollowMode mode) {
        if (m_followMode == mode) return;
        m_followMode = mode;
        notifyFollowPreference();
    }
    FollowMode getFollowMode() const { return m_followMode; }

    // New Snap System
    void setSnapSetting(::AestraUI::SnapGrid snap);
    ::AestraUI::SnapGrid getSnapSetting() const { return m_snapSetting; }

    // === CLIP MANIPULATION ===
    void splitSelectedClipAtPlayhead(); // Split clip at current playhead position
    // copySelectedClip moved to line 85
    void cutSelectedClip(); // Cut selected clip (copy + delete)
    // pasteClip replaced by pasteClipboardAtCursor
    // stampClipAtCursor replaced by onPaintClip
    void duplicateSelectedClip();                 // Duplicate selected clip immediately after
    void deleteSelectedClip();                    // Delete selected clip
    // Prompt 1 B/H: Delete/Escape for automation points and selected
    // automation clips, over the automation rows. Checked after the clip and
    // marker branches in onKeyEvent, so their behaviour is unchanged.
    bool deleteSelectedAutomation();
    bool clearSelectedAutomationPointSelection();
    TrackUIComponent* getSelectedTrackUI() const; // Get currently selected track UI

    // Instant clip dragging
    void startInstantClipDrag(TrackUIComponent* trackComp, ClipInstanceID clipId, const ::AestraUI::NUIPoint& clickPos);
    void updateInstantClipDrag(const ::AestraUI::NUIPoint& currentPos);
    // releasePos (optional): pointer position at release; release in empty grid space below
    // the last track creates a new track and moves the dragged clip there.
    void finishInstantClipDrag(const ::AestraUI::NUIPoint* releasePos = nullptr);
    bool moveDraggedClipToNewTrack(); // create a track + move the dragged clip there, one undo step
    void cancelInstantClipDrag();
    bool isInstantClipDragActive() const { return m_isDraggingClipInstant; }
    /** @brief Apply an intent to a batch of clips and push the set to rows (#848). */
    void selectClips(const std::vector<ClipInstanceID>& clipIds, TrackSelectionIntent intent);
    void pickClip(ClipInstanceID clipId); ///< the only selected clip, at once, and the one the pencil places
    const TimelineClipSelection& clipSelection() const { return m_clipSelection; }
    /** @brief A press on a clip that belongs to a multi-selection keeps the selection, so it can be dragged as a
     *  group; a click that did not drag collapses the selection to that clip. Called on release. */
    void resolvePendingGroupClick(ClipInstanceID clickedClip);
    /** @brief Move every selected clip by @p beats and @p laneDelta lanes as ONE undo step (arrow-key nudge).
     *  The block is clamped as a whole: it never crosses beat 0 or the first/last lane. */
    bool nudgeSelectedClips(double beats, int laneDelta);
    bool clampInstantClipDragPosition(::AestraUI::NUIPoint& position) const;
    bool placeFileOnTimeline(const std::string& filePath, const std::string& displayName = "");
    /// A clip a button has placed: scrolled to when it is out of view, and lit for a moment.
    void showPlacedClip(PlaylistLaneID lane, double startBeat, double durationBeats);

    // === IDropTarget Interface ===
    ::AestraUI::DropFeedback onDragEnter(const ::AestraUI::DragData& data,
                                         const ::AestraUI::NUIPoint& position) override;
    ::AestraUI::DropFeedback onDragOver(const ::AestraUI::DragData& data,
                                        const ::AestraUI::NUIPoint& position) override;
    void onDragLeave() override;
    ::AestraUI::DropResult onDrop(const ::AestraUI::DragData& data, const ::AestraUI::NUIPoint& position) override;
    std::optional<::AestraUI::DropResult> onDropAnother(const ::AestraUI::DragData& data, const ::AestraUI::NUIPoint& position, int index) override;
    ::AestraUI::DropResult placeDrop(const ::AestraUI::DragData& data, const ::AestraUI::NUIPoint& position);
    ::AestraUI::NUIRect getDropBounds() const override { return getBounds(); }
    bool drawsLandingPreview() const override { return true; }
    /// An Aestra project dropped anywhere on the timeline: open it.
    void setOnProjectDropped(std::function<void(const std::string&)> cb) { m_onProjectDropped = std::move(cb); }
    /// A MIDI file dropped on display row @p row at @p beat: the app reads it and gives its patterns to
    /// placeImportedPatterns(). False when the file made nothing (the app has said why).
    void setOnMidiDropped(std::function<bool(const std::string& path, int row, double beat)> cb) { m_onMidiDropped = std::move(cb); }
    /// Make the import's patterns and put each on a track, the first on @p row, as ONE undo step. A file with several
    /// parts takes the empty tracks below, and new ones when there are none, so it never covers a clip further down.
    bool placeImportedPatterns(const std::shared_ptr<ImportMidiPatternsCommand>& import, int row, double beat);
    /// A dropped file that turned out not to load, with what to tell the producer.
    void setOnImportFailed(std::function<void(const std::string&)> cb) { m_onImportFailed = std::move(cb); }

    // Loop markers (Visual feedback)
    void setLoopRegion(double startBeat, double endBeat, bool enabled);
    /// What a ruler drag over [startBeat, endBeat) does: loop that range (Selection preset).
    void selectLoopRange(double startBeat, double endBeat);
    /// What a ruler click without a drag does: clear the range and turn the loop off.
    void clearLoopRange();
    /// The loop of the project just opened (or the default, the whole song), replacing the last project's.
    void restoreLoop(int preset, double startBeat, double endBeat);
    /// The Project preset: keeps the loop on the whole song as it grows and shrinks.
    void followSongWithLoop();
    bool isLoopEnabled() const { return m_loopEnabled; }
    double getLoopStartBeat() const { return m_loopStartBeat; }
    double getLoopEndBeat() const { return m_loopEndBeat; }

    // === Song markers (v0.8.3 essentials: markers and song sections) ===
    // The model, its undo steps and the project-file section landed in slice 1
    // (#1337). This is the ruler: a marker is a chip on the ruler with its name on
    // it, a click jumps the playhead to it, a drag moves it (one undo step), and
    // M adds one at the playhead.
    /// Add a marker at the playhead and select it. Returns the new id, 0 when the model refused.
    uint64_t addMarkerAtPlayhead();
    uint64_t markerIdAtBeat(double beat, uint64_t ignoreId) const; // 0 when no other marker sits there
    /// Put the playhead on a marker and select it. False when the id is unknown.
    bool seekToMarker(uint64_t id);
    /// Select a marker (0 clears). The selected marker is what Delete and the rename box act on.
    void selectMarker(uint64_t id);
    uint64_t selectedMarkerId() const { return m_selectedMarkerId; }
    /// The marker's chip in component-local coordinates; empty when the marker is not drawn.
    ::AestraUI::NUIRect markerChipRect(uint64_t id) const;
    /// The marker whose chip covers `localX` in the ruler row, or 0. Pure hit-test.
    uint64_t markerAtX(float localX) const;
    /// The inline rename box over the chip. Commit is one undoable step.
    void beginMarkerRename(uint64_t id);
    void finishMarkerRename(bool commit);
    bool isRenamingMarker() const { return static_cast<bool>(m_markerRenameInput); }

    bool onMouseEvent(const ::AestraUI::NUIMouseEvent& event) override;
    bool onKeyEvent(const ::AestraUI::NUIKeyEvent& event) override;

    // Selection query for looping
    std::pair<double, double> getSelectionBeatRange() const;
    /// Whether the overview shows a highlight; it must agree with hasRulerSelection().
    /// What the overview shows as selected: exactly what the grid does, asked for each time so it cannot be left behind.
    ::AestraUI::TimelineRange minimapSelection() const;
    bool minimapShowsSelection() const { return minimapSelection().isValid(); }
    bool isContextMenuOpen() const { return m_activeContextMenu && m_activeContextMenu->isVisible(); }
    void closeContextMenu() { if (m_activeContextMenu) m_activeContextMenu->hide(); }

    /**
     * @brief A left press on empty grid in the Select tool (SPEC 3 §1.2): the default marquee.
     *
     * A plain press is the selection exit: it clears the clip selection and the ruler zone. With
     * Shift/Ctrl the press keeps them, so the band adds or toggles. Either way a marquee starts;
     * a release that never travelled is a click and selects nothing (marqueeReleasePlan).
     * @return True if the press started a marquee (the Select tool, left button, none active).
     */
    bool beginGridMarquee(const ::AestraUI::NUIMouseEvent& event);
    /**
     * @brief A drag that began in a clip's body, under its header: it highlights the grid and moves nothing (owner,
     * 7 Nov 2026: body = time, header = move, edges = trim).
     * @return False when the tool in hand is not Select; the drag is then the clip's.
     */
    bool beginHighlightInClip(const ::AestraUI::NUIPoint& press, const ::AestraUI::NUIMouseEvent& event);
    /** @brief Drop the ruler zone. The loop region it set stays. */
    void clearRulerSelection();
    bool hasRulerSelection() const { return m_hasRulerSelection; }
    /// A highlight made on the grid: a stretch of time on some tracks, filled with colour. One made in the ruler is the
    /// whole song's, and striped (owner, 29 Dec 2026).
    bool isGridHighlight() const { return m_hasRulerSelection && !m_highlightLanes.empty(); }
    const std::vector<PlaylistLaneID>& highlightedLanes() const { return m_highlightLanes; }
    double highlightStartBeat() const { return std::min(m_rulerSelectionStartBeat, m_rulerSelectionEndBeat); }
    /// Draw deletes a clip on a right click, as in FL Studio. With every other tool a right click opens the clip's menu.
    bool rightClickDeletes() const { return m_currentTool == PlaylistTool::Paint; }
    /// Rows about the highlight, for the menu of a clip that was right-clicked inside it.
    void addHighlightMenuItems(::AestraUI::NUIContextMenu& menu);
    bool isMarqueeActive() const { return m_marquee.active(); }

    // Time Signature Sync
    void setBeatsPerBar(int bpb) {
        if (m_beatsPerBar == bpb)
            return;
        m_beatsPerBar = bpb;
        for (auto& track : m_trackUIComponents) {
            if (track)
                track->setBeatsPerBar(bpb);
        }
        setDirty(true);
    }

    // Timeline zoom ceiling. 32000 px/beat reaches below one sample per pixel
    // at 120 BPM / 48 kHz, so the sample-level waveform rendering path is
    // reachable. Scroll offset is float absolute-pixels: at this zoom the far
    // end of a long song quantizes to ~1-2 px, which is display-only
    // (positions are stored in double beats).
    static constexpr float kMaxTimelinePixelsPerBeat = 32000.0f;

    // Issue #120: Track View Zoom/Scroll State Persistence
    /// A new project's view: 16 bars across the grid from bar 1, the first track at the top (owner, 13 Dec 2026).
    void showStartOfNewProject();
    void applyPendingStartView(); // the start view, once the timeline is visible at its real width
    float getTimelineGridWidthPixels() const; // the grid's drawable width (read-only; tests and view resets use it)
    float getHorizontalZoom() const { return m_pixelsPerBeat; }
    void setHorizontalZoom(float zoom) {
        m_pixelsPerBeat = std::clamp(zoom, 1.0f, kMaxTimelinePixelsPerBeat);
        m_targetPixelsPerBeat = m_pixelsPerBeat;
        for (auto& trackUI : m_trackUIComponents) {
            trackUI->setPixelsPerBeat(m_pixelsPerBeat);
        }
        invalidateCache();
    }

    float getHorizontalScroll() const { return m_timelineScrollOffset; }
    void setHorizontalScroll(float scroll) {
        m_timelineScrollOffset = std::max(0.0f, scroll);
        for (auto& trackUI : m_trackUIComponents) {
            trackUI->setTimelineScrollOffset(m_timelineScrollOffset);
        }
        invalidateCache();
    }

    float getVerticalScroll() const { return m_scrollOffset; }
    void setVerticalScroll(float scroll) {
        m_scrollOffset = std::max(0.0f, scroll);
        m_targetScrollOffset = m_scrollOffset;
        layoutTracks();
    }

    // FD-14 §10/§11: per-track lane collapse state (session-local, not
    // serialized). Collapsed tracks render only their primary lane row.
    bool isTrackCollapsed(uint64_t trackId) const { return m_collapsedTrackIds.count(trackId) > 0; }
    void toggleTrackCollapsed(uint64_t trackId);
    void expandTrack(uint64_t trackId) { m_collapsedTrackIds.erase(trackId); }
    /** Expand the lane's owning track, rebuild rows, and scroll it into view. */
    void revealLane(PlaylistLaneID laneId);
    /** Split by sound and Split one sound out, for a pattern with two sounds or more. */
    void addSplitBySoundItems(AestraUI::NUIContextMenu& menu, PatternID pattern);
    /// Opens the lane for @p target under its track and brings that row into view.
    void revealAutomationLane(PlaylistLaneID laneId, const AutomationRef& target);
    void scrollRowIntoView(size_t row);
    // V82-T1: the row under @p trackRow showing its lane's automation (refreshTracks), and the per-lane state.
    std::shared_ptr<TrackUIComponent> makeAutomationRow(const std::shared_ptr<TrackUIComponent>& trackRow,
                                                        const AutomationRef& target);
    struct AutomationLaneView {
        PlaylistLaneID laneId;
        AutomationRef target;
        bool chosen{false}; // until a curve is picked, the lane shows the curve it already has
        bool shown{false};
    };
    AutomationLaneView& automationLaneView(PlaylistLaneID laneId);
    const AutomationLaneView* findAutomationLaneView(PlaylistLaneID laneId) const;
    void toggleAutomationForSelectedTracks();

protected:
    void onRender(::AestraUI::NUIRenderer& renderer) override;
    void onUpdate(double deltaTime) override;
    void onResize(int width, int height) override;

    // Hide setDirty to trigger cache invalidation (except during cache rendering)
    void setDirty(bool dirty = true) {
        ::AestraUI::NUIComponent::setDirty(dirty);
        if (dirty && !m_isRenderingToCache) {
            m_cacheInvalidated = true;
        }
    }

    // 🔥 VIEWPORT CULLING: Override to only render visible tracks
    void renderChildren(::AestraUI::NUIRenderer& renderer);

private:
    std::shared_ptr<TrackManager> m_trackManager;
    std::vector<std::shared_ptr<TrackUIComponent>> m_trackUIComponents;
    /// Rebuild the rows when the project's tracks are no longer the ones they were built from: a track added, removed,
    /// renamed or moved by Muse (or anything else that does not call refreshTracks itself).
    void refreshTracksIfChanged();
    size_t trackListKey() const;
    size_t m_builtTrackListKey = 0;
    size_t m_builtLaneCount = 0;
    bool m_needsTrackRefresh = true; // Lazy-init: defer refreshTracks() from ctor to first render
    uint64_t m_refreshCount = 0;      // full row rebuilds, for the refreshTracks log line
    bool m_renderOccluded = false;   // an opaque panel covers the whole timeline: draw nothing
    ::AestraUI::NUIPlatformBridge* m_window = nullptr;

    // UI Layout
    // Spec 2 §8: 42 -> 38. Controls are 24px tall, so this keeps 7px of clear
    // space above and below them — compact without becoming cramped — and puts
    // another lane on screen at a typical window height.
    int m_trackHeight{46}; // FD-50 board 8: two-line headers (name, then what plays it → where it goes)
    // Contiguous rows (2026-08 plane redesign): the grid plane is continuous,
    // so rows carry no seam — a quiet separator line marks each boundary.
    int m_trackSpacing{0};
    // Resize a track (drag its header's bottom edge) and vertical zoom (Alt+wheel over the tracks). A row with no
    // entry here is m_trackHeight tall. Keyed by the row's lane id, so it survives reordering and refreshTracks().
    std::unordered_map<std::string, float> m_rowHeightOverrides;
    int m_resizingRow = -1;      ///< the row whose bottom edge is being dragged
    float m_resizeStartY = 0.0f; ///< pointer y and row height when the drag began
    float m_resizeStartH = 0.0f;
    float m_headerDragX = -1.0f; ///< while the header column's edge is dragged: pointer x minus the width
    float m_scrollOffset{0.0f};
    float m_targetScrollOffset{0.0f};
    std::unordered_set<uint64_t> m_collapsedTrackIds;
    std::vector<AutomationLaneView> m_automationLanes; // V82-T1, session-local
    PlaylistMode m_playlistMode{PlaylistMode::Clips};
    bool m_patternMode = false; // True when Pattern (Arsenal) playback is active

    // Timeline/Ruler settings
    float m_pixelsPerBeat{50.0f};       // Horizontal zoom level
    float m_timelineScrollOffset{0.0f}; // Horizontal scroll position
    int m_beatsPerBar{4};               // Time signature numerator
    int m_subdivision{4};               // Grid subdivision (4 = 16th notes)
    ::AestraUI::SnapGrid m_snapSetting = ::AestraUI::SnapGrid::Bar;

    // Legacy Snap (Check if used)
    bool m_snapEnabled = true;
    int m_snapDivision = 4;

    // UI Components
    std::shared_ptr<::AestraUI::NUIScrollbar> m_scrollbar;
    std::shared_ptr<::AestraUI::TimelineMinimapBar> m_timelineMinimap;
    std::shared_ptr<::AestraUI::NUIIcon> m_addTrackIcon;
    ::AestraUI::NUIRect m_addTrackBounds;

    // Timeline minimap state (beats-domain)
    ::AestraUI::TimelineSummaryCache m_timelineSummaryCache;
    ::AestraUI::TimelineSummarySnapshot m_timelineSummarySnapshot;
    std::vector<::AestraUI::NUIColor> m_minimapLaneColors; // each lane's clip display colour, by lane index
    std::vector<uint8_t> m_minimapLaneFlags; // per-lane render hints (TimelineMinimapModel::kLaneHidden)
    std::unordered_map<PlaylistLaneID, TrackUIComponent*> m_minimapRowByLane; // reused per update
    ::AestraUI::TimelineMinimapMode m_minimapMode{::AestraUI::TimelineMinimapMode::Clips};
    ::AestraUI::TimelineMinimapAggregation m_minimapAggregation{::AestraUI::TimelineMinimapAggregation::MaxPresence};
    double m_minimapDomainStartBeat{0.0};
    double m_minimapDomainEndBeat{0.0};
    bool m_minimapNeedsRebuild{true};
    // Set when a summary rebuild is requested; the lane colours (new lane order) are held back
    // until the worker publishes that exact rebuild (m_minimapLaneColorsGeneration).
    bool m_minimapLaneColorsPending{false};
    uint64_t m_minimapLaneColorsGeneration{0};
    uint64_t m_minimapLaneColorsHash{0};
    uint64_t m_minimapLaneFlagsHash{0};

    // Tool icons (toolbar)
    std::shared_ptr<::AestraUI::NUIIcon> m_menuIcon; // Menu dropdown icon (down arrow)
    std::shared_ptr<::AestraUI::NUIButton> m_addTrackBtn;
    std::shared_ptr<::AestraUI::NUIIcon> m_selectToolIcon;
    std::shared_ptr<::AestraUI::NUIIcon> m_splitToolIcon;
    std::shared_ptr<::AestraUI::NUIIcon> m_multiSelectToolIcon;
    std::shared_ptr<::AestraUI::NUIIcon> m_paintToolIcon;  // Paint/stamp tool icon
    std::shared_ptr<::AestraUI::NUIIcon> m_muteToolIcon;

    std::shared_ptr<::AestraUI::NUIContextMenu> m_activeContextMenu; // Keep track for cleanup

    // Clipboard
    std::function<PatternID()> m_openPattern;
    Audio::ClipInstance m_clipboardClip; // the anchor clip: the paint tool's stamp source and the single-clip paste
    struct ClipboardEntry {
        Audio::ClipInstance clip;
        PlaylistLaneID lane;
    };
    std::vector<ClipboardEntry> m_clipboardBlock; // every copied clip when the selection held several (paste keeps their layout)
    void pasteClipboardBlock();
    void captureClipboardBlock(const std::vector<ClipInstanceID>& targets);

    // Animation state
    float m_menuIconRotation = 0.0f;
    float m_menuIconTargetRotation = 0.0f;

    // The strip along the bottom: Stretch, Brush, Slip, Erase, and the active one's options (TrackManagerUIClipTools.cpp).
    // One gesture at a time, begun on a track row and owning the pointer until release.
    struct ClipToolStroke {
        bool active = false;
        ClipInstance clip;       // as it was at the press; for Brush, what is being painted
        PlaylistLaneID lane;
        ::AestraUI::NUIRect row; // window space: where the ghosts are drawn
        double pressBeat = 0.0, beat = 0.0;
        double from = 0.0;       // Brush: the first copy
        bool leftEnd = false;    // Stretch: which end was taken
        bool audio = false;
        ::AestraUI::NUIPoint last; // Erase: where the pointer was, so a fast sweep skips nothing
        std::vector<ClipInstanceID> crossed; // Erase: goes on release, all in one step
    };
    ClipToolStroke m_stroke;
    bool ownsGridCursor() const;  ///< the tool, or Draw's rubber, draws its own cursor over the grid
    bool m_rubberHeld = false;    ///< Draw's right button is down: the tool is Erase until it comes up
    double m_rubberShown = 0.0;   ///< seconds the rubber stays under the pointer after that, or a quick click hides it
    bool m_stretchKeepsPitch = true;
    std::array<::AestraUI::NUIRect, 4> m_clipToolBounds;
    ::AestraUI::NUIRect m_keepPitchBounds;
    int m_clipToolHover = -1; // a tool's index, 4 = Keep pitch
    std::array<std::shared_ptr<::AestraUI::NUIIcon>, 4> m_clipToolIcons;
    static int clipToolIndexOf(PlaylistTool tool); // -1: not one of the four
    static const char* clipToolName(PlaylistTool tool);
    void renderClipToolButtons(::AestraUI::NUIRenderer& renderer);
    void renderClipToolStroke(::AestraUI::NUIRenderer& renderer);
    bool handleClipToolMouse(const ::AestraUI::NUIMouseEvent& event);
    bool beginClipToolStroke(const ::AestraUI::NUIMouseEvent& event);
    void continueClipToolStroke(const ::AestraUI::NUIMouseEvent& event);
    void endClipToolStroke(bool commit);
    void clipToolChangedSong();

    ::AestraUI::NUIRect m_menuIconBounds;
    ::AestraUI::NUIRect m_selectToolBounds;
    ::AestraUI::NUIRect m_splitToolBounds;
    ::AestraUI::NUIRect m_multiSelectToolBounds;
    ::AestraUI::NUIRect m_paintToolBounds;
    ::AestraUI::NUIRect m_followPlayheadBounds; // Toggle button bounds
    ::AestraUI::NUIRect m_toolbarBounds;
    // Content-sized union of every corner button (add-track through menu) in
    // the ruler row's left cell — the hit-testable extent of the toolbar.
    ::AestraUI::NUIRect m_toolbarCornerBounds;

    bool m_menuHovered = false;
    bool m_selectToolHovered = false;
    bool m_splitToolHovered = false;
    bool m_multiSelectToolHovered = false;
    bool m_paintToolHovered = false;
    ::AestraUI::NUISlidingIndicator m_toolIndicator;
    // FD-50 board 7 toolbar row: Erase, the snap value, Fit song (TrackManagerUIToolbar.cpp).
    ::AestraUI::NUIRect m_muteToolBounds;
    ::AestraUI::NUIRect m_snapBounds;
    ::AestraUI::NUIRect m_fitSongBounds;
    bool m_muteToolHovered = false;
    bool m_snapHovered = false;
    bool m_fitSongHovered = false;
    void fitSong();          // zoom so the whole arrangement fills the grid, scrolled to bar 1
    void showSnapMenuAt(const ::AestraUI::NUIPoint& anchor);
    bool m_followPlayheadHovered = false;

    // Loop state
    TimelineLoopPreset m_loopPreset{TimelineLoopPreset::Project};
    double m_lastProjectLoopExtentBeats{-1.0};

    // Current editing tool
    // Starts on Draw (owner, 2026-10-20: "select probably shouldn't be the default"). With nothing to stamp yet, a Draw click falls
    // through to the usual gestures (select, marquee), so the default never feels dead.
    PlaylistTool m_currentTool = PlaylistTool::Select; ///< the app sets the one chosen in Settings
    bool m_cursorHidden = false; // Track cursor visibility state
    std::function<void(bool)> m_onCursorVisibilityChanged;
    std::function<void(uint32_t)> m_onShowRoutingGraph;

    // Multi-selection: projections of the one selection model. Selecting in any other surface clears them (no greyed
    // sub-selection; founder, 19 Dec 2026).
    Aestra::SelectionModel m_localSelection;
    Aestra::SelectionModel* m_selectionModel{&m_localSelection};
    Aestra::Subscription m_selectionSub;
    bool m_pushingSelection = false; ///< set while this view writes the model, so its own notification is ignored
    std::vector<uint64_t> m_syncedAutomationIds;  ///< the selected automation points as last pushed
    /// Write the mirrors into the model (TrackManagerUISelection.cpp); every selection mutation ends with one of these.
    void pushTrackSelection(Aestra::Reason reason);
    void pushClipSelection(Aestra::Reason reason);
    /// The model changed: clear the mirrors when another surface owns the selection, resync them otherwise.
    void onSelectionModelChanged();
    /// The model id for a lane: its routing channel's id when it has one (shared with the mixer), else its uuid.
    uint64_t trackSelectionKey(const PlaylistLaneID& laneId) const;
    TimelineTrackSelection m_trackSelection;
    std::unordered_set<TrackUIComponent*> m_selectedTracks;

    // Instant clip dragging (no ghost)
    bool m_isDraggingClipInstant = false;
    TrackUIComponent* m_draggedClipTrack = nullptr;
    ClipInstanceID m_draggedClipId;
    double m_clipDragOffsetBeats = 0.0;
    bool m_suppressPlaylistRefresh = false;

    float m_clipDragOffsetX = 0.0f;       // Offset from clip start to mouse
    double m_clipOriginalStartTime = 0.0; // Original position before drag
    struct GroupDragEntry {
        ClipInstanceID id;
        double startBeat = 0.0;
        PlaylistLaneID lane;
        int laneIndex = 0;
    };
    std::vector<GroupDragEntry> m_groupDrag; // the whole selection while a multi-selected clip is dragged
    double m_groupDragAnchorStart = 0.0;
    int m_groupDragAnchorLaneIndex = 0;
    ClipInstanceID m_pendingGroupCollapse;
    int laneIndexOf(const PlaylistLaneID& laneId) const;
    bool applyGroupMove(const std::vector<GroupDragEntry>& origin, double beatDelta, int laneDelta); // clamped; live model move
    int m_clipOriginalTrackIndex = -1;    // Original track before drag
    PlaylistLaneID m_clipOriginalLaneId;  // Original lane before drag

    /// Comping: a track whose comp a move can change, and the state to put back on undo. A clip that changes lane
    /// takes its comp range with it (TrackManager::moveClipWithComp); the gesture owns that state change, so it is
    /// captured before the first motion and restored by a CompStateCommand in the same undo step as the move.
    struct CompDragCapture {
        uint64_t trackId = 0;
        CompSnapshot before;
    };
    std::vector<CompDragCapture> m_dragCompCaptures;
    /// Captures the comp of every track owning one of @p lanes that has a comp. Deduplicated by track.
    std::vector<CompDragCapture> captureCompForLanes(const std::vector<PlaylistLaneID>& lanes);
    /// Adds one CompStateCommand per capture whose comp the gesture actually changed.
    /// Returns how many commands it added.
    size_t appendCompStateCommands(const std::vector<CompDragCapture>& captured, MacroCommand& macro);

    // Split tool cursor position
    float m_splitCursorX = 0.0f;
    bool m_showSplitCursor = false;
    ::AestraUI::NUIPoint m_lastMousePos; // Track mouse for split cursor rendering
    ::AestraUI::NUIPoint m_windowPointerPos; // Every window move, including ones a popup consumed
    bool m_hasWindowPointerPos = false;
    bool isHoverPointerCurrent() const; // m_lastMousePos still matches the real pointer
    bool minimapClaimsGrab() const;     // minimap viewport drag, or its hover from a current pointer

    // Playhead dragging state
    bool m_isDraggingPlayhead = false;

    // === RULER SELECTION (Right-click or Ctrl+Left-click on ruler for looping) ===
    bool m_isDraggingRulerSelection = false;
    double m_rulerSelectionStartBeat = 0.0;
    double m_rulerSelectionEndBeat = 0.0;
    bool m_hasRulerSelection = false;

    // === LOOP MARKERS (Visual feedback on ruler) ===
    bool m_loopEnabled = false; // Default OFF - no loop until user makes selection
    double m_loopStartBeat = 0.0;
    double m_loopEndBeat = 4.0;
    /// The whole loop being moved by its bar: where it was taken hold of and where it was then.
    struct LoopMove {
        double pressBeat, startBeat, endBeat;
    };
    std::optional<LoopMove> m_loopMove;
    bool m_hoveringLoopBody = false;
    void moveLoopTo(float gridX);
    /// The selected stretch of time, for a right-click on it: add, delete or clear it. True when the menu opened.
    bool openTimeMenu(const ::AestraUI::NUIPoint& windowPos);
    void editSelectedTime(TimeEdit edit);
    /// Shift+Delete on a highlight: that time goes and the song closes up. Delete alone empties it.
    bool deleteKeyOnHighlight(const ::AestraUI::NUIKeyEvent& event);
    /// Copy or cut what is under the selected stretch, on every track; paste puts it at the selection, or the playhead.
    /// The first two answer false when it is clips that are selected, or nothing is.
    bool copySelectedTime();
    bool cutSelectedTime();
    void pasteTime();
    bool hasCopiedTime() const { return !m_timeCopy.empty(); }
    TimeCopy m_timeCopy; ///< set by the newest copy if that was a stretch of time, else empty
    PlaylistLaneID m_trackRangeStart; ///< where a Shift+click range begins: the last header clicked without Shift
    std::optional<std::pair<double, double>> m_selectionBeforePress; ///< what a press in the ruler may put back
    std::vector<PlaylistLaneID> m_lanesBeforePress; ///< the tracks that selection was on, when it was a highlight on the grid
    /// A clip dragged against the top or bottom of the tracks scrolls them.
    void scrollTracksUnderDrag(double deltaTime);
    bool m_isDraggingLoopStart = false;
    bool m_isDraggingLoopEnd = false;
    bool m_hoveringLoopStart = false;
    bool m_hoveringLoopEnd = false;
    double m_loopDragStartBeat = 0.0; // Original beat position when drag started

    // === SONG MARKERS (ruler chips; TrackManagerUIMarkers.cpp) ===
    uint64_t m_selectedMarkerId = 0;
    bool m_isDraggingMarker = false;
    uint64_t m_draggingMarkerId = 0;
    bool m_markerDragMoved = false;
    double m_markerDragPreviewBeat = 0.0; // where the dragged chip is drawn and dropped
    std::shared_ptr<::AestraUI::NUITextInput> m_markerRenameInput; // inline box over the chip
    std::shared_ptr<::AestraUI::NUITextInput> m_retiredMarkerInput; // outlives a commit: focus may still be read
    uint64_t m_markerRenameId = 0;

    // === SELECTION BOX (left- or right-drag with the Multi-Select tool) ===
    // Widget-independent drag state machine (TimelineMarquee.h, #847): it owns
    // the sequencing rules (ownership until matching-button release, pure
    // endpoint updates); this widget keeps only the screen mapping and the
    // selection application on finalize.
    ::Aestra::Components::TimelineMarqueeDrag m_marquee;
    AestraUI::InlineRename m_trackRename; ///< the track-name field while a rename is open
    AestraUI::DoubleClickTimer m_gridDoubleClick; ///< empty grid with Select: a new pattern
    /// What was lit when the first of two clicks let go of it: the second one makes a pattern that size.
    struct LitGrid {
        double from, to;
        std::vector<PlaylistLaneID> lanes;
    };
    std::optional<LitGrid> m_litBeforeClick;
    std::function<void(PlaylistLaneID, double, double)> m_onNewPattern;
    bool newPatternOnDoubleClick(const AestraUI::NUIMouseEvent& event);
    AestraUI::DoubleClickTimer m_headerDoubleClick; ///< a header name (rename) or a header's bottom edge (reset height)
    /// Set by the command history (rename, undo, redo); onUpdate then re-reads every row's name. Shared so the
    /// history's listener stays safe if this view goes first.
    std::shared_ptr<std::atomic<bool>> m_namesDirty = std::make_shared<std::atomic<bool>>(false);
    ::Aestra::Components::MarqueeOrigin m_marqueeOrigin = ::Aestra::Components::MarqueeOrigin::Tool;
    std::vector<PlaylistLaneID> m_highlightLanes; ///< of a highlight made on the grid; empty for the ruler's
    /// A plain drag on the grid highlights the time and the tracks it crosses, and leaves the loop alone.
    struct BandHighlight {
        double anchorBeat; ///< where the drag began; in beats, so an edge scroll does not move it
        bool dragged = false; ///< it has travelled further than a click
    };
    std::optional<BandHighlight> m_bandHighlight;
    bool m_menuTime = false; ///< a clip's menu is being made for a right click inside the highlight
    bool beginBand(const ::AestraUI::NUIPoint& press, bool highlights);
    void updateBandHighlight(float windowX);
    void highlightGrid(double startBeat, double endBeat, std::vector<PlaylistLaneID> lanes);
    /// The grid step @p beat is in.
    std::pair<double, double> gridCellAt(double beat) const;
    std::vector<PlaylistLaneID> lanesBetween(float top, float bottom) const; ///< window y; automation rows are not lanes of clips
    void selectClipsInHighlight();
    /// A right click on the grid: on a clip its own menu, elsewhere the grid's. Returns true when it is dealt with.
    bool handleGridRightClick(const ::AestraUI::NUIMouseEvent& event);
    void deleteHighlightedTime();
    void drawGridHighlight(::AestraUI::NUIRenderer& renderer);
    bool beginDrawSelectBox(const AestraUI::NUIMouseEvent& event); ///< Ctrl+drag with Draw
    std::optional<ClipInstanceID> m_selectBoxPress;                ///< set while that box is open: the clip it began on, if any

    // === SMOOTH ZOOM ANIMATION ===
    bool m_pendingStartView = false; // showStartOfNewProject() asked, not yet applied
    float m_snapValueMaxW = 0.0f;    // the widest snap name, measured at first paint; sizes the snap button
    float m_targetPixelsPerBeat = 50.0f; // Target zoom level for animation (match initial m_pixelsPerBeat)
    float m_zoomVelocity = 0.0f;         // Current zoom velocity for momentum
    float m_lastMouseZoomX = 0.0f;       // Mouse X position during zoom for pivot
    bool m_isZooming = false;            // True while actively zooming
    bool m_dropTargetRegistered = false; // Flag to ensure one-time registration

    // === FBO CACHING SYSTEM (like AudioSettingsDialog) ===
    ::AestraUI::CachedRenderData* m_cachedRender = nullptr;
    uint64_t m_cacheId;
    bool m_cacheInvalidated = true;    // Start invalidated to force initial render
    bool m_isRenderingToCache = false; // Guard flag to prevent invalidation loops

    // Playlist View State
    bool m_playlistVisible{true};
    // V82-T2 (TrackManagerUIFold.cpp): untouched tracks can be folded into one row under the last track.
    bool m_showEmptyTracks{kShowEmptyTracksByDefault};
    size_t m_foldableEmptyTracks{0}; // what "hide" would fold, shown or not
    size_t m_foldedEmptyTracks{0};   // folded right now
    AestraUI::NUIRect m_foldedRowRect{};
    AestraUI::NUIRect m_foldedToggleRect{};
    bool isFoldableEmptyLane(const Audio::PlaylistLane& lane, size_t laneCountOfItsTrack) const;
    void renderTracksEnd(AestraUI::NUIRenderer& renderer, float viewportBottom);
    void layoutFoldButton();
    bool handleFoldedRowMouse(const AestraUI::NUIMouseEvent& event);

    // ⚡ MULTI-LAYER CACHING SYSTEM for 60+ FPS

    // Layer 1: Static Background (grid, ruler ticks)
    uint32_t m_backgroundTextureId = 0;
    int m_backgroundCachedWidth = 0;
    int m_backgroundCachedHeight = 0;
    float m_backgroundCachedZoom = 0.0f;
    bool m_backgroundNeedsUpdate = true;

    // Layer 2: Track Controls (buttons, labels - semi-static)
    uint32_t m_controlsTextureId = 0;
    bool m_controlsNeedsUpdate = true;

    // Layer 3: Waveforms (per-track FBO caching)
    struct TrackCache {
        uint32_t textureId = 0;
        bool needsUpdate = true;
        double lastContentHash = 0; // Simple hash to detect content changes
    };
    std::vector<TrackCache> m_trackCaches;

    // Dirty flags for smart invalidation
    bool m_playheadMoved = false; // Only redraw playhead overlay
    bool m_metersChanged = false; // Only redraw audio meters

    // === DROP PREVIEW STATE ===
    bool m_showDropPreview = false;        // True when drag is over timeline
    int m_dropTargetTrack = -1;            // Track index for drop preview
    double m_dropTargetTime = 0.0;         // Time position for drop preview

    // === SNAP-TO-GRID ===

    bool m_followPlayhead = false;              // The user's choice: off by default (SPEC 3 §3.1)
    FollowMode m_followMode = FollowMode::Page; // Default logic
    bool m_followSuspended = false;             // Focus freeze (Arsenal/Audition); never the user's choice
    std::function<void(bool, FollowMode)> m_onFollowPreferenceChanged;
    void notifyFollowPreference() {
        if (m_onFollowPreferenceChanged) m_onFollowPreferenceChanged(m_followPlayhead, m_followMode);
    }
    std::shared_ptr<::AestraUI::NUIIcon> m_followPlayheadIcon; // Icon for the toggle button

    // === CLIPBOARD for copy/paste (v3.0) ===
    struct ClipboardData {
        bool hasData = false;
        PatternID patternId;
        double durationBeats = 0.0;
        ClipEdits edits;
        std::string name;
        uint32_t colorRGBA = 0xFF4A90D9;
    };
    ClipboardData m_clipboard;

    ClipInstanceID m_selectedClipId; // Track single selected clip for manipulation
    TimelineClipSelection m_clipSelection; // Multi-clip selection set (#848 marquee)

    // === DELETE ANIMATION (Ripple effect) ===
    struct DeleteAnimation {
        PlaylistLaneID laneId;             // Lane being deleted from
        ClipInstanceID clipId;             // Clip ID (for reference during animation if needed)
        ::AestraUI::NUIPoint rippleCenter; // Center of ripple effect

        ::AestraUI::NUIRect clipBounds; // Original clip bounds
        std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
        float progress = 0.0f;          // Animation progress 0.0-1.0
        float duration = 0.25f;         // Animation duration in seconds
    };
    std::vector<DeleteAnimation> m_deleteAnimations;

    // Callbacks for toggles
    std::function<void()> m_onToggleMixer;
    std::function<void()> m_onTogglePianoRoll;
    std::function<void()> m_onToggleSequencer;
    std::function<void()> m_onTogglePlaylist;
    std::function<void(PatternID, double)> m_onOpenPatternInPianoRoll;
    std::function<void(ClipInstanceID)> m_onOpenAudioClipEditor;
    std::function<bool()> m_letterKeysTaken;
    std::function<void(const std::vector<ClipInstanceID>&)> m_onBounceInPlace;
    ClipJobUiHooks m_clipJobs;
    std::function<void(int)> m_onLoopPresetChanged;        // Called when loop preset dropdown changes
    std::function<void(double, double)> m_onSelectionMade; // Called when ruler selection finalized
    std::function<void(double, double)>
        m_onLoopRegionUpdate; // Called when loop region needs update (Project auto-update)
    std::function<void(uint32_t, const std::string&)> m_onSendToAudition; // Called for "Send to Audition"
    void deleteTracks(const std::vector<PlaylistLaneID>& rows);
    ConfirmDialogRequest m_onConfirmDialogRequest;
    std::function<void(double, double)> m_onSendSelectionToAudition;      // Called for "Send Selection to Audition"
    std::function<void()> m_onClipLibraryChanged;
    bool m_loopsFollowTempo = true;
    std::function<double(const std::string&)> m_loopTempoOf;
    mutable std::string m_draggedLoopPath;
    mutable std::optional<Aestra::Audio::TempoFollow::Loop> m_draggedLoop;

    void updateBackgroundCache(::AestraUI::NUIRenderer& renderer);
    void updateControlsCache(::AestraUI::NUIRenderer& renderer);
    void updateTrackCache(::AestraUI::NUIRenderer& renderer, size_t trackIndex);

    void syncViewToggleButtons();
    void layoutTracks();
    /** V8-X2b: the timeline's regions in Local space, from current bounds and theme (TrackManagerUILayout.h). */
    TimelineLayout currentTimelineLayout() const;
    void onAddTrackClicked();
    void onSelectionChanged(const Aestra::SelectionChange& change);
    void syncSelectionFromModel();
    bool laneIdForSelectionId(uint64_t selectionId, PlaylistLaneID& out) const;
    bool clipIdForSelectionId(uint64_t selectionId, ClipInstanceID& out) const;
    std::vector<PlaylistLaneID> currentTrackSelection() const;
    void pressInTimeline(Aestra::SelectionSurface surface);
    void syncTrackSelectionView();
    void selectClip(ClipInstanceID clipId);
    void countLinkedClips(); ///< who shares a pattern with whom, once per redraw
    LinkedClips m_linkedClips;
    /** @brief Ctrl+A: select every clip in the playlist (falls back to tracks when empty). */
    void selectAllClips();
    /** @brief Drop the multi-clip set and its row highlight. */
    void clearClipSelection();
    /** @brief Shift+click additive pick (#848): toggle-free add with anchor update. */
    void addToClipSelection(ClipInstanceID clipId);
    void updateSelectionLoopRegion(double startBeat, double endBeat);
    void updateTrackPositions();
    void updateScrollbar();
    void onScroll(double position);
    void onHorizontalScroll(double position);
    void deselectAllTracks();

    // Timeline minimap (top bar)
    void scheduleTimelineMinimapRebuild();
    void updateTimelineMinimap(double deltaTime);
    void setTimelineViewStartBeat(double viewStartBeat, bool isFinal);
    void resizeTimelineViewEdgeFromMinimap(::AestraUI::TimelineMinimapResizeEdge edge, double anchorBeat,
                                           double edgeBeat, bool isFinal);
    void centerTimelineViewAtBeat(double centerBeat);
    void zoomTimelineAroundBeat(double anchorBeat, float zoomMultiplier);
    double secondsToBeats(double seconds) const;
    void renderTimeRuler(::AestraUI::NUIRenderer& renderer, const ::AestraUI::NUIRect& rulerBounds);
    void renderPlayhead(::AestraUI::NUIRenderer& renderer);
    void renderDropPreview(::AestraUI::NUIRenderer& renderer);         // Render drop zone highlight
    void renderDeleteAnimations(::AestraUI::NUIRenderer& renderer);    // Render FL-style ripple delete
    void renderTrackManagerStatic(::AestraUI::NUIRenderer& renderer);  // Static content (cached)
    void renderTrackManagerDynamic(::AestraUI::NUIRenderer& renderer); // Dynamic content (real-time)

    // --- Timeline geometry: one conversion, many coordinate bases (#550) -----
    //
    // These take a distance FROM the grid's left edge, not an absolute x. That is
    // deliberate. The grid's origin is expressed in at least three different
    // bases across this component — component-relative, window-absolute
    // (getBounds()), and ruler-relative — and which one a call site means is
    // knowledge that belongs at the call site. What was duplicated, and what is
    // worth centralising, is the conversion itself: the same
    // `(x + scroll) / pixelsPerBeat` was written out inline in four places
    // alongside getTimeAtPosition, which does the same arithmetic and then
    // converts to seconds and clamps.
    //
    // Beat domain, unclamped: the zoom handler needs to keep negative beats to
    // compute an anchor, and clamping there would pin the zoom to bar 1.

    /** @brief Convert a pixel distance from the grid's left edge into beats. */
    double gridOffsetToBeat(float offsetFromGridStart) const {
        return timelineGridOffsetToBeat(offsetFromGridStart, m_timelineScrollOffset, m_pixelsPerBeat);
    }

    /** @brief Convert beats into a pixel distance from the grid's left edge. */
    float beatToGridOffset(double beat) const {
        return timelineBeatToGridOffset(beat, m_timelineScrollOffset, m_pixelsPerBeat);
    }

    // Helper to convert mouse position to track/time
    int getTrackAtPosition(float y) const;
    double getTimeAtPosition(float x) const;
    void clearDropPreview();                         // Clear drop preview state
    double snapBeatToGrid(double beat) const;        // Snap beat to nearest grid line
    double snapBeatToGridForward(double beat) const; // Snap beat to next grid line (paste-to-right)
    // Where a NEW clip starts when placed with the Draw tool: the grid cell the pointer is in (floor), not the nearest line.
    // Rounding put a clip placed in the right half of a cell on the NEXT cell, to the right of the pointer (the piano roll
    // had the same bug: SPEC 3 §2.5). Moves and trims keep snapBeatToGrid(): a relative drag lands on the nearest line.
    double snapPlacementToGrid(double beat) const;

    // Resolve a lane to its first pattern's mixer channel position, falling
    // back to fallbackIndex when the lane is missing or unresolved. Shared by
    // the per-track audition button and the toolbar's "Send Track to Audition".
    uint32_t resolveLaneToChannelIndex(const Audio::PlaylistLane* lane, uint32_t fallbackIndex) const;

    // Tool icons initialization and rendering
    void createToolIcons();
    void updateToolbarBounds();
    void addToolbarOverflow(AestraUI::NUIContextMenu& menu);
    bool m_toolNameShown{true}; // a narrow row gives the active tool's name up first
    void renderToolbar(::AestraUI::NUIRenderer& renderer);
    bool handleToolbarClick(const ::AestraUI::NUIPoint& position);
    void renderToolCursor(::AestraUI::NUIRenderer& renderer, const ::AestraUI::NUIPoint& position);
    void renderSplitGuide(::AestraUI::NUIRenderer& renderer, const ::AestraUI::NUIPoint& position);

    // onMouseEvent decomposition — called by the dispatcher in this order;
    // bool handlers return true when the event was consumed.
    void updateToolbarHover(const ::AestraUI::NUIMouseEvent& event);
    bool handleContextMenuMouse(const ::AestraUI::NUIMouseEvent& event);
    bool handleSelectionBoxMouse(const ::AestraUI::NUIMouseEvent& event, const ::AestraUI::NUIPoint& localPos);
    bool handleTimelineWheel(const ::AestraUI::NUIMouseEvent& event, const ::AestraUI::NUIPoint& localPos,
                             bool isInRuler, bool isInTrackArea);
    bool hitLoopHandle(const ::AestraUI::NUIPoint& localPos, float gridStartX, bool& hitStart, bool& onBody) const;
    void updateLoopHandleHover(const ::AestraUI::NUIPoint& localPos, float gridStartX);
    bool tryBeginLoopHandleDrag(const ::AestraUI::NUIMouseEvent& event, const ::AestraUI::NUIPoint& localPos);
    bool handleRulerPress(const ::AestraUI::NUIMouseEvent& event, const ::AestraUI::NUIPoint& localPos,
                          bool isInRuler);
    bool handleRulerSelectionDrag(const ::AestraUI::NUIMouseEvent& event, const ::AestraUI::NUIPoint& localPos);
    /// #544: "Send Selection to Audition" lives in the timeline's right-click and toolbar menus; a left press on the
    /// ruler always scrubs, so a menu there could never open. Adds the item when a ruler selection exists.
    void addSendSelectionToAudition(::AestraUI::NUIContextMenu& menu);
    bool handleLoopMarkerDrag(const ::AestraUI::NUIMouseEvent& event, const ::AestraUI::NUIPoint& localPos);
    // === Song markers: the ruler's chip layer (TrackManagerUIMarkers.cpp) ===
    void renderSongMarkers(::AestraUI::NUIRenderer& renderer, const ::AestraUI::NUIRect& rulerBounds);
    void renderMarkerRenameBox(::AestraUI::NUIRenderer& renderer);
    ::AestraUI::NUIRect markerChipRectFor(const Marker& marker) const;
    /// The chip in window coordinates, which is what a renderer and a popup
    /// anchor need. markerChipRect() stays component-local for hit-testing.
    ::AestraUI::NUIRect markerChipWindowRect(const Marker& marker) const;
    bool handleMarkerPress(const ::AestraUI::NUIMouseEvent& event, const ::AestraUI::NUIPoint& localPos,
                           bool isInRuler);
    bool handleMarkerDrag(const ::AestraUI::NUIMouseEvent& event, const ::AestraUI::NUIPoint& localPos);
    void openMarkerContextMenu(uint64_t id);
    void deleteMarker(uint64_t id);
    void jumpToAdjacentMarker(int direction);
    bool handlePlayheadDrag(const ::AestraUI::NUIMouseEvent& event, const ::AestraUI::NUIPoint& localPos);
    bool handleSplitToolClick(const ::AestraUI::NUIMouseEvent& event, const ::AestraUI::NUIPoint& localPos);
    // Rows are contiguous (m_trackSpacing == 0), but the seam handler stays:
    // sub-pixel row boundaries can still land a press inside no track's exact
    // bounds. Map an otherwise-unhandled left press in that sliver back to its
    // row and select it, so clicks between rows are not silently swallowed.
    bool handleTrackSeamSelect(const ::AestraUI::NUIMouseEvent& event, const ::AestraUI::NUIPoint& localPos);
    void renderMinimapResizeCursor(::AestraUI::NUIRenderer& renderer, const ::AestraUI::NUIPoint& position);
    /// The new look: the edge between the headers and the grid is under @p windowPos, or is being dragged.
    bool onHeaderEdge(const ::AestraUI::NUIPoint& windowPos) const;
    /// Drags that edge; a double-click goes back to the narrow header.
    bool handleHeaderEdgeMouse(const ::AestraUI::NUIMouseEvent& event, bool doubleClick);
    /// The row whose header bottom edge is under @p windowPos (within a few px), or -1.
    int trackResizeEdgeAt(const ::AestraUI::NUIPoint& windowPos) const;
    /// A press on a header's bottom edge starts a resize (double-click resets it); the drag and release follow.
    bool handleTrackResizeMouse(const ::AestraUI::NUIMouseEvent& event, bool doubleClick);

    // Split tool
    void performSplitAtPosition(int trackIndex, double timeSeconds);

    // Calculate maximum timeline extent based on samples
    double getMaxTimelineExtent() const;

    // Async waveform builder
    ::Aestra::Audio::WaveformCacheBuilder m_waveformBuilder;

    // Last SourceManager revision swept for missing waveform caches. Change-gate
    // only; never a correctness authority, since buildAllWaveformCaches() checks
    // each source itself.
    uint64_t m_lastSourcesRevision{0};

    // Waveform builds already dispatched, as source ID -> the content revision
    // being built. A queued build installs its cache asynchronously, so this is
    // what stops an import burst re-queueing the same source on every sweep.
    // Main-thread only: written by buildAllWaveformCaches() and released from
    // the drained pending task, never from the builder thread.
    std::unordered_map<uint64_t, uint64_t> m_waveformBuildsInFlight;

    // Async Task Queue (for main thread callbacks)
    std::mutex m_pendingTasksMutex;
    std::vector<std::function<void()>> m_pendingTasks;

    // graphDirty is a scoped subscription signal for TrackManagerUI graph rebuild requests.

    // === IMPORT ANIMATION ===
    struct PendingImport {
        std::string displayName;
        PlaylistLaneID laneId;
        double startBeat;
        double durationBeats = 0.0; // 0 until decoded, when the file's header does not tell it
        float animationTime = 0.0f;
        float progress = 0.0f;      // 0.0 to 1.0, as the decoder reports it
        float shownProgress = 0.0f; // what is drawn: it flows between the decoder's steps
    };
    std::vector<PendingImport> m_pendingImports;
    void renderPendingImports(AestraUI::NUIRenderer& renderer);

    /// A clip that has just landed: it keeps a light for a moment, so the eye finds it (TimelineLanding.h).
    struct LandedClip {
        PlaylistLaneID laneId;
        double startBeat = 0.0;
        double durationBeats = 0.0;
        float age = 0.0f;
    };
    std::vector<LandedClip> m_landedClips;
    std::function<void(const std::string&)> m_onImportFailed;
    std::function<void(const std::string&)> m_onProjectDropped;
    std::function<bool(const std::string&, int, double)> m_onMidiDropped;
    void renderLandedClips(AestraUI::NUIRenderer& renderer);
    void noteClipLanded(const PlaylistLaneID& lane, double startBeat, double durationBeats);
    /// The dragged content's length on this timeline, 0 when it is not known before decoding.
    double draggedLengthBeats(const AestraUI::DragData& data) const;
    float m_dropPreviewX = 0.0f; ///< where the held clip is drawn: it glides between snap positions
    int m_dropPreviewRow = -1;   ///< the row it was last drawn on; -1 = not shown
    float m_landingDt = 0.0f;    ///< this frame's step, from onUpdate

    // (Duplicate methods removed)
};

} // namespace Audio
} // namespace Aestra
