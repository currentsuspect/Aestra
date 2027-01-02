// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
/**
 * @file AestraContent.h
 * @brief Main content area for Aestra
 * 
 * This class manages the primary workspace including:
 * - Track manager and timeline
 * - File browser and preview
 * - Mixer, Piano Roll, and Arsenal panels
 * - View focus and panel positioning
 */

#pragma once

#include "BrowserAside.h"
#include "Harmony/SongKey.h"
#include "../AestraAudio/include/IO/BounceInPlace.h"
#include "../AestraUI/Widgets/NotificationToast.h"
#include "../Panels/ArsenalEmptyNotice.h"
#include "../Components/ClipJobUi.h"
#include "AuditionHooks.h"
#include "PanelPlacement.h"
#include "SamplerEditHistory.h"

#include "../AestraUI/Widgets/PanelMode.h"
#include "../AestraAudio/include/Commands/CommandParser.h"
#include "../AestraAudio/include/Commands/CommandResult.h"
#include "../AestraAudio/include/Commands/SessionLog.h"
#include "../AestraAudio/include/Models/UnitManager.h"
#include "../AestraUI/Core/NUIComponent.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Helpers/MixerPluginListPolicy.h"
#include "../AestraUI/Helpers/PluginPaletteRows.h"
#include "../AestraUI/Widgets/UIRoutingMap.h"
#include "../AestraUI/Widgets/UnitRow.h" // AestraUI::PluginLoadResult, named by the load functions below
#include "Events/Connection.h"
#include "KeyboardNoteInput.h"
#include "PreviewOwnership.h"
#include "SelectionModel.h"
#include "Models/NotesRecorder.h"
#include "MusicalTypingController.h"
#include "NUILabel.h"
#include "NUISegmentedControl.h"
#include "OverlayLayer.h"
#include "PatternSource.h"
#include "TransportBar.h"
#include "UISurfaceStore.h"
#include "ViewTypes.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Forward declarations - AestraUI
namespace AestraUI {
    class NUIRenderer;
    class NUIPlatformBridge;
    enum class NUICursorStyle;
    class FileBrowser;
    class FilePreviewPanel;
    class FileItem;
    class AudioVisualizer;
    class PluginUIController;
    class UIMixerPanel;
    class UIPluginPalettePanel;
    class NotificationToast;
}

// Forward declarations - Aestra::Audio (includes panel classes)
namespace Aestra::Audio {
    class AudioEngine;
    class MidiInputService;
    class PlaybackContextController;
    class ImportMidiPatternsCommand;
    class TrackManager;
    class TrackManagerUI;
    class PreviewEngine;
    enum class PreviewResult;
    class MixerPanel;
    class PianoRollPanel;
    class ArsenalPanel;
    class LoadSampleCommand;
    class SampleEditorPanel;
    class AudioClipEditorPanel;
    class PatternBrowserPanel;
    class WindowPanel;
    class TakesPanel;
    class AuditionEngine;  // For Audition Mode
    class PlaybackGraphController;
    struct ClipInstanceID;
}

namespace Aestra {
    class AuditionHub;     // For Audition Mode UI
}

namespace AestraUI {
    class PluginBrowserPanel;
}

// ViewFocus and the workspace-focus model (segment mapping, transition
// classification, visibility derivation) live in WorkspaceFocus.h — a pure,
// headless-constructible module shared by the app and the table-driven tests.
#include "../Panels/DspLoadReadout.h"
#include "WorkspaceFocus.h"
#include "ContentTaskQueue.h"

/**
 * @brief Playback scope - what the transport will play
 * Makes playback intent explicit to prevent user confusion
 */
enum class PlaybackScope {
    Pattern,      // Play active pattern (looped)
    Arrangement,  // Play timeline arrangement
    Selection,    // Future: play selected clips
    LoopRegion    // Future: play loop region
};

/**
 * @brief Main content area for Aestra
 */
class AestraContent : public AestraUI::NUIComponent {
public:
    void discardNotesTake(); ///< the project is being replaced: its take goes with it
    /** @brief Create the main application workspace component. */
    AestraContent();
    /** @brief Tear down the workspace and owned panels. */
    ~AestraContent();
    
    /**
     * @brief Persisted overlay-panel state for the current workspace.
     */
    struct ViewState {
        /** @brief True when the mixer overlay is open. */
        bool mixerOpen = false;
        /** @brief True when the piano-roll overlay is open. */
        bool pianoRollOpen = false;
        /** @brief True when the Arsenal overlay is open. */
        bool sequencerOpen = false;
        /** @brief True when the playlist/timeline view is the active overlay. */
        bool playlistActive = true;

        /** @brief True while an overlay panel is being dragged. */
        bool isDragging = false;
        /** @brief View currently being dragged. */
        Aestra::Audio::ViewType draggingView = Aestra::Audio::ViewType::Playlist;
        /** @brief Mouse origin in overlay coordinates for the active drag. */
        AestraUI::NUIPoint dragStartMouse = {0, 0}; // window-absolute
        /** @brief Panel origin in overlay coordinates at drag start. Drag
         * gestures reuse the stored size preference, never the displayed
         * size, so dragging a fitted panel cannot bake the fit into the
         * preference. */
        AestraUI::NUIPoint dragStartPos = {0, 0};
    };

    /** @brief Advance workspace state and child-panel updates. */
    void onUpdate(double dt) override;
    /** @brief Render the workspace and active overlays. */
    void onRender(AestraUI::NUIRenderer& renderer) override;
    /** @brief Relayout the workspace after a host resize. */
    void onResize(int width, int height) override;
    /** @brief Handle workspace mouse interactions (including dock resize drags). */
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    /// The pointer left the window: releases any toast hold (no pill is under it any more).
    void notePointerLeftWindow();
    /** @brief Handle global keyboard shortcuts for the workspace. */
    bool onKeyEvent(const AestraUI::NUIKeyEvent& event) override; // [NEW] Global shortcuts
    /** @brief Release notes held by computer-keyboard musical typing. */
    void releaseMusicalTypingNotes();

