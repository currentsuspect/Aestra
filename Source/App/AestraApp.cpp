// © 2025 Aestra Studios - All Rights Reserved. Licensed for personal & educational use only.
#include "AestraApp.h"
#include "../Core/PluginSaveNotice.h"
#include "RunLog.h"
#include "MuseHostVerbs.h"
#include "MuseProjectLoadReport.h"
#include "MuseRenderOffload.h"
#include "ProjectLifecycle.h"
#include "../Core/AutosavePatience.h"
#include "../Core/ProjectIdentity.h"
#include "AppLifecycle.h"
#include "CrashFlagPath.h"
#include "ServiceLocator.h"
#include "TerminationSignal.h"
#include "AestraRootComponent.h"
#include "Preferences.h"
#include "../AestraUI/Core/NUIPerfProbe.h"
#include <cstdlib>
#include "../AestraCore/include/AestraFile.h"
#include "../AestraCore/include/AestraUnifiedProfiler.h"
#include "../AestraCore/include/PointerRegistry.h"
#include "FileBrowser.h"
#include "TrackManagerUI.h"
#include "TransportBar.h"
#include "SettingsDialog.h"
#include "AudioSettingsPage.h"
#include "GeneralSettingsPage.h"
#include "MembershipSettingsPage.h"
#include "AppearanceSettingsPage.h"
#include "UnifiedHUD.h"
#include "RecoveryDialog.h"
#include "ConfirmationDialog.h"
#include "../Settings/AboutPanel.h"
#include "../Settings/MissingAssetsDialog.h"
#include "../Settings/ExportDialog.h"
#include "PluginManager.h"
#include "AudioGraphBuilder.h"
#include "TakeManager.h"
#include "VersionSteps.h"
#include "VersionsPanelWiring.h"
#include "../Panels/TakesPanel.h"
#include "../../AestraAudio/include/Core/PlaybackGraphController.h"
#include "../../AestraAudio/include/Core/ProjectTempo.h"
#include "../../AestraAudio/include/IO/AudioExporter.h"
#include "../../AestraAudio/include/IO/MiniAudioDecoder.h"
#include <iostream>
#include <fstream>
#include <sstream>
#include <chrono>
#include "../Core/AudioSettingsStore.h"
#include "../Core/DockedRailWidths.h"
#include "AestraJSONFile.h"
#include "AestraFileDialog.h"
#include "../Core/LegacyMixerSettingsImport.h"
#include "PlaylistMixer.h"
#include "ClipResampler.h"
#include <thread>
#include <cmath>
#include <algorithm>
#include <filesystem>

using namespace Aestra;
using namespace AestraUI;
using namespace Aestra::Audio;

namespace {

struct StartupTimer {
    const char* name;
    std::chrono::steady_clock::time_point start;
    explicit StartupTimer(const char* n)
        : name(n), start(std::chrono::steady_clock::now()) {}
    ~StartupTimer() {
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
        Log::info(std::string("[Startup] ") + name + ": " + std::to_string(elapsed) + " ms");
    }
};

}

// =============================================================================
// AestraApp Implementation
// =============================================================================

AestraApp::AestraApp()
    : m_running(false)
    , m_aliveToken(std::make_shared<bool>(true))
{
    auto multiLogger = std::make_shared<MultiLogger>(LogLevel::Info);
    multiLogger->addLogger(std::make_shared<ConsoleLogger>(LogLevel::Info));
    const std::string logPath = RunLog::path().string(); // the same per-run file main() opened (#889)
    auto fileLogger = std::make_shared<FileLogger>(logPath, LogLevel::Info);
    multiLogger->addLogger(fileLogger);
    m_asyncLogger = std::make_shared<AsyncLogger>(multiLogger);

    Log::init(m_asyncLogger);
    Log::info("Logging initialized to console and " + logPath);

    // Project document paths are initialized lazily after Platform is ready.
    m_windowManager = std::make_shared<AestraWindowManager>();
    m_audioController = std::make_unique<AestraAudioController>();
}

AestraApp::~AestraApp() {
    shutdown();
}

std::optional<std::string> AestraApp::getAppDataPath() {
    IPlatformUtils* utils = Platform::getUtils();
    if (!utils) {
        // Deliberately no fallback. This used to return the process working
        // directory, which is a perfectly valid-looking path that happens to
        // be the wrong one — callers could not tell, and neither could the
        // log. That is what made both #675 defects silent. There is no
        // portable-mode feature in the tree that wants a working-directory
        // app-data location, so failing is the honest answer (#676).
        Log::warning("[AppData] Platform utilities unavailable; no app-data path can be resolved");
        return std::nullopt;
    }
    std::string appDataDir = utils->getAppDataPath("Aestra");
    std::error_code ec;
    if (!std::filesystem::create_directories(appDataDir, ec) && ec) {
        // create_directories() returns false without setting ec when the
        // directory already exists, so a set ec is a genuine failure. A
        // directory we cannot create is one we cannot write to either.
        Log::warning("[AppData] Cannot create app-data directory " + appDataDir + ": " + ec.message());
        return std::nullopt;
    }
    return appDataDir;
}

namespace {
/// Join a file name onto the app-data directory, propagating "unresolved".
std::optional<std::string> appDataFile(const std::optional<std::string>& appDataDir, const char* fileName) {
    if (!appDataDir) {
        return std::nullopt;
    }
    return (std::filesystem::path(*appDataDir) / fileName).string();
}
} // namespace

std::optional<std::string> AestraApp::getAutosavePath() {
    return appDataFile(getAppDataPath(), "autosave.aes");
}

std::optional<std::string> AestraApp::getLegacyAutosavePath() {
    return appDataFile(getAppDataPath(), "autosave.Aestraproj");
}

std::optional<std::string> AestraApp::getCrashFlagPath() {
    return appDataFile(getAppDataPath(), "crash_flag");
}

std::string AestraApp::autosavePathOrEmpty() {
    static std::atomic<uint64_t> s_untitledCounter{0};
    const auto root = autosavesRootPath();
    if (!root) {
        Log::warning("[Autosave] No app-data path could be resolved; autosave is disabled for this document");
        return {};
    }
    return ProjectDocumentState::autosavePathForUntitled(*root, m_recoverySessionToken,
                                                         s_untitledCounter.fetch_add(1, std::memory_order_relaxed));
}

std::optional<std::string> AestraApp::autosavesRootPath() {
    return appDataFile(getAppDataPath(), "autosaves");
}

void AestraApp::retargetAutosavePath() {
    if (m_documentState.canonicalPath().empty())
        return;
    const auto root = autosavesRootPath();
    if (!root) {
        Log::warning(
            "[Autosave] No app-data path could be resolved; autosave stays on its current path for this document");
        return;
    }
    m_documentState.setAutosavePath(
        ProjectDocumentState::autosavePathForProject(*root, m_documentState.canonicalPath()));
}

std::optional<std::string> AestraApp::activeCrashFlagPath() {
    // Prefer the path resolved while platform utilities were alive. Resolving
    // fresh is only correct before priming; afterwards the platform may be
    // gone and there is no substitute path to offer.
    if (CrashFlagPath::isPrimed()) {
        return CrashFlagPath::get();
    }
    return getCrashFlagPath();
}

void AestraApp::writeCrashFlag() {
    // initialize() primes this immediately after Platform::initialize(). Prime
    // here only as a fallback for callers that reach the write without going
    // through startup — re-resolving unconditionally would let detection use
    // one path while the write and the clear use another (#675).
    if (!CrashFlagPath::isPrimed()) {
        const auto resolved = getCrashFlagPath();
        if (!resolved) {
            Log::warning("[CrashDetection] Cannot resolve crash flag path; no crash flag written this session");
            return;
        }
        CrashFlagPath::prime(*resolved);
    }
    const std::string flagPath = CrashFlagPath::get();
    std::ofstream out(flagPath, std::ios::trunc);
    if (out) {
        out << std::chrono::system_clock::now().time_since_epoch().count() << "\n";
        // The flag is a crash sentinel: without fsync a hard crash or power loss
        // right after startup can lose it to the OS cache — exactly the case
        // crash detection exists for (issue #284).
        if (!Aestra::syncOfstream(out, flagPath)) {
            // Best-effort: the unsynced flag stays on disk, but don't log success.
            Log::warning("[CrashDetection] Failed to sync crash flag: " + flagPath);
            out.close();
        } else {
            out.close();
            Log::info("[CrashDetection] Wrote crash flag: " + flagPath);
        }
    } else {
        Log::warning("[CrashDetection] Failed to write crash flag: " + flagPath);
    }
}

void AestraApp::clearCrashFlag() {
    // Use the path retained at startup. Resolving it here would go through
    // getAppDataPath(), which falls back to the working directory once
    // Platform::shutdown() has released the platform utilities — the flag would
    // then never be found and never be cleared (#675).
    //
    // Not primed means writeCrashFlag() never ran, so there is nothing this
    // process wrote to clear. Say so loudly rather than resolving a path that
    // is wrong by construction at this point in shutdown.
    if (!CrashFlagPath::isPrimed()) {
        Log::warning("[CrashDetection] Crash flag path was never resolved; nothing to clear");
        return;
    }
    const std::string& flagPath = CrashFlagPath::get();
    std::error_code ec;
    if (std::filesystem::exists(flagPath, ec)) {
        std::filesystem::remove(flagPath, ec);
        if (!ec) {
            Log::info("[CrashDetection] Cleared crash flag");
        } else {
            Log::warning("[CrashDetection] Failed to clear crash flag: " + ec.message());
        }
    }
}

bool AestraApp::isCrashedSession() {
    const auto flagPath = activeCrashFlagPath();
    if (!flagPath) {
        // Unresolvable is not the same as clean, but there is nothing to read
        // and no substitute worth inventing. Say so rather than reporting a
        // confident "no crash" derived from the wrong directory (#676).
        Log::warning("[CrashDetection] Cannot resolve crash flag path; treating this session as not crashed");
        return false;
    }
    std::error_code ec;
    return std::filesystem::exists(*flagPath, ec);
}

std::string AestraApp::getRecoveryMarkerPath(const std::string& autosavePath) {
    return autosavePath + ".recovery";
}

std::string AestraApp::readCrashFlagToken() {
    const auto flagPath = activeCrashFlagPath();
    if (!flagPath) {
        return {};
    }
    std::ifstream in(*flagPath, std::ios::binary);
    std::string token;
    std::getline(in, token);
    return token;
}

void AestraApp::writeRecoveryMarkerForAutosave(const std::string& autosavePath,
                                               const std::string& canonicalProjectPath) const {
    if (m_recoverySessionToken.empty()) {
        return;
    }

    std::ofstream out(getRecoveryMarkerPath(autosavePath), std::ios::binary | std::ios::trunc);
    if (!out) {
        Log::warning("[Recovery] Failed to write autosave recovery marker");
        return;
    }
    out << m_recoverySessionToken << "\n";
    out << canonicalProjectPath << "\n";
}

std::string AestraApp::readRecoveryOriginalProjectPath(const std::string& recoveryMarkerPath,
                                                       const std::string& expectedSessionToken) {
    if (expectedSessionToken.empty()) {
        return {};
    }

    std::ifstream marker(recoveryMarkerPath, std::ios::binary);
    std::string markerToken;
    if (!std::getline(marker, markerToken) || markerToken != expectedSessionToken) {
        return {};
    }

    std::string originalProjectPath;
    std::getline(marker, originalProjectPath);
    return originalProjectPath;
}

bool AestraApp::initialize(const std::string& projectPath) {
    StartupTimer totalTimer("Total startup");

    if (!transitionToInitializing()) return false;

    // Was a hand-written "v1.0.0", wrong since 0.5 and quoted back in reports
    // as though it were the build. It comes from the build now.
    Log::info(std::string("Aestra v") + AESTRA_VERSION_STRING + " - Initializing...");

    {
        StartupTimer t("Platform init");
        if (!Platform::initialize()) {
            Log::error("Failed to initialize platform");
            return false;
        }
    }

    // After platform init, so it replaces SDL's handler (TerminationSignal.h); the close button keeps its prompt.
    if (Aestra::TerminationSignal::install()) {
        Log::info("[Close] SIGTERM/SIGINT autosave and exit without a prompt");
    }

    // Resolve the crash-flag path ONCE, now that platform utilities exist, and
    // reuse it for every crash-flag operation in this process (#675).
    //
    // Every one of those operations previously called getAppDataPath()
    // independently, and that function silently falls back to the process
    // working directory whenever platform utilities are absent. Detection used
    // to run BEFORE Platform::initialize() and clearing runs AFTER
    // Platform::shutdown(), so both sat in exactly that window: the flag was
    // written to app-data, then looked for in the working directory. Clean
    // exits never cleared it, and — worse — a real crash was never detected,
    // because the read missed the file too. Proven by launching with a flag in
    // the working directory only: recovery fired.
    //
    // Detection therefore moved below platform init. Nothing between the old
    // and new positions consumed the result.
    if (const auto crashFlagPath = getCrashFlagPath()) {
        CrashFlagPath::prime(*crashFlagPath);
    } else {
        Log::error("[CrashDetection] Cannot resolve crash flag path at startup; "
                   "crash detection and recovery are unavailable this session");
    }

    const bool crashedSession = isCrashedSession();
    m_previousRecoverySessionToken = crashedSession ? readCrashFlagToken() : "";

    // An app-data autosave is recovery state, never an implicit canonical project.
    m_documentState.startUntitled(autosavePathOrEmpty());

    // ALWAYS write crash flag at session start. It is cleared only on clean
    // shutdown. If the app crashes at any point, the flag persists and the
    // next launch will detect it.
    writeCrashFlag();
    m_recoverySessionToken = readCrashFlagToken();

    // Load preferences and UI state early
    Preferences::instance().load();
    bool autoSaveEnabled = Preferences::instance().autoSaveEnabled;

    UIState uiState;
    uiState.load();

    // Before AestraContent exists: MixerPanel reads its preference from this store in its constructor.
    m_uiSurfaceStore = std::make_unique<Aestra::UISurfaceStoreFile>(Aestra::UISurfaceStore::defaultPath());
    if (m_uiSurfaceStore->path().empty()) {
        Log::warning("[UISurfaceStore] No app-data directory; UI layout will not persist");
    }
    switch (Aestra::importLegacyMixerInspectorPreference(*m_uiSurfaceStore, Aestra::legacyMixerSettingsPath())) {
    case Aestra::LegacyImportResult::Imported:
        Log::info("[UISurfaceStore] Imported the mixer inspector preference from mixer_settings.json");
        break;
    case Aestra::LegacyImportResult::SaveFailed:
        Log::warning("[UISurfaceStore] Could not save the imported mixer inspector preference to " +
                     m_uiSurfaceStore->path());
        break;
    case Aestra::LegacyImportResult::AlreadyInStore:
    case Aestra::LegacyImportResult::NothingToImport:
        break;
    }
    // V8-C14 step 5c: one-time, one-way import of the pre-store ui_state.json
    // rail width. A legacy value equal to the UIState default proves the user
    // never resized, so nothing imports and the computed default flows.
    const auto nowSeconds = static_cast<int64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
            .count());
    switch (Aestra::importLegacyBrowserRailWidth(*m_uiSurfaceStore, uiState.browserWidth, UIState{}.browserWidth,
                                                 nowSeconds)) {
    case Aestra::LegacyImportResult::Imported:
        Log::info("[UISurfaceStore] Imported the browser rail width from ui_state.json");
        break;
    case Aestra::LegacyImportResult::SaveFailed:
        // Keep the legacy value in ui_state.json so the next launch can retry:
        // the shutdown save below starts from a default-constructed UIState.
        m_unimportedLegacyBrowserWidth = uiState.browserWidth;
        Log::warning("[UISurfaceStore] Could not save the imported browser rail width to " + m_uiSurfaceStore->path() +
                     "; keeping it in ui_state.json to retry next launch");
        break;
    case Aestra::LegacyImportResult::AlreadyInStore:
    case Aestra::LegacyImportResult::NothingToImport:
        break;
    }
    Aestra::ServiceLocator::provide<Aestra::UISurfaceStoreFile>(m_uiSurfaceStore.get());

    {
        StartupTimer t("Platform + Window");
        if (!initializePlatformAndWindow(uiState)) return false;
    }
    {
        StartupTimer t("Audio init");
        initializeAudio();
    }
    {
        StartupTimer t("Content init");
        initializeContent();
    }
    {
        StartupTimer t("Autosave init");
        initializeAutosave(autoSaveEnabled);
    }
    {
        StartupTimer t("Recovery dialog");
        buildRecoveryDialog();
    }
    {
        StartupTimer t("Missing assets dialog");
        buildMissingAssetsDialog();
    }
    {
        StartupTimer t("Menu bar");
        buildMenuBar();
        // The status cluster is the account/plan status, so it opens Settings on the Membership
        // page, from the first click, before any dialog exists.
        m_windowManager->setOnMembershipClicked([this]() { openSettings("membership"); });
    }
    {
        StartupTimer t("Plugins init");
        initializePlugins();
    }
    {
        StartupTimer t("Project load/recovery");
        loadOrRecoverProject(projectPath, crashedSession);
    }
    {
        StartupTimer t("UI state restore");
        restoreUIState(uiState);
    }

    startMuseSocketIfConfigured();

    return transitionToRunning();
}

