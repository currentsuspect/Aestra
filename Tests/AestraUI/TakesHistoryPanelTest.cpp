// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Versions panel (class TakesPanel) behavior:
//   * The panel lists the takes manifest with lineage depth, routes every
//     action through app-layer callbacks, supports inline rename via key
//     events, and never mutates project state itself.
//   * Panel opening: hidden panels ignore input; showing + refresh presents
//     current data.

#include "../../Source/Panels/TakesPanel.h"

#include "../../Source/Core/TakeManager.h"
#include "../../Source/Core/SelectionModel.h"
#include "../../Source/Panels/VersionsTimeline.h"
#include "../Support/TestTempDirectory.h"
#include "../Support/NullRenderer.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>

using Aestra::Audio::TakesPanel;

namespace {

void require(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        std::exit(1);
    }
}

std::string readFileContents(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

AestraUI::NUIKeyEvent keyPress(AestraUI::NUIKeyCode code, char character = 0) {
    AestraUI::NUIKeyEvent e;
    e.keyCode = code;
    e.character = character;
    e.pressed = true;
    return e;
}

AestraUI::NUIMouseEvent leftPress(float x, float y) {
    AestraUI::NUIMouseEvent e;
    e.type = AestraUI::NUIMouseEventType::Down;
    e.pressed = true;
    e.button = AestraUI::NUIMouseButton::Left;
    e.position = {x, y};
    return e;
}

// =============================================================================
// Takes panel — manifest presentation, actions, rename, non-destructive branch
// =============================================================================

void testTakesPanel() {
    const Aestra::Tests::ScopedTempDirectory tempDirScope{"TakesPanel"};
    const auto projectPath = (tempDirScope.path() / "panel_project.aes").string();

    auto init = TakeManager::ensureManifest(projectPath, "state-main", "Main");
    require(init.ok, "Failed to initialize takes manifest");
    auto created = TakeManager::createTake(projectPath, "state-idea-b", "Idea B");
    require(created.ok, "Failed to create second take");

    TakesPanel panel;
    panel.setBounds(AestraUI::NUIRect(0.0f, 0.0f, 1100.0f, 560.0f));
    panel.setVisible(true);
    panel.setTakesProvider([&projectPath]() { return TakeManager::loadManifest(projectPath); });
    panel.setSnapshotsProvider([]() {
        return std::vector<TakesPanel::SnapshotEntry>{{"/nonexistent/snapshot.aes", "Jul 16 10:00"}};
    });

    // Opening semantics: refresh presents current manifest + snapshots.
    panel.refreshTakes();
    require(panel.getTakeCount() == 2, "Panel should list both takes");
    require(panel.getSnapshotCount() == 1, "Panel should list recovery snapshots");

    int mainRow = -1, ideaRow = -1;
    for (int i = 0; i < panel.getTakeCount(); ++i) {
        if (panel.getTakeAt(i).id == "main") mainRow = i;
        if (panel.getTakeAt(i).name == "Idea B") ideaRow = i;
    }
    require(mainRow >= 0 && ideaRow >= 0, "Both takes should be present");
    require(panel.getTakeDepthAt(mainRow) == 0, "Root take should have depth 0");
    require(panel.getTakeDepthAt(ideaRow) == 1, "Child take should be indented under its parent");
    require(panel.getTakeAt(ideaRow).active, "Newly created take should be marked active");

    // Open action routes through the callback with the selected take's id.
    std::string openedId;
    panel.setOnOpenTake([&](const std::string& takeId) -> TakesPanel::OpenVersionResult {
        openedId = takeId;
        // Mimic the app: activate the take in the manifest (snapshot load is app-side).
        return TakeManager::setActiveTake(projectPath, takeId).ok ? TakesPanel::OpenVersionResult::Opened
                                                                 : TakesPanel::OpenVersionResult::Failed;
    });
    panel.selectTake(mainRow);
    require(panel.getSelectedTake() == mainRow, "Selection should stick");
    require(panel.requestOpenSelected(), "Open action should succeed");
    require(openedId == "main", "Open action should receive the selected take id");
    // The refresh after the action must reflect the new active take.
    for (int i = 0; i < panel.getTakeCount(); ++i) {
        if (panel.getTakeAt(i).id == "main") {
            require(panel.getTakeAt(i).active, "Manifest refresh should show the opened take as active");
        }
    }

    // Create action → new take appears after the built-in refresh.
    panel.setOnCreateTake([&]() { return TakeManager::createTake(projectPath, "state-c", "Idea C").ok; });
    require(panel.requestCreateTake(), "Create action should succeed");
    require(panel.getTakeCount() == 3, "New take should appear in the panel");

    // The timeline: every version is a node, and clicking one selects it like its row does.
    panel.selectTake(-1);
    AestraUI::NUIPoint node;
    require(panel.getTimelineNodeCenter(2, node), "A version should have a node on the timeline");
    require(panel.onMouseEvent(leftPress(node.x, node.y)), "A node click should be consumed");
    require(panel.getSelectedTake() == 2, "Clicking a node should select that version");

    // The dock: the open version offers saves, with the steps behind it; an older one offers to open.
    std::vector<TakesPanel::StepEntry> steps{{"Add track", false, 0}, {"Gain", true, 1}};
    panel.setStepsProvider([&]() { return steps; });
    int jumpedTo = -1;
    panel.setOnStepActivated([&](const TakesPanel::StepEntry& e) { jumpedTo = e.stackIndex; });
    int unsavedCount = 3;
    panel.setUnsavedProvider([&]() { return TakesPanel::UnsavedInfo{unsavedCount, true}; });
    bool newBranch = false;
    panel.setOnSaveToNewBranch([&]() { newBranch = true; return true; });
    require(panel.requestSaveToNewBranch() && newBranch, "Save to new branch should route through its callback");
    panel.refreshTakes();
    int openRow = -1;
    for (int i = 0; i < panel.getTakeCount(); ++i) if (panel.getTakeAt(i).active) openRow = i;
    panel.selectTake(openRow);
    AestraUI::NUIPoint np;
    require(panel.getTimelineNodeCenter(openRow, np), "Open version has a node");
    panel.selectTake(-1);
    require(panel.getDockVersion() == openRow, "With nothing selected the dock shows the open version");

    // A bounce: the card appears for the version in view, its play button toggles through the callback,
    // and the bounce action runs only after the status has had frames to show.
    require(panel.getDockBounce() == nullptr, "A version with no bounce shows no card");
    const std::string openId = panel.getTakeAt(openRow).id;
    panel.setBounceProvider([&](const TakeManager::TakeEntry& t) -> std::optional<TakesPanel::BounceCard> {
        if (t.id != openId) return std::nullopt;
        TakesPanel::BounceCard card;
        card.path = "/tmp/x.bounce.wav";
        card.info.seconds = 161.0;
        card.info.lufs = -9.8;
        card.info.peaks = {0.5f, 1.0f};
        return card;
    });
    std::string toggled;
    panel.setOnToggleBounce([&](const std::string& path) { toggled = path; return true; });
    panel.setBouncePlayingProvider([](const std::string&) { return false; });
    panel.refreshTakes();
    require(panel.getDockBounce() != nullptr, "The open version shows its bounce card");
    AestraUI::NUIPoint play;
    require(panel.getBouncePlayCenter(play), "The card has a play button");
    require(panel.onMouseEvent(leftPress(play.x, play.y)) && toggled == "/tmp/x.bounce.wav", "Play routes the bounce path to the preview");
    std::string bounced;
    panel.setOnBounce([&](const std::string& id) { bounced = id; return true; });
    require(panel.requestBounce() && bounced == openId, "Bounce renders the version in view");

    // Bring over: the card opens for an older version, checks toggle, blocked rows refuse, and confirming hands back what is checked.
    int olderRow = -1;
    for (int i = 0; i < panel.getTakeCount(); ++i) if (!panel.getTakeAt(i).active) olderRow = i;
    require(olderRow >= 0, "There is an older version to bring from");
    panel.selectTake(olderRow);
    panel.setBringOverProvider([&](const std::string&) -> std::optional<Aestra::BringOverCard> {
        Aestra::BringOverCard card;
        card.from = "Alt hook v2";
        card.into = "Mix pass 1";
        card.rows = {{"Hook vox", "take 4 kept", Aestra::BringOverCard::Status::New, true, false, 11},
                     {"Pad", "same as current", Aestra::BringOverCard::Status::Same, false, false, 12},
                     {"Lonely", "needs an instrument", Aestra::BringOverCard::Status::Blocked, false, true, 13},
                     {"Hook B", "new in Alt hook v2", Aestra::BringOverCard::Status::New, true, true, 14}};
        return card;
    });
    std::vector<Aestra::BringOverCard::Row> handed;
    panel.setOnBringOver([&](const std::string&, const std::vector<Aestra::BringOverCard::Row>& rows) { handed = rows; return true; });
    require(panel.requestBringOver() && panel.isBringOverOpen(), "Bring over opens its card for an older version");
    require(panel.getBringOver()->checkedCount() == 2 && panel.getBringOver()->bringLabel() == "Bring over 2 items", "New things start checked");
    AestraUI::NUIPoint at;
    require(panel.getBringOverRowCenter(1, at) && panel.onMouseEvent(leftPress(at.x, at.y)), "A row click is taken by the card");
    require(panel.getBringOver()->rows[1].checked, "...and checks the row");
    require(panel.getBringOverRowCenter(2, at) && panel.onMouseEvent(leftPress(at.x, at.y)) && !panel.getBringOver()->rows[2].checked, "A blocked row cannot be checked");
    require(panel.getBringOverButtonCenter("bring", at) && panel.onMouseEvent(leftPress(at.x, at.y)), "Bring over confirms");
    require(!panel.isBringOverOpen() && handed.size() == 3 && handed[0].id == 11 && handed[2].pattern, "The checked rows are handed back, tracks and patterns");
    panel.selectTake(olderRow);
    require(panel.requestBringOver() && panel.handleKeyEvent(keyPress(AestraUI::NUIKeyCode::Escape)) && !panel.isBringOverOpen(), "Escape closes the card");

    // Inline rename: keyboard-driven edit, committed through the callback.
    panel.setOnRenameTake([&](const std::string& takeId, const std::string& name) {
        return TakeManager::renameTake(projectPath, takeId, name).ok;
    });
    for (int i = 0; i < panel.getTakeCount(); ++i) {
        if (panel.getTakeAt(i).name == "Idea C") panel.selectTake(i);
    }
    panel.beginRenameSelected();
    require(panel.isRenameActive(), "Rename edit should be active");
    // Text input is delivered via the focused-component path — the panel must
    // hold focus for the duration of the edit and release it afterwards.
    require(panel.isFocused(), "Rename edit must claim keyboard focus");
    // Clear the prefilled name, type a new one, commit with Enter.
    while (!panel.getRenameBuffer().empty()) {
        require(panel.handleKeyEvent(keyPress(AestraUI::NUIKeyCode::Backspace)), "Backspace should be consumed");
    }
    for (char c : std::string("Chorus V2")) {
        require(panel.handleKeyEvent(keyPress(AestraUI::NUIKeyCode::Unknown, c)), "Typing should be consumed");
    }
    require(panel.getRenameBuffer() == "Chorus V2", "Rename buffer should reflect typed name");
    require(panel.handleKeyEvent(keyPress(AestraUI::NUIKeyCode::Enter)), "Enter should commit rename");
    require(!panel.isRenameActive(), "Rename edit should end on commit");
    require(!panel.isFocused(), "Committing a rename must release keyboard focus");
    auto renamedManifest = TakeManager::loadManifest(projectPath);
    require(renamedManifest.ok, "Manifest should reload after rename");
    bool foundRenamed = false;
    for (const auto& take : renamedManifest.takes) {
        foundRenamed = foundRenamed || take.name == "Chorus V2";
    }
    require(foundRenamed, "Rename should persist to the manifest");

    // Escape cancels a rename without touching the manifest.
    panel.beginRenameSelected();
    require(panel.handleKeyEvent(keyPress(AestraUI::NUIKeyCode::Escape)), "Escape should be consumed");
    require(!panel.isRenameActive(), "Escape should cancel rename");
    require(!panel.isFocused(), "Cancelling a rename must release keyboard focus");

    // Branch: duplicate + activate, source take untouched (non-destructive).
    const auto beforeBranch = TakeManager::loadManifest(projectPath);
    require(beforeBranch.ok, "Manifest should load before branch");
    const auto* branchSource = beforeBranch.findTake("main");
    require(branchSource != nullptr, "Branch source should exist");
    const std::string sourceSnapshotPath = TakeManager::resolveSnapshotPath(projectPath, *branchSource);
    const std::string sourceContentsBefore = readFileContents(sourceSnapshotPath);
    require(!sourceContentsBefore.empty(), "Branch source snapshot should exist");

    panel.setOnBranchTake([&](const std::string& takeId) {
        auto dup = TakeManager::duplicateTake(projectPath, takeId, "Main Branch");
        if (!dup.ok) return false;
        return TakeManager::setActiveTake(projectPath, dup.take.id).ok;
    });
    for (int i = 0; i < panel.getTakeCount(); ++i) {
        if (panel.getTakeAt(i).id == "main") panel.selectTake(i);
    }
    require(panel.requestBranchSelected(), "Branch action should succeed");

    const auto afterBranch = TakeManager::loadManifest(projectPath);
    require(afterBranch.ok, "Manifest should load after branch");
    require(afterBranch.takes.size() == beforeBranch.takes.size() + 1, "Branch should add a take");
    const auto* branch = afterBranch.activeTake();
    require(branch != nullptr && branch->name == "Main Branch", "Branch should be active");
    require(branch->parentId == "main", "Branch should record its source as parent");
    require(readFileContents(sourceSnapshotPath) == sourceContentsBefore,
            "Branching must not modify the source take snapshot");
    require(readFileContents(TakeManager::resolveSnapshotPath(projectPath, *branch)) == sourceContentsBefore,
            "Branch snapshot should start as a copy of its source");

    // Delete: refused for the active take, works for others, row disappears.
    panel.setOnDeleteTake([&](const std::string& takeId) { return TakeManager::deleteTake(projectPath, takeId).ok; });
    int activeRow = -1, chorusRow = -1;
    for (int i = 0; i < panel.getTakeCount(); ++i) {
        if (panel.getTakeAt(i).active) activeRow = i;
        if (panel.getTakeAt(i).name == "Chorus V2") chorusRow = i;
    }
    require(activeRow >= 0 && chorusRow >= 0, "Active and Chorus V2 takes should exist before delete");
    panel.selectTake(activeRow);
    require(!panel.requestDeleteSelected(), "Deleting the active take must be refused by the panel");
    require(!panel.getStatusText().empty(), "Refused delete should explain itself");
    const int countBeforeDelete = panel.getTakeCount();
    panel.selectTake(chorusRow);
    require(panel.requestDeleteSelected(), "Deleting a non-active take should succeed");
    require(panel.getTakeCount() == countBeforeDelete - 1, "Deleted take row should disappear");
    for (int i = 0; i < panel.getTakeCount(); ++i) {
        require(panel.getTakeAt(i).name != "Chorus V2", "Deleted take must not reappear");
    }

    // A failing action surfaces a status message instead of silently dropping.
    panel.setOnDuplicateTake([](const std::string&) { return false; });
    panel.selectTake(0);
    require(!panel.requestDuplicateSelected(), "Failing duplicate should report false");
    require(!panel.getStatusText().empty(), "Failing action should surface a status message");

    // Hidden panel ignores input.
    panel.setVisible(false);
    require(!panel.onMouseEvent(leftPress(np.x, np.y)), "Hidden takes panel must not consume events");
    require(!panel.handleKeyEvent(keyPress(AestraUI::NUIKeyCode::Enter)), "Hidden takes panel must not consume keys");

    std::cout << "[PASS] Takes panel actions\n";
}

// =============================================================================
// A project never saved still has a history: the unsaved timeline (owner, 13 Dec 2026)
// =============================================================================

void testUnsavedTimelineShowsSteps() {
    TakesPanel panel;
    panel.setBounds(AestraUI::NUIRect(0.0f, 0.0f, 1100.0f, 560.0f));
    panel.setVisible(true);
    panel.setTakesProvider([]() { TakeManager::Manifest m; m.errorMessage = "No Takes manifest"; return m; }); // never saved: no manifest yet
    // Newest first, as the command history gives them: one step taken back (redo), two done.
    panel.setStepsProvider([]() {
        return std::vector<TakesPanel::StepEntry>{{"Set tempo to 92", true, 0, 0}, {"Move clip to bar 5", false, 1, 0}, {"Add track", false, 0, 0}};
    });
    std::string wentTo;
    panel.setOnStepActivated([&](const TakesPanel::StepEntry& e) { wentTo = e.label; });
    panel.refreshTakes();

    require(panel.getTakeCount() == 0, "A never-saved project has no versions");
    require(panel.showsUnsavedTimeline(), "A never-saved project shows the unsaved timeline, not an empty panel");
    AestraUI::NUIPoint row;
    require(panel.getStepRowCenter(2, row), "Its steps are listed, even before the first save");
    require(panel.onMouseEvent(leftPress(row.x, row.y)), "A click on a step is taken");
    require(wentTo == "Add track", "A click on a step goes back to that step");
    require(panel.getStepRowCenter(0, row), "A step taken back stays listed as redo");

    std::cout << "[PASS] Unsaved timeline shows the steps\n";
}


// The count chip and "you are here" (CR review, 14 Dec 2026): the chip was clamped to the panel's right edge
// without looking at the marker, so at 1100 px it covered the marker it was counting from.
void testTailChipNeverCoversTheMarker() {
    for (const float panelW : {660.0f, 900.0f, 1100.0f, 1600.0f}) {
        const float left = 0.0f, right = panelW - 24.0f;
        for (const float nodeX : {left + 300.0f, right - 320.0f, right - 120.0f}) {
            for (const float chipW : {120.0f, 190.0f}) {
                const auto place = Aestra::VersionsTimeline::placeTailAndChip(nodeX, left, right, chipW, 300.0f);
                const float markerR = 6.0f;
                const bool chipBesideMarker = place.chipX >= place.tailEndX + markerR &&
                                              place.chipX >= place.tailEndX - markerR &&
                                              std::fabs(place.chipY - (300.0f - 14.0f)) < 0.5f;
                const bool chipAboveMarker = place.chipY < 300.0f - 40.0f;
                require(chipBesideMarker || chipAboveMarker, "the count chip never covers the you-are-here marker");
                require(place.tailEndX >= nodeX + 14.0f, "the tail still starts at the open version");
                require(place.chipX >= left + 6.0f && place.chipX + chipW <= right - 6.0f + 0.5f,
                        "the count chip stays inside the panel");
            }
        }
    }
    std::cout << "[PASS] The count chip never covers the marker\n";
}


// Menu Undo changes which steps are applied without changing the snapshot's size or newest label; the
// panel's poll must still pick it up, or it keeps marking the undone step as current (CR review, 14 Dec 2026).
void testUndoRefreshesTheStepsSnapshot() {
    TakesPanel panel;
    panel.setBounds(AestraUI::NUIRect(0.0f, 0.0f, 1100.0f, 560.0f));
    panel.setVisible(true);
    panel.setTakesProvider([]() { TakeManager::Manifest m; m.errorMessage = "No Takes manifest"; return m; });
    std::vector<TakesPanel::StepEntry> steps{{"C", false, 2, 0}, {"B", false, 1, 0}, {"A", false, 0, 0}};
    panel.setStepsProvider([&]() { return steps; });
    TakesPanel::StepEntry activated;
    bool clicked = false;
    panel.setOnStepActivated([&](const TakesPanel::StepEntry& e) { activated = e; clicked = true; });
    panel.refreshTakes();

    steps[0].undone = true;  // the menu's Undo: same rows, newest one now on the redo side
    Aestra::Testing::NullRenderer renderer;
    for (int i = 0; i < 15; ++i) panel.onRender(renderer);  // one poll tick

    AestraUI::NUIPoint row;
    require(panel.getStepRowCenter(0, row), "The newest step row is listed");
    require(panel.onMouseEvent(leftPress(row.x, row.y)), "A click on the step is taken");
    require(clicked && activated.undone, "After Undo the panel's snapshot shows the step as redo, without a refresh");
    std::cout << "[PASS] Undo refreshes the steps snapshot\n";
}

} // namespace

