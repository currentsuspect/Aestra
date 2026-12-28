// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Aestra's own file picker (owner, 16 Dec 2026: opening a MIDI file or auditioning a sound should not send you out
// of Aestra). Built once, installed as the one way to ask for a file, and drawn as a sheet like File > Open.
// Kept out of AestraApp.cpp, which is at its size pin.
#include "AestraApp.h"
#include "AestraLog.h"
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

// Where a save starts: the project's own folder, else the Aestra folder, else home (the first that exists).
std::string saveFolderFor(const std::string& projectPath) {
    std::error_code ec;
    const std::filesystem::path own = std::filesystem::path(projectPath).parent_path();
    if (!projectPath.empty() && std::filesystem::is_directory(own, ec)) return own.string();
    const std::string home = userHome();
    const std::filesystem::path aestraRoot = std::filesystem::path(home) / "Documents" / "Aestra";
    if (!home.empty() && std::filesystem::is_directory(aestraRoot, ec)) return aestraRoot.string();
    return home;
}

Aestra::FilePickerRequest projectSaveRequest(std::string title, std::string name, const std::string& projectPath) {
    Aestra::FilePickerRequest request;
    request.title = std::move(title);
    request.kind = Aestra::FilePicking::Kind::Project;
    request.actionLabel = "Save";
    request.startFolder = saveFolderFor(projectPath);
    request.save = true;
    request.saveName = std::move(name);
    request.saveExtension = "aes";
    return request;
}

Aestra::IPlatformUtils::SaveFileDialogOptions systemSaveOptions(std::string title, std::string defaultPath) {
    Aestra::IPlatformUtils::SaveFileDialogOptions options;
    options.title = std::move(title);
    options.filter =
        std::string("Aestra Project\0*.aes\0All Files\0*.*\0", sizeof("Aestra Project\0*.aes\0All Files\0*.*\0") - 1);
    options.defaultPath = std::move(defaultPath);
    options.defaultExtension = "aes";
    return options;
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
    picker->setIsAuditioning([this]() { return m_content && m_content->isSoundPreviewPlaying(); });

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
    // This request answers for the project and the Missing audio list it was opened from. Another project opened
    // meanwhile starts its own list, where the same source number can be a different sound, so a late answer here
    // changes nothing (PR #1604 review: it relinked the other project's source).
    const uint64_t documentAtOpen = m_documentGeneration.load(std::memory_order_relaxed);
    const uint64_t listAtOpen = dialog ? dialog->generation() : 0;
    const auto stillCurrent = [this, dialog, documentAtOpen, listAtOpen]() {
        const bool current = dialog && dialog->generation() == listAtOpen &&
                             m_documentGeneration.load(std::memory_order_relaxed) == documentAtOpen;
        if (!current) Aestra::Log::info("[MissingAssets] Dropping a relink answer for a project that is no longer open");
        return current;
    };
    request.onPick = [this, entry, stillCurrent](const std::string& path) {
        if (stillCurrent()) relinkMissingAssetFrom(entry, path);
    };
    // A cancel puts the row back the way the system picker's cancel did.
    request.onCancel = [dialog, stored = entry.storedPath, stillCurrent]() {
        if (stillCurrent()) dialog->markRelinkFailed(stored);
    };
    request.onBrowse = [this, entry, stillCurrent]() {
        if (stillCurrent()) relinkMissingAssetFrom(entry, {});
    };
    Aestra::InAppFilePicker::openOrBrowse(std::move(request));
}

bool AestraApp::systemPickerOpen() const {
    return m_mainThreadQueue && m_mainThreadQueue->fileDialogInFlight.load();
}

// First save and Save as: Aestra's own picker in save mode; Browse… still opens the system window.
// Both saves wait while a system window is open, as they did when they used it: an Open still pending there could
// switch the project before the save answers, and the save would write the wrong one.
void AestraApp::saveProjectAs(std::function<void(bool)> onDone) {
    if (systemPickerOpen()) {
        Aestra::Log::warning("Cannot save project: a file picker is already open");
        if (onDone) onDone(false);
        return;
    }
    const std::string current = m_documentState.canonicalPath();
    auto finish = [this, onDone](const std::string& pickedPath) {
        bool ok = false;
        if (!pickedPath.empty()) {
            ok = saveProjectToPath(Aestra::withProjectExtension(pickedPath), true);
            if (ok) Aestra::Log::info("Project saved as: " + pickedPath);
        }
        if (onDone) onDone(ok);
    };
    auto request = projectSaveRequest("Save project", m_documentState.displayName(), current);
    request.onPick = finish;
    request.onCancel = [onDone]() { if (onDone) onDone(false); };
    request.onBrowse = [this, current, finish, onDone]() {
        const auto options = systemSaveOptions("Save Project As", current);
        if (!pickFileAsync([options](Aestra::IPlatformUtils& utils) { return utils.saveFileDialog(options); }, finish)) {
            Aestra::Log::warning("Cannot save project: a file picker is already open or the platform layer is unavailable");
            if (onDone) onDone(false);
        }
    };
    Aestra::InAppFilePicker::openOrBrowse(std::move(request));
}

// Save a copy: the same picker, named "<project> copy". Choosing the open file itself is an ordinary save.
void AestraApp::saveProjectCopy() {
    if (systemPickerOpen()) {
        Aestra::Log::warning("Cannot save a copy: a file picker is already open");
        return;
    }
    const std::string current = m_documentState.canonicalPath();
    auto finish = [this](const std::string& pickedPath) {
        if (pickedPath.empty()) return;
        const std::string target = Aestra::withProjectExtension(pickedPath);
        const bool ok = target == m_documentState.canonicalPath() ? saveProject() : saveProjectToPath(target, false);
        if (ok) Aestra::Log::info("Project copy saved: " + pickedPath);
        else Aestra::Log::warning("Could not save a copy to " + pickedPath);
    };
    auto request = projectSaveRequest("Save a copy", m_documentState.displayName() + " copy", current);
    request.onPick = finish;
    request.onBrowse = [this, current, finish]() {
        std::string defaultPath;
        if (!current.empty()) {
            const std::filesystem::path p(current);
            defaultPath = (p.parent_path() / (p.stem().string() + " copy.aes")).string();
        }
        const auto options = systemSaveOptions("Save a Copy", defaultPath);
        if (!pickFileAsync([options](Aestra::IPlatformUtils& utils) { return utils.saveFileDialog(options); }, finish))
            Aestra::Log::warning("Cannot save a copy: a file picker is already open or the platform layer is unavailable");
    };
    Aestra::InAppFilePicker::openOrBrowse(std::move(request));
}
