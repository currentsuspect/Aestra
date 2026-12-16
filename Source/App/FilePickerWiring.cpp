// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Aestra's own file picker (owner, 16 Dec 2026: opening a MIDI file or auditioning a sound should not send you out
// of Aestra). Built once, installed as the one way to ask for a file, and drawn as a sheet like File > Open.
// Kept out of AestraApp.cpp, which is at its size pin.
#include "AestraApp.h"
#include "Core/AestraContent.h"
#include "Core/AestraWindowManager.h"
#include "Settings/FilePickerDialog.h"
#include "Settings/MissingAssetsDialog.h"
#include "FileBrowser.h"

#include <cstdlib>
#include <filesystem>
#include <memory>

namespace {

std::string userHome() {
#if defined(_WIN32)
    const char* home = std::getenv("USERPROFILE");
#else
    const char* home = std::getenv("HOME");
#endif
    return home && *home ? std::string(home) : std::string();
}

} // namespace

void AestraApp::buildFilePicker() {
    auto picker = std::make_shared<Aestra::FilePickerDialog>();
    // Places: the open project's folder, the Aestra folder, then the usual places for music (those that exist).
    picker->setPlacesProvider([this]() {
        const std::string home = userHome();
        const std::string project = m_documentState.canonicalPath();
        const std::string projectDir = project.empty() ? std::string() : std::filesystem::path(project).parent_path().string();
        const std::string aestraRoot = home.empty() ? std::string() : (std::filesystem::path(home) / "Documents" / "Aestra").string();
        return Aestra::FilePicking::places(projectDir, home, aestraRoot);
    });
    // Sounds play through the browser's preview voice: one at a time, the same level as the browser.
    picker->setOnAudition([this](const std::string& path) {
        if (!m_content) return;
        const auto name = std::filesystem::path(path).filename().string();
        m_content->playSoundPreview(AestraUI::FileItem(name, path, AestraUI::FileType::AudioFile, false));
    });
    picker->setOnStopAudition([this]() { if (m_content) m_content->stopSoundPreview(); });

    std::weak_ptr<Aestra::FilePickerDialog> weak = picker;
    Aestra::InAppFilePicker::install([weak](Aestra::FilePickerRequest& request) {
        auto sheet = weak.lock();
        if (!sheet) return false;
        sheet->open(std::move(request));
        return true;
    });
    m_windowManager->addSheet(std::move(picker));
}

void AestraApp::relinkMissingAsset(const Aestra::MissingAssetsDialog::MissingEntry& entry) {
    if (m_mainThreadQueue && m_mainThreadQueue->relinkInFlight.load()) return; // one relink at a time, as before
    auto dialog = m_windowManager ? m_windowManager->getMissingAssetsDialog() : nullptr;
    Aestra::FilePickerRequest request;
    request.title = "Find the missing sound";
    request.kind = Aestra::FilePicking::Kind::Audio;
    request.actionLabel = "Relink";
    std::error_code ec;
    const std::filesystem::path stored(entry.storedPath);
    if (!entry.storedPath.empty() && std::filesystem::is_directory(stored.parent_path(), ec))
        request.startFolder = stored.parent_path().string(); // where it was, when that folder is still there
    request.onPick = [this, entry](const std::string& path) { relinkMissingAssetFrom(entry, path); };
    // A cancel puts the row back the way the system picker's cancel did.
    request.onCancel = [dialog, stored = entry.storedPath]() { if (dialog) dialog->markRelinkFailed(stored); };
    request.onBrowse = [this, entry]() { relinkMissingAssetFrom(entry, {}); };
    Aestra::InAppFilePicker::openOrBrowse(std::move(request));
}