bool AestraApp::transitionToInitializing() {
    if (!Aestra::AppLifecycle::instance().transitionTo(Aestra::AppState::Initializing)) {
        Log::error("Failed to transition to Initializing state");
        return false;
    }
    return true;
}

bool AestraApp::initializePlatformAndWindow(const UIState& uiState) {
    AestraWindowManager::WindowConfig winConfig;
    winConfig.title = "Aestra";
    winConfig.width = uiState.windowWidth;
    winConfig.height = uiState.windowHeight;
    winConfig.fullscreen = false;
    // #655: the persisted state decides this. It used to be forced true inside
    // the window manager, so a window saved un-maximized still came back
    // maximized and the stored size was never visible.
    winConfig.startMaximized = uiState.maximized;

    if (!m_windowManager->initialize(winConfig)) {
        Log::error("Failed to initialize Window Manager");
        return false;
    }

    AestraWindowManager::WindowState windowState;
    windowState.x = uiState.windowX;
    windowState.y = uiState.windowY;
    windowState.width = uiState.windowWidth;
    windowState.height = uiState.windowHeight;
    windowState.maximized = uiState.maximized;
    m_windowManager->applyWindowState(windowState);

    Log::info("[UIState] Applied window state: " + std::to_string(uiState.windowWidth) + "x" +
              std::to_string(uiState.windowHeight) + " at (" + std::to_string(uiState.windowX) + "," +
              std::to_string(uiState.windowY) + ") maximized=" + (uiState.maximized ? "true" : "false"));
    return true;
}

bool AestraApp::initializeAudio() {
    if (!m_audioController->initialize()) {
        Log::warning("Audio Controller initialization failed (continuing without audio)");
        return false;
    }
    // Heavy stream open/start is deferred to finalizeAudioSetup() after the
    // window is visible, for instant startup perception.
    return true;
}

void AestraApp::initializeContent() {
    m_content = std::make_shared<AestraContent>();
    m_content->setPlatformBridge(m_windowManager->getWindow());
    m_content->onOpenProjectRequested = [this](const std::string& path) {
        enqueueMainThreadTask([this, path] { confirmLeaveProject("opening another project", [this, path]() { openProjectWithProgress(path); }); }); // not inside the click or drop that asked
    };
    m_content->setAudioStatus(m_audioController->isInitialized());
    if (m_audioController->getEngine()) {
        m_content->setAudioEngine(m_audioController->getEngine());
    }
    m_content->setMidiInput(m_audioController->getMidiInput());
    syncRecordingProjectPath(m_content, m_documentState.canonicalPath());

    m_windowManager->setContent(m_content); startUpdateChecks(); watchAudioDevice();
    m_audioController->setContent(m_content);

    // Forward project dirty state to autosave. TrackManager marks itself modified
    // from its own command history (see its constructor); this is the only hop the
    // application layer owns. It lives here, not in connectAudioToUI(), because a
    // failed audio device must not cost the user their unsaved-changes tracking.
    if (auto trackMgr = m_content->getTrackManager()) {
        trackMgr->setOnModified([this]() {
            m_autoSaveManager.markDirty();
            m_journalManager.markDirty();
        });
    }

    wireTakesPanel(); installClipJobs(); // FD-105/106: Denoise, Bounce in Place off the UI thread (AestraAppClipJobs.cpp)
    wireTimelineConfirmations(); // ProjectLifecycle.cpp
    wireArsenalConfirmations(); // ProjectLifecycle.cpp

    // Performance HUD is created eagerly: it must exist independently of the
    // lazily built settings dialogs, or F12 / View → Performance Stats are
    // silent no-ops until the user happens to open Settings or Export first.
    // The HUD itself is lightweight; the "heavy — deferred" rationale in
    // buildSettingsAndDialogs() applies to the dialogs, not to this.
    auto unifiedHUD = std::make_shared<UnifiedHUD>(m_windowManager->getAdaptiveFPS());
    unifiedHUD->setVisible(false);
    unifiedHUD->setAudioEngine(m_audioController->getEngine());
    m_windowManager->setUnifiedHUD(unifiedHUD);

    // Text pipeline diagnostic (V8-C9, FD-21). Built here for the same reason
    // the HUD is: an overlay created lazily is a key that does nothing until
    // the user happens to open something else first.
    auto textDiagnostics = std::make_shared<TextDiagnosticOverlay>();
    // AESTRA_TEXT_DIAG=1 starts it open. A diagnostic that can only be reached
    // by a keypress can only be used by a human at a keyboard — this one has to
    // compose with AESTRA_DISABLE_LCD=1, because the LCD comparison is a
    // two-run comparison by construction (fontUseLCD_ is read while the atlas
    // is baked). Launch flag and F11 toggle are the same overlay.
    const char* diagEnv = std::getenv("AESTRA_TEXT_DIAG");
    textDiagnostics->setVisible(diagEnv != nullptr && diagEnv[0] == '1');
    m_windowManager->setTextDiagnostics(textDiagnostics);
}

std::chrono::seconds AestraApp::resolveAutosaveInterval() {
    // ONE place decides this. Three numbers used to describe the autosave
    // interval and disagreed: Preferences said 300, AutosaveManager's own
    // default said 30, and initializeAutosave hard-coded 60 — which won,
    // because the other two were never consulted.
    //
    // reinitAutosaveManager() hard-coded 60 a second time, so a user's stored
    // interval was silently discarded whenever the autosave manager was rebuilt
    // (project load, save-as). Both sites now resolve through here.
    //
    // Clamped because this is user-editable JSON on disk, and the corrected
    // value is written back so the file and the running config agree.
    const int persisted = Preferences::instance().autoSaveIntervalSeconds;
    const int seconds = std::clamp(persisted, 10, 3600);
    if (seconds != persisted) {
        Log::warning("[AutoSave] autoSaveIntervalSeconds " + std::to_string(persisted) +
                     " out of range; using " + std::to_string(seconds));
        Preferences::instance().autoSaveIntervalSeconds = seconds;
    }
    return std::chrono::seconds(seconds);
}

Aestra::Audio::AutosaveManager::SerializerFunc AestraApp::makeAutosaveSerializer(std::function<bool()> stopping) {
    return [this, stopping, patience = std::make_shared<AutosavePatience>()](std::string& outData) -> bool {
        if (!m_content || !m_content->getTrackManager())
            return false;
        // Tempo/playhead are sampled on the model thread inside the final
        // hop (sampler below), not here on the autosave worker: edits that
        // land during capture would otherwise serialize mixed-time.
        auto sampler = [this]() -> std::pair<double, double> {
            const double tempo = (m_audioController && m_audioController->getEngine())
                                     ? static_cast<double>(m_audioController->getEngine()->getBPM())
                                     : (m_content && m_content->getTransportBar()
                                            ? static_cast<double>(m_content->getTransportBar()->getTempo())
                                            : 120.0);
            const double playhead =
                (m_content && m_content->getTrackManager()) ? m_content->getTrackManager()->getPosition() : 0.0;
            return {tempo, playhead};
        };
        auto ser = ProjectSerializer::serializeWithAsyncPluginCapture(
            m_content->getTrackManager(), 120.0, 0.0, 0, nullptr,
            [this](std::function<void()> task) { return enqueueMainThreadTask(std::move(task)); },
            std::chrono::seconds(10), sampler, stopping); // stopping: the owner's shutdown runs on the main thread
        if (!ser.ok || !patience->goAhead(ser.pluginStateCaptureFailed, stopping && stopping()))
            return false;
        outData = std::move(ser.contents);
        return true;
    };
}

Aestra::Audio::AutosaveManager::SerializerFunc AestraApp::makeSyncAutosaveSerializer() {
    // Emergency path (forceAutosave from the model thread, signal-exit
    // recovery): serialize inline on the caller thread. The async hop would deadlock or time out empty here.
    return [this](std::string& outData) -> bool {
        if (!m_content || !m_content->getTrackManager())
            return false;
        const double tempo =
            (m_audioController && m_audioController->getEngine())
                ? static_cast<double>(m_audioController->getEngine()->getBPM())
                : (m_content->getTransportBar() ? static_cast<double>(m_content->getTransportBar()->getTempo())
                                                : 120.0);
        const double playhead = m_content->getTrackManager()->getPosition();
        auto ser = ProjectSerializer::serialize(m_content->getTrackManager(), tempo, playhead, 0, nullptr);
        if (!ser.ok) // there may be no second try: with a plugin's last good settings is better than not at all
            return false;
        outData = std::move(ser.contents);
        return true;
    };
}

std::string AestraApp::journalPathForDocument() const {
    // SPEC-033 owner decision (2026-12-13): app-data by default — beside the
    // per-project autosave in its identity directory — with an opt-in
    // beside-project location in <project>.history/. Untitled documents
    // (no canonical path) always journal to app-data.
    if (Preferences::instance().journalLocation == "project" && !m_documentState.canonicalPath().empty()) {
        return (std::filesystem::path(ProjectSerializer::getHistoryDirectory(m_documentState.canonicalPath())) /
                "journal.aesj")
            .string();
    }
    const std::string autosave = m_documentState.autosavePath();
    if (autosave.empty())
        return {};
    return (std::filesystem::path(autosave).parent_path() / "journal.aesj").string();
}

void AestraApp::initializeJournal(bool enabled) {
    Aestra::Audio::JournalManager::Config config;
    config.serializer = makeAutosaveSerializer([this] { return m_journalManager.isStopRequested(); });
    config.journalPath = journalPathForDocument();
    config.enabled = enabled;
    const std::string canonicalProjectPath = m_documentState.canonicalPath();
    config.onCommitted = [this, canonicalProjectPath](const std::string& journalPath) {
        writeRecoveryMarkerForAutosave(journalPath, canonicalProjectPath);
    };
    m_journalManager.initialize(std::move(config));
}

void AestraApp::initializeAutosave(bool enabled) {
    Aestra::Audio::AutosaveManager::Config config;
    config.enabled = enabled;
    // Three numbers used to describe this interval and disagreed: Preferences
    // said 300, AutosaveManager's own default said 30, and this line hard-coded
    // 60 — which won, because the other two were never consulted. Preferences is
    // the persisted authority; clamped because it is user-editable JSON on disk.
    config.autosaveInterval = resolveAutosaveInterval();
    retargetAutosavePath();
    config.autosavePathOverride = m_documentState.autosavePath();
    const std::string canonicalProjectPath = m_documentState.canonicalPath();
    config.onAutosaveCommitted = [this, canonicalProjectPath](const std::string& autosavePath) {
        writeRecoveryMarkerForAutosave(autosavePath, canonicalProjectPath);
    };
    config.serializer = makeAutosaveSerializer([this] { return m_autoSaveManager.isStopRequested(); });
    config.syncSerializer = makeSyncAutosaveSerializer();
    m_autoSaveManager.initialize(m_documentState.canonicalPath(), std::move(config));
    initializeJournal(enabled);
}

void AestraApp::buildRecoveryDialog() {
    m_windowManager->setRecoveryDialog(std::make_shared<RecoveryDialog>());
}

void AestraApp::buildMissingAssetsDialog() {
    auto dialog = std::make_shared<MissingAssetsDialog>();
    dialog->setRelinkRequestedCallback([this](const Aestra::MissingAssetsDialog::MissingEntry& entry) {
        relinkMissingAsset(entry);
    });
    m_windowManager->setMissingAssetsDialog(std::move(dialog));
}

bool AestraApp::enqueueMainThreadTask(std::function<void()> task) {
    if (!m_mainThreadQueue) {
        return false;
    }
    return m_mainThreadQueue->enqueue(std::move(task));
}

void AestraApp::drainMainThreadTasks() {
    std::vector<std::function<void()>> tasks;
    if (m_mainThreadQueue) {
        std::lock_guard<std::mutex> lock(m_mainThreadQueue->mutex);
        tasks.swap(m_mainThreadQueue->tasks);
    }
    for (auto& task : tasks) {
        if (task) {
            task();
        }
    }
}

