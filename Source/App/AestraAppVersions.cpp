// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The app's side of Versions (SPEC-017, V81-V1): the panel's data, the title-bar chip, and the branch picker.
#include "AestraApp.h"

#include "AestraRootComponent.h"
#include "TrackManagerUI.h"
#include "VersionPicker.h"
#include "VersionsPanelWiring.h"
#include "../Panels/TakesPanel.h"
#include "../Panels/VersionsTimeline.h"
#include "../Core/AestraWindowManager.h"
#include "../Core/UnsavedPromptCopy.h"
#include "../Settings/ConfirmationDialog.h"
#include "../AestraUI/Base/NUIContextMenu.h"
#include "../Core/AuditionHooks.h"
#include "AestraFileDialog.h"
#include "../Settings/InAppFilePicker.h"
#include <filesystem>
#include <mutex>

using namespace Aestra;

namespace {

/// Two versions' logs are the same log when every row is the same row (TakeEntry::Step carries no comparison).
bool sameSteps(const std::vector<TakeManager::TakeEntry::Step>& a,
               const std::vector<TakeManager::TakeEntry::Step>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].label != b[i].label || a[i].commandType != b[i].commandType || a[i].atMs != b[i].atMs) return false;
    }
    return true;
}

} // namespace

void AestraApp::showUnsavedPrompt(ConfirmationDialog& dialog, const std::string& what,
                                  std::function<void(DialogResponse)> answer) {
    // The close prompt joins the history surfaces (canvas 9DiuPEuniZKskvFKSMqJQJ, 13 Dec 2026): it names what would be
    // lost and shows it on the same line the Versions panel draws, ending at now.
    std::vector<Audio::TakesPanel::StepEntry> done;
    if (m_content && m_content->getTrackManager())
        for (auto& step : versionStepEntries(m_content->getTrackManager()->getCommandHistory()))
            if (!step.undone) done.push_back(std::move(step));  // newest first
    const auto edits = currentVersionEdits();
    // An uncounted stack (steps taken back) cannot say WHICH steps are unsaved: the applied ones sit under steps
    // that are already in a saved version, so listing them would report saved work as unsaved. UnsavedPromptCopy
    // owns that rule; the prompt only ever shows the steps it authorises.
    // A recovered autosave is loaded state the undo stack cannot count: one new edit on top of it is not
    // "1 change", because discarding would lose the recovered work as well.
    const auto copy = UnsavedPrompt::forHistory(edits.counted, edits.steps, done.size(), m_documentState.isRecovered());
    done.resize(copy.steps);
    const size_t unsaved = copy.steps;

    AestraUI::HistorySheet::Line line;
    const bool neverSaved = m_documentState.canonicalPath().empty();
    const std::string oldest = done.empty() ? std::string() : VersionsTimeline::clockLabel(done.back().atMs);
    line.startLabel = neverSaved ? (oldest.empty() ? std::string("Started") : "Started " + oldest) : std::string("Last saved");
    line.endLabel = "Now";
    for (size_t i = 0; i < unsaved; ++i) line.ticks.push_back(static_cast<float>(i + 1) / static_cast<float>(unsaved + 1));
    std::vector<ConfirmationDialog::HistoryStep> recent;
    for (const auto& step : done) recent.push_back({step.label, VersionsTimeline::clockLabel(step.atMs)});
    dialog.setHistory(std::move(line), std::move(recent));

    dialog.show("Save \"" + m_documentState.displayName() + "\" before " + what + "?", copy.message, std::move(answer));
    dialog.setLabels(what == "closing" ? "Close without saving" : "Don't save", "Keep working", "Save");
}

void AestraApp::wireVersionsPanel(Aestra::Audio::TakesPanel& panel) {
    const auto path = [this]() { return m_documentState.canonicalPath(); };
    wireVersionsDock(panel, [this]() -> Audio::CommandHistory& { return m_content->getTrackManager()->getCommandHistory(); },
                     [this]() { return m_documentState.displayName(); }, [this]() { m_content->refreshAfterHistoryChange(); });
    panel.setUnsavedProvider([this]() {
        const auto edits = currentVersionEdits();
        // A number only when it is exact; "Edited" when steps were taken back and no count is honest. A project
        // still on its version reports a clean, counted zero, and the dock draws no tail for it. Recovered work
        // is outside the stack too, so it never earns a number here either.
        const bool exact = (edits.counted || (!edits.diverged && edits.steps == 0)) && !m_documentState.isRecovered();
        return Audio::TakesPanel::UnsavedInfo{edits.steps, exact};
    });
    wireVersionBounces(panel, path, [this](const std::string& p) { return m_content->togglePreviewFile(p); },
                       [this](const std::string& p) { return m_content->isPreviewFilePlaying(p); },
                       [this, path](const std::string& id) {
                           return bounceSavedVersion(path(), id, [this](std::vector<float>& a, uint32_t& c, uint32_t& r) { return m_content->renderMixToBuffer(a, c, r); });
                       });
    wireBringOver(panel, path, [this]() { return m_content->getTrackManager().get(); },
                  [this](const std::string&) { m_content->refreshAfterHistoryChange(); return true; });
    panel.setOnRefreshed([this]() { refreshVersionChip(); });
    if (m_windowManager) m_windowManager->setOnVersionChip([this](float x) { showVersionPicker(x); });
}

