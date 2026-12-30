// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../Core/TransportSeek.h"
#include "../AestraCore/include/AestraLog.h"
#include "../Core/UIState.h"
#include "../Core/UISurfaceStore.h"
#include "../Settings/MissingAssetsDialog.h"
#include "AestraAudioController.h"
#include "AestraContent.h"
#include "AestraFileDialog.h"
#include "AestraWindowManager.h"
#include "AudioDeviceNotice.h"
#include "AutosaveManager.h"
#include "BounceService.h"
#include "ClipJobBoard.h"
#include "Commands/MuseService.h"
#include "Commands/MuseSocketServer.h"
#include "DenoiseService.h"
#include "JournalManager.h"
#include "MuseRenderOffload.h"
#include "Playback/NoteScheduleKeeper.h"
#include "ProjectDocumentState.h"
#include "ProjectSerializer.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

/**
 * @brief Main application class
 *
 * Manages the lifecycle of all AESTRA subsystems and the main event loop.
 * Refactored to delegate to AestraWindowManager and AestraAudioController.
 */
#include "MainThreadQueue.h"
#include "../Core/RecoveryInfo.h"
#include "../Core/VersionEdits.h"
#include "../Panels/AuditionBounceTile.h"
namespace Aestra {
struct ReportDetails;
enum class RecoveryResponse;
enum class DialogResponse;
class RecoveryDialog;
class MuseRenderOffload;
class UpdateNotifier;
class SettingsDialog;
class AboutPanel;
class ProjectLoadingOverlay;
struct ProjectOpenJob;
struct DemoSongDownload;
struct CollectJob;
struct FirstRunAnswers;
class FirstRunCard;
struct ContentPackResult;
namespace Audio { class TakesPanel; class DecodedProjectAssets; }
}
namespace AestraUI { class NUIContextMenu; }

class AestraApp {
public:
    AestraApp();
    ~AestraApp();

    /**
     * @brief Initialize all subsystems
     * @param projectPath Optional path to project file to load on startup
     */
    bool initialize(const std::string& projectPath = "");

    /**
     * @brief Main application loop
     */
    void run();

    /**
     * @brief Shutdown all subsystems
     */
    void shutdown();

    /**
     * @brief Access content manager (needed for audio callbacks)
     */
    std::shared_ptr<AestraContent> getAestraContent() const { return m_content; }
    Aestra::Audio::AudioEngine* getAudioEngine() const {
        return m_audioController ? m_audioController->getEngine() : nullptr;
    }

    /**
     * @brief Register the project.* Muse host verbs (save, open, new).
     *
     * Defined in ProjectLifecycle.cpp, not here: the verbs need this class's
     * private save/load path, and AestraApp.cpp is pinned at its exact line count
     * by Tests/Guards/file_size_baseline.txt. A member function can be defined in
     * any translation unit, so the capability surface lives in its own file and
     * the menu items it replaced are gone from this one.
     *
     * These are host verbs rather than built-ins because ProjectSerializer lives
     * in Source/ and AestraAudio must not depend upward. That also means they are
     * genuinely absent from a headless MuseRepl: there is no application there to
     * register them.
     */
    void registerMuseProjectVerbs(Aestra::Audio::MuseService& service);

    // Helpers exposed for easier refactoring.
    //
    // These return std::nullopt rather than a substitute path when the app-data
    // directory cannot be resolved. They used to fall back to the process
    // working directory, which produced a different but equally valid-looking
    // path that callers and the log could not distinguish from the real one —
    // the mechanism behind both #675 defects. Callers must now decide what a
    // missing app-data location means for them (#676).
    static std::optional<std::string> getAppDataPath();
    static std::optional<std::string> getAutosavePath();
    static std::optional<std::string> getLegacyAutosavePath();
    static std::optional<std::string> getCrashFlagPath();
    static void writeCrashFlag();
    static void clearCrashFlag();
    static bool isCrashedSession();
    static std::optional<std::string> activeCrashFlagPath();