// @p chosenPath: the file Aestra's picker chose; empty = ask the system picker on the worker (Browse…).
void AestraApp::relinkMissingAssetFrom(const Aestra::MissingAssetsDialog::MissingEntry& entry, const std::string& chosenPath) {
    auto dialog = m_windowManager ? m_windowManager->getMissingAssetsDialog() : nullptr;
    auto trackManager = (m_content && m_content->getTrackManager()) ? m_content->getTrackManager() : nullptr;
    auto queue = m_mainThreadQueue;
    // Resolved here on the main thread and shared into the worker: the raw
    // getUtils() pointer is freed by Platform::shutdown(), which can run
    // while this worker is still blocked inside the native picker.
    auto utils = Aestra::Platform::getUtilsShared();
    if (!dialog || !trackManager || !queue) {
        return;
    }
    // Session token: if the user dismisses (or a new missing-assets session
    // starts) while the picker/decoder is still running, the queued
    // completion must drop instead of rebinding — Escape promised placeholders.
    const uint64_t dialogGeneration = dialog->generation();
    // One picker at a time: a second Relink click while the native dialog is
    // up would stack pickers (and both decode) for the same entry.
    if (queue->relinkInFlight.exchange(true)) {
        Log::info("[MissingAssets] Relink already in progress; ignoring extra request");
        return;
    }

    // The native file dialog (zenity/qarma/kdialog subprocess) and the decode
    // both BLOCK. Running either on the UI thread freezes the event loop for
    // the whole pick — the compositor flags the app unresponsive and the modal
    // overlay can't repaint. Picker + decode on a worker; only the engine
    // rebind hops back to the main thread.
    //
    // Lifetime: this thread is detached, so it captures NO `this` and no
    // plain members — only the heap-shared queue, the track manager, and the
    // dialog (all shared_ptr). Quitting mid-picker/mid-decode is safe: the
    // queued UI work is dropped by the shutdown gate and the worker's own
    // state frees itself.
    std::thread([queue, dialog, tm = trackManager, entry, utils, dialogGeneration, chosenPath]() {
        const std::string storedPath = entry.storedPath;

        const auto finish = [queue, dialog, dialogGeneration, storedPath](std::function<void()> uiWork) {
            {
                std::lock_guard<std::mutex> lock(queue->mutex);
                if (!queue->shuttingDown && uiWork) {
                    // Session gate for every completion kind (success, fail,
                    // cancel): a dismissed or superseded session must not be
                    // touched — Escape promised placeholders, and a later
                    // session's same-path rows belong to that session.
                    uiWork = [dialog, dialogGeneration, storedPath, uiWork = std::move(uiWork)]() {
                        if (dialog && dialog->generation() == dialogGeneration) {
                            uiWork();
                        } else {
                            Log::info("[MissingAssets] Dropping stale relink completion for '" + storedPath +
                                      "'");
                        }
                    };
                    queue->tasks.push_back(std::move(uiWork));
                }
            }
            queue->relinkInFlight.store(false);
        };

        try {
            std::string pickedPath = chosenPath;
            if (pickedPath.empty() && utils) {
                const std::string filter = std::string(
                    "Audio Files\0*.wav;*.flac;*.ogg;*.mp3;*.aif;*.aiff\0All Files\0*.*\0",
                    sizeof("Audio Files\0*.wav;*.flac;*.ogg;*.mp3;*.aif;*.aiff\0All Files\0*.*\0") - 1);
                pickedPath = utils->openFileDialog("Relink missing audio file", filter);
            }
            if (pickedPath.empty() || !std::filesystem::exists(pickedPath)) {
                Log::info("[MissingAssets] Relink cancelled for '" + storedPath + "'");
                finish([dialog, storedPath]() { dialog->markRelinkFailed(storedPath); });
                return;
            }

            std::vector<float> decodedData;
            uint32_t sampleRate = 0;
            uint32_t numChannels = 0;
            if (!decodeAudioFile(pickedPath, decodedData, sampleRate, numChannels, nullptr)) {
                Log::warning("[MissingAssets] Relink decode failed: " + pickedPath);
                finish([dialog, storedPath]() { dialog->markRelinkFailed(storedPath); });
                return;
            }
            if (numChannels == 0) numChannels = 1;

            auto buffer = std::make_shared<AudioBufferData>();
            buffer->interleavedData = std::move(decodedData);
            buffer->sampleRate = sampleRate;
            buffer->numChannels = numChannels;
            buffer->numFrames = buffer->interleavedData.size() / buffer->numChannels;
            const uint64_t numFrames = buffer->numFrames;

            finish([tm, dialog, entry, storedPath, pickedPath, buffer = std::move(buffer), numFrames]() {
                // Validate before rebinding: a decode that "succeeds" with no
                // audio must not move the path and close the row, stranding a
                // rebound-but-silent source with no retry affordance.
                // (Staleness itself is gated in finish(): dismissed or
                // superseded sessions never reach this closure.)
                if (!buffer || !buffer->isValid()) {
                    Log::warning("[MissingAssets] Relink decoded no audio: " + pickedPath);
                    dialog->markRelinkFailed(storedPath);
                    return;
                }
                auto& sourceManager = tm->getSourceManager();
                const auto sourceId =
                    entry.sourceId.isValid() ? entry.sourceId : sourceManager.findSourceByPath(storedPath);
                if (!sourceManager.getSource(sourceId)) {
                    Log::warning("[MissingAssets] No source to relink for: " + storedPath);
                    dialog->markRelinkFailed(storedPath);
                    return;
                }
                if (!sourceManager.relinkSource(sourceId, pickedPath)) {
                    Log::warning("[MissingAssets] Path already used by another source: " + pickedPath);
                    dialog->markRelinkFailed(storedPath);
                    return;
                }
                sourceManager.attachBuffer(sourceManager.getSource(sourceId), buffer);

                // The new path must survive save/autosave, not just this session.
                tm->markModified();
                Log::info("[MissingAssets] Relinked '" + storedPath + "' -> " + pickedPath + " (" +
                          std::to_string(numFrames) + " frames)");
                dialog->markRelinked(storedPath);
            });
        } catch (const std::exception& e) {
            Log::warning("[MissingAssets] Relink worker threw for '" + storedPath + "': " + e.what());
            finish([dialog, storedPath]() { dialog->markRelinkFailed(storedPath); });
        } catch (...) {
            Log::warning("[MissingAssets] Relink worker threw for '" + storedPath + "'");
            finish([dialog, storedPath]() { dialog->markRelinkFailed(storedPath); });
        }
    }).detach();
}

void AestraApp::buildSettingsAndDialogs() {
    StartupTimer t("SettingsAndDialogs build");
    auto settingsDialog = std::make_shared<SettingsDialog>();
    auto generalPage = std::make_shared<GeneralSettingsPage>();
    generalPage->setOnAutoSaveToggled([this](bool enabled) {
        m_autoSaveManager.setEnabled(enabled);
        // Persist as well as apply. Startup reads Preferences::autoSaveEnabled
        // (see run()), but nothing ever wrote it back, so turning autosave off
        // held for the session and silently came back on at the next launch.
        // Preferences::save() runs at shutdown, so recording it here is enough.
        Preferences::instance().autoSaveEnabled = enabled;
        Log::info(std::string("[AutoSave] ") + (enabled ? "Enabled" : "Disabled"));
    });
    settingsDialog->addPage(generalPage);

    auto audioPage = std::make_shared<AudioSettingsPage>(
        m_audioController->getDeviceManager(),
        m_audioController->getEngine()
    );
    audioPage->setOnStreamRestore([this]() {
         m_audioController->closeStream();
         m_audioStreamReady = false;
         // Stream is restarting: let the RT-scheduling state be re-reported
         // for the new stream (the audio thread re-verifies on first callback).
         m_rtStateLogged = false;
         m_audioConfigSynced = false;
         if (m_audioController->openDefaultStream(nullptr)) {
             m_audioController->startStream();
         }
    });
    settingsDialog->addPage(audioPage);
    auto membershipPage = std::make_shared<MembershipSettingsPage>();
    membershipPage->setOnSignOutConfirmed([settingsDialog]() {
        settingsDialog->hide();
        // TODO: Transition app to activation / sign-in screen
    });
    settingsDialog->addPage(membershipPage);
    settingsDialog->addPage(std::make_shared<AppearanceSettingsPage>()); addUpdatesPage(*settingsDialog);
    settingsDialog->setBounds(AestraUI::NUIRect(0, 0, 950, 600));

    m_windowManager->setSettingsDialog(settingsDialog);
    m_windowManager->setConfirmationDialog(std::make_shared<ConfirmationDialog>());

    auto exportDialog = std::make_shared<ExportDialog>();
    m_windowManager->setExportDialog(exportDialog);

    // Performance HUD is created in initializeContent() — it must not be tied
    // to this lazily built path (see note there).
}

void AestraApp::ensureSettingsAndDialogs() {
    if (!m_windowManager->getSettingsDialog()) {
        buildSettingsAndDialogs();
    }
}

// The one open-Settings path: File -> Settings and the title bar's status cluster both use it,
// so neither depends on the other having built the (lazily created) dialog first.
// @p pageId selects a page first (show() keeps the active page); empty keeps whichever page
// the dialog was last on, which is what File -> Settings does.
void AestraApp::openAboutPanel() {
    if (!m_windowManager) return;
    if (!m_aboutPanel) {
        m_aboutPanel = std::make_shared<AboutPanel>();
        m_windowManager->setAboutPanel(m_aboutPanel);
    }
    m_aboutPanel->show();
}

void AestraApp::openSettings(const std::string& pageId) {
    ensureSettingsAndDialogs();
    if (auto dialog = m_windowManager->getSettingsDialog()) {
        if (!pageId.empty()) {
            dialog->setActivePage(pageId);
        }
        dialog->show();
    }
}

void AestraApp::buildMenuBar() {
    auto menuBar = std::make_shared<AestraUI::NUIMenuBar>();

    buildProjectBrowserDialog(); buildFilePicker(); buildFirstRunCard(); // File > Open Project browser (#19, slice 1); Aestra's file picker

    // File Menu
    menuBar->addItem("File", [this]() {
        auto menu = std::make_shared<AestraUI::NUIContextMenu>();

        // The menu system (owner-approved 12 Dec): named groups, keys as caps, the way out last.
        menu->addHeader("Project");
        menu->addItem("New project", [this]() { confirmLeaveProject("starting a new project", [this]() { createNewProject(); }); });
        menu->addItem("Open...", [this]() {
            confirmLeaveProject("opening another project", [this]() {
                m_windowManager->showProjectBrowserDialog();
            });
        });
        addOpenRecentMenu(*menu); // ProjectLifecycle.cpp

        menu->addHeader("Save");
        auto saveItem = std::make_shared<AestraUI::NUIContextMenuItem>("Save");
        saveItem->setShortcut("Ctrl+S"); saveItem->setOnClick([this]() { saveCurrentProject(); }); menu->addItem(saveItem);

        menu->addItem("Save as...", [this]() { saveProjectAs(); });
        menu->addItem("Save a copy...", [this]() { saveProjectCopy(); }); // ProjectLifecycle.cpp

        // Versions = every saved state of the song and the steps inside it (Takes and History, merged: V81-V1).
        auto versionsItem = std::make_shared<AestraUI::NUIContextMenuItem>("Versions");
        versionsItem->setShortcut("Ctrl+H"); versionsItem->setOnClick([this]() { if (m_content) m_content->toggleTakesPanel(); }); menu->addItem(versionsItem);

        menu->addHeader("Share");
        addImportExportMenu(*menu); // MidiFileMenu.cpp: Import and Export, each a submenu
        menu->addSeparator();
        menu->addItem("Settings...", [this]() { openSettings(); });
        menu->addItem("Exit", [this]() { requestClose(); });

        m_windowManager->showDropdownMenu(menu, 10.0f);
    });

    // Edit Menu
    menuBar->addItem("Edit", [this]() {
        auto menu = std::make_shared<AestraUI::NUIContextMenu>();

        auto trackMgr = m_content ? m_content->getTrackManager() : nullptr;
        bool canUndo = trackMgr && trackMgr->getCommandHistory().canUndo();
        bool canRedo = trackMgr && trackMgr->getCommandHistory().canRedo();

        menu->addHeader("History");
        auto undoItem = std::make_shared<AestraUI::NUIContextMenuItem>();
        undoItem->setShortcut("Ctrl+Z");
        undoItem->setEnabled(canUndo);
        undoItem->setText(canUndo ? trackMgr->getCommandHistory().getUndoName() : "Undo");
        undoItem->setOnClick([this]() {
            if (m_content && m_content->getTrackManager()) {
                // Guard on the result: a failed op must not mark the project modified.
                if (m_content->getTrackManager()->getCommandHistory().undo())
                    m_content->refreshAfterHistoryChange();
            }
        });
        menu->addItem(undoItem);

        auto redoItem = std::make_shared<AestraUI::NUIContextMenuItem>();
        redoItem->setShortcut("Ctrl+Y");
        redoItem->setEnabled(canRedo);
        redoItem->setText(canRedo ? trackMgr->getCommandHistory().getRedoName() : "Redo");
        redoItem->setOnClick([this]() {
            if (m_content && m_content->getTrackManager()) {
                // Guard on the result: a failed op must not mark the project modified.
                if (m_content->getTrackManager()->getCommandHistory().redo())
                    m_content->refreshAfterHistoryChange();
            }
        });
        menu->addItem(redoItem);

        menu->addHeader("Clipboard");
        const auto keyed = [&menu](const char* text, const char* keys, std::function<void()> action) {
            auto item = std::make_shared<AestraUI::NUIContextMenuItem>(text);
            item->setShortcut(keys);
            item->setOnClick(std::move(action));
            menu->addItem(item);
            return item;
        };
        keyed("Cut", "Ctrl+X", [this]() {
            if (auto tmUI = m_content ? m_content->getTrackManagerUI() : nullptr) tmUI->cutSelectedClip();
        });
        keyed("Copy", "Ctrl+C", [this]() { if (!m_content || m_content->arsenalClipboardKey(AestraUI::NUIKeyCode::C)) return;
            if (auto tmUI = m_content->getTrackManagerUI()) tmUI->copySelectedClip();
        });
        keyed("Paste", "Ctrl+V", [this]() { if (!m_content || m_content->arsenalClipboardKey(AestraUI::NUIKeyCode::V)) return;
            if (auto tmUI = m_content->getTrackManagerUI()) tmUI->pasteClipboardAtCursor();
        });
        menu->addSeparator();
        keyed("Delete", "Delete", [this]() {
            if (auto tmUI = m_content ? m_content->getTrackManagerUI() : nullptr) tmUI->deleteSelectedClip();
        })->setDestructive(true); // rule 7: last, alone, red

        m_windowManager->showDropdownMenu(menu, 55.0f);
    });

    // View Menu
    menuBar->addItem("View", [this]() {
        auto menu = std::make_shared<AestraUI::NUIContextMenu>();

        menu->addHeader("Panels");
        menu->addItem(m_content && m_content->isBrowserVisible() ? "Hide sound browser (F4)" : "Show sound browser (F4)", [this]() { if (m_content) m_content->toggleFileBrowser(); });
        auto showVersions = std::make_shared<AestraUI::NUIContextMenuItem>("Versions");
        showVersions->setShortcut("Ctrl+H"); showVersions->setOnClick([this]() { if (m_content) m_content->toggleTakesPanel(); }); menu->addItem(showVersions);
        menu->addItem("Routing graph", [this]() { if (m_content) m_content->showRoutingGraph(0); });
        menu->addItem("Gather panels", [this]() { if (m_content) m_content->gatherPanels(); });
        menu->addItem("Reset panel positions", [this]() { if (m_content) m_content->resetPanelPositions(); });
        menu->addHeader("Window");
        menu->addItem(m_windowManager && m_windowManager->isFullScreen() ? "Exit full screen" : "Full screen", [this]() {
            if (m_windowManager) m_windowManager->toggleFullScreen();
        });
        menu->addItem("Performance stats", [this]() {
            if (auto hud = m_windowManager->getUnifiedHUD()) {
                hud->setVisible(!hud->isVisible());
            }
        });

        m_windowManager->showDropdownMenu(menu, 100.0f);
    });

    // Help Menu
    menuBar->addItem("Help", [this]() {
        auto menu = std::make_shared<AestraUI::NUIContextMenu>();
        menu->addItem("About Aestra", [this]() { openAboutPanel(); });
        m_windowManager->showDropdownMenu(menu, 145.0f);
    });

    // Collapsed (a narrow window): the one "Menu" button lists the same menus; choosing one opens it as it would from the full bar.
    menuBar->setOnCollapsedClick([this, weak = std::weak_ptr<AestraUI::NUIMenuBar>(menuBar)]() {
        auto bar = weak.lock();
        if (!bar) return;
        auto list = std::make_shared<AestraUI::NUIContextMenu>();
        for (const auto& item : bar->items()) {
            auto action = item.onClick;
            list->addItem(item.label, [this, action]() { m_windowManager->hideActiveMenu(); if (action) action(); }); // close first: File opens at the list's x, and the same-x toggle shut it
        }
        m_windowManager->showDropdownMenu(list, 10.0f);
    });
    menuBar->setBounds(AestraUI::NUIRect(10.0f, 4.0f, 230.0f, 24.0f));
    m_windowManager->setMenuBar(menuBar);

    setupCallbacks();
    m_windowManager->initializeCustomCursors();
    connectAudioToUI();
    m_running = true;
}