    /**
     * @brief Refresh every panel after an undo/redo/history mutation.
     *
     * Single source of truth for the post-history refresh: the keyboard
     * shortcut path, the Edit-menu items, the window-manager shortcuts and the
     * history panel must all invalidate the same surfaces.
     */
    void refreshAfterHistoryChange();
    void settleDrags(bool keep = true, bool goOn = false); ///< MixerViewModel::settleDrags() before a save (@p goOn) or an undo; dropDrags() before a redo

    /** @brief Open or close a specific workspace overlay. */
    void setViewOpen(Aestra::Audio::ViewType view, bool open);
    /** @brief Toggle visibility for a specific workspace overlay. */
    void toggleView(Aestra::Audio::ViewType view);
    /**
     * @brief The two independent truths about a workspace overlay.
     *
     * These are genuinely different properties, and collapsing them into one
     * boolean is what made the old single-value query misleading (see
     * `docs/technical/settings_view_state_map.md`, B1).
     *
     * `requestedOpen` is the user's or agent's standing intent, and survives
     * modes that hide panels temporarily. `visible` is what is on screen right
     * now. They diverge in Audition mode, where setViewFocus() hides the mixer,
     * piano roll and Arsenal panels WITHOUT clearing the intent — deliberately,
     * because that intent is what restores them on the way out.
     */
    struct ViewOpenState {
        /** @brief Standing intent: what the user asked to be open. */
        bool requestedOpen = false;
        /** @brief Ground truth: what is actually on screen right now. */
        bool visible = false;
    };

    /**
     * @brief Both truths about a workspace overlay.
     *
     * Every view answers from the same two sources. Previously the query read
     * intent for four views and actual visibility for the other two, so its
     * meaning depended on which view you asked about.
     */
    ViewOpenState getViewOpenState(Aestra::Audio::ViewType view) const;

    /**
     * @brief Whether a workspace overlay is currently on screen.
     *
     * Deliberately the VISIBLE half, not the intent: a caller asking a single
     * yes/no question about a view almost always means "can the user see it".
     * A caller that needs the standing intent — to restore it, or to report both
     * — should use getViewOpenState().
     */
    bool isViewOpen(Aestra::Audio::ViewType view) const;
    /** @brief Toggle visibility of the left browser area. */
    void toggleFileBrowser();
    /** @brief Synchronize overlay state into owned child views. */
    void syncViewState();

    /** @brief Get the active browser column width. */
    float getBrowserWidth() const;
    /** @brief Set the active browser column width. */
    void setBrowserWidth(float width);
    /** @brief Seed rail widths from the surface store on first layout.
     *
     * V8-C14 step 5c: prefs start unset; a stored width applies wholesale,
     * an absent entry leaves the pref for the computed default below. Runs
     * every layout pass but only acts while a pref is still unset. */
    void seedDockedRailWidths();
    /** @brief Persist the dragged rail's width at resize-drag end.
     *
     * Single write per gesture (the store saves write-through): per-move
     * drag updates stay in the memory prefs. Reads m_browserResizeTarget to
     * write only the rail the user actually dragged — layout has by then
     * backfilled both prefs with computed defaults, which must stay
     * memory-only. Unset prefs are skipped. */
    void persistDockedRailWidths();
    /** @brief Check whether the left browser area is visible. */
    bool isBrowserVisible() const;
    /** @brief Show or hide the left browser area. */
    void setBrowserVisible(bool visible);
    /** @brief Check whether the mixer panel is visible. */
    bool isMixerVisible() const;
    /** @brief Show or hide the mixer panel. */
    void setMixerVisible(bool visible);
    /** @brief Set the active workspace mode. */
    void setViewFocus(ViewFocus focus);
    /** @brief The user picked a workspace (its title-bar tab, or View > Go to): the mode and what its panels do. */
    void chooseWorkspace(ViewFocus focus);
    /** @brief The user picked a panel in the View menu: shown, brought forward or hidden, leaving Audition for it. */
    void choosePanel(Aestra::Audio::ViewType view);
    /** @brief Whether View should offer to hide this panel: it is on screen with nothing over it. */
    bool isPanelInFront(Aestra::Audio::ViewType view) { return isViewOpen(view) && !isCovered(view); }
    /// Open the routing graph (V81-R1), selecting `channelId` first when it is not 0. Remembers where to go back.
    void showRoutingGraph(uint32_t channelId);
    /** @brief Get the active workspace mode. */
    ViewFocus getViewFocus() const { return m_viewFocus; }
    /** @brief Whether the piano-roll overlay is remembered-open (for persistence). */
    bool isPianoRollOpen() const { return m_viewState.pianoRollOpen; }
    /** @brief Whether the sequencer overlay is remembered-open (for persistence). */
    bool isSequencerOpen() const { return m_viewState.sequencerOpen; }
    /**
     * @brief Restore persisted workspace state (project load).
     * Restores the remembered-open overlay flags, then applies the workspace
     * focus through the single control point. Optional on load: callers that
     * have no persisted state simply keep the defaults.
     */
    void restoreWorkspaceState(ViewFocus focus, bool pianoRollOpen, bool sequencerOpen);

