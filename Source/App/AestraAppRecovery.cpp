// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// What the app does with the crash-recovery card's answers (SPEC-017, V81-V1).
#include "AestraApp.h"

#include "AestraRootComponent.h"
#include "AppLifecycle.h"
#include "CrashFlagPath.h"
#include "ProjectLifecycle.h"
#include "RecoveryDialog.h"
#include "TakeManager.h"
#include "../Core/AestraWindowManager.h"
#include "../Core/PluginSaveNotice.h"
#include "../Core/ProjectUpgradeCopy.h"
#include "../Core/RecoveryInfo.h"
#include "../../AestraCore/include/AestraLog.h"
#include "Models/RecordingTakeStream.h"
#include "Playback/PreviewEngine.h"
#include "Plugin/PluginManager.h"

#include <chrono>
#include <filesystem>
#include <memory>
#include <thread>

using namespace Aestra;

RecoveryInfo::Info AestraApp::recoveryInfoFor(const std::string& originalProjectPath, const std::vector<std::string>& candidates) {
    const auto fileTimeMs = [](const std::string& path) -> uint64_t {
        std::error_code ec;
        const auto ftime = std::filesystem::last_write_time(path, ec);
        if (ec) return 0;
        const auto sys = std::chrono::time_point_cast<std::chrono::milliseconds>(
            ftime - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
        return static_cast<uint64_t>(sys.time_since_epoch().count());
    };

    std::vector<uint64_t> times;
    for (const auto& path : candidates) {
        if (const uint64_t t = fileTimeMs(path)) times.push_back(t);
    }
    const auto manifest = originalProjectPath.empty() ? TakeManager::Manifest{} : TakeManager::loadManifest(originalProjectPath);
    // A project saved to disk but never versioned still has a save to report (#1309). Existence is passed
    // separately from the timestamp: a readable file whose mtime converts to zero is still a saved project.
    const uint64_t projectSavedMs = originalProjectPath.empty() ? 0 : fileTimeMs(originalProjectPath);
    const bool projectFileExists =
        !originalProjectPath.empty() && std::filesystem::exists(originalProjectPath);
    const uint64_t nowMs =
        static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    return RecoveryInfo::build(manifest, std::move(times), projectSavedMs, nowMs, projectFileExists);
}

/// Keep the autosave as a rescued session beside the project instead of deleting it.
/// @return false when no rescued copy was made: the caller must then KEEP the autosave. The card promises
/// nothing is thrown away, and a failed copy must not turn that promise into a deletion.
static bool archiveAutosave(const std::string& autosavePath, const std::string& projectPath) {
    if (projectPath.empty() || !std::filesystem::exists(autosavePath)) return true;  // nothing to keep beside, or nothing to lose
    const std::filesystem::path dir = ProjectSerializer::getHistoryDirectory(projectPath);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        Log::warning("[Recovery] Could not create the rescued-session folder: " + ec.message());
        return false;
    }
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y%m%d_%H%M%S", &tm);
    std::filesystem::copy_file(autosavePath, dir / (std::filesystem::path(projectPath).stem().string() + "_rescued_" + stamp + ".aes"),
                               std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        Log::warning("[Recovery] Could not keep the autosave as a rescued session: " + ec.message());
        return false;
    }
    return true;
}

// The next start looks only at files marked with the session whose crash flag it finds, and that is this session's: the
// flag stays, and the files get this session's mark in place of the last one's.
void AestraApp::offerAgainNextStart(const std::vector<std::string>& autosaves) {
    m_keepSessionForRecovery = true;
    for (const auto& file : autosaves) {
        std::error_code ec;
        if (!std::filesystem::exists(getRecoveryMarkerPath(file), ec)) continue;
        writeRecoveryMarkerForAutosave(file, readRecoveryOriginalProjectPath(getRecoveryMarkerPath(file), m_previousRecoverySessionToken));
    }
}

