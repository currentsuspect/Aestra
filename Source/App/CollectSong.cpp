// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// File > Save a copy, and Collect and save (FD-114): the song and a copy of every audio file it uses, in a folder of
// its own. The open song is not touched and stays open. Copying runs on its own thread; the menu item says so meanwhile.
#include "../Core/CollectAndSave.h"
#include "../Settings/InAppFilePicker.h"
#include "AestraApp.h"

#include <atomic>
#include <filesystem>
#include <thread>

namespace Aestra {
struct CollectJob {
    std::string song; ///< the project being copied: its recordings are not cleaned up meanwhile
    std::atomic<bool> stop{false};
    std::thread worker;
    ~CollectJob() {
        stop = true;
        if (worker.joinable()) worker.join(); // it stops after the file it is on
    }
};
} // namespace Aestra

using namespace Aestra;

void AestraApp::addSaveCopyItems(AestraUI::NUIContextMenu& menu) {
    menu.addItem("Save a copy...", [this]() { saveProjectCopy(); }); // FilePickerWiring.cpp
    auto item = std::make_shared<AestraUI::NUIContextMenuItem>("Collect and save...");
    if (m_collectJob) {
        item->setNote("Copying");
        item->setEnabled(false);
    }
    item->setOnClick([this]() { collectAndSave(); });
    menu.addItem(item);
}

bool AestraApp::isBeingCollected(const std::string& audioFile) const {
    return m_collectJob && m_collectJob->song.find(std::filesystem::path(audioFile).generic_string()) != std::string::npos;
}

void AestraApp::collectAndSave() {
    if (m_collectJob || !m_content) return;
    if (systemPickerOpen()) return m_content->showToast("Close the open file window first."); // it could switch the song
    // The answer is for the song that was open when it was asked: another one's sounds are elsewhere.
    const uint64_t documentAtOpen = m_documentGeneration.load(std::memory_order_relaxed);
    const std::string current = m_documentState.canonicalPath();
    FilePickerRequest request;
    request.title = "Collect and save";
    request.kind = FilePicking::Kind::Project;
    request.actionLabel = "Collect";
    if (!current.empty()) request.startFolder = std::filesystem::path(current).parent_path().string();
    request.save = true;
    request.saveName = m_documentState.displayName();
    request.newFolder = true; // a name that is taken becomes "name 2"; nothing is replaced
    request.hint = "Makes a folder with this name, holding the song and a copy of every sound it uses.";
    request.onPick = [this, current, documentAtOpen](const std::string& picked) {
        if (picked.empty() || m_collectJob || !m_content) return;
        if (m_documentGeneration.load(std::memory_order_relaxed) != documentAtOpen)
            return m_content->showToast("Collect and save stopped: another song was opened.");
        const std::filesystem::path path(picked);
        const std::string name = path.extension() == ".aes" ? path.stem().string() : path.filename().string();
        const auto uiState = captureUIState();
        const auto song = serializeCurrentProject(0, &uiState);
        if (!song.ok) return m_content->showToast("Collect and save stopped: the song could not be read.");
        m_collectJob = std::make_shared<CollectJob>();
        m_collectJob->song = song.contents;
        auto* job = m_collectJob.get(); // outlives its worker: the destructor joins
        const bool olderSettings = song.pluginStateCaptureFailed;
        job->worker = std::thread([this, job, olderSettings, contents = song.contents, current, where = path.parent_path(), name]() {
            CollectAndSave::Result result;
            try {
                result = CollectAndSave::collect(contents, current, where, name, &job->stop);
            } catch (const std::exception& e) {
                result.error = e.what();
            }
            if (job->stop.load()) return;
            std::string text = CollectAndSave::message(result);
            if (result.ok && olderSettings) text += " A plugin's latest settings couldn't be read; the ones before went in.";
            enqueueMainThreadTask([this, text]() {
                m_collectJob.reset();
                if (m_content) m_content->showToast(text);
            });
        });
    };
    if (!InAppFilePicker::open(std::move(request))) m_content->showToast("Collect and save needs Aestra's own file window.");
}