    /** @brief Explicitly show or hide the Arsenal panel. */
    void setArsenalPanelVisible(bool visible);
    /** @brief Toggle the Arsenal panel regardless of active mode. */
    void toggleArsenalPanel();
    /** @brief Toggle the History panel visibility. */
    /** @brief Toggle the Takes panel visibility. */
    void toggleTakesPanel();
    /// The whole project's mix, rendered offline into memory (a version's bounce). False when there is nothing to render.
    bool renderMixToBuffer(std::vector<float>& interleaved, uint32_t& channels, uint32_t& sampleRate);
    /// The render inside renderMixToBuffer, without stopping the stream: for a worker thread, with the stream already
    /// stopped (pauseStreamForRender) and input held, the way Export renders. `progress` gets 0..1, `cancel` stops it.
    bool renderMixCore(std::vector<float>& interleaved, uint32_t& channels, uint32_t& sampleRate,
                       const std::function<void(float)>& progress = nullptr, const std::function<bool()>& cancel = nullptr);
    /// Stop the device stream so a render can drive the engine by hand; true when it was running.
    bool pauseStreamForRender();
    void resumeStreamAfterRender(bool wasRunning);
    /// Play a version's bounce on the shared preview voice (heard in every view), or stop it if it is the one playing.
    /// True when it is playing after.
    bool togglePreviewFile(const std::string& path);
    /// Silences a version's bounce while it still holds the preview voice; every transport Stop calls it.
    void stopVersionPreview();
    /// What the Audition hub needs from the app (the open project, the reference list, import and bounce); applied when it is shown.
    void setAuditionHooks(Aestra::AuditionHooks hooks) { m_auditionHooks = std::move(hooks); applyAuditionHooks(); }
    void applyAuditionHooks();
    /// Audition shown or hidden: the hub appears, and the file browser steps aside (and comes back as it was).
    void setAuditionActive(bool active);
    void addAuditionReference(const std::string& path);
    bool isPreviewFilePlaying(const std::string& path) const;
    /** @brief Get the Takes panel (for app-level action wiring). */
    std::shared_ptr<Aestra::Audio::TakesPanel> getTakesPanel() const { return m_takesPanel; }
    std::shared_ptr<Aestra::Audio::MixerPanel> getMixerPanel() const { return m_mixerPanel; }
    std::shared_ptr<Aestra::Audio::PianoRollPanel> getPianoRollPanel() const { return m_pianoRollPanel; }

    /** @brief Compute the safe workspace rectangle after chrome and sidebars. */
    AestraUI::NUIRect computeSafeRect() const;
    /** @brief Get the x coordinate of the visible browser edge. */
    float getVisibleBrowserEdge() const;
    /**
     * @brief The single placement region for persistent surfaces (V8-C14 step 5).
     *
     * Replaces computeAllowedRectForPanels()/computeMaximizedRect(): one region,
     * no minimum floor — per-surface size limits live in NUISizeLimits, where
     * FD-18 constraint 4 puts them. A degenerate region is reported as-is;
     * resolveSurfacePlacement answers DegenerateRegion and callers keep current
     * bounds instead of inventing geometry.
     */
    AestraUI::NUIRect computePlacementRegion() const;
    /** @brief Clamp an overlay rectangle to the current allowed bounds. */
    AestraUI::NUIRect clampRectToAllowed(AestraUI::NUIRect panel, const AestraUI::NUIRect& allowed) const;
    /** @brief Resolve resize cursor style for floating panel edges at a mouse position. */
    AestraUI::NUICursorStyle getPanelResizeCursorStyle(const AestraUI::NUIPoint& mouseScreen) const;

    // Constructor decomposition — each sets up one workspace region, called
    // once in sequence from the constructor (order matters: later sections
    // reference members created by earlier ones).
    /** @brief Create TrackManagerUI and wire its toggles, loop and audition callbacks. */
    void setupTrackManagerUI();
    /** @brief Create the transport bar and wire it to the audio engine. */
    void setupTransportBar();
    /** @brief Create the file/plugin/preview/pattern browser panels. */
    void setupBrowserPanels();
    /** @brief Create the mixer overlay and the routing-map full panel. */
    void setupMixerPanels();
    /** @brief Create the piano-roll overlay and musical-typing wiring. */
    void setupPianoRollPanel();
    /** @brief Create the Arsenal and sample-editor overlays. */
    void setupArsenalPanels();
    /** @brief Create the History and Takes overlays. */
    void setupHistoryAndTakesPanels();

    /**
     * @brief Wire the floating-panel behaviors shared by every overlay panel.
     *
     * Covers maximize-capture, the drag trio (begin/update/end) routed through
     * captureSurfaceGesture, the resize handler routed through capture, and the
     * panel minimum size. Geometry itself lives in the UISurfaceStore under the
     * panel's key — never in ViewState. Panel-specific wiring (close action,
     * visibility, z-order addChild) stays at the call site.
     */
    void wireFloatingPanel(const std::shared_ptr<Aestra::Audio::WindowPanel>& panel, Aestra::Audio::ViewType view);

    // SPEC 3 section 1.1 (AestraContentPanelMode.cpp): Floating/Docked and Contextual/Keep Open per panel.
    AestraUI::PanelMode panelMode(Aestra::Audio::ViewType view) const;
    void applyPanelMode(Aestra::Audio::ViewType view);
    void wireEditorMode();  ///< the plugin editors' shared mode, from the store
    void showKnobMenu(const std::shared_ptr<Aestra::Audio::IPluginInstance>& plugin, uint32_t param,
                      const AestraUI::NUIPoint& at); ///< AestraContentKnobAutomation.cpp: automate, clear, reset
    void wirePluginPresets(); ///< AestraContentPresets.cpp: the preset bar's track name and undo (FD-72)
    void wirePanelMode(const std::shared_ptr<Aestra::Audio::WindowPanel>& panel, Aestra::Audio::ViewType view);
    void showPanelMenu(Aestra::Audio::ViewType view, const AestraUI::NUIPoint& at);
    void closeRollOfGonePattern(); ///< AestraContentPlacement.cpp: undoing a new pattern goes back to the timeline
    void newPatternInTimeline(Aestra::Audio::PlaylistLaneID lane, double startBeat, double lengthBeats); ///< AestraContentPlacement.cpp: a double-click on empty grid
    void placePatternInTimeline(Aestra::Audio::PatternID pattern); ///< AestraContentPlacement.cpp: the Arsenal's "Place in timeline"
    void noteOutsidePress(Aestra::Audio::ViewType view);  ///< a contextual panel saw a press outside it
    void closeContextualPanels();                         ///< runs a frame later, once the press has been handled
    int m_viewChangeSerial = 0;                           ///< bumped whenever a view is opened or closed
    int m_outsidePressSerial = -1;
    std::vector<Aestra::Audio::ViewType> m_outsidePressViews;
    /** @brief View > Gather Panels: every open panel and editor back fully inside the window. */
    void gatherPanels();
    /** @brief View > Reset Panel Positions: default geometry for every panel; editors re-centred. */
    void resetPanelPositions();