// Selection System Spec slice 3: a picked version or snapshot is the one selection; another surface clears it.
void testVersionsAreOneSelection() {
    const Aestra::Tests::ScopedTempDirectory tempDirScope{"TakesSelection"};
    const auto projectPath = (tempDirScope.path() / "sel_project.aes").string();
    require(TakeManager::ensureManifest(projectPath, "state-main", "Main").ok, "manifest");
    require(TakeManager::createTake(projectPath, "state-idea-b", "Idea B").ok, "second take");
    TakesPanel panel;
    panel.setBounds(AestraUI::NUIRect(0.0f, 0.0f, 1100.0f, 560.0f));
    panel.setVisible(true);
    panel.setTakesProvider([&projectPath]() { return TakeManager::loadManifest(projectPath); });
    panel.setSnapshotsProvider([]() { return std::vector<TakesPanel::SnapshotEntry>{{"/nonexistent/snap.aes", "Jul 16 10:00"}}; });
    panel.refreshTakes();
    Aestra::SelectionModel model;
    panel.setSelectionModel(&model);

    panel.selectTake(0);
    const auto& picked = panel.getTakeAt(0);
    require(model.active() && model.active()->surface == Aestra::SelectionSurface::Takes &&
                model.active()->primary == TakesPanel::takeSelectionKey(picked.id),
            "a picked version is the one selection, keyed by its id");
    model.select(Aestra::SelectionSurface::ArsenalUnits, {4}, Aestra::SelectMode::Replace, Aestra::Reason::Click);
    require(panel.getSelectedTake() == -1 && panel.getSelectedSnapshot() == -1, "another surface clears the version");
    panel.selectSnapshot(0);
    require(model.active() && model.active()->surface == Aestra::SelectionSurface::Takes &&
                model.active()->primary == TakesPanel::snapshotSelectionKey("/nonexistent/snap.aes"),
            "a picked snapshot is the one selection, keyed by its path");
    require(TakesPanel::snapshotSelectionKey("x") != TakesPanel::takeSelectionKey("x"), "a version and a snapshot never share an id");
    panel.selectSnapshot(-1);
    require(!model.active(), "clearing the pick clears the model");
    std::cout << "[PASS] versions are one selection\n";
}

int main() {
    testTakesPanel();
    testVersionsAreOneSelection();
    testUnsavedTimelineShowsSteps();
    testTailChipNeverCoversTheMarker();
    testUndoRefreshesTheStepsSnapshot();
    std::cout << "[PASS] TakesHistoryPanelTest\n";
    return 0;
}
