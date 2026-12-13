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
#include "../Core/RecoveryInfo.h"
#include "../../AestraCore/include/AestraLog.h"
#include "Models/RecordingTakeStream.h"
#include "Playback/PreviewEngine.h"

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
    // A project saved to disk but never versioned still has a save to report (#1309).
    const uint64_t projectSavedMs = originalProjectPath.empty() ? 0 : fileTimeMs(originalProjectPath);
    const uint64_t nowMs =
        static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    return RecoveryInfo::build(manifest, std::move(times), projectSavedMs, nowMs);
}

/// Keep the autosave as a rescued session beside the project instead of deleting it.
static void archiveAutosave(const std::string& autosavePath, const std::string& projectPath) {
    if (projectPath.empty() || !std::filesystem::exists(autosavePath)) return;
    const std::filesystem::path dir = ProjectSerializer::getHistoryDirectory(projectPath);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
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
    if (ec) Log::warning("[Recovery] Could not keep the autosave as a rescued session: " + ec.message());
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
        if (result.ok) {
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
            Log::error("[Recovery] Failed to load autosave");
            if (m_content) m_content->resetToDefaultProject();
            clearProjectLoadReport();
            m_documentState.startUntitled(autosavePathOrEmpty());
            reinitAutosaveManager();
            syncRecordingProjectPath(m_content, m_documentState.canonicalPath());
        }
    } else if (response == Aestra::RecoveryResponse::Discard || response == Aestra::RecoveryResponse::OpenLastSaved) {
        if (response == Aestra::RecoveryResponse::OpenLastSaved) archiveAutosave(autosavePath, originalProjectPath);
        std::error_code ec;
        std::filesystem::remove(autosavePath, ec);
        std::filesystem::remove(getRecoveryMarkerPath(autosavePath), ec);
        if (ec) Log::warning("[Recovery] Failed to remove autosave: " + ec.message());
        else Log::info("[Recovery] Autosave discarded");
        if (hasRequestedProject) {
            if (!loadProjectFromPath(projectPath).ok) Log::error("Failed to load requested project after discarding recovery: " + projectPath);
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
    preview.stop = [engine, playing]() { if (auto* e = engine()) e->stop(); playing->clear(); };
    dialog.setRecordingPreview(std::move(preview));

    auto queue = m_mainThreadQueue;
    auto alive = m_aliveToken;
    RecoveryDialog* target = &dialog;  // owned by the window manager for the app's lifetime; `alive` guards shutdown
    std::vector<std::string> paths;
    for (const auto& rec : m_content && m_content->getTrackManager() ? m_content->getTrackManager()->listUnfinishedRecordings()
                                                                         : std::vector<Audio::TrackManager::UnfinishedRecording>{})
        paths.push_back(rec.partialPath);
    for (const auto& path : paths) {
        std::thread([queue, alive, target, path]() {
            auto peaks = Audio::RecordingTakeStream::readPartialPeaks(path, 160);
            const int64_t frames = Audio::RecordingTakeStream::readPartialFrameCount(path);
            const uint32_t rate = Audio::RecordingTakeStream::readPartialSampleRate(path);
            const double seconds = frames > 0 && rate > 0 ? static_cast<double>(frames) / rate : 0.0;
            if (queue)
                queue->enqueue([alive, target, path, peaks = std::move(peaks), seconds]() mutable {
                    if (alive && *alive) target->setRecordingShape(path, std::move(peaks), seconds);
                });
        }).detach();
    }
}