void AestraApp::initializePlugins() {
    // Register the first-load trust callback BEFORE PluginManager::initialize():
    // initialize() can kick off an asynchronous scan when no plugin cache exists,
    // and untrusted plugins must never be binary-loaded without explicit approval.
    // The callback runs on the scanner worker thread; it captures no raw app or UI
    // pointers, only the shared main-thread queue and a weak window-manager ref.
    {
        // The confirmation dialog is otherwise created lazily (buildSettingsAndDialogs);
        // make sure one exists so plugin approval never fails closed on missing UI.
        if (m_windowManager && !m_windowManager->getConfirmationDialog()) {
            m_windowManager->setConfirmationDialog(std::make_shared<ConfirmationDialog>());
        }

        auto queue = m_mainThreadQueue;
        std::weak_ptr<AestraWindowManager> weakWindowManager = m_windowManager;
        auto& scanner = Aestra::Audio::PluginManager::getInstance().getScanner();

        scanner.setFirstLoadWarningCallback(
            [queue, weakWindowManager](const std::filesystem::path& pluginPath, const std::string& pluginName) -> bool {
                auto& scanner = Aestra::Audio::PluginManager::getInstance().getScanner();

                auto request = std::make_shared<Aestra::Audio::FirstLoadApprovalRequest>();
                if (!scanner.registerOutstandingApproval(request)) {
                    Log::warning("[PluginApproval] registration rejected (cancellation in progress); failing closed");
                    return false; // scan cancellation already in progress: fail closed
                }

                const std::string fullPath = pluginPath.string();
                const std::string title = "Allow third-party plugin?";
                const std::string message =
                    "Plugin: " + pluginName + "\n" +
                    "Path: " + fullPath + "\n\n" +
                    "Allowing runs native third-party code with your permissions. Only allow plugins you trust.";

                const bool enqueued =
                    queue && queue->enqueue([weakWindowManager, request, title, message]() {
                        // Runs on the main thread; re-check lifetime + cancellation first.
                        if (request->isResolved()) {
                            return; // cancelled while queued: fail closed
                        }

                        auto windowManager = weakWindowManager.lock();
                        if (!windowManager) {
                            Log::warning("[PluginApproval] window manager unavailable; failing closed");
                            request->cancel(); // missing UI: fail closed
                            return;
                        }

                        auto dialog = windowManager->getConfirmationDialog();
                        if (!dialog) {
                            Log::warning("[PluginApproval] confirmation dialog unavailable; failing closed");
                            request->cancel(); // missing UI: fail closed
                            return;
                        }

                        // Never replace an already-visible confirmation dialog
                        // (unsaved-project, destructive-action, ...): fail closed.
                        if (dialog->isDialogVisible()) {
                            Log::warning("[PluginApproval] confirmation dialog occupied; failing closed");
                            request->cancel();
                            return;
                        }

                        if (auto* root = windowManager->getRootComponent()) {
                            dialog->setBounds(root->getBounds());
                            root->removeChild(dialog);
                            root->addChild(dialog);
                        }

                        dialog->showConfirm(title, message, "Allow", [request](Aestra::DialogResponse response) {
                            // Confirm == allow; Cancel/Escape/click-outside deny. Resolved exactly once.
                            request->resolve(response == Aestra::DialogResponse::Confirm);
                        });
                    });

                if (!enqueued) {
                    Log::warning("[PluginApproval] main-thread queue rejected task; failing closed");
                    request->cancel(); // queue rejection / shutdown: fail closed
                }

                // Block the scanner worker until the dialog answers, the request is
                // cancelled, or shutdown/cancelScan resolves it. No busy-waiting.
                const bool allowed = request->wait();
                scanner.unregisterOutstandingApproval(request);
                return allowed;
            });
    }

    auto& plugins = Aestra::Audio::PluginManager::getInstance();
    if (plugins.initialize(Aestra::Audio::PluginManager::InitialScan::Defer)) {
        Log::info("Plugin Manager initialized");
        plugins.getScanner().addDefaultSearchPaths();
        if (m_content) {
            m_content->refreshPluginList(); // the cached plugins: AestraContent is built before the cache loads
            if (plugins.initialScanDeferred())
                m_content->scanPlugins(); // no cache: the Scan button's path, which republishes every finder (#1514)
        }
    }
}

static std::string unfinishedRecordingLabel(const Aestra::Audio::TrackManager::UnfinishedRecording& rec) {
    const long long totalSeconds = rec.sampleRate > 0.0 ? static_cast<long long>(rec.frames / rec.sampleRate) : 0;
    char buf[64];
    if (totalSeconds >= 3600)
        std::snprintf(buf, sizeof(buf), "Unfinished recording - %lld:%02lld:%02lld", totalSeconds / 3600,
                      (totalSeconds / 60) % 60, totalSeconds % 60);
    else
        std::snprintf(buf, sizeof(buf), "Unfinished recording - %02lld:%02lld", totalSeconds / 60, totalSeconds % 60);
    return buf;
}

void AestraApp::loadOrRecoverProject(const std::string& projectPath, bool crashedSession) {
    const bool hasRequestedProject = !projectPath.empty() && std::filesystem::exists(projectPath);
    const std::string autosavePath = m_documentState.autosavePath();
    std::vector<std::string> recoveryCandidates;
    std::vector<std::string> offeredJournals; // journal files + materialized snapshots, archived on answer
    if (crashedSession && !m_previousRecoverySessionToken.empty()) {
        std::vector<std::pair<std::filesystem::file_time_type, std::string>> found;
        const auto consider = [&](const std::string& candidate) {
            if (candidate.empty())
                return;
            std::ifstream marker(getRecoveryMarkerPath(candidate), std::ios::binary);
            std::string token;
            if (!std::getline(marker, token) || token != m_previousRecoverySessionToken)
                return;
            std::error_code ec;
            const auto written = std::filesystem::last_write_time(candidate, ec);
            if (!ec)
                found.push_back({written, candidate});
        };
        if (const auto root = autosavesRootPath()) {
            for (const auto& candidate : Aestra::Audio::AutosaveManager::listAutosaveFiles(*root))
                consider(candidate);
        }
        consider(autosavePath);
        if (const auto legacy = getAutosavePath())
            consider(*legacy);

        // SPEC-033: replay crashed-session journals to snapshot candidates.
        // Token-filtered like autosaves; when both sides name a project, the
        // marker's canonical path must also match the requested project.
        const auto considerJournal = [&](const std::string& journalPath) {
            if (journalPath.empty() || !std::filesystem::exists(journalPath))
                return;
            std::ifstream marker(getRecoveryMarkerPath(journalPath), std::ios::binary);
            std::string token;
            if (!std::getline(marker, token) || token != m_previousRecoverySessionToken)
                return;
            std::string markerCanonical;
            std::getline(marker, markerCanonical);
            if (hasRequestedProject && !markerCanonical.empty() &&
                markerCanonical != std::filesystem::path(projectPath).lexically_normal().string() &&
                markerCanonical != projectPath)
                return;
            std::string snapshot;
            uint64_t upToMs = 0;
            if (!ProjectSerializer::replayJournalFile(journalPath, snapshot, upToMs))
                return;
            const std::filesystem::path dir = std::filesystem::path(journalPath).parent_path();
            const std::filesystem::path materialized = dir / ("journal-recovered-" + std::to_string(upToMs) + ".aes");
            if (!ProjectSerializer::writeAtomically(materialized.string(), snapshot))
                return;
            const auto sysTime = std::chrono::system_clock::time_point(std::chrono::milliseconds(upToMs));
            const auto ft = std::filesystem::file_time_type::clock::now() +
                            std::chrono::duration_cast<std::filesystem::file_time_type::duration>(
                                sysTime - std::chrono::system_clock::now());
            std::error_code ec;
            std::filesystem::last_write_time(materialized, ft, ec);
            offeredJournals.push_back(journalPath);
            offeredJournals.push_back(materialized.string());
            found.push_back({ft, materialized.string()});
        };
        if (const auto root = autosavesRootPath()) {
            std::error_code ec;
            for (const auto& entry : std::filesystem::directory_iterator(*root, ec)) {
                if (entry.is_directory(ec))
                    considerJournal((entry.path() / "journal.aesj").string());
            }
        }
        if (hasRequestedProject) {
            considerJournal(
                (std::filesystem::path(ProjectSerializer::getHistoryDirectory(projectPath)) / "journal.aesj").string());
        }
        std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
            return a.first != b.first ? a.first > b.first : a.second > b.second;
        });
        if (!found.empty()) {
            recoveryCandidates.push_back(found.front().second);
            for (auto& backup : Aestra::Audio::AutosaveManager::listBackupsForAutosavePath(recoveryCandidates.front()))
                recoveryCandidates.push_back(std::move(backup));
        }
    }

    std::shared_ptr<Aestra::Audio::TrackManager> recordingTrackManager =
        m_content ? m_content->getTrackManager() : nullptr;
    std::vector<RecoveryDialog::UnfinishedRecordingRow> recordingRows;
    if (recordingTrackManager != nullptr) {
        for (const auto& rec : recordingTrackManager->listUnfinishedRecordings()) {
            RecoveryDialog::UnfinishedRecordingRow row;
            row.partialPath = rec.partialPath;
            row.label = unfinishedRecordingLabel(rec);
            recordingRows.push_back(std::move(row));
        }
    }
    auto pendingRecordingRecoveries = std::make_shared<std::vector<std::string>>();
    const auto runPendingRecordingRecoveries = [this, pendingRecordingRecoveries]() {
        if (!m_content || !m_content->getTrackManager())
            return;
        for (const auto& path : *pendingRecordingRecoveries)
            m_content->getTrackManager()->recoverUnfinishedRecording(path);
        pendingRecordingRecoveries->clear();
    };
    const auto wireRecordingCallbacks = [this, pendingRecordingRecoveries, &recordingRows](RecoveryDialog& dialog) {
        auto alive = m_aliveToken; wireRecordingPreview(dialog); // listen before you decide
        dialog.setUnfinishedRecordings(
            recordingRows,
            [pendingRecordingRecoveries](const std::string& path) { pendingRecordingRecoveries->push_back(path); },
            [this, alive](const std::string& path) {
                return *alive && m_content && m_content->getTrackManager() &&
                       m_content->getTrackManager()->discardUnfinishedRecording(path);
            });
    };

    std::vector<std::string> offeredRollbacks;
    if (hasRequestedProject) {
        const auto rollbacks = ProjectSerializer::listOrphanedRollbacks(projectPath);
        for (size_t i = 0; i < rollbacks.size() && i < 2; ++i) {
            offeredRollbacks.push_back(rollbacks[i]);
            recoveryCandidates.push_back(rollbacks[i]);
        }
    }

    if (!recoveryCandidates.empty()) {
        const std::string recoveryDisplayPath = recoveryCandidates.front();
        Log::info("[Recovery] Crash detected, showing recovery dialog");
        m_pendingAutosavePath = recoveryDisplayPath;
        m_recoveryHandled = false;

        if (auto recoveryDialog = m_windowManager->getRecoveryDialog()) {
            auto alive = m_aliveToken;
            std::string originalProjectPath = readRecoveryOriginalProjectPath(
                getRecoveryMarkerPath(recoveryDisplayPath), m_previousRecoverySessionToken);
            if (originalProjectPath.empty()) {
                const std::filesystem::path displayPath(recoveryDisplayPath);
                if (displayPath.parent_path().filename() == ".history")
                    originalProjectPath = displayPath.parent_path().parent_path().string();
            }
            wireRecordingCallbacks(*recoveryDialog);
            recoveryDialog->show(
                recoveryDisplayPath,
                [this, alive, recoveryDisplayPath, projectPath, hasRequestedProject, originalProjectPath, recoveryCandidates,
                 offeredRollbacks, offeredJournals, runPendingRecordingRecoveries](Aestra::RecoveryResponse response) {
                    if (!*alive)
                        return;
                    // Archive/remove the DISPLAYED file, not this session's own autosave path.
                    onRecoveryResponse(response, recoveryDisplayPath, projectPath, hasRequestedProject, originalProjectPath,
                                       recoveryCandidates);
                    if (!m_recoveryHandled) return;  // retained autosave: follow-ups wait for a later launch
                    runPendingRecordingRecoveries();
                    for (const auto& rollback : offeredRollbacks) {
                        std::error_code ec;
                        const std::filesystem::path src(rollback);
                        const std::filesystem::path archiveDir = src.parent_path() / "archive";
                        std::filesystem::create_directories(archiveDir, ec);
                        if (ec) {
                            Log::warning("[Recovery] Could not archive offered rollback " + rollback + ": " +
                                         ec.message());
                            continue;
                        }
                        const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
                        const std::filesystem::path dest =
                            archiveDir / (src.filename().string() + ".archived-" + std::to_string(stamp));
                        std::filesystem::rename(src, dest, ec);
                        if (ec)
                            Log::warning("[Recovery] Could not archive offered rollback " + rollback + ": " +
                                         ec.message());
                    }
                    // SPEC-033: journals are archived on answer, never deleted unseen.
                    for (const auto& journalFile : offeredJournals) {
                        std::error_code ec;
                        const std::filesystem::path src(journalFile);
                        const std::filesystem::path archiveDir = src.parent_path() / "archive";
                        std::filesystem::create_directories(archiveDir, ec);
                        if (ec) {
                            Log::warning("[Recovery] Could not archive offered journal " + journalFile + ": " +
                                         ec.message());
                            continue;
                        }
                        const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
                        const std::filesystem::path dest =
                            archiveDir / (src.filename().string() + ".archived-" + std::to_string(stamp));
                        std::filesystem::rename(src, dest, ec);
                        if (ec)
                            Log::warning("[Recovery] Could not archive offered journal " + journalFile + ": " +
                                         ec.message());
                    }
                },
                recoveryInfoFor(originalProjectPath, recoveryCandidates));
            Log::info("[Recovery] Showing recovery dialog for autosave");
        } else {
            Log::warning("[Recovery] RecoveryDialog not available — discarding autosave");
            std::error_code ec;
            std::filesystem::remove(autosavePath, ec);
            std::filesystem::remove(getRecoveryMarkerPath(recoveryDisplayPath), ec);
            m_recoveryHandled = true;
            if (hasRequestedProject) {
                loadProjectFromPath(projectPath);
            } else {
                clearProjectLoadReport();
            }
        }
        return;
    }

    if (!recordingRows.empty()) {
        if (auto recoveryDialog = m_windowManager->getRecoveryDialog()) {
            auto alive = m_aliveToken;
            m_recoveryHandled = false;
            wireRecordingCallbacks(*recoveryDialog);
            recoveryDialog->show("", [this, alive, projectPath, hasRequestedProject,
                                      runPendingRecordingRecoveries](Aestra::RecoveryResponse) {
                if (!*alive)
                    return;
                m_recoveryHandled = true;
                if (hasRequestedProject) {
                    auto result = loadProjectFromPath(projectPath);
                    if (!result.ok)
                        Log::error("Failed to load requested project: " + projectPath + " (" + result.errorMessage +
                                   ")");
                }
                runPendingRecordingRecoveries();
            });
            Log::info("[Recovery] Showing unfinished recordings dialog");
            return;
        }
        Log::warning(
            "[Recovery] RecoveryDialog not available — unfinished recordings are not offered (and never deleted)");
    }

    m_recoveryHandled = true;
    if (hasRequestedProject) {
        auto result = loadProjectFromPath(projectPath);
        if (!result.ok) {
            Log::error("Failed to load requested project: " + projectPath + " (" + result.errorMessage + ")");
        }
    }
}

void AestraApp::restoreUIState(const UIState& uiState) {
    if (m_content) {
        m_content->setBrowserVisible(uiState.browserVisible);
        // V8-C14 step 5c: the rail width lives in the surface store (imported
        // once at startup); live prefs seed from it on first layout, so the
        // legacy ui_state.json value is no longer applied here.
        m_content->setMixerVisible(uiState.mixerVisible);
        Log::info("[UIState] Applied panel state: browserVisible=" +
                  std::string(uiState.browserVisible ? "true" : "false") +
                  ", mixerVisible=" + std::string(uiState.mixerVisible ? "true" : "false"));
    }

    if (m_content && m_content->getFileBrowser()) {
        auto fileBrowser = m_content->getFileBrowser();
        // Library state (favorites, places, collections, sort, library root) is
        // the browser's own file; where it was looking is restored from UIState below.
        fileBrowser->initLibraryState(resolveAppDataFilePath("Aestra", "browser_library.json"));
        // "Current Project" lists the audio the project has loaded (clip and
        // recording sources). Weak: the browser must not keep the model alive.
        std::weak_ptr<Aestra::Audio::TrackManager> weakTracks = m_content->getTrackManager();
        fileBrowser->setProjectFilesProvider([weakTracks]() {
            std::vector<std::string> paths;
            if (auto tracks = weakTracks.lock()) {
                const auto& sources = tracks->getSourceManager();
                for (const auto id : sources.getAllSourceIDs()) {
                    if (const auto* source = sources.getSource(id); source && !source->getFilePath().empty()) {
                        paths.push_back(source->getFilePath());
                    }
                }
            }
            return paths;
        });
        if (!uiState.lastBrowsedPath.empty() && std::filesystem::exists(uiState.lastBrowsedPath)) {
            fileBrowser->setCurrentPath(uiState.lastBrowsedPath);
            Log::info("[UIState] Restored file browser path: " + uiState.lastBrowsedPath);
        }
        if (!uiState.expandedFolders.empty()) {
            std::vector<std::string> folders(uiState.expandedFolders.begin(), uiState.expandedFolders.end());
            fileBrowser->expandFolders(folders);
            Log::info("[UIState] Restored expanded folders: " + std::to_string(folders.size()));
        }
    }

    if (m_content && m_content->getTrackManagerUI()) {
        auto trackManagerUI = m_content->getTrackManagerUI();
        // Launch opens a fresh project, so it opens like one: 16 bars from bar 1 at the first track, not the last
        // session's zoom and scroll (owner, 13 Dec 2026). A project opened later brings its own view.
        trackManagerUI->showStartOfNewProject();
    }
}