void AestraApp::refreshVersionChip() {
    const std::string path = m_documentState.canonicalPath();
    // The frame loop reaches here through updateWindowTitle() with nothing changed, and reading the manifest is a
    // stat, a read and a JSON parse. Its size and timestamp say whether there is anything new to read.
    uint64_t mtime = 0;
    uint64_t size = 0;
    if (!path.empty()) {
        std::error_code ec;
        const std::string manifestPath = TakeManager::getManifestPath(path);
        const auto stamp = std::filesystem::last_write_time(manifestPath, ec);
        if (!ec) {
            mtime = static_cast<uint64_t>(stamp.time_since_epoch().count());
            size = static_cast<uint64_t>(std::filesystem::file_size(manifestPath, ec));
            if (ec) size = 0;
        }
    }
    if (m_versionManifestKnown && path == m_versionManifestPath && mtime == m_versionManifestMtime &&
        size == m_versionManifestSize) {
        return; // nothing wrote the manifest: the chip and the open version's rows are what they were
    }
    m_versionManifestPath = path;
    m_versionManifestMtime = mtime;
    m_versionManifestSize = size;
    m_versionManifestKnown = true;

    const auto manifest = path.empty() ? TakeManager::Manifest{} : TakeManager::loadManifest(path);
    const auto* open = manifest.ok ? manifest.activeTake() : nullptr;
    const std::vector<TakeManager::TakeEntry::Step> steps =
        open ? open->steps : std::vector<TakeManager::TakeEntry::Step>{};
    // Only the version's own rows come from disk; the save point is this session's. The cached answer is
    // invalidated when those rows actually change, not on every refresh.
    if (!sameSteps(steps, m_versionBaseline.recorded)) {
        m_versionBaseline.recorded = steps;
        m_versionEditsStale = true;
    }

    if (!m_windowManager) return;
    const auto chip = VersionPicker::chip(manifest);
    m_windowManager->setVersionChip(chip.branch, AestraUI::NUIColor::fromHex(VersionsTimeline::laneHex(chip.lane)), chip.version);
}

VersionEdits::State AestraApp::currentVersionEdits() {
    auto* tm = m_content ? m_content->getTrackManager().get() : nullptr;
    if (!tm) return {};
    const auto& history = tm->getCommandHistory();
    // Reading one counter is O(1); measuring walks the steps. The frame loop asks every frame, so measure only
    // when the history moved — the mutation count, not the stack depths: a command at the history limit replaces
    // the oldest and leaves both depths unchanged, which a cached answer must not survive.
    const uint64_t mutations = history.mutationCount();
    if (m_versionEditsStale || mutations != m_versionEditsMutation) {
        m_versionEdits = VersionEdits::measure(history, m_versionBaseline);
        m_versionEditsMutation = mutations;
        m_versionEditsStale = false;
    }
    // A restored snapshot clears the history and marks the project modified: the steps cannot say what changed,
    // but the project is not the version, and a switch must ask before writing over it.
    if (!m_versionEdits.diverged && tm->isModified()) {
        m_versionEdits.diverged = true;
        m_versionEdits.counted = false;
    }
    return m_versionEdits;
}

void AestraApp::pushProjectStatus() {
    if (!m_windowManager) return;
    auto* tm = m_content ? m_content->getTrackManager().get() : nullptr;
    const bool modified = tm && tm->isModified();
    std::string note = m_documentState.statusNote();
    if (note.empty() && modified) {  // what has been done since the open version was saved
        const auto edits = currentVersionEdits();
        if (edits.counted && edits.steps > 0) note = std::to_string(edits.steps) + " unsaved";
        else if (edits.diverged) note = "Edited"; // steps were taken back: not a count, but not the version either
    }
    m_windowManager->setProjectStatus(m_documentState.displayName(), modified, note);
}