    /** @brief Begin dragging an overlay panel. */
    void beginPanelDrag(Aestra::Audio::ViewType view, const AestraUI::NUIPoint& mouseScreen);
    /** @brief Update the active overlay-panel drag. */
    void updatePanelDrag(Aestra::Audio::ViewType view, const AestraUI::NUIPoint& mouseScreen);
    /** @brief End the active overlay-panel drag. */
    void endPanelDrag(Aestra::Audio::ViewType view);

    /** @brief The panel owned for a floating view, or nullptr for other views. */
    std::shared_ptr<Aestra::Audio::WindowPanel> panelForView(Aestra::Audio::ViewType view);
    /** @brief Bring an open panel forward when another panel overlaps it from above; false if it was already in front (or closed). */
    bool raiseIfCovered(Aestra::Audio::ViewType view);
    /** @brief True when an open panel has another visible panel overlapping it from above (it is not in front). */
    bool isCovered(Aestra::Audio::ViewType view);
    /** @brief Push each panel key's Closed / Covered / Front look to the transport; redraws only on a change. */
    void syncPanelPresence();

    // One accessor per floating panel, existing so the descriptor table can name
    // a panel without friendship or type erasure. The five members are distinct
    // derived types (MixerPanel, PianoRollPanel, ArsenalPanel, TakesPanel), so they cannot share a member pointer; a pointer-to-member-
    // function is compile-checked, allocates nothing and carries no std::any or
    // std::function through the frame loop. Each is the upcast panelForView()
    // already performed inside its switch arm.
    std::shared_ptr<Aestra::Audio::WindowPanel> mixerWindowFor() const;
    std::shared_ptr<Aestra::Audio::WindowPanel> pianoRollWindowFor() const;
    std::shared_ptr<Aestra::Audio::WindowPanel> sequencerWindowFor() const;
    std::shared_ptr<Aestra::Audio::WindowPanel> takesWindowFor() const;
    /** @brief The app-owned surface store, or nullptr before AestraApp provides it. */
    Aestra::UISurfaceStoreFile* surfaceStore() const;
    /**
     * @brief The stored preference for a floating panel, or its per-panel
     * default when the user never moved, resized or maximized it. Never writes:
     * an absent entry stays absent until a real gesture arrives.
     */
    Aestra::UISurfaceGeometry panelPreference(Aestra::Audio::ViewType view) const;
    /** @brief Persist a captured preference (save-on-change, shared store). */
    void savePanelPreference(Aestra::Audio::ViewType view, const Aestra::UISurfaceGeometry& preference);
    /**
     * @brief Show a panel from its preference: setBounds from
     * resolveSurfacePlacement against the current region, and derive the
     * widget maximized flag from the preference — never the reverse.
     * @return The applied bounds, or the panel's current bounds when the
     * region is degenerate (nothing is moved then).
     */
    AestraUI::NUIRect applyPanelPreference(Aestra::Audio::ViewType view);
    /// A full-area editor takes everything under the transport, over the browser, and ignores stored geometry.
    /// Returns false for an ordinary floating panel.
    bool placeFullWindowPanel(Aestra::Audio::WindowPanel& panel);

    /** @brief Update the transport/UI audio-active state. */
    void setAudioStatus(bool active);
    /** @brief Get the transport bar widget. */
    Aestra::TransportBar* getTransportBar();
    /** @brief Get the compact transport VU visualizer. */
    std::shared_ptr<AestraUI::AudioVisualizer> getAudioVisualizer();
    /** @brief Get the transport waveform visualizer. */
    std::shared_ptr<AestraUI::AudioVisualizer> getWaveformVisualizer();
    /** @brief Get the preview engine used for browser audition. */
    Aestra::Audio::PreviewEngine* getPreviewEngine();
    /** @brief Get the shared track manager. */
    std::shared_ptr<Aestra::Audio::TrackManager> getTrackManager();
    /** @brief Get the track/timeline UI component. */
    std::shared_ptr<Aestra::Audio::TrackManagerUI> getTrackManagerUI();
    /** @brief Get the top-level mode toggle. */
    std::shared_ptr<AestraUI::NUISegmentedControl> getViewToggle();
    /** @brief Get the currently active pattern identifier. */
    Aestra::Audio::PatternID getActivePatternID() const;
    /** @brief Get the file-browser widget. */
    std::shared_ptr<AestraUI::FileBrowser> getFileBrowser() const;
    /** @brief Request timeline-aware transport play/start behavior. */
    void requestTransportPlay();
    /** @brief Start playback based on the current focus mode. */
    void playFromCurrentFocus();
    /** @brief Stop playback based on the current focus mode. */
    void stopFromCurrentFocus(bool hardStop = false);
    /** Log every playback-mode mirror when any of them changes (mode-drift probe). */
    void logModeStateIfChanged();
    /** @brief Pause playback based on the current focus mode. */
    void pauseFromCurrentFocus();