bool AestraApp::transitionToRunning() {
    if (!Aestra::AppLifecycle::instance().transitionTo(Aestra::AppState::Running)) {
        Log::error("Failed to transition to Running state");
        return false;
    }
    return true;
}

void AestraApp::connectAudioToUI() {
    // Connect deferred audio settings (idempotent — safe to call again after stream opens)
    if (m_audioController->getEngine() && m_content && m_content->getTrackManager()) {
        if (m_audioController->isInitialized() && !m_audioConfigSynced) {
            m_audioConfigSynced = true;
            auto& config = m_audioController->getStreamConfig();
            m_content->getTrackManager()->setInputChannelCount(config.numInputChannels);
            m_content->getTrackManager()->setOutputSampleRate(config.sampleRate);
            m_content->getTrackManager()->setInputSampleRate(config.sampleRate);
            // T-6: same live provider as the controller stream-start path
            // (covers re-sync after the stream is already up; idempotent).
            if (auto* deviceManager = m_audioController->getDeviceManager()) {
                m_content->getTrackManager()->setRecordLatencyProvider(
                    [deviceManager](double& inMs, double& outMs) {
                        deviceManager->getLatencyCompensationValues(inMs, outMs);
                    });
            }
            Log::info("[AestraApp] TrackManager audio config synced. SampleRate=" + std::to_string(config.sampleRate) +
                      ", InputChannels=" + std::to_string(config.numInputChannels) +
                      ", OutputChannels=" + std::to_string(config.numOutputChannels));

            auto meterBuffer = std::make_shared<Audio::MeterSnapshotBuffer>();
            m_audioController->getEngine()->setMeterSnapshots(meterBuffer);
            m_content->getTrackManager()->setMeterSnapshots(meterBuffer);
            m_audioController->getEngine()->setContinuousParams(m_content->getTrackManager()->getContinuousParams());

            auto slotMap = m_content->getTrackManager()->getChannelSlotMapShared();
            if (slotMap) {
                m_audioController->getEngine()->setChannelSlotMap(slotMap);
            }

            Aestra::ServiceLocator::provide<Aestra::Audio::AudioEngine>(m_audioController->getEngine());
            Aestra::ServiceLocator::provide<Aestra::Audio::AudioDeviceManager>(m_audioController->getDeviceManager());
            Aestra::ServiceLocator::provide<Aestra::Audio::TrackManager>(m_content->getTrackManager());

            auto trackMgr = m_content->getTrackManager();
            // Dirty tracking (command history -> markModified -> autosave) is wired
            // in initializeContent(); it must not depend on the audio device coming up.
            Aestra::PointerRegistry::expectNotNull("AudioEngine", m_audioController->getEngine());
            Aestra::PointerRegistry::expectNotNull("TrackManager", trackMgr.get());
            Aestra::PointerRegistry::validateAll();
        }
    }

    // Transport Bar Wiring
    if (m_content && m_content->getTransportBar() && m_audioController->getEngine()) {
        // Play / pause / stop / metronome are owned by AestraContent so transport-aware
        // features like count-in, preview stop, and deferred capture all go through one path.

        // Tempo change — re-resolve the engine inside the callback to avoid capturing
        // a raw pointer that could dangle if the audio controller is destroyed.
        m_content->getTransportBar()->setOnTempoChange([this](float bpm) {
            // Engine, playlist, clock and playhead together, holding the playhead on its beat.
            if (auto* engine = m_audioController ? m_audioController->getEngine() : nullptr) {
                Aestra::Audio::changeProjectTempo(*engine, m_content ? m_content->getTrackManager().get() : nullptr, bpm);
            }
            if (m_content) {
                m_content->setPluginTempo(bpm);
                if (auto trackManagerUI = m_content->getTrackManagerUI()) {
                    trackManagerUI->invalidateCache();
                }
            }
        });

        // Load metronome click sounds (Redundant but safe fallback if Controller update missed it)
        if (auto* engine = m_audioController->getEngine()) {
            engine->loadMetronomeClicks(
                "AestraAudio/assets/Aestra_metronome.wav",
                "AestraAudio/assets/Aestra_metronome_up.wav"
            );
            if (engine->getBPM() <= 0.0f) engine->setBPM(120.0f); // reruns after a launch-time load: a fixed 120 here split engine/metronome from the screen
        }
    }
}

void AestraApp::finalizeAudioSetup() {
    bool streamOpened = false; // the deferred open's result, delivered once (Linux opens it off the UI thread)
    if (m_audioStreamReady || !m_audioController->pollDeferredOpen(streamOpened)) return m_audioController->followLiveRate();
    if (streamOpened) {
        // Establish the effective DSP configuration BEFORE the stream starts
        // producing callbacks. This is not merely tidier ordering: setThreadCount
        // replaces the engine's thread pool outright
        // (m_threadPool = std::make_unique<RealTimeThreadPool>(count)), so running
        // it against a live stream races the audio thread that is using that pool.
        applyPersistedEngineSettings();

        m_audioController->startStream();
        if (m_content) {
            m_content->setAudioStatus(true);
        }
        connectAudioToUI(); // Sync configs now that stream is open
        m_audioStreamReady = true;

        // Re-wire the performance HUD in case the engine wasn't constructed
        // yet when the HUD was created in initializeContent() (e.g. audio init
        // failed at startup and recovered here). Idempotent when already set.
        if (auto* hud = m_windowManager->getUnifiedHUD()) {
            hud->setAudioEngine(m_audioController->getEngine());
        }
    }
    announceAudioUnavailableAtStart(streamOpened);
}

// Apply the persisted DSP configuration once the engine exists (#649).
//
// These settings used to be applied by AudioSettingsPage's constructor, reached
// lazily through ensureSettingsAndDialogs() — so whether the engine ran with the
// user's safety-limiter, dither and multi-threading choices depended on whether
// they had opened the Settings dialog this session. The safety limiter in
// particular defaults to ON (AudioEngine.h), so a user who turned it off got it
// back every launch and lost it again mid-session on opening Settings.
//
// Startup owns this now. The Settings dialog edits and displays; it does not
// initialise.
void AestraApp::applyPersistedEngineSettings() {
    auto* engine = m_audioController ? m_audioController->getEngine() : nullptr;
    if (!engine) {
        return;
    }

    const Aestra::AudioSettings saved = Aestra::loadAudioSettings();

    if (Aestra::isSet(saved.masterLimiter)) {
        engine->setSafetyLimiterEnabled(saved.masterLimiter != 0);
    }
    if (Aestra::isSet(saved.dcRemoval)) {
        engine->setDCRemovalEnabled(saved.dcRemoval != 0);
    }
    if (Aestra::isSet(saved.stopCutsSound)) engine->setStopCutsSound(saved.stopCutsSound != 0); // default: off
    if (Aestra::isSet(saved.dithering)) {
        if (Aestra::isPlausibleDitheringMode(saved.dithering)) {
            engine->setDitheringMode(static_cast<Aestra::Audio::DitheringMode>(saved.dithering));
        } else {
            Log::warning("[Audio] dithering " + std::to_string(saved.dithering) +
                         " is not a valid mode; leaving the engine default");
        }
    }
    if (Aestra::isSet(saved.previewDuckingDb)) {
        engine->setPreviewDuckingAttenuationDb(static_cast<float>(saved.previewDuckingDb));
    }
    if (Aestra::isSet(saved.resampling) && !Aestra::isPlausibleResamplingIndex(saved.resampling)) {
        Log::warning("[Audio] resampling " + std::to_string(saved.resampling) +
                     " is not a valid quality index; leaving the engine default");
    } else if (Aestra::isSet(saved.resampling)) {
        // Index-to-quality mapping mirrors AudioSettingsPage::applyChanges. It is
        // duplicated rather than shared only because the page cannot be linked
        // headlessly; unifying it belongs with the page rewire.
        using Aestra::Audio::Interpolators::InterpolationQuality;
        InterpolationQuality engineQ = InterpolationQuality::Sinc16;
        Aestra::Audio::ClipResamplingQuality globalQ = Aestra::Audio::ClipResamplingQuality::High;
        switch (saved.resampling) {
            case 0: engineQ = InterpolationQuality::Cubic;  globalQ = Aestra::Audio::ClipResamplingQuality::Fast;     break;
            case 1: engineQ = InterpolationQuality::Sinc32; globalQ = Aestra::Audio::ClipResamplingQuality::Draft;    break;
            case 2: engineQ = InterpolationQuality::Cubic;  globalQ = Aestra::Audio::ClipResamplingQuality::Standard; break;
            case 3: engineQ = InterpolationQuality::Sinc64; globalQ = Aestra::Audio::ClipResamplingQuality::High;     break;
            default: break; // unreachable: guarded by isPlausibleResamplingIndex above
        }
        engine->setInterpolationQuality(engineQ);
        Aestra::Audio::PlaylistMixer::setResamplingQuality(globalQ);
    }
    if (Aestra::isSet(saved.multiThreading)) {
        const bool enabled = saved.multiThreading != 0;
        engine->setMultiThreadingEnabled(enabled);
        if (enabled && Aestra::isSet(saved.threads)) {
            const unsigned hw = std::thread::hardware_concurrency();
            const int maxThreads = hw > 0 ? static_cast<int>(hw) : 8;
            const int clamped = std::max(1, std::min(saved.threads, maxThreads));
            if (clamped != saved.threads) {
                Log::warning("[Audio] threads " + std::to_string(saved.threads) + " out of range; using " +
                             std::to_string(clamped));
            }
            engine->setThreadCount(clamped);
        }
    }

    Log::info("[Audio] Applied persisted engine settings at startup");
}

void AestraApp::setupCallbacks() {
    m_windowManager->setCloseCallback([this]() {
        requestClose();
    });

    m_windowManager->setOnExportRequested([this]() {
        startExport();
    });

    m_windowManager->setSaveCallback([this]() {
        saveCurrentProject();
    });

    m_windowManager->setTransportCallback([this](Aestra::TransportAction action) {
        if (!m_content) return;

        if (action == Aestra::TransportAction::Play) {
            m_content->requestTransportPlay();
        }
        else if (action == Aestra::TransportAction::Pause) {
            m_content->pauseFromCurrentFocus();
        }
        else if (action == Aestra::TransportAction::Stop) {
            m_content->stopFromCurrentFocus(false);
        }
    });

    // Other callbacks handled by WindowManager internally
}

void AestraApp::run() {
    m_windowManager->render(); // Initial render — window visible NOW
    m_noteScheduleKeeper->start(); // queues notes while the loop below is parked in a present or a frame sleep

    // The stream opens while the window already answers; finalizeAudioSetup() completes it when the open lands.
    m_audioController->beginDeferredOpen(nullptr); // nullptr: the controller is the callback's userData
    while (m_running && m_windowManager->processEvents()) {
        finalizeAudioSetup();
        // A logout or `kill` never waits on a dialog nobody will answer; shutdown() autosaves (SPEC 3 §6.7).
        if ((m_exitSignal = Aestra::TerminationSignal::pending()) != 0) {
            Log::info("[Close] Signal " + std::to_string(m_exitSignal) + ": exiting without the unsaved-changes prompt");
            m_running = false;
            break;
        }

        // Worker → UI hop (native dialogs/decode off the UI thread); pumped
        // before UI update so a completed relink lands this frame.
        drainMainThreadTasks();

        // The title bar's Saved/Unsaved lamp follows the project's modified
        // flag; the title bar ignores repeats, so this repaints only on a flip.
        pushProjectStatus();

        UnifiedProfiler::getInstance().beginFrame();
        m_windowManager->beginFrame(); // Start timing

        {
            AESTRA_ZONE("UI_Update");

            // AestraContent is the root content (a raw pointer on the root
            // component, not a child in the NUI tree), so nothing else pumps
            // its per-frame update. Without this full-cadence call nothing
            // drives updatePendingCountIn (count-in → recording start),
            // sound-preview pumping, or the mixer view-model resync — and it
            // must live here (not in render), because render is idle-elided.
            if (m_content) {
                m_content->onUpdate(m_windowManager ? m_windowManager->getDeltaTime() : (1.0 / 60.0));
            }

            // Sync Transport State
            if (m_audioController->getEngine() && m_content && m_content->getTrackManager()) {
                auto engine = m_audioController->getEngine();
                auto tm = m_content->getTrackManager();

                const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
                if (const auto seek = m_scrubSeek.next(tm->isUserScrubbing(), tm->getPosition(), now)) {
                    Aestra::seekTransport(*tm, *engine, *seek);
                } else if (!tm->isUserScrubbing() && engine->isTransportPlaying() && tm->isPlaying()) {
                    double realTime = engine->getPositionSeconds();
                    tm->syncPositionFromEngine(realTime);
                }

                if (m_content->getTransportBar()) {
                   auto* transportBar = m_content->getTransportBar();
                   transportBar->setPosition(tm->getPosition());
                   transportBar->syncTransportState(tm->isPlaying(), tm->isPaused(), tm->isRecordArmed());
                }
                updateWindowTitle();

                // Playback needs the 60 FPS target for smooth playhead/meters;
                // when stopped this decays back to the idle target via the
                // governor's timeout.
                if (auto* fps = m_windowManager->getAdaptiveFPS()) {
                    fps->setAudioVisualizationActive(tm->isPlaying());
                }
            }

            // Rebuild graph check - uses PlaybackGraphController for canonical drain
            if (m_audioController->getEngine() && m_content) {
                auto* controller = m_content->getPlaybackGraphController();
                if (controller) {
                    controller->drainIfDirty(m_audioController->getSampleRate());
                }
            }

            // Muse socket: execute agent requests on the main thread, exactly like user edits (shared undo history,
            // shared command system). They wait while a project open decodes, or the open would replace their edits.
            if (m_museSocketServer && m_museService && !isProjectOpenInFlight()) {
                if (m_museSocketServer->processPending(*m_museService) > 0) {
                    // Defeat idle frame elision so agent edits show up.
                    if (auto* root = m_windowManager->getRootComponent()) {
                        root->setDirty(true);
                    }
                }
            }
        }

        // ---- Idle frame elision (labs/perf/idle-frame-elision-spec.md) ----
        // Events and updates above always run at full cadence (input latency
        // is untouched); only the render+swap work is elided when nothing can
        // have changed on screen. A ~3 fps heartbeat keeps the window alive.
        const bool presentThisFrame = shouldRenderThisFrame();

        if (presentThisFrame) {
            AESTRA_ZONE("Render_Prep");
            // Consume the pending-invalidation bit at render START: everything
            // dirty up to this point is included in this frame; anything that
            // dirties DURING render survives and triggers the next frame.
            // (Clearing after present would eat mid-render invalidations; the
            // skip path never clears.)
            if (auto* root = m_windowManager->getRootComponent()) {
                AestraUI::PerfProbe::consumeFrameRegion(root->getBounds()); root->setDirty(false); // SPEC-028 R0
            }
            m_windowManager->render();
        }

        // Capture the mutable project graph only on its owning application
        // thread. AutosaveManager commits the resulting immutable string on its
        // worker, so active edits never race ProjectSerializer traversal.
        m_autoSaveManager.captureSnapshotIfDue();

        // Non-realtime audio work (graph rebuilds, plugin state commits) should
        // happen before frame pacing so it doesn't eat into the sleep budget.
        if (m_audioController && m_audioController->getEngine()) {
            m_audioController->getEngine()->performNonRealtimeMaintenance();
            m_noteScheduleKeeper->noteRefilled();
        }

        double sleepTime = m_windowManager->endFrame();
        m_noteScheduleKeeper->park(); // present + sleep touch no project state; a hidden-workspace present blocks ~1 s
        if (presentThisFrame) {
            sleepTime = AestraUI::NUIAdaptiveFPS::restAfterPresent(sleepTime, m_windowManager->swapBuffers());
            m_lastPresentedFrame = std::chrono::steady_clock::now();
        }
        AestraUI::PerfProbe::frameWorkEnd(presentThisFrame); // AESTRA_FRAME_STATS report (NUIPerfProbe.h)
        if (sleepTime > 0.0) {
             if (auto fps = m_windowManager->getAdaptiveFPS()) {
                 fps->sleep(sleepTime);
             } else {
                 std::this_thread::sleep_for(std::chrono::duration<double>(sleepTime));
             }
         }
        m_noteScheduleKeeper->unpark(); // waits out a refill in flight before the loop touches the project

        UnifiedProfiler::getInstance().endFrame();
        AestraUI::PerfProbe::frameWorkBegin();
    }
}

