// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The demo song in the File menu (owner, 22 Dec 2026): not in the installer. The first click fetches it, once, while
// Aestra stays usable; after that it opens from disk. With no connection it says where the song is and changes nothing.
#include "AestraApp.h"
#include "AestraContent.h"
#include "AestraWindowManager.h"
#include "ContentPack.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <atomic>
#include <thread>

namespace Aestra {
/// One download. Destroying it stops the worker and waits for it.
struct DemoSongDownload {
    std::atomic<bool> stop{false};
    std::atomic<int> percent{0};
    std::thread worker;
    ~DemoSongDownload() {
        stop = true;
        if (worker.joinable()) worker.join();
    }
};
} // namespace Aestra

using namespace Aestra;

void AestraApp::addDemoSongItem(AestraUI::NUIContextMenu& menu) {
    auto item = std::make_shared<AestraUI::NUIContextMenuItem>("Demo song: " + demoSongPack().title);
    if (m_demoSongDownload) {
        item->setShortcut("Downloading " + std::to_string(m_demoSongDownload->percent.load()) + "%");
        item->setEnabled(false);
    } else if (installedPackProject(demoSongPack(), aestraDocumentsFolder()).empty()) {
        item->setShortcut(std::to_string((demoSongPack().size + 500000) / 1000000) + " MB download");
    }
    item->setOnClick([this]() { openDemoSong(); });
    menu.addItem(item);
}

void AestraApp::openDemoSong() {
    if (m_demoSongDownload || !m_content) return;
    const auto folder = aestraDocumentsFolder();
    if (!installedPackProject(demoSongPack(), folder).empty()) {
        std::string error;
        const auto song = packProjectCopy(demoSongPack(), folder, error);
        if (song.empty()) return m_content->showToast(error);
        return confirmLeaveProject("opening the demo song", [this, path = song.string()]() { openProjectWithProgress(path); });
    }

    m_content->showToast("Downloading the demo song. You can keep working.");
    m_demoSongDownload = std::make_shared<DemoSongDownload>();
    auto* job = m_demoSongDownload.get(); // outlives its worker: the destructor joins
    job->worker = std::thread([this, job, folder]() {
        ContentPackResult result;
        if (auto transport = License::createDefaultHttpTransport())
            result = installContentPack(*transport, "https://update.aestra.studio", demoSongPack(), folder,
                                        [job](uint64_t done, uint64_t) {
                                            job->percent = static_cast<int>(std::min<uint64_t>(100, done * 100 / demoSongPack().size));
                                            return !job->stop.load();
                                        });
        else result.status = ContentPackResult::Status::Offline;
        if (!job->stop.load()) enqueueMainThreadTask([this, result]() { demoSongArrived(result); });
    });
}

void AestraApp::demoSongArrived(const Aestra::ContentPackResult& result) {
    m_demoSongDownload.reset();
    if (!m_content) return;
    using Status = ContentPackResult::Status;
    if (result.status == Status::Offline)
        return m_content->showToast("The demo song is available online. Connect to the internet, then choose it again.");
    if (result.status == Status::Failed) return m_content->showToast(result.error);
    if (result.status != Status::Ok) return;
    // Never pull the song from under someone who went on working while it came down.
    const auto tracks = m_content->getTrackManager();
    if (tracks && (tracks->isModified() || tracks->isPlaying()))
        return m_content->showToast("The demo song is ready. Open it from the File menu.");
    openDemoSong();
}

void AestraApp::stopDemoSongDownload() { m_demoSongDownload.reset(); }
