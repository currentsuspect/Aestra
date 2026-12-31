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
#include "AudioFileTypes.h"
#include "Core/SampleFingerprint.h"
#include "../../AestraAudio/include/IO/MiniAudioDecoder.h"
#include "FileBrowser.h"

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <thread>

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

bool AestraApp::relinkMissingAsset(const Aestra::MissingAssetsDialog::MissingEntry& entry) {
    if (m_mainThreadQueue && m_mainThreadQueue->relinkInFlight.load()) return false; // one relink at a time, as before
    if (!entry.acceptPath.empty()) { // "Use anyway": the file was already picked, and the user took it knowing (#264)
        relinkMissingAssetFrom(entry, entry.acceptPath);
        return true;
    }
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
    return true;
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

// @p chosenPath: the file Aestra's picker chose; empty = ask the system picker on the worker (Browse…).
void AestraApp::relinkMissingAssetFrom(const Aestra::MissingAssetsDialog::MissingEntry& entry, const std::string& chosenPath) {
    using namespace Aestra;
    using namespace Aestra::Audio;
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
    // What the project was saved with, read here on the main thread: the worker compares the picked file to it (#264).
    Aestra::Audio::ClipContentFingerprint recorded;
    {
        auto& sources = trackManager->getSourceManager();
        const auto id = entry.sourceId.isValid() ? entry.sourceId : sources.findSourceByPath(entry.storedPath);
        if (const auto* source = sources.getSource(id)) recorded = source->getRecordedFingerprint();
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
    std::thread([queue, dialog, tm = trackManager, entry, utils, dialogGeneration, chosenPath, recorded]() {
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
                pickedPath = utils->openFileDialog("Relink missing audio file", Aestra::AudioFileTypes::dialogFilter());
            }
            if (pickedPath.empty() || !std::filesystem::exists(pickedPath)) {
                Log::info("[MissingAssets] Relink cancelled for '" + storedPath + "'");
                finish([dialog, storedPath]() { dialog->markRelinkFailed(storedPath); });
                return;
            }

            // A file that is not the one the project was saved with is not taken quietly: the row says so and waits for
            // "Use anyway" (which comes back with acceptPath set to this very file) or another Relink (#264).
            const auto picked = Aestra::SampleFingerprint::ofFile(pickedPath);
            if (entry.acceptPath != pickedPath && !Aestra::SampleFingerprint::relinkMatches(recorded, picked)) {
                Log::info("[MissingAssets] Picked file is not the one the project was saved with: " + pickedPath);
                finish([dialog, storedPath, pickedPath]() { dialog->markMismatch(storedPath, pickedPath); });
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
            // The audio just decoded must be the file that was checked: a file replaced between the two reads would
            // play one sound and be remembered as another (#264).
            if (const auto now = Aestra::SampleFingerprint::ofFile(pickedPath);
                picked.ok && (!now.ok || now.fingerprint.sizeBytes != picked.fingerprint.sizeBytes ||
                              now.fingerprint.sha256 != picked.fingerprint.sha256)) {
                Log::warning("[MissingAssets] Picked file changed while it was read: " + pickedPath);
                finish([dialog, storedPath]() { dialog->markRelinkFailed(storedPath); });
                return;
            }

            auto buffer = std::make_shared<AudioBufferData>();
            buffer->interleavedData = std::move(decodedData);
            buffer->sampleRate = sampleRate;
            buffer->numChannels = numChannels;
            buffer->numFrames = buffer->interleavedData.size() / buffer->numChannels;
            const uint64_t numFrames = buffer->numFrames;

            finish([tm, dialog, entry, storedPath, pickedPath, buffer = std::move(buffer), numFrames, picked]() {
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
                // From now on the project remembers this file: the one it was saved with, or the one the user took.
                sourceManager.getSource(sourceId)->setRecordedFingerprint(
                    Aestra::SampleFingerprint::afterRelink(picked));
                // Playback holds the buffers it was built with, so it is rebuilt to play the relinked file.
                tm->requestAudioGraphRebuild(Aestra::Audio::GraphDirtyReason::TimelineChanged);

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