void AestraApp::onRecoveryResponse(Aestra::RecoveryResponse response, const std::string& autosavePath, const std::string& projectPath,
                                   bool hasRequestedProject, const std::string& originalProjectPath,
                                   const std::vector<std::string>& recoveryCandidates) {
    m_recoveryHandled = true;
    m_pendingAutosavePath.clear();
    if (response == Aestra::RecoveryResponse::Recover || response == Aestra::RecoveryResponse::RecoverAsAlt) {
        beginProjectLoadAttempt();
        auto selected = ProjectSerializer::loadFirstValid(recoveryCandidates, m_content ? m_content->getTrackManager() : nullptr, originalProjectPath);
        auto result = std::move(selected.result);
        recordProjectLoadAttempt(result, ProjectLoadSource::Recovery);
        // Autosave goes on over the file it is recovered from: what a newer Aestra left there is kept first.
        const bool kept = !result.ok || Aestra::ProjectUpgradeCopy::keepNewerAutosaves(recoveryCandidates, selected.loadedPath,
                                                                                      ProjectSerializer::PROJECT_VERSION_CURRENT);
        if (result.ok && kept) {
            const std::string selectedOriginal = readRecoveryOriginalProjectPath(
                getRecoveryMarkerPath(selected.loadedPath), m_previousRecoverySessionToken);
            const std::string& effectiveOriginal = selectedOriginal.empty() ? originalProjectPath : selectedOriginal;
            result = applyLoadedProject(selected.loadedPath, ProjectLoadSource::Recovery, effectiveOriginal,
                                        std::move(result));
            if (m_content && m_content->getTrackManager()) m_content->getTrackManager()->markModified();
            m_autoSaveManager.markDirty();
            updateWindowTitle();
            Log::info("[Recovery] Autosave recovered successfully from: " + selected.loadedPath);
            // As an alt: the recovered state becomes its own branch, and the saved branch is left as it was.
            if (response == Aestra::RecoveryResponse::RecoverAsAlt && !m_documentState.canonicalPath().empty()) {
                if (!createTakeFromCurrentProject(true)) Log::warning("[Recovery] Recovered, but could not save it as an alt");
                refreshVersionChip();
            }
        } else {
            Log::error(kept ? "[Recovery] Failed to load autosave" : "[Recovery] Autosave left alone: no copy of it could be made");
            if (!kept) offerAgainNextStart(recoveryCandidates);
            if (!kept && m_content) m_content->showToast("Not recovered yet. Aestra could not make a safety copy first, so it left the file as it is. Check that the disk has room, then start Aestra again.");
            if (m_content) m_content->resetToDefaultProject();
            clearProjectLoadReport();
            m_documentState.startUntitled(autosavePathOrEmpty());
            reinitAutosaveManager();
            syncRecordingProjectPath(m_content, m_documentState.canonicalPath());
        }
    } else if (response == Aestra::RecoveryResponse::Discard || response == Aestra::RecoveryResponse::OpenLastSaved) {
        // The rescued copy comes first: if it could not be written, the autosave stays exactly where it is
        // (and the marker with it), so the next launch offers recovery again instead of finding nothing.
        if (response == Aestra::RecoveryResponse::OpenLastSaved && !archiveAutosave(autosavePath, originalProjectPath)) {
            Log::error("[Recovery] Autosave kept because its rescued copy could not be written: " + autosavePath);
            m_pendingAutosavePath = autosavePath;
            m_recoveryHandled = false;
            offerAgainNextStart({autosavePath}); // the retry has to last, not just the file
            return;
        }
        std::error_code ec;
        std::filesystem::remove(autosavePath, ec);
        std::filesystem::remove(getRecoveryMarkerPath(autosavePath), ec);
        if (ec) Log::warning("[Recovery] Failed to remove autosave: " + ec.message());
        else Log::info("[Recovery] Autosave discarded");
        // Open the project the crash marker names, not only a project handed to this launch: after a crash in
        // a disk-saved project the marker is the only place that path survives, and starting untitled here
        // would silently drop the project the card just offered to open.
        const std::string savedProjectPath =
            hasRequestedProject ? projectPath
                                : (std::filesystem::is_regular_file(originalProjectPath) ? originalProjectPath : std::string{});
        if (!savedProjectPath.empty()) {
            if (!loadProjectFromPath(savedProjectPath).ok)
                Log::error("Failed to load saved project after discarding recovery: " + savedProjectPath);
        } else {
            if (m_content) m_content->resetToDefaultProject();
            clearProjectLoadReport();
            m_documentState.startUntitled(autosavePathOrEmpty());
            reinitAutosaveManager();
            syncRecordingProjectPath(m_content, m_documentState.canonicalPath());
            updateWindowTitle();
        }
    }
}