    /** @brief Bind the platform bridge used by file dialogs and native helpers. */
    void setPlatformBridge(AestraUI::NUIPlatformBridge* bridge);
    /** @brief Bind the live audio engine used by transport-aware panels. */
    void setAudioEngine(Aestra::Audio::AudioEngine* engine);
    /** @brief Bind hardware MIDI input; live notes follow the selected unit. */
    void setMidiInput(Aestra::Audio::MidiInputService* midiInput);
    /** @brief Propagate transport tempo to tempo-aware internal plugins. */
    void setPluginTempo(float bpm);
    /** @brief File > Import MIDI File: one pattern per MIDI track, one undo step (AestraContentMidiFile.cpp). */
    /// @p unit plays the notes (0: the unit being edited). @p place runs the import when it does more than add patterns.
    using MidiImportPlacer = std::function<bool(const std::shared_ptr<Aestra::Audio::ImportMidiPatternsCommand>&)>;
    bool importMidiFile(const std::string& path, Aestra::Audio::UnitID unit = 0, const MidiImportPlacer& place = {});
    /** @brief A sound or a MIDI file dropped on an Arsenal row, or on its floor (@p unit 0). */
    void dropFileOnArsenal(Aestra::Audio::UnitID unit, const std::string& path);
    /** @brief Files opened or dropped that hold notes: timeline drops place them, the browser's open imports them. */
    void wireMidiDrops();
    /** @brief File > Export Selected Pattern as MIDI: the active pattern to a .mid, written atomically. */
    bool exportActivePatternAsMidi(const std::string& path);
    /** @brief Get the playback graph controller for canonical graph invalidation. */
    Aestra::Audio::PlaybackGraphController* getPlaybackGraphController() const;

    /** @brief Reset the workspace back to the default starter project. */
    void resetToDefaultProject();  // Clear and recreate default tracks
    
    /** @brief Populate the project with demo tracks for testing. */
    void addDemoTracks();
    /** @brief Generate a temporary sine-wave WAV file for testing. */
    bool generateTestWavFile(const std::string& filename, float frequency, double duration);

    /** @brief Refresh the visible plugin list in the browser. */
    void refreshPluginList();
    /** @brief Map the scanned plugins onto the mixer dropdown's entry type. */
    std::vector<Aestra::Components::MixerPluginEntry> buildMixerCatalogEntries() const;
    /** @brief Give the inspector's per-click plugin finder its catalog, Recent/Favorites and full-list action. */
    void wirePluginFinders();
    /** @brief The same for the mixer strips' finder, plus the catalog refresh it asks for. */
    void wireMixerFinder(AestraUI::UIMixerPanel& mixerUI);
    /** @brief Open the full plugin list, seeded with a finder's search. */
    void openFullPluginList(const std::string& searchQuery, Aestra::Components::PaletteInsertTarget target);
    /** @brief Scan for plugins (the library's Scan button, the finders' "Scan for plugins"); one at a time. */
    void scanPlugins();
    /** @brief Show where a scan is on every surface that offers one. */
    void publishScanState(Aestra::Components::PluginScanState state, const std::string& status);
    /** @brief The full plugin list is open: it is modal, so nothing is drawn over it. */
    bool pluginPaletteOpen() const;
    /** @brief Refresh track/pattern/arsenal UI after an external project load. */
    void refreshProjectViews();
    double songPosition() const; ///< what a save writes: the song's playhead, in the Arsenal and Audition too
    void adoptProjectPosition(); ///< AestraContentPlacement.cpp: the last project's playhead places are forgotten
    /// Escape: the open mixer shows no channel selected. False when it had none.
    bool clearMixerSelection();
    /// Edit > Copy and Paste while the Arsenal owns the keys: hands it that key. False when the timeline should act.
    bool arsenalClipboardKey(AestraUI::NUIKeyCode key);

    /** @brief Start preview playback for a file-browser item. */
    void playSoundPreview(const AestraUI::FileItem& file);
    // Follow tempo in the browser's preview (AestraContentTempo.cpp).
    void wireFollowTempo();
    std::optional<Aestra::Audio::TempoFollow::Loop> previewLoop(const std::string& path) const;
    Aestra::Audio::PreviewResult startFilePreview(const std::string& path);
    struct StatedTempo { std::string path; double bpm = 0.0, seconds = 0.0; };
    const StatedTempo& statedTempoOf(const std::string& path) const; ///< the last file asked about is remembered
    mutable StatedTempo m_statedTempo;
    double m_previewStretch = 1.0; ///< how much faster than the file the preview plays
    /** @brief Stop the active file-browser preview. */
    void stopSoundPreview();
    /// True from playSoundPreview until the browser's preview stops: by a stop, at its end, at its time limit, or
    /// when another part of Aestra takes the preview voice.
    bool isSoundPreviewPlaying() const {
        return m_previewIsPlaying && m_previewOwnership.current() == PreviewOwner::BrowserPreview;
    }
    /** @brief A new Arsenal sampler row playing @p filePath (the preview dock's Add to Arsenal). */
    void addSampleToArsenal(const std::string& filePath);
    /** @brief Load a sample into the currently selected track. */
    void loadSampleIntoSelectedTrack(const std::string& filePath);
    void addSoundWhereYouAre(const std::string& filePath); ///< the dock's Add and File > Import: at the playhead, or a row in the Arsenal
    /** @brief Decode and publish a sample to an Arsenal unit off the UI/drop path. */
    void loadSampleIntoUnitAsync(Aestra::Audio::UnitID unitId, const std::string& samplePath, bool openEditorWhenReady);
    /** @brief Browse a folder in the Arsenal (AestraContentKit.cpp): a folder of sounds or one sound into a sampler. */
    void wireArsenalKit();
    void loadKitIntoUnit(Aestra::Audio::UnitID unit, const std::string& path, bool folder);
    /** @brief As a sample load commits: a kit load also sets the unit's kit folder, in the same undo step. */
    void applyKitSoundSource(Aestra::Audio::UnitID unit, uint64_t generation, Aestra::Audio::LoadSampleCommand& command);
    /** @brief Advance preview-state bookkeeping. */
    void updateSoundPreview();
    /** @brief Seek inside the active file preview. */
    void seekSoundPreview(double seconds);
    /** @brief Check whether file preview playback is active. */
    bool isPlayingPreview() const;
    /** @brief True while any non-transport audio playback drives visuals
        (file preview or Audition engine) — used by idle frame elision. */
    bool hasRealtimePlaybackVisuals() const;
    /** @brief Update the preview playhead visible in the UI. */
    void updatePreviewPlayhead();

