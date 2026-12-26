// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Opening a project from the UI without the window hanging. Nearly all of a load is decoding the project's audio
// (an 18-file project: ~2.4 s of ~2.4 s, all of it on the UI thread). Here the audio decodes on a worker, in
// parallel, while the window keeps drawing the loading screen (ProjectLoadingOverlay: the screen dimmed, the
// Aestra mark animating, a progress bar); then the ordinary openProjectFromPath runs on the UI thread with that
// audio already decoded, which leaves it only the quick part. Kept out of AestraApp.cpp, which is at its size pin.

#include "AestraApp.h"
#include "AestraWindowManager.h"
#include "Components/ProjectLoadingOverlay.h"
#include "IO/ProjectAssetDecode.h"
#include "ProjectAssetPaths.h"

#include "../AestraCore/include/AestraLog.h"
#include "../AestraUI/Core/NUIAdaptiveFPS.h"

#include <chrono>
#include <filesystem>

namespace Aestra {
/// One open in flight: the worker fills `assets` and sets `finished`; the UI thread reads them after that.
struct ProjectOpenJob {
    std::string path;
    std::shared_ptr<Audio::ProjectAssetDecodeProgress> progress = std::make_shared<Audio::ProjectAssetDecodeProgress>();
    Audio::DecodedProjectAssets assets;
    std::atomic<bool> finished{false};
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now(), decoded; // for the log line
};
} // namespace Aestra

void AestraApp::openProjectWithProgress(const std::string& path) {
    if (m_projectOpen) {
        Aestra::Log::info("[ProjectOpen] Already opening a project; ignoring: " + path);
        return;
    }
    if (!m_windowManager) { // no window to animate: open it the plain way
        openProjectFromPath(path);
        return;
    }
    if (m_content && m_content->getTrackManager())
        m_content->getTrackManager()->stop(); // the old song stops now, not after the new one has decoded

    auto job = std::make_shared<Aestra::ProjectOpenJob>();
    job->path = path;
    if (!m_projectLoadingOverlay) {
        m_projectLoadingOverlay = std::make_shared<Aestra::ProjectLoadingOverlay>();
        m_windowManager->setProjectLoadingOverlay(m_projectLoadingOverlay);
    }
    m_projectLoadingOverlay->show(std::filesystem::path(path).stem().string(), job->progress);
    if (auto* fps = m_windowManager->getAdaptiveFPS())
        fps->setAnimationActive(true); // full frame rate while the mark moves
    m_projectOpen = job;

    // Pure file work on the worker: list the project's audio and decode it. Nothing in the open project is touched
    // until finishProjectOpen, on the UI thread.
    m_projectOpenThread = std::thread([this, job]() {
        const auto paths = Aestra::ProjectAssets::listProjectAudioAssets(job->path, job->path);
        job->assets = Aestra::Audio::decodeProjectAssets(paths, job->progress.get());
        job->decoded = std::chrono::steady_clock::now();
        job->finished = true;
        if (!job->progress->cancel.load())
            enqueueMainThreadTask([this, job]() { finishProjectOpen(job); });
    });
}

void AestraApp::finishProjectOpen(const std::shared_ptr<Aestra::ProjectOpenJob>& job) {
    if (!job || job != m_projectOpen)
        return; // cancelled (shutdown) or superseded
    if (m_projectOpenThread.joinable())
        m_projectOpenThread.join(); // already done: it posted this as its last act

    m_predecodedAssets = &job->assets;
    const bool opened = openProjectFromPath(job->path).ok; // the ordinary open, with the audio already decoded
    m_predecodedAssets = nullptr;

    // One line that says where the time went, so a slow open can be read straight from the log.
    const auto ms = [](auto from, auto to) {
        return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count());
    };
    const auto now = std::chrono::steady_clock::now();
    Aestra::Log::info(std::string(opened ? "[ProjectOpen] Opened " : "[ProjectOpen] Failed to open ") +
                      std::filesystem::path(job->path).filename().string() + " in " +
                      ms(job->started, now) + " ms (audio decode on a worker " + ms(job->started, job->decoded) +
                      " ms, then " + ms(job->decoded, now) + " ms on the UI thread)");

    m_projectOpen.reset();
    if (m_projectLoadingOverlay)
        m_projectLoadingOverlay->hide();
    if (m_windowManager) {
        if (auto* fps = m_windowManager->getAdaptiveFPS())
            fps->setAnimationActive(false);
    }
}

void AestraApp::stopProjectOpenWorker() {
    m_collectJob.reset(); // stops and joins its copying, while the queue it answers on is still here
    stopDemoSongDownload();
    if (m_projectOpen)
        m_projectOpen->progress->cancel.store(true);
    if (m_projectOpenThread.joinable())
        m_projectOpenThread.join();
    m_projectOpen.reset();
}
