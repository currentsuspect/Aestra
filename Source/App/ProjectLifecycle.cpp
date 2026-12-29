// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "ProjectLifecycle.h"

#include "AestraApp.h"

#include "Commands/HostVerbRegistry.h"
#include "Commands/MuseGrammar.h"
#include "Commands/MuseService.h"
#include "Core/AestraContent.h"
#include "Panels/ArsenalPanel.h"
#include "Components/TrackManagerUI.h"
#include "Core/PathText.h"
#include "Core/ProjectSerializer.h"
#include "Models/ProjectReset.h"
#include "MuseProjectLoadReport.h"
#include "Preferences.h"
#include "../AestraUI/Base/NUIContextMenu.h"

#include "AestraLog.h"
#include "Settings/ConfirmationDialog.h"
#include "Core/AestraWindowManager.h"
#include "AestraRootComponent.h"

#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

// AestraApp and AestraContent are both in the global namespace — see
// MuseHostVerbs.h, which explains why forward-declaring AestraApp inside
// namespace Aestra silently creates a second, unrelated type. Log is in
// Aestra, so it needs naming from here.

// Fully qualified: this file is at global scope, because AestraApp is. The
// MuseHostVerbs family gets away with short names only by sitting inside
// namespace Aestra.
using Aestra::Log;
using Aestra::JSON;
using Aestra::Preferences;
using Aestra::MuseProjectLoadOrigin;
using Aestra::makeMuseProjectLoadReport;
using Aestra::Audio::FlagType;
using Aestra::Audio::HostThreadAffinity;
using Aestra::Audio::HostVerbArg;
using Aestra::Audio::HostVerbDomain;
using Aestra::Audio::HostVerbHandler;
using Aestra::Audio::HostVerbRegistry;
using Aestra::Audio::HostVerbResult;
using Aestra::Audio::HostVerbSpec;

void syncRecordingProjectPath(const std::shared_ptr<AestraContent>& content,
                              const std::string& projectPath) {
    if (!content) {
        return;
    }
    if (auto trackManager = content->getTrackManager()) {
        trackManager->setRecordingProjectPath(projectPath);
    }
}

// --- The operations ----------------------------------------------------------
//
// Extracted from the File menu's inline lambdas verbatim. The menu items now
// call these, so the agent and the human run the same sequence.

// New and Open used to replace the session without asking, while Quit asked
// (FD-50). The same dialog now guards all three. Don't Save keeps the autosave:
// unlike Quit, the work is only being left, and Versions can still reach it.
void AestraApp::confirmLeaveProject(const std::string& what, std::function<void()> proceed) {
    auto trackManager = m_content ? m_content->getTrackManager() : nullptr;
    if (!trackManager || !trackManager->isModified() || !m_windowManager) {
        proceed();
        return;
    }
    m_autoSaveManager.forceAutosave(); // recoverable even if the app dies with the dialog open
    auto dialog = m_windowManager->getConfirmationDialog();
    if (!dialog) {
        dialog = std::make_shared<Aestra::ConfirmationDialog>();
        m_windowManager->setConfirmationDialog(dialog);
    }
    if (auto* root = m_windowManager->getRootComponent()) {
        dialog->setBounds(root->getBounds());
        root->removeChild(dialog);
        root->addChild(dialog);
    }
    showUnsavedPrompt(*dialog, what,
                 [this, proceed = std::move(proceed)](Aestra::DialogResponse response) {
                     if (response == Aestra::DialogResponse::Save) {
                         saveCurrentProject([this, proceed](bool saved) {
                             if (savedEverything(saved)) proceed();
                         });
                     } else if (response == Aestra::DialogResponse::DontSave) {
                         proceed();
                     }
                 });
}