    /// Today's bounce: stops the stream and renders on the UI thread. The fallback when the off-thread one cannot run.
    Aestra::Audio::BounceInPlaceResult bounceClipsInPlaceBlocking(const std::vector<Aestra::Audio::ClipInstanceID>& clipIds);
    /// FD-105 / FD-106: the long clip jobs (Denoise, Bounce in Place) the views start and show (AestraContentEditorPreview.cpp).
    void setClipJobHooks(Aestra::ClipJobUiHooks hooks);
    /// A clip job finished and changed the project: refresh the editor and the timeline.
    void clipJobApplied(Aestra::Audio::ClipInstanceID clip);
    /// Commit any pending editor gesture on @p clip against the CURRENT audio (no selection side effects).
    void finalizeClipEditorGesture(Aestra::Audio::ClipInstanceID clip);
    /** @brief Show a transient status pill (bottom-center overlay). */
    /// A project file was opened from the file browser (double-click, Enter). The app asks about unsaved work, then loads it.
    std::function<void(const std::string&)> onOpenProjectRequested;

    void showToast(const std::string& message); // one wait time for every toast (ToastStack.h)
    /// A toast with buttons, in the same bottom slot (the "no sound yet" notice; AestraContentEmptyNotice.cpp).
    void showActionToast(AestraUI::ActionToastSpec spec);
    void dismissLastingToast() { if (m_notificationToast) m_notificationToast->dismissLasting(); }
    /// Queues silent units for the "no sound yet" toast; it shows when the rules allow (once per unit, never while recording).
    void noteEmptySounds(const std::vector<Aestra::Audio::UnitID>& units);
    void noteArsenalPlay();
    void updateEmptySoundNotice();
    void wireEmptySoundNotice();
    Aestra::ArsenalEmptyNotice::Tracker m_emptyNotice;

    // Plugins that crashed (AestraContentPluginStopped.cpp): said once each, restarted when the user asks.
    void wirePluginRestart();
    void updateStoppedPlugins(double dt);
    void restartPlugins(const std::vector<std::shared_ptr<Aestra::Audio::IPluginInstance>>& plugins);
    void showStoppedState();
    double m_stoppedLookSeconds = 0.0;
    std::vector<std::weak_ptr<Aestra::Audio::IPluginInstance>> m_stoppedTold;    ///< the user has been told about these
    std::vector<std::weak_ptr<Aestra::Audio::IPluginInstance>> m_stoppedOnToast; ///< the last message was about these

    /** @brief Load an effect plugin onto the selected track. */
    void loadEffectToSelectedTrack(const std::string& pluginId);
    /** @brief Load an instrument plugin into Arsenal. */
    AestraUI::PluginLoadResult loadInstrumentToArsenal(const std::string& pluginId);
    /** @brief Load an instrument plugin into a specific Arsenal unit. */
    AestraUI::PluginLoadResult loadInstrumentIntoArsenalUnit(Aestra::Audio::UnitID unitId, const std::string& pluginId);
    /** @brief Toast and return a refused plugin load ("Couldn't load <name>: <reason>"). */
    AestraUI::PluginLoadResult reportPluginLoadFailure(const std::string& pluginName, const std::string& fallbackReason);
    /** @brief Open a pattern in the piano-roll editor. */
    // unitId: the unit to edit (a row's "Open in Piano Roll"); 0 resolves the pattern's own unit.
    // openedFromBeat: song beat of the timeline clip this open came from (<0 = not from a clip);
    // the editor's song-mode scrub/loop mapping lands in that clip when the playhead is elsewhere.
    void openPatternInPianoRoll(Aestra::Audio::PatternID patternId, Aestra::Audio::UnitID unitId = 0,
                                double openedFromBeat = -1.0);

    /** @brief Execute a Muse CLI command string through the grammar/parser pipeline. */
    Aestra::Audio::CommandResult executeMuseCommand(const std::string& input);

    /** @brief Set the session directory for the Muse command log. */
    void setMuseSessionDirectory(const std::string& path);

private:
    Aestra::Audio::UnitID resolveEditingUnitForPattern(Aestra::Audio::PatternID patternId) const;
    ViewFocus resolveTransportFocus() const;
    bool isTransportRolling() const;
    void handleTransportPlayRequest();
    void clearPendingCountIn();
    void updatePendingCountIn();
    void startPatternClipPreview(Aestra::Audio::PatternID patternId);
    void stopPatternClipPreview(bool restoreTimelineUi);
    enum class BrowserResizeTarget {
        None,
        FileRail,
        PatternRail
    };
    BrowserResizeTarget hitTestBrowserResizeTarget(const AestraUI::NUIPoint& mouseScreen) const;
    void updateBrowserResizeDrag(const AestraUI::NUIPoint& mouseScreen);
    float* getActiveBrowserWidthPrefPtr();
    const float* getActiveBrowserWidthPrefPtr() const;

    // Pattern loop length helpers
    double getActivePatternLengthBeats() const;
    void updatePatternLoopLength(Aestra::Audio::PatternID patternId);
    /// Each frame: when the open pattern's length changed with no edit in a panel (undo, redo, Muse), what plays and the
    /// Arsenal's grid follow it.
    void followPatternLength();
    std::pair<uint64_t, double> m_patternLengthSeen{0, 0.0}; ///< the open pattern and its length at the last frame