bool AestraApp::shouldRenderThisFrame() {
    using AestraUI::PerfProbe::presentBecause; // records the reason at AESTRA_FRAME_STATS=2
    // Conservative v1 gate: render unless EVERY skip condition holds
    // (dirty == false && realtime_visuals == false && input_recent == false).

    // Pending invalidation — any component's setDirty(true) propagates here.
    auto* root = m_windowManager->getRootComponent();
    if (!root || root->isDirty())
        return presentBecause("dirty");

    // Input recency — the adaptive FPS governor already tracks this (fed by
    // mouse/key callbacks); align with its idle timeout.
    auto* fps = m_windowManager->getAdaptiveFPS();
    if (!fps || fps->getIdleTime() < 2.0)
        return presentBecause("input");

    // Realtime visuals — transport (playhead/meters), record-arm input
    // monitoring, file preview, and Audition playback.
    if (m_audioController && m_audioController->getEngine() && m_audioController->getEngine()->isTransportPlaying()) {
        return presentBecause("transport");
    }
    if (m_content) {
        if (auto tm = m_content->getTrackManager()) {
            if (tm->isPlaying() || tm->isRecordArmed())
                return presentBecause("playing or armed");
        }
        if (m_content->hasRealtimePlaybackVisuals())
            return presentBecause("realtime visuals");
    }

    // Overlays that animate or need fresh samples (HUD, dialogs, menus).
    if (m_windowManager->requiresContinuousRender())
        return presentBecause("overlay");

    // Deeply idle: heartbeat only (~3.3 fps) so caret blink, tooltips and any
    // unsignaled change still surface within ~300 ms.
    const auto now = std::chrono::steady_clock::now();
    const double sinceLastPresent = std::chrono::duration<double>(now - m_lastPresentedFrame).count();
    return sinceLastPresent >= 0.3 && presentBecause("heartbeat");
}

void AestraApp::startMuseSocketIfConfigured() {
    const char* portEnv = std::getenv("AESTRA_MUSE_PORT");
    if (!portEnv || !*portEnv) return;

    if (!m_content || !m_content->getTrackManager() || !m_audioController ||
        !m_audioController->getEngine()) {
        Log::warning("[MuseSocket] AESTRA_MUSE_PORT set but session not ready; not starting");
        return;
    }

    int port = 0;
    try {
        port = std::stoi(portEnv);
    } catch (const std::exception&) {
        port = -1;
    }
    if (port < 0 || port > 65535) {
        Log::warning(std::string("[MuseSocket] invalid AESTRA_MUSE_PORT: ") + portEnv);
        return;
    }

    m_museService = std::make_unique<Aestra::Audio::MuseService>(
        m_content->getTrackManager().get(), m_audioController->getEngine());
    if (m_projectLoadReport) {
        m_museService->setProjectLoadReport(*m_projectLoadReport);
    }

    // Requests are executed from the frame pump (see processPending in UI_Update),
    // so UI-affine host verbs can be honoured here. Headless processes leave this
    // false and refuse them with a reason rather than running host code on a
    // thread that does not own the state it touches.
    m_museService->setHostUiThreadAvailable(true);
    registerMuseHostVerbs(*m_museService, *m_content, *this);
    installMuseRenderOffload(); installMuseClipJobVerbs();

    m_museSocketServer = std::make_unique<Aestra::Audio::MuseSocketServer>();
    std::string error;
    if (!m_museSocketServer->start(static_cast<uint16_t>(port), error)) {
        Log::warning("[MuseSocket] failed to start: " + error);
        m_museSocketServer.reset();
        m_museService.reset();
    }
}

void AestraApp::cleanupUnreferencedRecordings(const std::string& keeperProjectPath) {
    if (!m_content) {
        return;
    }
    auto trackManager = m_content->getTrackManager();
    if (!trackManager) {
        return;
    }
    // A saved project owns its recording assets: anything the on-disk project
    // file still references is kept. For an unsaved session the keeper is
    // absent, so discarded takes become cleanup candidates. The keeper file can
    // be overridden to the PREVIOUS project path after a successful Open, when
    // the document path has already switched to the newly loaded project.
    const std::string projectPath = !keeperProjectPath.empty() ? keeperProjectPath : m_documentState.canonicalPath();
    std::function<bool(const std::string&)> keepCheck;
    if (!projectPath.empty()) {
        // Everything the project can still be reopened onto owns its recordings: the project file itself, and
        // every version snapshot beside it. An alt can hold a recording the open project file never mentions,
        // and cleaning it up would leave that version pointing at a file that is gone. Each owner is read once;
        // the check itself runs per candidate file.
        std::vector<std::string> owners{projectPath};
        for (const auto& take : TakeManager::loadManifest(projectPath).takes) {
            const std::string snapshot = TakeManager::resolveSnapshotPath(projectPath, take);
            if (!snapshot.empty()) owners.push_back(snapshot);
        }
        std::vector<std::string> bodies;
        for (const auto& file : owners) {
            std::ifstream in(file, std::ios::in | std::ios::binary);
            if (!in) continue;
            std::ostringstream buffer;
            buffer << in.rdbuf();
            bodies.push_back(buffer.str());
        }
        keepCheck = [bodies](const std::string& path) {
            const std::string needle = std::filesystem::path(path).generic_string();
            for (const auto& body : bodies) {
                if (body.find(needle) != std::string::npos) return true;
            }
            return false;
        };
    }
    const auto removed = trackManager->cleanupOrphanedRecordings(keepCheck);
    if (!removed.has_value()) {
        // Realtime misuse: refused rather than attempted (never expected on the
        // UI thread). Observable instead of silently conflated with a
        // zero-file cleanup.
        Log::warning("[AestraApp] Recording cleanup refused: called from the realtime thread");
        return;
    }
    if (*removed > 0) {
        Log::info("[AestraApp] Removed " + std::to_string(*removed) + " orphaned recording file(s)");
    }
}

void AestraApp::shutdown() {
    if (m_noteScheduleKeeper) m_noteScheduleKeeper->stop(); // before the engine and the patterns it reads go
    stopUpdateChecks(); stopBounceWorker(); stopProjectOpenWorker(); Log::info("[SHUTDOWN] Entering shutdown function...");
    if (m_denoise) m_denoise->shutdown(); if (m_bounce) m_bounce->shutdown(); if (m_museRenderOffload) m_museRenderOffload->shutdown(); // kill any helper (denoise, snapshot render), join the workers
    Aestra::AppLifecycle::instance().transitionTo(Aestra::AppState::ShuttingDown);

    // Invalidate lifetime token so any async callbacks that fire during teardown
    // bail out before touching partially-destroyed members.
    if (m_aliveToken) *m_aliveToken = false;

    // Gate the main-thread task queue: detached workers may still be mid-
    // picker/mid-decode; their queued UI work must not run against a torn-down
    // app. Workers hold the queue by shared_ptr, so they only ever touch this
    // heap state after this point — dropping tasks here is sufficient.
    if (m_mainThreadQueue) {
        std::lock_guard<std::mutex> lock(m_mainThreadQueue->mutex);
        m_mainThreadQueue->shuttingDown = true;
        m_mainThreadQueue->tasks.clear();
    }

    // Stop the Muse socket before anything it references tears down.
    if (m_museSocketServer) m_museSocketServer->stop();

    // Emergency autosave before clearing crash flag — if shutdown crashes after this,
    // the autosave is still available for recovery on next launch.
    if (m_content && m_content->getTrackManager() && m_content->getTrackManager()->isModified()) {
        Log::info("[SHUTDOWN] Emergency autosave before shutdown...");
        // A signal exit never asked, so this autosave is the only copy: keep the crash flag (below). A retained recovery file keeps it too.
        m_keepSessionForRecovery = m_keepSessionForRecovery || (m_autoSaveManager.forceAutosave() && m_exitSignal != 0);
    } else {
        // Clean quit with no unsaved changes: nothing left to replay (SPEC-033).
        // A dirty quit keeps the journal for the next launch's recovery sweep.
        m_journalManager.clearJournal();
    }
    m_journalManager.shutdown();
    m_autoSaveManager.shutdown();

    // NOTE: recording cleanup intentionally does NOT run here. Shutdown still
    // serves crash recovery until clearCrashFlag() (below) — deleting discarded
    // takes now would leave the just-written emergency autosave referencing
    // files that no longer exist if this process dies before the flag clears.
    // Discarded takes are removed at the next project new/open transition,
    // where no recovery is pending and the on-disk project is the keeper.

    // Save preferences and UI state (Issue #120)
    Preferences::instance().save();

    // Capture current window/panel states and save UI state
    UIState uiState;
    if (m_windowManager) {
        // Capture window geometry from actual window
        auto windowState = m_windowManager->captureWindowState();
        uiState.windowX = windowState.x;
        uiState.windowY = windowState.y;
        uiState.windowWidth = windowState.width;
        uiState.windowHeight = windowState.height;
        uiState.maximized = windowState.maximized;

        Log::info("[UIState] Captured window state: " + std::to_string(windowState.width) + "x" +
                  std::to_string(windowState.height) + " at (" + std::to_string(windowState.x) + "," +
                  std::to_string(windowState.y) + ") maximized=" + (windowState.maximized ? "true" : "false"));
    }

    // V8-C14 step 5c: browserWidth is no longer written back — the surface
    // store owns the rail width (written at resize-drag end) and ui_state.json
    // keeps only its last value as a harmless import orphan. The one exception
    // is a legacy width whose import failed to save: preserve it so the next
    // launch can retry rather than reading back the default.
    if (m_unimportedLegacyBrowserWidth) {
        uiState.browserWidth = *m_unimportedLegacyBrowserWidth;
    }

    // Capture panel states from AestraContent (Issue #120)
    if (m_content) {
        uiState.browserVisible = m_content->isBrowserVisible();
        uiState.mixerVisible = m_content->isMixerVisible();

        Log::info("[UIState] Captured panel state: browserVisible=" +
                  std::string(uiState.browserVisible ? "true" : "false") +
                  ", mixerVisible=" + std::string(uiState.mixerVisible ? "true" : "false"));
    }

    // Capture file browser state (Issue #120: expanded folders + last selected path)
    if (m_content && m_content->getFileBrowser()) {
        auto fileBrowser = m_content->getFileBrowser();

        // Get expanded folders
        auto expanded = fileBrowser->getExpandedFolders();
        uiState.expandedFolders.clear();
        for (const auto& path : expanded) {
            uiState.expandedFolders.insert(path);
        }

        // Get current path (last browsed)
        uiState.lastBrowsedPath = fileBrowser->getCurrentPath();

        Log::info("[UIState] Captured file browser state: expandedFolders=" +
                  std::to_string(uiState.expandedFolders.size()) +
                  ", lastPath=" + uiState.lastBrowsedPath);
    }

    // Issue #120: Capture track view zoom/scroll state
    if (m_content && m_content->getTrackManagerUI()) {
        auto trackManagerUI = m_content->getTrackManagerUI();
        uiState.horizontalZoom = trackManagerUI->getHorizontalZoom();
        uiState.scrollPositionX = trackManagerUI->getHorizontalScroll();
        uiState.scrollPositionY = trackManagerUI->getVerticalScroll();
        Log::info("[UIState] Captured track view state: zoom=" + std::to_string(uiState.horizontalZoom) +
                  ", hScroll=" + std::to_string(uiState.scrollPositionX) +
                  ", vScroll=" + std::to_string(uiState.scrollPositionY));
    }

    uiState.save();

    if (m_audioController) {
        m_audioController->stopStream();
        m_audioController->closeStream();
    }

    // Reject pending plugin approvals, stop + join the scanner thread, and
    // clear the trust callback BEFORE destroying content or the window manager:
    // no scanner work may still be submitting UI work or waiting on a dialog.
    {
        auto& pluginManager = Aestra::Audio::PluginManager::getInstance();
        pluginManager.getScanner().cancelAndJoin();          // wakes outstanding approvals as denied
        pluginManager.getScanner().setFirstLoadWarningCallback(nullptr);
        pluginManager.shutdown();
    }

    // AestraContent owns UI-facing preview state and detaches it from AudioEngine
    // in its destructor. Destroy content while the engine still exists.
    if (m_windowManager) {
        m_windowManager->shutdown();
    }
    m_content.reset();

    if (m_audioController) {
        m_audioController->shutdown();
    }

    Platform::shutdown();
    Log::info("Aestra shutdown complete");
    Aestra::AppLifecycle::instance().transitionTo(Aestra::AppState::Terminated);

    // Clear crash flag LAST — if anything above crashes, the flag persists.
    // Also clear ServiceLocator last so shutdown paths can still resolve services.
    Aestra::ServiceLocator::clear();
    if (m_keepSessionForRecovery) { // the next launch then offers the emergency autosave (SPEC 3 §6.7)
        Log::info("[CrashDetection] Kept crash flag: signal exit left unsaved work for recovery");
    } else {
        clearCrashFlag();
    }
    Log::shutdown();
}

// Project Helpers
void AestraApp::requestClose() {
    if (m_pendingClose) {
        if (m_windowManager) {
            auto dialog = m_windowManager->getConfirmationDialog();
            if (dialog && dialog->isDialogVisible()) {
                if (auto* root = m_windowManager->getRootComponent()) {
                    dialog->setBounds(root->getBounds());
                    root->removeChild(dialog);
                    root->addChild(dialog);
                }
                return;
            }
        }
        m_pendingClose = false;
    }

    auto trackManager = m_content ? m_content->getTrackManager() : nullptr;
    if (!trackManager || !trackManager->isModified()) {
        m_running = false;
        return;
    }

    m_pendingClose = true;

    // Emergency autosave before showing close dialog — if the app is force-killed
    // while the dialog is open, the autosave is still recoverable.
    if (trackManager && trackManager->isModified()) {
        Log::info("[Close] Emergency autosave before close dialog...");
        m_autoSaveManager.forceAutosave();
    }

    if (!m_windowManager) {
        m_pendingClose = false;
        return;
    }

    auto dialog = m_windowManager->getConfirmationDialog();
    if (!dialog) {
        dialog = std::make_shared<ConfirmationDialog>();
        m_windowManager->setConfirmationDialog(dialog);
    }

    if (auto* root = m_windowManager->getRootComponent()) {
        dialog->setBounds(root->getBounds());
        root->removeChild(dialog);
        root->addChild(dialog);
    }

    showUnsavedPrompt(*dialog, "closing",
                 [this](Aestra::DialogResponse response) {
                     switch (response) {
                     case Aestra::DialogResponse::Save:
                         // Save As answers asynchronously; keep the close
                         // pending until the save has actually landed.
                         saveCurrentProject([this](bool saved) {
                             if (savedEverything(saved)) {
                                 m_running = false;
                             } else {
                                 m_pendingClose = false;
                             }
                         });
                         break;
                     case Aestra::DialogResponse::DontSave: {
                         // User explicitly chose not to save — remove the autosave
                         // so it isn't offered for recovery on the next launch.
                         if (const auto autosavePath = getAutosavePath()) {
                             std::error_code ec;
                             std::filesystem::remove(*autosavePath, ec);
                             if (ec) {
                                 Log::warning("[Close] Failed to remove autosave on Discard: " + ec.message());
                             }
                         } else {
                             // Never delete based on a guessed path.
                             Log::warning("[Close] Cannot resolve autosave path; nothing removed on Discard");
                         }
                         m_running = false;
                         break;
                     }
                     case Aestra::DialogResponse::Cancel:
                     case Aestra::DialogResponse::None:
                     default:
                         m_pendingClose = false;
                         break;
                     }
                 });
}