void AestraApp::createNewProject() {
    if (m_content && m_content->getTrackManager()) m_content->getTrackManager()->stop();
    // Leave the old session: discards its unsaved/unreferenced takes.
    cleanupUnreferencedRecordings();
    if (m_content) m_content->resetToDefaultProject();
    clearProjectLoadReport();
    // The tempo lives in four places (engine, playlist, the clock notes are
    // scheduled by, the transport field); a new project resets all of them, the
    // way applyLoadedProject() sets them from a file. The playhead goes home.
    constexpr double tempo = Aestra::Audio::kNewProjectTempo;
    if (m_audioController && m_audioController->getEngine()) {
        m_audioController->getEngine()->setBPM(static_cast<float>(tempo));
        m_audioController->getEngine()->setGlobalSamplePos(0);
    }
    if (m_content) {
        m_content->setPluginTempo(static_cast<float>(tempo));
        if (auto trackManager = m_content->getTrackManager()) {
            trackManager->getPlaylistModel().setBPM(tempo);
            trackManager->getTimelineClock().setTempo(tempo);
            trackManager->getPatternPlaybackEngine().rewindScheduledInstances();
            trackManager->setPosition(0.0);
            trackManager->setPlayStartPosition(0.0);
            trackManager->setModified(false);
        }
        if (auto transportBar = m_content->getTransportBar()) {
            transportBar->setTempo(static_cast<float>(tempo));
            transportBar->setPosition(0.0);
        }
        m_content->refreshProjectViews(); // mixer, pattern browser and Arsenal show the empty project
    }
    m_documentState.startUntitled(autosavePathOrEmpty());
    reinitAutosaveManager();
    syncRecordingProjectPath(m_content, m_documentState.canonicalPath());
    m_lastWindowTitle.clear();
    updateWindowTitle();
    Log::info("New project created");
}

void AestraApp::sayWhatStillLoads() {
    // One notice at a time: that parts may be missing matters more than what is still loading.
    if (!m_content || m_documentState.isOverwriteProtected()) return;
    std::string first;
    size_t count = 0;
    for (const auto& plugin : ProjectSerializer::collectPluginStateTargets(m_content->getTrackManager())) {
        if (plugin->isStillLoading() && count++ == 0) first = plugin->getInfo().name;
    }
    if (count == 1) m_content->showToast(first + " is still loading its sounds. It plays as soon as it is ready.");
    if (count > 1) m_content->showToast(std::to_string(count) + " plugins are still loading their sounds. They play as soon as they are ready.");
}

void AestraApp::protectOpenedFile(const ProjectSerializer::LoadResult& result) {
    using Protection = Aestra::ProjectDocumentState::Protection;
    // Damaged is what the title shows when it is both; the notice about the newer Aestra comes either way.
    const bool damaged = result.integrity == ProjectSerializer::LoadIntegrity::Mismatch;
    if (damaged || result.savedByNewer) m_documentState.protectCanonicalFromOverwrite(damaged ? Protection::Damaged : Protection::FromNewerAestra);
    if (result.savedByNewer) {
        if (m_content)
            m_content->showToast("This song was saved by a newer Aestra, so parts of it may be missing here. "
                                 "Save makes a new file and leaves this one as it is.");
    }
}

void AestraApp::sayNotOpened(const std::string& path, bool needsNewer) {
    if (!m_content) return;
    const std::string name = Aestra::PathText::utf8(std::filesystem::path(path).filename());
    m_content->showToast(needsNewer ? name + " needs a newer Aestra. Update Aestra to open it."
                                    : "Could not open " + name + ". The file is missing, damaged or not an Aestra song.");
}

bool AestraApp::savedEverything(bool saved) const {
    // Save leaves the song marked as changed when it missed something, and says so: stay, or nobody reads it.
    return saved && !(m_content && m_content->getTrackManager() && m_content->getTrackManager()->isModified());
}

bool AestraApp::sayNotSaved() {
    m_content->showToast("Not saved. The last saved version is untouched. Check that the disk has room and the folder "
                         "can be written to, or use Save as.");
    return false;
}

ProjectSerializer::LoadResult AestraApp::openProjectFromPath(const std::string& path) {
    // Old session's keeper path: captured BEFORE the load, so discarded-take
    // cleanup (which runs only on a successful switch) keeps exactly the previous
    // project's recordings. The old session's redo history may still require its
    // WAVs if the new project fails to load, so cleanup is not unconditional.
    const std::string oldKeeperPath = m_documentState.canonicalPath();
    auto result = loadProjectFromPath(path);
    if (result.ok) {
        cleanupUnreferencedRecordings(oldKeeperPath);
        rememberRecentProject(path);
        sayWhatStillLoads();
    } else {
        Log::error("Failed to load project: " + path + " (" + result.errorMessage + ")");
    }
    return result;
}

// --- Recent projects ---------------------------------------------------------