    /// The autosave path, or an empty string when it cannot be resolved.
    /// Empty disables autosave downstream (AutosaveManager treats an empty
    /// override as "not set"), which is the correct degraded behaviour:
    /// no autosave beats an autosave written somewhere unexpected.
    std::string autosavePathOrEmpty();
    std::optional<std::string> autosavesRootPath();
    void retargetAutosavePath();

private:
    enum class ProjectLoadSource { Canonical, Recovery, Snapshot };

    // Initialization helpers (extracted from initialize() for readability)
    bool transitionToInitializing();
    bool initializePlatformAndWindow(const Aestra::UIState& uiState);
    bool initializeAudio();
    void initializeContent();
    /// The one place the autosave interval is decided (#646). Both the initial
    /// setup and reinitAutosaveManager() resolve through this.
    std::chrono::seconds resolveAutosaveInterval();
    void initializeAutosave(bool enabled);
    void initializeJournal(bool enabled);
    std::string journalPathForDocument() const;
    void buildRecoveryDialog(); // lightweight — needed during startup
    void buildMissingAssetsDialog(); // lightweight — needed before the first project load (T-7)
    void buildProjectBrowserDialog(); // File > Open Project: Aestra project browser (#19, slice 1)
    void buildFirstRunCard();   // Muse's greeting, once (FirstRunSetup.cpp, SPEC-021)
    void offerCrashReport();    // after a crash: may Aestra send a report? (AestraAppCrashReport.cpp)
    void offerFirstRun();       // waits for recovery and any other question to be answered first
    void applyFirstRun(const Aestra::FirstRunAnswers& answers);
    std::shared_ptr<Aestra::FirstRunCard> m_firstRunCard;
    void buildFilePicker(); // Aestra's own file picker, for every open/import that used the system picker (FilePickerWiring.cpp)
    /// Relink in Aestra's picker (Browse… = the system picker); falls back to the system picker without one.
    void relinkMissingAsset(const Aestra::MissingAssetsDialog::MissingEntry& entry);
    void relinkMissingAssetFrom(const Aestra::MissingAssetsDialog::MissingEntry& entry, const std::string& chosenPath);
    // Main-thread hop for workers (the dialog's picker+decode run off-thread so
    // the event loop never blocks behind a native dialog).
    // @return true if the task was queued; false if rejected (null task or shutdown in progress).
    bool enqueueMainThreadTask(std::function<void()> task);
    void drainMainThreadTasks();
    // Idle frame elision (labs/perf/idle-frame-elision-spec.md)
    bool shouldRenderThisFrame();
    std::chrono::steady_clock::time_point m_lastPresentedFrame{};

    void buildSettingsAndDialogs();  // heavy — deferred until first open
    void ensureSettingsAndDialogs(); // lazy guard
    void openSettings(const std::string& pageId = {}); // builds the dialogs if needed, then shows Settings
    void openAboutPanel();
    void openViewMenu(); ///< View: the other workspaces, every panel, the window
    void buildMenuBar();
    void initializePlugins();
    void loadOrRecoverProject(const std::string& projectPath, bool crashedSession);
    void restoreUIState(const Aestra::UIState& uiState);
    bool transitionToRunning();

    // Glue logic
    void setupCallbacks();
    void connectAudioToUI();
    void finalizeAudioSetup(); // Deferred after window shown for instant startup
    void applyPersistedEngineSettings(); // #649: startup owns DSP config, not the dialog