    std::shared_ptr<AestraUI::NUIComponent> m_workspaceLayer;
    std::shared_ptr<OverlayLayer> m_overlayLayer;

    std::shared_ptr<Aestra::TransportBar> m_transportBar;
    Aestra::Audio::Harmony::SongKeyWatch m_songKeyWatch; ///< the key offered while the song has none
    
    // View focus toggle (Arsenal/Timeline segmented control)
    std::shared_ptr<AestraUI::NUISegmentedControl> m_viewToggle;
    std::shared_ptr<AestraUI::NUILabel> m_scopeLabel;
    

    
    std::shared_ptr<AestraUI::NotificationToast> m_notificationToast;

    // Browser section
    std::shared_ptr<AestraUI::NUISegmentedControl> m_browserToggle;
    std::shared_ptr<AestraUI::FileBrowser> m_fileBrowser;
    std::shared_ptr<AestraUI::PluginBrowserPanel> m_pluginBrowser;
    std::shared_ptr<AestraUI::UIPluginPalettePanel> m_pluginPalette; ///< the finder's full list, made on first use
    std::shared_ptr<AestraUI::FilePreviewPanel> m_previewPanel;
    std::shared_ptr<Aestra::Audio::PatternBrowserPanel> m_patternBrowser;
    float m_fileBrowserWidthPref{-1.0f};
    float m_patternBrowserWidthPref{-1.0f};
    bool m_browserResizing{false};
    BrowserResizeTarget m_browserResizeTarget{BrowserResizeTarget::None};
    float m_browserResizeStartX{0.0f};
    float m_browserResizeStartFileWidth{0.0f};
    float m_browserResizeStartPatternWidth{0.0f};
    std::shared_ptr<AestraUI::AudioVisualizer> m_audioVisualizer;
    std::shared_ptr<AestraUI::AudioVisualizer> m_waveformVisualizer;
    std::shared_ptr<Aestra::Audio::TrackManager> m_trackManager;
    std::shared_ptr<Aestra::Audio::TrackManagerUI> m_trackManagerUI;
    // The single writer of the playback-mode mirrors. Declared after m_trackManager
    // (it holds a reference to it), so it is destroyed first.
    std::unique_ptr<Aestra::Audio::PlaybackContextController> m_playbackContext;
    AestraUI::NUIPlatformBridge* m_platformBridge = nullptr;
    Aestra::Audio::AudioEngine* m_audioEngine = nullptr;
    Aestra::Audio::MidiInputService* m_midiInput = nullptr;

    Aestra::SelectionModel m_selectionModel;
    bool m_patternFromBrowser = false; // the pattern browser is changing the active pattern: select no unit (spec decision 2)
    std::shared_ptr<Aestra::Audio::MixerPanel> m_mixerPanel;
    std::shared_ptr<Aestra::Audio::PianoRollPanel> m_pianoRollPanel;
    // Musical typing: QWERTY plays the piano roll's editing unit live.
    Aestra::KeyboardNoteInput m_keyboardNoteInput;
    std::shared_ptr<Aestra::Audio::ArsenalPanel> m_sequencerPanel;
    std::shared_ptr<Aestra::Audio::TakesPanel> m_takesPanel;
    std::shared_ptr<AestraUI::PluginUIController> m_pluginController;
    std::shared_ptr<AestraUI::UIRoutingMap> m_routingMapPanel;

    // Temp files for Audition (v4.0)
    std::vector<std::string> m_tempFiles;

    // Audition Mode
    std::shared_ptr<Aestra::Audio::AuditionEngine> m_auditionEngine;
    std::shared_ptr<Aestra::AuditionHub> m_auditionPanel;
    Aestra::AuditionHooks m_auditionHooks;
    Aestra::BrowserAside m_browserAside; ///< the browser is out of the way while Audition is open

    std::unique_ptr<Aestra::Audio::PreviewEngine> m_previewEngine;
    /// The one preview owner at a time (browser / clip editor / Audition / Sample Editor); UI thread only.
    PreviewOwnership m_previewOwnership;
    std::string m_versionPreviewPath; ///< the bounce togglePreviewFile started, while Versions owns the preview voice
    /// Register each preview owner's takeover callback (resets ITS UI only) — called once both editors exist.
    void wirePreviewOwnership();
    /// Claim the preview voice for Audition and stop the PreviewEngine voice it replaces, if browser/clip had it.
    PreviewOwner claimAuditionPreview();
    /// Before transport Play resumes Audition: silences every other preview, so only the Audition engine is heard.
    void stopPreviewsForAudition();
    Aestra::MusicalTypingController m_musicalTyping;
    bool m_spaceShortcutLatched{false};
    bool m_audioActive = false;

    // View state
    ViewState m_viewState;
    ViewFocus m_viewFocus = ViewFocus::Timeline;
    // Where Delete/Backspace/Escape/F2/Ctrl+A go: the surface last pressed in (the piano roll overlay never takes
    // widget focus and leaves m_viewFocus alone, so the view focus cannot say which one the user is working in).
    WorkspaceFocusModel::KeySurface m_keySurface = WorkspaceFocusModel::KeySurface::Workspace;
    bool m_pianoRollWasShown = false;
    void applyKeySurfaceEvent(WorkspaceFocusModel::KeySurfaceEvent event);
    void publishKeyOwner(); // hands the owner to the panels' key-owner tick (WorkspaceFocusModel::setCurrentKeyOwner)
    void syncKeyOwner();
    ViewFocus m_previousViewFocus = ViewFocus::Timeline;
    uint32_t m_lastSelectedChannelId = 0xFFFFFFFFu;
    // Fingerprint of the mixer's displayed state; the per-frame engine->view
    // sync only runs when this changes (see onUpdate), so an idle mixer stops
    // re-dirtying every frame.
    uint64_t m_lastMixerFingerprint = 0;