void AestraApp::saveCurrentProject(std::function<void(bool)> onDone) {
    if (m_documentState.requiresSaveAs()) {
        saveProjectAs(std::move(onDone));
        return;
    }
    const bool ok = saveProject();
    if (onDone) onDone(ok);
}

bool AestraApp::pickFileAsync(Aestra::FileDialogCall call, std::function<void(const std::string&)> onPicked) {
    auto queue = m_mainThreadQueue;
    if (!queue || queue->fileDialogInFlight.exchange(true)) {
        return false;
    }
    // The worker never calls onPicked (which captures `this`): it only queues
    // it, under the shutdown gate, for drainMainThreadTasks() on the UI thread.
    const bool started = Aestra::runFileDialogDetached(
        std::move(call), [queue, onPicked = std::move(onPicked)](std::string picked) mutable {
            std::lock_guard<std::mutex> lock(queue->mutex);
            if (queue->shuttingDown) return;
            queue->tasks.push_back([queue, onPicked = std::move(onPicked), picked = std::move(picked)]() {
                queue->fileDialogInFlight.store(false);
                onPicked(picked);
            });
        });
    if (!started) queue->fileDialogInFlight.store(false);
    return started;
}

ProjectSerializer::LoadResult AestraApp::loadProjectFromPath(const std::string& path, ProjectLoadSource source,
                                                             const std::string& canonicalPath) {
    beginProjectLoadAttempt();
    ProjectSerializer::LoadResult result;
    if (path.empty()) {
        result.errorMessage = "Project path is empty";
        recordProjectLoadAttempt(result, source);
        return result;
    }

    const std::string assetBasePath =
        source == ProjectLoadSource::Canonical || canonicalPath.empty() ? path : canonicalPath;
    const auto trackManager = m_content ? m_content->getTrackManager() : nullptr;
    const std::string idBefore = trackManager ? trackManager->projectId() : std::string();
    result = ProjectSerializer::load(path, trackManager, assetBasePath, m_predecodedAssets);
    recordProjectLoadAttempt(result, source);
    if (!result.ok) {
        Log::error("Failed to load project: " + path + " (" + result.errorMessage + ")");
        return result;
    }
    if (trackManager) { // a version or recovery copy is still the same project (ProjectIdentity.h)
        const auto kind = source == ProjectLoadSource::Snapshot   ? ProjectIdentity::LoadKind::Version
                          : source == ProjectLoadSource::Recovery ? ProjectIdentity::LoadKind::Recovery
                                                                  : ProjectIdentity::LoadKind::Open;
        trackManager->projectId() = ProjectIdentity::afterLoad(kind, trackManager->projectId(), idBefore);
    }
    m_documentGeneration.fetch_add(1, std::memory_order_relaxed);
    // Keep-length samplers start rendering the loaded notes now, off the audio thread.
    if (m_content && m_content->getTrackManager()) {
        m_content->getTrackManager()->prewarmSamplerKeepLength(false);
    }

    return applyLoadedProject(path, source, canonicalPath, std::move(result));
}

void AestraApp::beginProjectLoadAttempt() {
    m_projectLoadReport.reset();
    if (m_museService) m_museService->clearProjectLoadReport();
}

void AestraApp::recordProjectLoadAttempt(const ProjectSerializer::LoadResult& result,
                                        ProjectLoadSource source) {
    Aestra::MuseProjectLoadOrigin origin = Aestra::MuseProjectLoadOrigin::Canonical;
    switch (source) {
    case ProjectLoadSource::Canonical:
        break;
    case ProjectLoadSource::Recovery:
        origin = Aestra::MuseProjectLoadOrigin::Recovery;
        break;
    case ProjectLoadSource::Snapshot:
        origin = Aestra::MuseProjectLoadOrigin::Snapshot;
        break;
    }

    m_projectLoadReport = Aestra::makeMuseProjectLoadReport(result, origin);
    if (m_museService) m_museService->setProjectLoadReport(*m_projectLoadReport);
}

void AestraApp::clearProjectLoadReport() {
    beginProjectLoadAttempt();
}

ProjectSerializer::LoadResult AestraApp::applyLoadedProject(const std::string& path, ProjectLoadSource source,
                                                            const std::string& canonicalPath,
                                                            ProjectSerializer::LoadResult result) {
    if (m_content) m_content->discardNotesTake(); // played over the project this one replaced

    // Snapshot callers may pass the current canonical path by reference.
    // Resolve it before mutating the document state.
    const std::string resolvedCanonicalPath =
        canonicalPath.empty() ? m_documentState.canonicalPath() : canonicalPath;

    switch (source) {
    case ProjectLoadSource::Canonical:
        m_documentState.openCanonical(path);
        break;
    case ProjectLoadSource::Recovery:
        m_documentState.recoverFrom(path, resolvedCanonicalPath);
        break;
    case ProjectLoadSource::Snapshot:
        m_documentState.restoreSnapshot(path, resolvedCanonicalPath);
        break;
    }
    if (result.integrity == ProjectSerializer::LoadIntegrity::Mismatch) {
        m_documentState.protectCanonicalFromOverwrite();
    }

    if (m_audioController && m_audioController->getEngine()) {
        auto* engine = m_audioController->getEngine();
        engine->setTransportPlaying(false);
        engine->setBPM(static_cast<float>(result.tempo));
        if (m_content) {
            m_content->setPluginTempo(static_cast<float>(result.tempo));
        }
        const double sampleRate = std::max(1.0, static_cast<double>(engine->getSampleRate()));
        engine->setGlobalSamplePos(static_cast<uint64_t>(std::max(0.0, result.playhead) * sampleRate));
    }

    if (m_content) {
        if (auto trackManager = m_content->getTrackManager()) {
            trackManager->getPlaylistModel().setBPM(result.tempo);
            trackManager->getTimelineClock().setTempo(result.tempo);
            trackManager->getPatternPlaybackEngine().rewindScheduledInstances();
            trackManager->setPosition(result.playhead);
            trackManager->setPlayStartPosition(result.playhead);
            trackManager->getCommandHistory().clear();
            // The stack no longer holds the version's own commands: nothing on it is chronicled, and the rows
            // come from whichever version is open (refreshVersionChip reads them).
            m_versionBaseline = Aestra::VersionEdits::Baseline{};
            m_versionManifestKnown = false; // the open version moved: read the manifest again
            m_versionEditsStale = true;
            // Only an in-memory transformation requires a save. Merely
            // advancing an older no-op schema stamp must not create a false
            // dirty prompt (#662).
            trackManager->setModified(result.requiresSaveAfterLoad());
        }

        if (auto transportBar = m_content->getTransportBar()) {
            transportBar->setTempo(static_cast<float>(result.tempo));
            transportBar->setPosition(result.playhead);
        }

        m_content->refreshProjectViews();
    }

    // Project load - use PlaybackGraphController if available, otherwise fallback
    if (m_audioController && m_audioController->getEngine() && m_content) {
        auto* controller = m_content->getPlaybackGraphController();
        if (controller) {
            controller->requestRebuild(Aestra::Audio::PlaybackGraphController::GraphDirtyReason::ProjectLoaded);
            controller->drainIfDirty(m_audioController->getSampleRate());
        } else if (m_content->getTrackManager()) {
            auto graph = AudioGraphBuilder::buildFromTrackManager(*m_content->getTrackManager());
            m_audioController->getEngine()->setGraph(graph);
            m_content->getTrackManager()->rebuildAndPushSnapshot();
        }
    }

    syncRecordingProjectPath(m_content, m_documentState.canonicalPath());
    reinitAutosaveManager();
    if (result.ui) applyUIState(*result.ui);
    else applyTimelineView({}); // never the last project's loop or heights
    // Loading may change the project (and its takes manifest) out from under
    // an open Takes panel — re-pull the providers.
    if (m_content) {
        if (auto takesPanel = m_content->getTakesPanel(); takesPanel && takesPanel->isVisible()) {
            takesPanel->refreshTakes();
        }
    }
    updateWindowTitle();
    Log::info("Project loaded into app state from " + path);

    // T-7 (C-004): missing/moved audio must be loud, not a log line. The
    // project still loads (sources stay as retryable placeholders); this
    // tells the user which files vanished and offers a relink per file.
    // Successful loads only: a failed load never reaches a state whose
    // sources are safe to rebind.
    if (result.ok && !result.missingAssets.empty()) {
        if (auto dialog = m_windowManager ? m_windowManager->getMissingAssetsDialog() : nullptr) {
            auto trackManager = (m_content) ? m_content->getTrackManager() : nullptr;
            if (!trackManager) {
                Log::warning("[MissingAssets] Skipping dialog: no track manager for " + path);
                return result;
            }
            auto& sourceManager = trackManager->getSourceManager();
            std::vector<Aestra::MissingAssetsDialog::MissingEntry> entries;
            entries.reserve(result.missingAssets.size());
            for (const auto& storedPath : result.missingAssets) {
                // Only registered sources get a row: the loader records a
                // missing path before its commit loop skips source records
                // with id 0, and a row with no source behind it could never
                // relink (it would fail forever at getSource). The path still
                // shows in the load log/summary; it just has no rebind target.
                const auto id = sourceManager.findSourceByPath(storedPath);
                if (!id.isValid()) {
                    continue;
                }
                entries.push_back({storedPath, id});
            }
            if (entries.empty()) {
                return result;
            }
            dialog->show(std::move(entries), [this](std::size_t stillMissing) {
                Log::info("[MissingAssets] Dialog dismissed with " + std::to_string(stillMissing) +
                          " asset(s) still missing");
            });
        }
    }
    return result;
}

ProjectSerializer::LoadResult AestraApp::loadProject() {
    ProjectSerializer::LoadResult result;

    if (!m_content || !m_content->getTrackManager()) {
        result.errorMessage = "No active project context";
        return result;
    }

    if (m_documentState.canonicalPath().empty()) {
        result.errorMessage = "Project path is empty";
        return result;
    }

    return loadProjectFromPath(m_documentState.canonicalPath());
}

bool AestraApp::saveProject() {
    if (m_documentState.requiresSaveAs()) {
        Log::warning("Cannot use Save without a canonical project path");
        return false;
    }
    return saveProjectToPath(m_documentState.canonicalPath());
}

ProjectSerializer::SerializeResult
AestraApp::serializeCurrentProject(int indentSpaces, const ProjectSerializer::UIState* uiState,
                                   const Audio::PluginStateCaptureFn* capturer) const {
    ProjectSerializer::SerializeResult result;
    if (!m_content || !m_content->getTrackManager()) {
        return result;
    }

    const double tempo = (m_audioController && m_audioController->getEngine())
        ? static_cast<double>(m_audioController->getEngine()->getBPM())
        : (m_content->getTransportBar() ? static_cast<double>(m_content->getTransportBar()->getTempo()) : 120.0);
    const double playhead = m_content->getTrackManager()->getPosition();

    return ProjectSerializer::serialize(m_content->getTrackManager(), tempo, playhead, indentSpaces, uiState, capturer);
}

bool AestraApp::saveProjectToPath(const std::string& path, bool establishCanonical) {
    if (!m_content || !m_content->getTrackManager()) {
        Log::warning("Cannot save project without an active TrackManager");
        return false;
    }

    if (path.empty()) {
        Log::warning("Cannot save project to empty path");
        return false;
    }

    const double tempo = (m_audioController && m_audioController->getEngine())
        ? static_cast<double>(m_audioController->getEngine()->getBPM())
        : (m_content->getTransportBar() ? static_cast<double>(m_content->getTransportBar()->getTempo()) : 120.0);
    const double playhead = m_content->getTrackManager()->getPosition();
    const auto uiState = captureUIState();

    // A project's lasting id (ProjectIdentity.h): kept by Save, new for Save As, the copy's own for Save a Copy.
    std::string& projectId = m_content->getTrackManager()->projectId();
    const std::string idBefore = projectId;
    const auto idPlan = ProjectIdentity::planSave(idBefore, path, m_documentState.canonicalPath(), establishCanonical);
    projectId = idPlan.write;
    std::vector<std::string> notRead; // plugins the file holds older settings of
    const bool ok = ProjectSerializer::save(path, m_content->getTrackManager(), tempo, playhead, &uiState, &notRead);
    projectId = ok ? idPlan.after : idBefore;
    if (ok && establishCanonical) {
        m_documentState.adoptCanonical(path);
        reinitAutosaveManager();
    }

    if (ok && path == m_documentState.canonicalPath()) {
        m_documentState.adoptCanonical(path);
        rememberRecentProject(path);
        if (saveActiveTakeSnapshot(&uiState, &notRead)) {
            if (notRead.empty()) { // else there is still something to save
                m_content->getTrackManager()->setModified(false);
                m_autoSaveManager.markClean();
                m_journalManager.clearJournal(); // clean save: journal has nothing left to replay
            } else m_content->getTrackManager()->markModified(); // autosave tries those plugins again, without waiting for an edit
            syncRecordingProjectPath(m_content, m_documentState.canonicalPath());
            updateWindowTitle();
        } else {
            Log::warning("[Takes] Project saved but take snapshot failed, keeping dirty state");
            return false;
        }
    }
    if (ok) { // a save updates the active take's timestamp: keep an open Takes panel honest
        if (!notRead.empty()) m_content->showToast(pluginSaveNotice(notRead));
        if (auto takesPanel = m_content->getTakesPanel(); takesPanel && takesPanel->isVisible()) {
            takesPanel->refreshTakes();
        }
    }
    return ok || sayNotSaved();
}

bool AestraApp::saveActiveTakeSnapshot(const ProjectSerializer::UIState* uiState, std::vector<std::string>* pluginsNotRead) {
    if (m_documentState.canonicalPath().empty() || !m_content || !m_content->getTrackManager()) {
        return false;
    }

    ProjectSerializer::UIState capturedState;
    const ProjectSerializer::UIState* state = uiState;
    if (!state) {
        capturedState = captureUIState();
        state = &capturedState;
    }

    auto ser = serializeCurrentProject(2, state);
    if (!ser.ok || ser.contents.empty()) {
        Log::warning("[Takes] Could not serialize active Take");
        return false;
    }
    if (pluginsNotRead) pluginsNotRead->insert(pluginsNotRead->end(), ser.pluginsNotRead.begin(), ser.pluginsNotRead.end());
    auto result = TakeManager::saveActiveTake(m_documentState.canonicalPath(), ser.contents);
    if (!result.ok) {
        Log::warning("[Takes] Could not save active Take: " + result.errorMessage);
        return false;
    }
    // The version's own rows, then the commands made since: opening a version clears the history, so writing the
    // stack alone would erase the log the Versions dock shows (and a save one step after a reopen would leave it
    // holding that single step).
    const auto& history = m_content->getTrackManager()->getCommandHistory();
    const auto rows = VersionEdits::stepsToRecord(history, m_versionBaseline);
    const auto stepResult = TakeManager::setVersionSteps(m_documentState.canonicalPath(), result.take.id, rows);
    if (!stepResult.ok) {
        // The project file and the snapshot are on disk but the log is not. Leave the save point where it was so
        // the next save writes these rows again, and say so: reporting success here would start the next save
        // past the commands whose rows never landed.
        Log::warning("[Takes] Version snapshot saved, but its step log did not: " + stepResult.errorMessage);
        m_versionEditsStale = true;
        return false;
    }
    m_versionBaseline = VersionEdits::saved(history, m_versionBaseline, rows);
    refreshVersionChip(); // this version just wrote the steps the unsaved count measures against
    m_versionEditsStale = true;
    return true;
}