    // Project management
    // New and Open are the bodies of what were inline File-menu lambdas; the
    // menu items and the project.* Muse verbs both call these, so there is one
    // implementation. Defined in ProjectLifecycle.cpp.
    void createNewProject();
    /** @brief Ask "Save <name> before <what>?" when the project has unsaved changes, then run
        @p proceed after a save that landed or after Don't Save; Cancel runs nothing (FD-50). */
    void confirmLeaveProject(const std::string& what, std::function<void()> proceed);
    ProjectSerializer::LoadResult openProjectFromPath(const std::string& path);
    /// Open from the UI with the loading screen (ProjectOpenWithProgress.cpp): the project's audio decodes on a
    /// worker while the Aestra mark animates over the dimmed window, then openProjectFromPath runs with that audio.
    /// The Muse verb, startup and recovery loads stay synchronous (they still decode in parallel inside the load).
    void openProjectWithProgress(const std::string& path);
    void finishProjectOpen(const std::shared_ptr<Aestra::ProjectOpenJob>& job);
    bool isProjectOpenInFlight() const { return m_projectOpen != nullptr; }
    void stopProjectOpenWorker(); ///< cancel and join the decode worker, if any (shutdown)
    /// Recent projects (ProjectLifecycle.cpp): remember a project opened or saved as the document, and
    /// File > Open Recent listing them (newest first, missing files left out).
    void rememberRecentProject(const std::string& path);
    void addOpenRecentMenu(AestraUI::NUIContextMenu& menu);
    void addDemoSongItem(AestraUI::NUIContextMenu& menu); // DemoSong.cpp
    void openDemoSong(); ///< fetches it first when it is not on this computer yet
    void demoSongArrived(const Aestra::ContentPackResult& result);
    void stopDemoSongDownload();
    /// File > Import MIDI File..., Export Audio..., Export Selected Pattern as MIDI... (MidiFileMenu.cpp).
    void addImportExportMenu(AestraUI::NUIContextMenu& menu);
    /// The timeline's view in the project's UI state: track heights (ProjectLifecycle.cpp).
    void captureTimelineView(ProjectSerializer::UIState& state) const;
    /// Destructive timeline actions (Delete Lane, Delete Track on rows with clips) ask through the app's dialog.
    /// Wired at startup; the dialog itself is built on first use (it lived in the lazy builder, so until Settings or
    /// Export had been opened such deletes ran unasked).
    void wireTimelineConfirmations();
    Aestra::ConfirmationDialog* askFirst(const std::string& title, const std::string& message,
                                         const std::string& confirmLabel, std::function<void(bool)> onResult);
    void wireArsenalConfirmations();
    void applyTimelineView(const ProjectSerializer::UIState& state);
    void requestClose();
    /// Save, or Save As when the document has no path yet. Save As shows a
    /// picker off the UI thread, so the outcome arrives through @p onDone
    /// (true = written) on the UI thread, possibly frames later.
    void saveCurrentProject(std::function<void(bool)> onDone = {});
    void saveProjectAs(std::function<void(bool)> onDone = {});
    /// Writes the project to a new file and stays on the open one (its saved state unchanged).
    void saveProjectCopy();
    void addSaveCopyItems(AestraUI::NUIContextMenu& menu); // CollectSong.cpp
    void collectAndSave();
    /// Whether @p audioFile belongs to a song whose files are being copied right now.
    bool isBeingCollected(const std::string& audioFile) const;
    /// Show a native picker without blocking the UI thread; @p onPicked runs on
    /// the UI thread (empty = cancelled). One picker at a time: returns false,
    /// without calling @p onPicked, if one is already open.
    bool pickFileAsync(Aestra::FileDialogCall call, std::function<void(const std::string&)> onPicked);
    /// A system file window is still open (it answers on its own thread, and the app stays usable meanwhile).
    bool systemPickerOpen() const;
    ProjectSerializer::LoadResult loadProjectFromPath(const std::string& path,
                                                      ProjectLoadSource source = ProjectLoadSource::Canonical,
                                                      const std::string& canonicalPath = "");
    void beginProjectLoadAttempt();
    void recordProjectLoadAttempt(const ProjectSerializer::LoadResult& result,
                                  ProjectLoadSource source);
    void clearProjectLoadReport();
    ProjectSerializer::LoadResult applyLoadedProject(const std::string& path,
                                                     ProjectLoadSource source,
                                                     const std::string& canonicalPath,
                                                     ProjectSerializer::LoadResult result);
    ProjectSerializer::LoadResult loadProject();
    bool saveProject();
    void sayNotOpened(const std::string& path, bool needsNewer);
    void protectOpenedFile(const ProjectSerializer::LoadResult& result); ///< from Save, when it holds what is not loaded
    void sayWhatStillLoads(); ///< names the plugins still loading their sound after a song opened
    bool savedEverything(bool saved) const; ///< safe to leave the song: false when a plugin's settings were missed
    bool sayNotSaved(); ///< tells the user a save failed; always false
    bool saveProjectToPath(const std::string& path, bool establishCanonical = false);
    ProjectSerializer::SerializeResult
    serializeCurrentProject(int indentSpaces, const ProjectSerializer::UIState* uiState = nullptr,
                            const Aestra::Audio::PluginStateCaptureFn* capturer = nullptr) const;
    Aestra::Audio::AutosaveManager::SerializerFunc makeAutosaveSerializer(std::function<bool()> stopping);
    Aestra::Audio::AutosaveManager::SerializerFunc makeSyncAutosaveSerializer();
    bool saveActiveTakeSnapshot(const ProjectSerializer::UIState* uiState = nullptr,
                                std::vector<std::string>* pluginsNotRead = nullptr);
    bool createTakeFromCurrentProject(bool newBranch = false);
    /**
     * @brief Loads a version's snapshot into the open project.
     * @param saveCurrent When false the working state is left behind (the user chose Discard in the switch prompt).
     */
    ProjectSerializer::LoadResult switchToTake(const std::string& takeId, bool saveCurrent = true);
    /**
     * @brief A user asked to open a version: asks first when the project has moved on from it (SPEC-017 scope 5).
     * @return whether the version was opened, the user declined, or the switch failed — the panel says which.
     */
    Aestra::VersionEdits::OpenOutcome requestSwitchToTake(const std::string& takeId);
    /** @brief The panel's word for a switch that was attempted: opened, or failed with its reason logged. */
    Aestra::VersionEdits::OpenOutcome reportSwitch(const ProjectSerializer::LoadResult& result);
    bool branchFromTake(const std::string& takeId);
    void wireTakesPanel();
    void reinitAutosaveManager();
    ProjectSerializer::UIState captureUIState() const;
    double projectTempo() const;
    void applyUIState(const ProjectSerializer::UIState& state);
    void updateWindowTitle();
    void startExport();
    /** @brief Delete recording files this session can no longer reference
     *  (discarded takes in unsaved projects). Runs at project New/Open
     *  boundaries, where no crash recovery is pending and the on-disk project
     *  is the keeper — never at shutdown, which may still serve recovery.
     *  Files referenced by a live clip or by the saved project on disk are
     *  always kept. @p keeperProjectPath overrides the project file consulted
     *  as the on-disk keeper (used after a successful Open, where the document
     *  path has already moved to the newly loaded project). */
    void cleanupUnreferencedRecordings(const std::string& keeperProjectPath = "");
    /** @brief Push the project name and saved state to the title bar. */
    void pushProjectStatus();
    void wireVersionsPanel(Aestra::Audio::TakesPanel& panel);
    void refreshVersionChip();
    void wireAudition();
    void stopBounceWorker(); ///< cancel and join the Audition bounce worker, if any
    void ensureMuseRenderOffload();  ///< the snapshot runner exists with or without a Muse socket (Bounce in Place uses it)
    void installClipJobs();          ///< FD-105 / FD-106: Denoise and Bounce in Place off the UI thread (AestraAppClipJobs.cpp)
    void installMuseClipJobVerbs();  ///< denoise_clip and bounce_in_place answered through deferred replies
    void installMuseRenderOffload(); ///< FD-104: Muse renders come from a snapshot in MuseRepl (AestraAppMuseRender.cpp)
    std::thread m_bounceThread;
    std::shared_ptr<Aestra::BounceJob> m_bounceJob;
    std::shared_ptr<Aestra::ProjectOpenJob> m_projectOpen; ///< an open whose audio is decoding (openProjectWithProgress)
    std::thread m_projectOpenThread;
    std::shared_ptr<Aestra::CollectJob> m_collectJob; ///< set while a song's files are being copied into its own folder
    std::shared_ptr<Aestra::DemoSongDownload> m_demoSongDownload; ///< set while the demo song is coming down
    std::shared_ptr<Aestra::ProjectLoadingOverlay> m_projectLoadingOverlay;
    const Aestra::Audio::DecodedProjectAssets* m_predecodedAssets = nullptr; ///< set only around that open's final load
    Aestra::RecoveryInfo::Info recoveryInfoFor(const std::string& originalProjectPath, const std::vector<std::string>& candidates);
    /// The recovery card's player for unfinished recordings (AestraAppRecovery.cpp): preview engine, shapes read on a worker.
    void wireRecordingPreview(Aestra::RecoveryDialog& dialog);
    void offerAgainNextStart(const std::vector<std::string>& autosaves);
    void onRecoveryResponse(Aestra::RecoveryResponse response, const std::string& autosavePath, const std::string& projectPath,
                            bool hasRequestedProject, const std::string& originalProjectPath, const std::vector<std::string>& candidates);
    void showVersionPicker(float x);
    /** @brief Asks what to do with steps the open version does not have, then switches (SPEC-017 scope 5). */
    void showVersionSwitchPrompt(const std::string& takeId, const Aestra::VersionEdits::State& edits);
    /** @brief Steps the open version recorded, and whether the project has moved on from it. Cheap between changes. */
    Aestra::VersionEdits::State currentVersionEdits();
    /// The unsaved-work prompt (close, open, new): the shared history sheet with the unsaved steps (AestraAppVersions.cpp).
    void showUnsavedPrompt(Aestra::ConfirmationDialog& dialog, const std::string& what,
                           std::function<void(Aestra::DialogResponse)> answer);
    /** The open version's log, the commands it was saved with, and the history evictions seen then. */
    Aestra::VersionEdits::Baseline m_versionBaseline;
    Aestra::VersionEdits::State m_versionEdits;
    uint64_t m_versionEditsMutation{0}; ///< the history's mutation count the cached answer was measured at
    bool m_versionEditsStale{true};
    /** The manifest read behind the chip: the frame loop asks, so an unchanged file is not read again. */
    std::string m_versionManifestPath;
    uint64_t m_versionManifestMtime{0};
    uint64_t m_versionManifestSize{0};
    bool m_versionManifestKnown{false};
    /** @brief Writes the working state aside so a switch that fails can hand it back; empty when it could not. */
    std::string stageWorkingState();
    /** @brief Puts a staged session, or the canonical file, back after a switch failed part-way. */
    void restoreWorkingState(const std::string& stagedPath);
    static std::string getRecoveryMarkerPath(const std::string& autosavePath);
    static std::string readCrashFlagToken();
    static std::string readRecoveryOriginalProjectPath(const std::string& recoveryMarkerPath,
                                                       const std::string& expectedSessionToken);
    void writeRecoveryMarkerForAutosave(const std::string& autosavePath, const std::string& canonicalProjectPath) const;

private:
    std::shared_ptr<AestraWindowManager> m_windowManager;
    std::unique_ptr<AestraAudioController> m_audioController;
    // Queues notes while run() is parked in a present or a frame sleep: a window on a hidden desktop
    // workspace blocks the present for up to a second, longer than the note lookahead.
    std::unique_ptr<Aestra::Audio::NoteScheduleKeeper> m_noteScheduleKeeper{
        std::make_unique<Aestra::Audio::NoteScheduleKeeper>([this] { // refills only while run() is parked
            if (auto* engine = m_audioController ? m_audioController->getEngine() : nullptr) engine->refillNoteSchedule();
        })};