void AestraApp::rememberRecentProject(const std::string& path) {
    std::error_code ec;
    const auto absolute = std::filesystem::weakly_canonical(path, ec);
    auto& prefs = Preferences::instance();
    prefs.addRecentFile(ec ? path : absolute.string());
    prefs.save();
}

void AestraApp::addOpenRecentMenu(AestraUI::NUIContextMenu& menu) {
    auto recent = std::make_shared<AestraUI::NUIContextMenu>();
    int shown = 0;
    for (const auto& path : Preferences::instance().recentFiles) {
        std::error_code ec;
        if (path.empty() || !std::filesystem::exists(path, ec))
            continue; // moved or deleted since: leave it out rather than offer a dead entry
        const std::filesystem::path p(path);
        recent->addItem(p.stem().string() + " \xc2\xb7 " + p.parent_path().filename().string(), [this, path]() {
            confirmLeaveProject("opening another project", [this, path]() { openProjectWithProgress(path); });
        });
        ++shown;
    }
    if (shown == 0) {
        auto none = std::make_shared<AestraUI::NUIContextMenuItem>("No recent projects");
        none->setEnabled(false);
        recent->addItem(none);
    } else {
        recent->addSeparator();
        recent->addItem("Clear the List", []() {
            Preferences::instance().clearRecentFiles();
            Preferences::instance().save();
        });
    }
    menu.addSubmenu("Open recent", recent);
    addDemoSongItem(menu);
}

// --- Timeline confirmations --------------------------------------------------

/// The app's one way to ask before something destructive. Fails closed: with no dialog to ask in, the answer is no.
Aestra::ConfirmationDialog* AestraApp::askFirst(const std::string& title, const std::string& message,
                                                const std::string& confirmLabel, std::function<void(bool)> onResult) {
    if (!onResult) return nullptr;
    if (m_windowManager) ensureSettingsAndDialogs(); // the confirmation dialog is built with the others
    auto dialog = m_windowManager ? m_windowManager->getConfirmationDialog() : nullptr;
    if (!dialog) {
        onResult(false);
        return nullptr;
    }
    if (auto* root = m_windowManager->getRootComponent()) { // over everything, as requestClose's dialog is
        dialog->setBounds(root->getBounds());
        root->removeChild(dialog);
        root->addChild(dialog);
    }
    dialog->showConfirm(title, message, confirmLabel,
                        [onResult](Aestra::DialogResponse response) { onResult(response == Aestra::DialogResponse::Confirm); });
    return dialog.get();
}

void AestraApp::wireTimelineConfirmations() {
    const auto ask = [this](const std::string& title, const std::string& message, const std::string& confirmLabel,
                            std::function<void(bool)> onResult) { askFirst(title, message, confirmLabel, std::move(onResult)); };
    if (auto tmUI = m_content ? m_content->getTrackManagerUI() : nullptr) tmUI->setOnConfirmDialogRequest(ask);
    if (auto mixer = m_content ? m_content->getMixerPanel() : nullptr) mixer->setOnConfirmDelete(ask);
}

void AestraApp::wireArsenalConfirmations() {
    auto panelBase = m_content ? m_content->sequencerWindowFor() : nullptr;
    auto panel = std::dynamic_pointer_cast<Aestra::Audio::ArsenalPanel>(panelBase);
    if (!panel) return;
    panel->setOnConfirmDelete([this](const std::string& title, const std::string& message, const std::string& confirmLabel,
                                     std::function<void(bool)> onResult) { askFirst(title, message, confirmLabel, std::move(onResult)); });
    panel->setOnConfirmPaste([this](const std::string& title, const std::string& message,
                                    const std::string& confirmLabel, std::function<void(bool)> onResult) {
        if (!onResult) return;
        if (!Preferences::instance().confirmArsenalPaste) { onResult(true); return; }
        auto* dialog = askFirst(title, message, confirmLabel, std::move(onResult));
        if (!dialog) return;
        dialog->offerDontAskAgain([]() {
            Preferences::instance().confirmArsenalPaste = false;
            Preferences::instance().save();
        });
    });
}

// --- Timeline view in the project --------------------------------------------

void AestraApp::captureTimelineView(ProjectSerializer::UIState& state) const {
    auto timeline = m_content ? m_content->getTrackManagerUI() : nullptr;
    if (!timeline) return;
    state.trackHeight = timeline->defaultTrackHeight();
    state.loop = {timeline->getLoopPreset(), timeline->getLoopStartBeat(), timeline->getLoopEndBeat()};
    state.trackHeights.assign(timeline->rowHeightOverrides().begin(), timeline->rowHeightOverrides().end());
}