void AestraApp::showVersionPicker(float x) {
    const auto manifest = TakeManager::loadManifest(m_documentState.canonicalPath());
    const auto entries = VersionPicker::entries(manifest);
    if (!m_windowManager || entries.empty()) return;
    auto menu = std::make_shared<AestraUI::NUIContextMenu>();
    auto header = std::make_shared<AestraUI::NUIContextMenuItem>("BRANCHES");
    header->setEnabled(false);
    menu->addItem(header);
    for (const auto& e : entries) {
        auto item = std::make_shared<AestraUI::NUIContextMenuItem>(e.branch);
        item->setShortcut(e.versionName);
        item->setSwatch(AestraUI::NUIColor::fromHex(VersionsTimeline::laneHex(e.lane)));
        item->setChecked(e.current);
        if (!e.current) {
            item->setOnClick([this, id = e.versionId]() {
                requestSwitchToTake(id); // the prompt, when one is needed, refreshes the dock when it answers
            });
        }
        menu->addItem(item);
    }
    menu->addSeparator();
    menu->addItem("Open versions...", [this]() { m_content->setViewOpen(Audio::ViewType::Takes, true); });
    menu->addItem("Save as an alt...", [this]() { if (createTakeFromCurrentProject(true)) refreshVersionChip(); });
    m_windowManager->showDropdownMenu(menu, x);
}

VersionEdits::OpenOutcome AestraApp::requestSwitchToTake(const std::string& takeId) {
    if (takeId.empty() || m_documentState.canonicalPath().empty()) {
        return reportSwitch(switchToTake(takeId));
    }
    const auto edits = currentVersionEdits();
    if (!edits.diverged) { // the project is still the version: nothing to ask about
        return reportSwitch(switchToTake(takeId));
    }
    showVersionSwitchPrompt(takeId, edits);
    return VersionEdits::OpenOutcome::Declined; // the dialog answers later; nothing has moved yet
}

VersionEdits::OpenOutcome AestraApp::reportSwitch(const ProjectSerializer::LoadResult& result) {
    if (result.ok) return VersionEdits::OpenOutcome::Opened;
    Log::error("[Versions] Could not open the version: " + result.errorMessage);
    return VersionEdits::OpenOutcome::Failed;
}

void AestraApp::showVersionSwitchPrompt(const std::string& takeId, const VersionEdits::State& edits) {
    if (!m_windowManager) return;
    const auto manifest = TakeManager::loadManifest(m_documentState.canonicalPath());
    const std::string openName = VersionPicker::chip(manifest).version;

    // One line: the dialog draws its message without wrapping.
    std::string message;
    if (edits.counted && edits.steps > 0)
        message = "\"" + openName + "\" does not have your latest " + std::to_string(edits.steps) +
                  (edits.steps == 1 ? " step yet." : " steps yet.");
    else
        message = "The project has changed since \"" + openName + "\" was saved.";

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

    dialog->showVersionSwitch("Unsaved Work", message, [this, takeId](DialogResponse response) {
        // The answer decides everything, and only Discard leaves work behind (VersionEdits::plan, tested headlessly).
        const auto choice = response == DialogResponse::Save           ? VersionEdits::Choice::Save
                            : response == DialogResponse::SaveAsBranch ? VersionEdits::Choice::SaveAsNewBranch
                            : response == DialogResponse::DontSave     ? VersionEdits::Choice::Discard
                                                                       : VersionEdits::Choice::Cancel;
        const auto plan = VersionEdits::plan(choice);
        if (!plan.proceed) return; // Cancel or a dismissed dialog: nothing moves
        if (plan.saveAsNewBranch && !createTakeFromCurrentProject(true)) {
            Log::warning("[Versions] Could not save the working state as an alt; not switching");
            reportSwitch({});  // the alt failed: the panel says the version was not opened
            if (auto panel = m_content->getTakesPanel()) panel->refreshTakes();
            return;
        }
        reportSwitch(switchToTake(takeId, plan.saveCurrent));
        if (auto panel = m_content->getTakesPanel()) panel->refreshTakes();
    });
}