    // Muse socket entry (opt-in via AESTRA_MUSE_PORT): agents drive the live
    // session through the same command system as the UI. Socket IO runs on
    // its own thread; requests execute on the main thread once per frame.
    std::unique_ptr<Aestra::Audio::MuseService> m_museService;
    std::unique_ptr<Aestra::Audio::MuseSocketServer> m_museSocketServer;
    std::unique_ptr<Aestra::MuseRenderOffload> m_museRenderOffload; // after the service: torn down first
    std::unique_ptr<Aestra::ClipJobBoard> m_clipJobBoard;           // the services below report to it: declared first
    std::unique_ptr<Aestra::DenoiseService> m_denoise;
    std::unique_ptr<Aestra::BounceService> m_bounce;
    std::optional<Aestra::JSON> m_projectLoadReport;

    // Main-thread task queue (worker → UI hop). Heap-shared so DETACHED
    // workers (the relink picker+decode run off-thread) never touch a
    // half-destroyed app: they hold a copy of this shared_ptr, so the mutex,
    // the queue, and the shutdown gate outlive AestraApp itself. Workers and
    // their queued UI work must only use this struct plus other shared_ptrs
    // (track manager, dialog) — never raw `this` or plain members.
    std::shared_ptr<Aestra::MainThreadQueue> m_mainThreadQueue{std::make_shared<Aestra::MainThreadQueue>()};
    void startMuseSocketIfConfigured();
    // Updates (AestraAppUpdates.cpp): the background check and its one notification.
    void startUpdateChecks();
    void stopUpdateChecks();
    void addUpdatesPage(Aestra::SettingsDialog& dialog); // Settings > Updates
    std::shared_ptr<Aestra::UpdateNotifier> m_updateNotifier;
    // Audio interface lost / back (AestraAppAudioStatus.cpp, #650): tells the user in a toast.
    void watchAudioDevice();
    void showAudioNotice(const Aestra::AudioDeviceNotice& notice);
    void soundStarted(); // after a stop or a failed start: the status, and an end to "No sound"
    Aestra::ReportDetails collectReportDetails() const;
    std::string reportDetails() const; // the computer, for a bug report (AestraAppReportDetails.cpp)
    void logReportDetails() const;
    void logComputer() const; // what is known before the window: a start that fails at the window has it in its log too
    void copyReportDetails();
public:
    std::string startProblem() const; // why initialize() failed, for the user; empty when it was not the window
private:
    void announceAudioUnavailableAtStart(bool streamOpened); // no real device at startup: say so, once
    Aestra::AudioDeviceNoticeState m_audioDeviceNotice;