bool AestraApp::createTakeFromCurrentProject(bool newBranch) {
    if (m_documentState.canonicalPath().empty() || !m_content || !m_content->getTrackManager()) {
        return false;
    }

    // No save-into-the-open-version first: "Save as an alt" (and the switch prompt's answer of the same name)
    // keeps the working state in the new version only. Writing it into the source take first changed that take
    // even when creating the alt then failed.
    const auto uiState = captureUIState();
    auto ser = serializeCurrentProject(2, &uiState);
    if (!ser.ok || ser.contents.empty()) {
        Log::warning("[Takes] Could not serialize project while creating Take");
        return false;
    }

    const auto manifest = TakeManager::loadManifest(m_documentState.canonicalPath());
    const std::string takeName = "Version " + std::to_string(manifest.ok ? manifest.takes.size() + 1 : 2);
    const std::string branchName = newBranch ? "Alt " + std::to_string(manifest.ok ? manifest.branches().size() : 1) : ""; // empty continues the open branch
    const std::string previousActive = manifest.ok ? manifest.activeTakeId : std::string{};
    const auto& history = m_content->getTrackManager()->getCommandHistory();
    const auto rows = VersionEdits::stepsToRecord(history, m_versionBaseline);
    auto result = TakeManager::createVersion(m_documentState.canonicalPath(), ser.contents, takeName, "", branchName,
                                             TakeManager::TakeEntry::Kind::Saved, rows);
    if (!result.ok) { Log::warning("[Takes] Could not create version: " + result.errorMessage); return false; }
    m_versionBaseline = VersionEdits::saved(history, m_versionBaseline, rows);
    m_versionManifestKnown = false;
    refreshVersionChip(); // the new version is open, and its steps are the ones the unsaved count measures against
    m_versionEditsStale = true;

    // Reopening a project loads the canonical file, so the open version has to match it: without this the next
    // open shows the previous version's contents under this one's name. Only the canonical project is written;
    // the source version's snapshot is left alone.
    if (!saveProjectToPath(m_documentState.canonicalPath())) {
        Log::warning("[Takes] New version created, but the project file could not follow it");
        // Do not leave a version published as open that a reopen cannot load.
        if (!previousActive.empty()) {
            const auto reverted = TakeManager::setActiveTake(m_documentState.canonicalPath(), previousActive);
            if (!reverted.ok) {
                Log::error("[Takes] Could not put the previous version back as open: " + reverted.errorMessage);
            }
            m_versionManifestKnown = false;
            refreshVersionChip();
        }
        return false;
    }

    Log::info("[Takes] Active version: " + result.take.name); return true;
}

ProjectSerializer::LoadResult AestraApp::switchToTake(const std::string& takeId, bool saveCurrent) {
    ProjectSerializer::LoadResult result;
    if (takeId.empty()) {
        result.errorMessage = "Take id is empty";
        return result;
    }
    if (m_documentState.canonicalPath().empty()) {
        result.errorMessage = "Project path is empty";
        return result;
    }

    // The save-before-switch rule lives here and nowhere else. `saveCurrent` is false only when the user
    // answered Discard in the switch prompt, which is the one path allowed to leave the working state behind.
    if (saveCurrent && !saveProject()) {
        result.errorMessage = "Could not save the current Take before switching";
        return result;
    }

    const auto manifest = TakeManager::loadManifest(m_documentState.canonicalPath());
    if (!manifest.ok) {
        result.errorMessage = manifest.errorMessage;
        return result;
    }

    const auto* take = manifest.findTake(takeId);
    if (!take) {
        result.errorMessage = "Take not found: " + takeId;
        return result;
    }

    const std::string snapshotPath = TakeManager::resolveSnapshotPath(m_documentState.canonicalPath(), *take);
    if (snapshotPath.empty() || !std::filesystem::exists(snapshotPath)) {
        result.errorMessage = "Take snapshot is missing: " + snapshotPath;
        return result;
    }

    // The manifest's active selection moves before the working session is replaced: from here on nothing can
    // fail in a way that loses work, and only a version that will open is published as open.
    const std::string previousActive = manifest.activeTakeId;
    const auto activeResult = TakeManager::setActiveTake(m_documentState.canonicalPath(), takeId);
    if (!activeResult.ok) {
        result.errorMessage = activeResult.errorMessage;
        return result;
    }
    m_versionManifestKnown = false;

    // With Discard nothing on disk holds the working session any more, so a failure below would leave nothing to
    // hand back. Keep a copy of it first; a switch that succeeds drops the copy.
    const std::string staged = saveCurrent ? std::string{} : stageWorkingState();

    result = loadProjectFromPath(snapshotPath, ProjectLoadSource::Snapshot, m_documentState.canonicalPath());
    if (!result.ok) {
        // The version did not open: unpublish it and leave the project as it was.
        if (!previousActive.empty() && !TakeManager::setActiveTake(m_documentState.canonicalPath(), previousActive).ok) {
            Log::error("[Takes] Could not put the previous version back as open");
        }
        m_versionManifestKnown = false;
        restoreWorkingState(staged);
        return result;
    }

    // The loaded snapshot is now the open version: read its own log before the mirror save below writes it back,
    // or the mirror would append this version's new steps onto the previous version's log.
    refreshVersionChip();
    if (!saveProject()) {
        // The version loaded but the canonical file did not follow it. Put the working session back — a Discard
        // switch that fails must not take the work with it — and unpublish the version.
        if (!previousActive.empty() && !TakeManager::setActiveTake(m_documentState.canonicalPath(), previousActive).ok) {
            Log::error("[Takes] Could not put the previous version back as open");
        }
        m_versionManifestKnown = false;
        restoreWorkingState(staged);
        result.ok = false;
        result.errorMessage = "Switched Take but could not mirror it to the canonical project file";
        return result;
    }

    if (!staged.empty()) {
        std::error_code ec;
        std::filesystem::remove(staged, ec);
    }

    Log::info("[Takes] Switched to Take: " + activeResult.take.name);
    refreshVersionChip(); // the open version moved: the chip and the unsaved count follow it
    return result;
}

std::string AestraApp::stageWorkingState() {
    if (!m_content || !m_content->getTrackManager()) return {};
    const auto uiState = captureUIState();
    const auto ser = serializeCurrentProject(2, &uiState);
    if (!ser.ok || ser.contents.empty()) {
        Log::warning("[Takes] Could not stage the working state before a switch");
        return {};
    }
    std::error_code ec;
    const auto dir = std::filesystem::temp_directory_path(ec);
    if (ec) return {};
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::string path = (dir / ("aestra-switch-" + std::to_string(stamp) + ".aes")).string();
    if (!ProjectSerializer::writeAtomically(path, ser.contents)) {
        Log::warning("[Takes] Could not write the staged working state: " + path);
        return {};
    }
    return path;
}

void AestraApp::restoreWorkingState(const std::string& stagedPath) {
    // The staged copy is the session as it was; the canonical file lags it whenever the switch was discarding.
    // It is read as a recovered session, then handed back to the canonical document it belongs to, still unsaved.
    if (!stagedPath.empty()) {
        auto restored = loadProjectFromPath(stagedPath, ProjectLoadSource::Recovery, m_documentState.canonicalPath());
        std::error_code ec;
        std::filesystem::remove(stagedPath, ec);
        if (restored.ok) {
            m_documentState.openCanonical(m_documentState.canonicalPath());
            if (m_content && m_content->getTrackManager())
                m_content->getTrackManager()->markModified();
            updateWindowTitle();
            return;
        }
        Log::error("[Takes] Could not restore the working session: " + restored.errorMessage);
    }
    // Nothing staged (the work was saved before the switch): the canonical file is the session.
    const auto rolledBack = loadProjectFromPath(m_documentState.canonicalPath());
    if (!rolledBack.ok) {
        Log::error("[Takes] CRITICAL: Failed to roll back after a failed Take switch: " + rolledBack.errorMessage);
    }
}

bool AestraApp::branchFromTake(const std::string& takeId) {
    if (m_documentState.canonicalPath().empty() || takeId.empty()) {
        return false;
    }

    // Preserve the working state before anything else touches the manifest.
    if (!saveProject()) {
        Log::warning("[Takes] Could not save the current Take before branching");
        return false;
    }

    const auto manifest = TakeManager::loadManifest(m_documentState.canonicalPath());
    const auto* source = manifest.ok ? manifest.findTake(takeId) : nullptr; const std::string branchName = source ? (source->name + " alt") : "";
    const std::string newBranch = "Alt " + std::to_string(manifest.ok ? manifest.branches().size() : 1); // a branch of its own (SPEC-017)

    auto dup = TakeManager::duplicateTake(m_documentState.canonicalPath(), takeId, branchName, newBranch);
    if (!dup.ok) {
        Log::warning("[Takes] Could not branch from Take: " + dup.errorMessage);
        return false;
    }

    auto result = switchToTake(dup.take.id);
    if (!result.ok) {
        // Don't leave a half-made branch behind: the duplicate is not active
        // (the failed switch rolled back), so it can be deleted safely.
        auto rollback = TakeManager::deleteTake(m_documentState.canonicalPath(), dup.take.id);
        Log::error("[Takes] Branch created but could not switch to it: " + result.errorMessage +
                   (rollback.ok ? " (branch rolled back)" : " (rollback also failed: " + rollback.errorMessage + ")"));
        return false;
    }
    return true;
}

void AestraApp::wireTakesPanel() {
    if (!m_content) {
        return;
    }
    auto takesPanel = m_content->getTakesPanel();
    if (!takesPanel) {
        return;
    }

    takesPanel->setTakesProvider([this]() -> TakeManager::Manifest {
        if (m_documentState.canonicalPath().empty()) {
            TakeManager::Manifest manifest;
            manifest.errorMessage = "No Takes manifest";
            return manifest;
        }
        return TakeManager::loadManifest(m_documentState.canonicalPath());
    });

    takesPanel->setSnapshotsProvider([this]() {
        std::vector<Aestra::Audio::TakesPanel::SnapshotEntry> entries;
        if (m_documentState.canonicalPath().empty()) {
            return entries;
        }
        for (const auto& entry : ProjectSerializer::listHistory(m_documentState.canonicalPath())) {
            entries.push_back({entry.path, entry.label});
        }
        return entries;
    });

    takesPanel->setOnCreateTake([this]() { return createTakeFromCurrentProject(); });
    takesPanel->setOnSaveToNewBranch([this]() { return createTakeFromCurrentProject(true); });
    wireVersionsPanel(*takesPanel); wireAudition();
    takesPanel->setOnSaveActiveTake([this]() { return saveProject(); });
    takesPanel->setOnOpenTake([this](const std::string& takeId) { return requestSwitchToTake(takeId); });

    takesPanel->setOnRenameTake([this](const std::string& takeId, const std::string& name) {
        if (m_documentState.canonicalPath().empty()) return false;
        auto result = TakeManager::renameTake(m_documentState.canonicalPath(), takeId, name);
        if (!result.ok) Log::warning("[Takes] Could not rename Take: " + result.errorMessage);
        return result.ok;
    });

    takesPanel->setOnDuplicateTake([this](const std::string& takeId) {
        if (m_documentState.canonicalPath().empty()) return false;
        auto result = TakeManager::duplicateTake(m_documentState.canonicalPath(), takeId);
        if (!result.ok) Log::warning("[Takes] Could not duplicate Take: " + result.errorMessage);
        return result.ok;
    });

    takesPanel->setOnDeleteTake([this](const std::string& takeId) {
        if (m_documentState.canonicalPath().empty()) return false;
        auto result = TakeManager::deleteTake(m_documentState.canonicalPath(), takeId);
        if (!result.ok) Log::warning("[Takes] Could not delete Take: " + result.errorMessage);
        return result.ok;
    });

    takesPanel->setOnBranchTake([this](const std::string& takeId) { return branchFromTake(takeId); });
    takesPanel->setOnRestoreSnapshot([this](const std::string& path) {
        // Save the current take first so a snapshot restore never silently
        // destroys the working state.
        if (!saveProject()) {
            Log::warning("[Takes] Could not save the current Take before restoring a snapshot");
            return false;
        }
        auto result = loadProjectFromPath(path, ProjectLoadSource::Snapshot, m_documentState.canonicalPath());
        if (!result.ok) {
            Log::error("Failed to restore snapshot: " + path + " (" + result.errorMessage + ")");
            return false;
        }
        // The project file still holds the pre-restore save; the restored
        // state is unsaved work until the user commits it.
        if (m_content && m_content->getTrackManager()) {
            m_content->getTrackManager()->markModified();
        }
        return true;
    });
}

void AestraApp::reinitAutosaveManager() {
    Aestra::Audio::AutosaveManager::Config config;
    config.enabled = m_autoSaveManager.isEnabled();
    config.autosaveInterval = resolveAutosaveInterval();
    retargetAutosavePath();
    config.autosavePathOverride = m_documentState.autosavePath();
    const std::string canonicalProjectPath = m_documentState.canonicalPath();
    config.onAutosaveCommitted = [this, canonicalProjectPath](const std::string& autosavePath) {
        writeRecoveryMarkerForAutosave(autosavePath, canonicalProjectPath);
    };
    config.serializer = makeAutosaveSerializer([this] { return m_autoSaveManager.isStopRequested(); });
    config.syncSerializer = makeSyncAutosaveSerializer();
    m_autoSaveManager.initialize(m_documentState.canonicalPath(), std::move(config));
    initializeJournal(m_autoSaveManager.isEnabled());
}

ProjectSerializer::UIState AestraApp::captureUIState() const {
    ProjectSerializer::UIState state;

    if (m_windowManager) {
        if (auto settingsDialog = m_windowManager->getSettingsDialog()) {
            state.settingsDialogVisible = settingsDialog->isVisible();
            state.settingsDialogActivePage = settingsDialog->getActivePageID();
        }
    }

    // Phase-3 workspace state: active workspace + remembered-open overlays.
    if (m_content) {
        state.viewFocus = WorkspaceFocusModel::workspaceFocusName(m_content->getViewFocus());
        state.pianoRollOpen = m_content->isPianoRollOpen();
        state.sequencerOpen = m_content->isSequencerOpen();
    }
    captureTimelineView(state); // ProjectLifecycle.cpp
    return state;
}

void AestraApp::applyUIState(const ProjectSerializer::UIState& state) {
    if (!m_windowManager) {
        return;
    }
    if (auto settingsDialog = m_windowManager->getSettingsDialog()) {
        if (!state.settingsDialogActivePage.empty()) {
            settingsDialog->setActivePage(state.settingsDialogActivePage);
        }
        if (state.settingsDialogVisible) {
            settingsDialog->show();
        } else {
            settingsDialog->hide();
        }
    }

    // Restore persisted workspace state. Legacy files leave viewFocus empty,
    // which keeps the default Timeline workspace; a malformed value likewise
    // falls back to Timeline while still restoring the remembered-open flags.
    if (m_content) {
        ViewFocus focus = ViewFocus::Timeline;
        WorkspaceFocusModel::parseWorkspaceFocus(state.viewFocus, focus);
        m_content->restoreWorkspaceState(focus, state.pianoRollOpen, state.sequencerOpen);
        applyTimelineView(state); // ProjectLifecycle.cpp
    }
}

void AestraApp::updateWindowTitle() {
    m_windowManager->setWindowTitle(m_documentState.windowTitle());
    refreshVersionChip();
    pushProjectStatus();
}

void AestraApp::startExport() {
    if (!m_content || !m_content->getTrackManager()) {
        Log::warning("No project loaded for export");
        return;
    }
    auto* engine = m_audioController ? m_audioController->getEngine() : nullptr;
    if (!engine) {
        Log::warning("No audio engine available for export");
        return;
    }
    ensureSettingsAndDialogs();
    auto& trackMgr = *m_content->getTrackManager();
    auto exportDialog = m_windowManager->getExportDialog();
    if (exportDialog) {
        exportDialog->show(m_documentState.canonicalPath(), *engine, trackMgr);
    }
}