void AestraApp::applyTimelineView(const ProjectSerializer::UIState& state) {
    auto timeline = m_content ? m_content->getTrackManagerUI() : nullptr;
    if (!timeline) return;
    timeline->restoreLoop(state.loop.preset, state.loop.startBeat, state.loop.endBeat);
    if (state.trackHeight <= 0.0f) { // a file saved without heights opens at the default, not the last project's
        timeline->restoreTrackHeights(Aestra::Audio::TrackManagerUI::kDefaultTrackHeight, {});
        return;
    }
    timeline->restoreTrackHeights(state.trackHeight, {state.trackHeights.begin(), state.trackHeights.end()});
}

// --- The verbs ---------------------------------------------------------------

// Save a Copy: the file picked gets the project as it is now, and the document stays where it was (same file, same
// saved or unsaved state, same autosave). Choosing the open file itself is an ordinary Save.
// saveProjectCopy lives in FilePickerWiring.cpp with the other pickers.

void AestraApp::registerMuseProjectVerbs(Aestra::Audio::MuseService& service) {
    const auto registerOrLog = [&service](HostVerbSpec spec, HostVerbHandler handler) {
        std::string error;
        if (service.hostVerbs().registerVerb(std::move(spec), std::move(handler), error) !=
            HostVerbRegistry::RegisterStatus::Ok) {
            Log::warning("[MuseProjectVerbs] refused: " + error);
        }
    };

    // --- project.save -------------------------------------------------------
    //
    // No path means "save where this project already lives". An untitled project
    // has nowhere to live, and that is reported rather than guessed: inventing a
    // path in the user's home directory is how an agent ends up scattering
    // projects where nobody will find them.
    {
        HostVerbSpec spec;
        spec.name = "project.save";
        spec.domain = HostVerbDomain::Project;
        spec.affinity = HostThreadAffinity::HostUiThread;
        spec.mutates = true;
        spec.description = "Save the project to disk. With 'path', write there and make it the "
                           "project's canonical location. Without one, save to the current "
                           "canonical path, which fails for a project that has never been saved. "
                           "Returns the path written and whether it is now the canonical path. "
                           "With 'copy': true, write 'path' as a copy and stay on the open project.";
        HostVerbArg path;
        path.name = "path";
        path.type = FlagType::String;
        path.required = false;
        path.description = "Absolute or relative project file path (.aes). Omit to re-save in place.";
        spec.args.push_back(path);
        HostVerbArg copy;
        copy.name = "copy";
        copy.type = FlagType::Bool;
        copy.required = false;
        copy.description = "Save a Copy: write 'path' and keep the open project where it is.";
        spec.args.push_back(copy);
        // The refusals a caller can act on: each one has an answer (pass a path,
        // or a different one), so they belong in the manifest rather than in a
        // message the agent only sees after a failed attempt.
        spec.failureCodes = {"no_canonical_path", "save_as_required", "copy_needs_path", "save_failed"};

        registerOrLog(std::move(spec), [this](const JSON& args) -> HostVerbResult {
            const bool wantsPath = args.has("path") && args["path"].isString() &&
                                   !args["path"].asString().empty();
            const std::string target = wantsPath ? args["path"].asString()
                                                 : m_documentState.canonicalPath();

            if (target.empty()) {
                return HostVerbResult::failure(
                    "no_canonical_path",
                    "this project has never been saved, so there is nowhere to save it; "
                    "pass an explicit 'path'");
            }

            // A pathless save is Save, not Save As, so it inherits Save's refusal.
            // requiresSaveAs() is true when the canonical file is empty OR when the
            // project loaded with an integrity Mismatch and protectCanonicalFromOverwrite()
            // was set — in which case the app deliberately refuses to overwrite the
            // original on disk, because it is not the project that was just opened.
            // Ordinary Save checks this in AestraApp::saveProject(); without the same
            // check here the verb was SAFER for a human than for an agent, which is
            // exactly backwards. An explicit 'path' is the Save As route and stays
            // allowed: writing elsewhere cannot destroy the protected original.
            if (!wantsPath && m_documentState.requiresSaveAs()) {
                return HostVerbResult::failure(
                    "save_as_required",
                    "this project must not overwrite its canonical file "
                    "(it loaded with an integrity mismatch, so the file on disk is not "
                    "the project now open); pass an explicit 'path' to save elsewhere");
            }

            // copy:true is Save a Copy: write the named file, stay on the open one.
            const bool copy = args.has("copy") && args["copy"].isBool() && args["copy"].asBool();
            if (copy && (!wantsPath || target == m_documentState.canonicalPath())) {
                return HostVerbResult::failure("copy_needs_path",
                                               "a copy needs an explicit 'path' other than the open project's file");
            }
            // establishCanonical only when the caller named a path: re-saving in
            // place must not re-point the document at itself, which is the
            // caller's decision to make, not a side effect of a verb.
            const bool established = saveProjectToPath(target, wantsPath && !copy);
            if (!established) {
                return HostVerbResult::failure("save_failed",
                                               "the project could not be written to " + target);
            }

            JSON result = JSON::object();
            result.set("path", JSON(m_documentState.canonicalPath()));
            if (copy)
                result.set("copy", JSON(target));
            result.set("untitled", JSON(m_documentState.canonicalPath().empty()));
            return HostVerbResult::success(result);
        });
    }

    // --- project.open -------------------------------------------------------
    //
    // A failed load still produces a full diagnostic report — missing samples,
    // missing plugins, plugins that rejected their state — and that report is
    // published rather than returned here, because HostVerbResult::failure
    // carries no payload. An agent that gets `load_failed` should then call
    // get_project_load_report, which is the verb that exists to answer "what
    // actually went wrong".
    {
        HostVerbSpec spec;
        spec.name = "project.open";
        spec.domain = HostVerbDomain::Project;
        spec.affinity = HostThreadAffinity::HostUiThread;
        spec.mutates = true;
        spec.description =
            "Open a project file, replacing the current session. Returns the load "
            "report on success. On failure the reason is in the error and the full "
            "diagnostics (missing samples, missing or state-rejecting plugins) are "
            "available from get_project_load_report.";
        HostVerbArg path;
        path.name = "path";
        path.type = FlagType::String;
        path.required = true;
        path.description = "Path to an Aestra project file (.aes).";
        spec.args.push_back(path);

        spec.failureCodes = {"no_such_file", "load_failed"};

        registerOrLog(std::move(spec), [this, &service](const JSON& args) -> HostVerbResult {
            const std::string path = args["path"].asString();

            std::error_code ec;
            if (!std::filesystem::exists(path, ec)) {
                // Record the attempt before returning. loadProjectFromPath() is what
                // normally clears and publishes the report, and this branch never
                // reaches it — so without this, get_project_load_report would go on
                // describing some EARLIER load, and an agent that opened a typo'd path
                // would be told the previous project's load had succeeded.
                const std::string reason =
                    ec ? "could not read " + path + " (" + ec.message() + ")"
                       : "no such project file: " + path;
                ProjectSerializer::LoadResult missing;
                missing.errorMessage = reason;
                service.setProjectLoadReport(
                    makeMuseProjectLoadReport(missing, MuseProjectLoadOrigin::Canonical));
                return HostVerbResult::failure("no_such_file", reason);
            }

            const auto result = openProjectFromPath(path);
            if (!result.ok) {
                return HostVerbResult::failure("load_failed", result.errorMessage);
            }

            JSON payload = makeMuseProjectLoadReport(result, MuseProjectLoadOrigin::Canonical);
            payload.set("path", JSON(m_documentState.canonicalPath()));
            return HostVerbResult::success(payload);
        });
    }

    // --- project.new --------------------------------------------------------
    {
        HostVerbSpec spec;
        spec.name = "project.new";
        spec.domain = HostVerbDomain::Project;
        spec.affinity = HostThreadAffinity::HostUiThread;
        spec.mutates = true;
        spec.description =
            "Discard the current session and start an empty project. Anything not "
            "saved is lost, exactly as it is when a person picks File > New Project.";
        registerOrLog(std::move(spec), [this](const JSON&) -> HostVerbResult {
            const std::string previous = m_documentState.canonicalPath();
            createNewProject();

            JSON result = JSON::object();
            // An untitled project has an empty canonical path, and saying so
            // plainly is more useful than reporting "" as if it were a location.
            result.set("previousPath", JSON(previous));
            result.set("untitled", JSON(true));
            return HostVerbResult::success(result);
        });
    }
}