// Listen before you decide (owner, 13 Dec 2026): each unfinished recording on the recovery card plays here through the
// preview engine, one at a time, and shows its shape. The shapes are read on a worker (a long take is never loaded
// whole, and never on the UI thread); results come back through the main-thread queue.
void AestraApp::wireRecordingPreview(RecoveryDialog& dialog) {
    auto playing = std::make_shared<std::string>();
    const auto engine = [this]() { return m_content ? m_content->getPreviewEngine() : nullptr; };
    RecoveryDialog::RecordingPreview preview;
    preview.isPlaying = [engine, playing](const std::string& path) {
        auto* e = engine();
        return e && e->isPlaying() && *playing == path;
    };
    preview.toggle = [engine, playing](const std::string& path) {
        auto* e = engine();
        if (!e) return false;
        if (e->isPlaying() && *playing == path) { e->stop(); playing->clear(); return false; }
        *playing = path;
        e->play(path, 0.0f, 6.0 * 3600.0);  // the whole take, at its own level
        return true;
    };
    preview.playFrom = [engine, playing](const std::string& path, double seconds) {
        auto* e = engine();
        if (!e) return;
        if (!(e->isPlaying() && *playing == path)) { *playing = path; e->play(path, 0.0f, 6.0 * 3600.0); }
        e->seek(seconds);
    };
    preview.position = [engine]() { auto* e = engine(); return e ? e->getPlaybackPosition() : 0.0; };
    // How much of the take the preview decoder actually holds (its decode is capped, so a two-minute take
    // is not two playable minutes): the card marks the rest and never seeks into it.
    preview.playableSeconds = [engine, playing](const std::string& path) {
        auto* e = engine();
        return e && *playing == path && e->isBufferReady() ? e->getDuration() : 0.0;
    };
    preview.stop = [engine, playing]() { if (auto* e = engine()) e->stop(); playing->clear(); };
    dialog.setRecordingPreview(std::move(preview));

    auto queue = m_mainThreadQueue;
    auto alive = m_aliveToken;
    RecoveryDialog* target = &dialog;  // owned by the window manager for the app's lifetime; `alive` guards shutdown
    std::vector<std::string> paths;
    for (const auto& rec : m_content && m_content->getTrackManager() ? m_content->getTrackManager()->listUnfinishedRecordings()
                                                                         : std::vector<Audio::TrackManager::UnfinishedRecording>{})
        paths.push_back(rec.partialPath);
    if (paths.empty()) return;
    // ONE bounded worker for every shape, never a thread per file: however many partials a crashed session
    // left behind, startup spawns at most one thread, and if even that cannot start the card still shows
    // (rows simply arrive without shapes instead of the setup throwing).
    try {
        std::thread([queue, alive, target, paths]() {
            for (const auto& path : paths) {
                auto peaks = Audio::RecordingTakeStream::readPartialPeaks(path, 160);
                const int64_t frames = Audio::RecordingTakeStream::readPartialFrameCount(path);
                const uint32_t rate = Audio::RecordingTakeStream::readPartialSampleRate(path);
                const double seconds = frames > 0 && rate > 0 ? static_cast<double>(frames) / rate : 0.0;
                if (queue)
                    queue->enqueue([alive, target, path, peaks = std::move(peaks), seconds]() mutable {
                        if (alive && *alive) target->setRecordingShape(path, std::move(peaks), seconds);
                    });
            }
        }).detach();
    } catch (const std::exception& e) {
        Log::warning("[Recovery] Recording shapes could not be started: " + std::string(e.what()));
    }
}

/// Plugins that would not take the settings saved in the song are left off, and said (AUD-09).
void AestraApp::sayPluginsLeftOff(const ProjectSerializer::LoadResult& result) {
    if (!result.ok || !m_content) return;
    std::vector<std::string> names;
    for (const auto& refused : result.unreadablePluginState) {
        const auto* info = Audio::PluginManager::getInstance().findPlugin(refused.pluginId);
        names.push_back(info ? info->name : refused.pluginId);
    }
    if (const std::string notice = pluginLoadNotice(names); !notice.empty()) m_content->showToast(notice);
}