    // Declared before m_content so it outlives every surface that reads it (reverse destruction order).
    std::unique_ptr<Aestra::UISurfaceStoreFile> m_uiSurfaceStore;
    /// V8-C14 step 5c: set only when the one-time ui_state.json rail-width
    /// import could not be saved to the surface store. The shutdown UIState is
    /// default-constructed, so without carrying the value through, that save
    /// would overwrite the legacy width with the default and the next launch
    /// would see NothingToImport — the width would be unrecoverable.
    std::optional<float> m_unimportedLegacyBrowserWidth;
    std::shared_ptr<AestraContent> m_content;
    std::shared_ptr<Aestra::ILogger> m_asyncLogger;

    bool m_running;
    Aestra::ScrubSeek m_scrubSeek; ///< turns a playhead drag into seeks
    bool m_pendingClose{false};
    int m_exitSignal{0};                  // the SIGTERM/SIGINT that ended the run loop, or 0
    bool m_keepSessionForRecovery{false}; // signal exit + emergency autosave written: keep the crash flag
    Aestra::ProjectDocumentState m_documentState;
    std::atomic<uint64_t> m_documentGeneration{1}; // bumped on every successful project/Take load; nonzero so 0 stays "unchecked"

    // Auto-save
    Aestra::Audio::AutosaveManager m_autoSaveManager;

    // State journal (SPEC-033): coalesced diff frames beside the autosave.
    Aestra::Audio::JournalManager m_journalManager;

    // Window title state (to avoid updating every frame)
    std::string m_lastWindowTitle;
    bool m_lastModifiedState{false};

    // Recovery state (for deferred project loading during startup)
    std::string m_pendingAutosavePath;
    std::string m_recoverySessionToken;
    std::string m_previousRecoverySessionToken;
    bool m_recoveryHandled{false};

    // Lifetime token — set to false during shutdown so async callbacks can bail
    std::shared_ptr<bool> m_aliveToken;

    std::shared_ptr<Aestra::AboutPanel> m_aboutPanel;

    // Startup optimization flags
    bool m_audioStreamReady = false;
    bool m_audioConfigSynced = false;
    bool m_rtStateLogged = false;
};