/// What the Audition hub gets from the app: the open project, a place to keep references, and the two requests.
void AestraApp::wireAudition() {
    if (!m_content) return;
    AuditionHooks hooks;
    hooks.project = [this]() { return std::make_pair(m_documentState.displayName(), m_documentState.canonicalPath()); };
    if (const auto autosave = getAutosavePath())
        hooks.libraryFile = (std::filesystem::path(*autosave).parent_path() / "audition_references.txt").string();
    hooks.importReference = [this]() { // Aestra's own picker, where you hear a sound before you add it
        const auto add = [this](const std::string& picked) { if (!picked.empty() && m_content) m_content->addAuditionReference(picked); };
        FilePickerRequest request{"Add a reference", FilePicking::Kind::Audio, "Add reference", {}, add, {}, {}};
        request.onBrowse = [this, add]() {
            const std::string filter("Audio\0*.wav;*.flac;*.mp3;*.ogg;*.aiff;*.aif;*.m4a\0All Files\0*.*\0", sizeof("Audio\0*.wav;*.flac;*.mp3;*.ogg;*.aiff;*.aif;*.m4a\0All Files\0*.*\0") - 1);
            pickFileAsync([filter](Aestra::IPlatformUtils& utils) { return utils.openFileDialog("Import a reference", filter); }, add);
        };
        InAppFilePicker::openOrBrowse(std::move(request));
    };
    hooks.bounceNow = [this]() -> std::shared_ptr<BounceJob> {
        const std::string path = m_documentState.canonicalPath();
        if (path.empty()) return BounceJob::failed("Save the project first: a bounce is kept with the saved project.");
        // The bounce renders the project as it is now, so the open version's snapshot must be the same state:
        // save it first (it also creates the Versions manifest a project opened from disk doesn't have yet;
        // without one the tile did nothing at all). A failed save means no bounce.
        if (!saveActiveTakeSnapshot()) return BounceJob::failed("The project couldn't be saved, so nothing was bounced.");
        const auto manifest = TakeManager::loadManifest(path);
        const auto* open = manifest.ok ? manifest.activeTake() : nullptr;
        if (!open) return BounceJob::failed("No open version to bounce. Nothing was changed.");
        stopBounceWorker(); // the tile allows one at a time; this only reaps the last, finished thread

        // Owner rule (2026-11-08): no render on the UI thread. The live song renders on a worker, as Export does:
        // the stream is stopped and input is held (presses, wheel, keys) until it is done, so nothing edits or plays
        // what is being rendered, and the window keeps painting the tile filling up. A render of a fresh copy would
        // free the song meanwhile, but the offline path does not sound like the app yet (#1332).
        auto job = std::make_shared<BounceJob>();
        m_bounceJob = job;
        const bool resumeStream = m_content->pauseStreamForRender();
        auto queue = m_mainThreadQueue;
        auto* content = m_content.get(); // outlives the worker: shutdown() joins it first (stopBounceWorker)
        const std::string takeId = open->id;
        m_bounceThread = std::thread([job, queue, content, path, takeId, resumeStream]() {
            const std::string name = VersionBounce::writeBounce(path, takeId,
                [&](std::vector<float>& a, uint32_t& c, uint32_t& r) {
                    return content->renderMixCore(a, c, r,
                        [&job](float pct) { job->progress.store(std::max(0.01f, pct), std::memory_order_relaxed); },
                        [&job]() { return job->cancel.load(std::memory_order_relaxed); });
                },
                [](const std::vector<float>& audio, uint32_t channels, uint32_t rate) { return Audio::analyzeAudio(audio, channels, rate).integratedLufs; });
            std::lock_guard<std::mutex> lock(queue->mutex);
            if (queue->shuttingDown) return;
            queue->tasks.push_back([job, content, path, takeId, name, resumeStream]() {
                content->resumeStreamAfterRender(resumeStream);
                const bool ok = !name.empty() && TakeManager::setVersionBounce(path, takeId, name).ok;
                job->outcome = {ok, ok ? std::string() : "The timeline didn't render. Is there anything on it?"};
                job->finished = true;
            });
        });
        return job;
    };
    hooks.albums = albumsHooks(); // AlbumsWiring.cpp
    m_content->setAuditionHooks(std::move(hooks));
    // Input is held while a bounce is rendering the live song (and released on the frame its result lands), and while a
    // project opens behind the loading screen (openProjectWithProgress).
    if (m_windowManager)
        m_windowManager->setInputHold([this]() { return (m_bounceJob && !m_bounceJob->finished) || isProjectOpenInFlight(); });
}

void AestraApp::stopBounceWorker() {
    if (m_bounceJob) m_bounceJob->cancel.store(true);
    if (m_bounceThread.joinable()) m_bounceThread.join();
    m_bounceJob.reset();
}