    // Sound preview state
    bool m_previewIsPlaying = false;
    std::chrono::steady_clock::time_point m_previewStartTime{};
    double m_previewDuration = 300.0;
    std::string m_currentPreviewFile;
    std::vector<float> m_transportWaveformScratch;

    // Playback state persistence
    bool m_patternClipPreviewActive{false};
    std::string m_lastModeProbe;
    Aestra::Audio::PatternID m_previewPatternId{};
    bool m_countInEnabled{false};
    bool m_forcedMetronomeForCountIn{false};
    // Count-in completion gate: the engine applies the start command
    // asynchronously (a block or two), so the app waits for the metronome to
    // be observed ACTIVE before treating its absence as "finished".
    bool m_countInFullyStarted{false};
    int m_countInStartupFrames{0};

    std::shared_ptr<Aestra::Audio::SampleEditorPanel> m_sampleEditorPanel;
    std::shared_ptr<Aestra::Audio::AudioClipEditorPanel> m_audioClipEditorPanel;
    AestraUI::NUIRect m_sampleEditorRect{0.0f, 0.0f, 640.0f, 430.0f};

    // Playback graph controller - single authoritative drain for graph rebuilds
    std::unique_ptr<Aestra::Audio::PlaybackGraphController> m_playbackGraphController;

    // Scoped connections for playback-critical callback lifecycle safety
    Aestra::Events::ScopedConnections m_connections;
    Aestra::Audio::UnitID m_sampleEditorUnitId{0};
    /// The unit whose Sample Editor Preview actually started: selection (above) can be cleared or changed while
    /// it sounds (opening the clip editor clears it), so stops must address this retained ID, not the selection.
    Aestra::Audio::UnitID m_samplePreviewUnitId{0};
    bool m_sampleEditorDragging{false};
    AestraUI::NUIPoint m_sampleEditorDragStartMouse{0.0f, 0.0f}; // window-absolute
    AestraUI::NUIRect m_sampleEditorDragStartRect{0.0f, 0.0f, 0.0f, 0.0f};

    void openSampleEditorForUnit(Aestra::Audio::UnitID unitId, const std::string& samplePath);
    void openAudioClipEditor(Aestra::Audio::ClipInstanceID clipId);
    /** V8-W5: render the clips' track output, replace them with it, tell the user the outcome. */
    void bounceClipsInPlace(const std::vector<Aestra::Audio::ClipInstanceID>& clipIds);
    /// AudioEngine::bounceRangeToWav with the live stream paused around it (AestraContentBounce.cpp).
    bool bounceRangeWithStreamPaused(double startBeat, double endBeat, const std::string& path, int32_t trackId);
    void syncSampleEditorToUnit(Aestra::Audio::UnitID unitId);
    Aestra::ClipJobUiHooks m_clipJobHooks;
    void wireEditorActions(); ///< normalize, reverse, Preview in both editors (AestraContentEditorPreview.cpp)
    void updateDspLoadReadout(double dt); ///< feeds the transport's DSP load (AestraContentMeters.cpp)
    /// Per-frame services that live outside this (size-pinned) file: the DSP load readout and, every two seconds, a
    /// MIDI port rescan so a controller plugged in after startup is picked up (#456). AestraContentMeters.cpp.
    void updateFrameServices(double dt);
    /** @brief Connect the transport bar's KEY module (AestraContentKey.cpp); showKeyModule() keeps it in step each frame. */
    void wireKeyModule();
    void wireRecordAids(); ///< Loop record and Punch (AestraContentRecordAids.cpp)
    void releaseRecordCallbacks(); ///< the recorder's callbacks into this, before teardown
    bool canRecordNotes() const; ///< a sound is selected and the song, not a pattern, is what plays
    void updateNotesRecording(); ///< each frame: follow a MIDI take, and put it on the timeline when it ends
    Aestra::Audio::NotesRecorder m_notesRecorder;
    Aestra::Audio::PunchWindow m_notesPunch; ///< for the notes take now running, set when it starts
    void showKeyModule();
    double m_midiPortPollSeconds = 0.0;
    Aestra::DspLoadReadout m_dspLoad;
    float m_dspDrawn = -1.0f;      ///< the DSP percent last handed to the transport bar (-1: none yet)
    double m_dspSinceDrawn = 0.0;  ///< seconds since then
    Aestra::SamplerEditHistory m_samplerEdits; ///< undo for the Sample Editor's controls
    void enqueueMainThreadTask(std::function<void()> task);
    // AestraContentImport.cpp: the sample decodes on a worker thread, the clip is placed on the main one.
    void placeSampleOnTimeline(Aestra::Audio::ClipSourceID sourceId, const std::string& filePath);
    std::unordered_set<std::string> m_sampleImportsInFlight; ///< main thread only
    void drainMainThreadTasks();
    void clearMainThreadTasks();

    // Heap-shared so scanner workers can queue work without dereferencing
    // AestraContent; queued tasks capture weak_from_this() and no-op once destroyed.
    std::shared_ptr<ContentTaskQueue> m_mainThreadTasks{std::make_shared<ContentTaskQueue>()};
    std::mutex m_sampleUnitLoadGenerationsMutex;
    std::unordered_map<Aestra::Audio::UnitID, uint64_t> m_sampleUnitLoadGenerations;
    struct PendingKitSource {
        uint64_t generation = 0;  ///< the sample load it belongs to
        std::string previousFolder, previousSet, newFolder, sound;  ///< sound: the one loading; a folder's first plays once it is in
        std::string loadedNote;  ///< a folder: "Loaded N sounds from X", said once the first sound is in
    };
    std::unordered_map<Aestra::Audio::UnitID, PendingKitSource> m_pendingKitSources;  ///< main thread only

    Aestra::Audio::CommandParser m_commandParser;
    std::unique_ptr<Aestra::Audio::SessionLog> m_sessionLog;
};
