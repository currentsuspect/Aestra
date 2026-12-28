// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "WindowPanel.h"
#include "../Core/SelectionModel.h"
#include "../Core/TakeManager.h"
#include "../Core/VersionEdits.h"
#include "../Core/VersionBounce.h"
#include "BringOverCard.h"
#include "VersionsTimeline.h"
#include "VersionsDock.h"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief Workspace panel for project Takes — named, versioned project states.
 *
 * Answers "which version of the work do I want?" (the History panel answers
 * "what actions did I perform?"). Lists the takes manifest with lineage
 * indentation, lets the user create, open, rename, duplicate and branch takes,
 * and exposes recent automatic save snapshots as a recovery section.
 *
 * The panel owns no project logic: data arrives through providers and every
 * action is delegated through a callback so the app layer keeps its
 * save-before-switch safety rules in one place. Callbacks return false on
 * failure and the panel surfaces a status line.
 */
class TakesPanel : public WindowPanel {
public:
    /** @brief A recovery snapshot row (from the automatic save history). */
    struct SnapshotEntry {
        std::string path;   ///< Absolute snapshot file path.
        std::string label;  ///< Human-readable label (timestamp).
    };

    /**
     * @brief How many steps the open version is missing, and whether that number is exact.
     *
     * The app measures this (VersionEdits). After steps are taken back the count describes work that is no
     * longer applied, so the dock says "Edited" instead of claiming a number the title bar already declines.
     */
    struct UnsavedInfo {
        int steps{0};
        bool counted{false};
    };

    /// What asking for a version came to (VersionEdits::OpenOutcome): declining is not failing.
    using OpenVersionResult = Aestra::VersionEdits::OpenOutcome;

    using TakesProvider = std::function<TakeManager::Manifest()>;
    using SnapshotsProvider = std::function<std::vector<SnapshotEntry>()>;

    TakesPanel();
    ~TakesPanel() override = default;

    void renderContent(AestraUI::NUIRenderer& renderer) override; // inside the panel motion (WindowPanel::onRender)
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    /** @brief Focused key delivery (text input arrives here while renaming). */
    bool onKeyEvent(const AestraUI::NUIKeyEvent& event) override;

    /** @brief Handle keys while an inline rename is active. Returns true if consumed. */
    bool handleKeyEvent(const AestraUI::NUIKeyEvent& event);

    /** @brief Bind the manifest source (typically TakeManager::loadManifest). */
    void setTakesProvider(TakesProvider provider) { m_takesProvider = std::move(provider); }
    /** @brief Bind the recovery-snapshot source (automatic save history). */
    void setSnapshotsProvider(SnapshotsProvider provider) { m_snapshotsProvider = std::move(provider); }

    /** @brief Capture the current project state as a new take. */
    void setOnCreateTake(std::function<bool()> cb) { m_onCreateTake = std::move(cb); }
    /** @brief Save the current state into the active take's snapshot. */
    void setOnSaveActiveTake(std::function<bool()> cb) { m_onSaveActiveTake = std::move(cb); }
    /** @brief Open (restore) a take after safely saving the current one. */
    void setOnOpenTake(std::function<OpenVersionResult(const std::string& takeId)> cb) { m_onOpenTake = std::move(cb); }
    /** @brief Rename a take. */
    void setOnRenameTake(std::function<bool(const std::string& takeId, const std::string& name)> cb) {
        m_onRenameTake = std::move(cb);
    }
    /** @brief Duplicate a take without activating it. */
    void setOnDuplicateTake(std::function<bool(const std::string& takeId)> cb) { m_onDuplicateTake = std::move(cb); }
    /** @brief Delete a non-active take. */
    void setOnDeleteTake(std::function<bool(const std::string& takeId)> cb) { m_onDeleteTake = std::move(cb); }
    /** @brief Branch: duplicate a take and continue working on the branch. */
    void setOnBranchTake(std::function<bool(const std::string& takeId)> cb) { m_onBranchTake = std::move(cb); }
    /** @brief Save the current state to a new branch (a branch of its own, starting at the open version). */
    void setOnSaveToNewBranch(std::function<bool()> cb) { m_onSaveToNewBranch = std::move(cb); }

    /// One step of the open version, newest first: what the dock lists, and what a click goes back to.
    struct StepEntry {
        std::string label;
        bool undone{false};   ///< Sits on the redo side: the version has been taken back past it.
        int stackIndex{0};    ///< Index in the command history's undo or redo stack.
        uint64_t atMs{0};     ///< When the step was made (epoch ms); 0 when unknown.
    };
    using StepsProvider = std::function<std::vector<StepEntry>()>;
    /// The open version's live steps (the command history), for the dock.
    void setStepsProvider(StepsProvider provider) { m_stepsProvider = std::move(provider); }
    /// A step in the dock was clicked: go back (or forward) to it.
    void setOnStepActivated(std::function<void(const StepEntry&)> cb) { m_onStepActivated = std::move(cb); }
    /// A project never saved has no versions but still has a history: it shows as the unsaved timeline (lane + steps).
    bool showsUnsavedTimeline() const { return computeLayout().unsavedTimeline; }
    /// Centre of step row @p index (newest first) when the steps list is on screen; false otherwise.
    bool getStepRowCenter(int index, AestraUI::NUIPoint& out) const;
    /// How many steps have been made since the open version was saved (the timeline's dashed tail).
    void setUnsavedProvider(std::function<UnsavedInfo()> provider) { m_unsavedProvider = std::move(provider); }
    /// A version's bounce, when it has one: its file and what the card shows. Read once per refresh, not per frame.
    struct BounceCard {
        std::string path;
        VersionBounceInfo info;
    };
    void setBounceProvider(std::function<std::optional<BounceCard>(const TakeManager::TakeEntry&)> provider) { m_bounceProvider = std::move(provider); }
    /// Play the bounce, or stop it when it is the one playing; returns whether it is playing afterwards.
    void setOnToggleBounce(std::function<bool(const std::string&)> cb) { m_onToggleBounce = std::move(cb); }
    /// Render the open version's mix to its bounce. Slow (a few seconds per minute of music), so the panel says so first.
    void setOnBounce(std::function<bool(const std::string&)> cb) { m_onBounce = std::move(cb); }
    bool requestBounce();
    void setBouncePlayingProvider(std::function<bool(const std::string&)> provider) { m_bouncePlaying = std::move(provider); }
    /// The bounce card shown in the dock for the version in view, when it has one.
    const BounceCard* getDockBounce() const;
    /// Where the card's play button is, for the version in view (false when it has no bounce or it is scrolled away).
    bool getBouncePlayCenter(AestraUI::NUIPoint& out) const;

    /// The dock's parts as laid out now (window space, scrolled): one column, top to bottom, that never overlaps.
    struct DockParts {
        AestraUI::NUIRect dock;
        AestraUI::NUIRect header, bounce, actions, detail, rescued;  ///< empty when the part is not there
        float scroll{0.0f};
        float maxScroll{0.0f};
    };
    DockParts getDockParts() const;
    /// Scroll the dock's column by @p pixels (down is positive); the wheel over the dock does the same.
    void scrollDock(float pixels);
    /// Where a dock button is (by id: "save", "newbranch", "bounce", "open"...); false when absent or scrolled away.
    bool getDockButtonCenter(const std::string& id, AestraUI::NUIPoint& out) const;
    /// Centre of a rescued-session row; false when absent or scrolled away.
    bool getSnapshotRowCenter(int index, AestraUI::NUIPoint& out) const;

    /// Bring over: the card for an older version (what it has that could come across), or nothing when it cannot be read.
    void setBringOverProvider(std::function<std::optional<BringOverCard>(const std::string& takeId)> provider) { m_bringProvider = std::move(provider); }
    /// The chosen rows were confirmed: bring them into the open version (one undo step).
    void setOnBringOver(std::function<bool(const std::string& takeId, const std::vector<BringOverCard::Row>& chosen)> cb) { m_onBringOver = std::move(cb); }
    bool requestBringOver();       ///< open the card for the version in view
    bool confirmBringOver();       ///< bring over what is checked
    void closeBringOver() { m_bring.reset(); setDirty(true); }
    bool isBringOverOpen() const { return m_bring.has_value(); }
    BringOverCard* getBringOver() { return m_bring ? &*m_bring : nullptr; }
    /// Where a row's check box and a card button are, for tests and hit-testing (false when the card is closed).
    bool getBringOverRowCenter(int row, AestraUI::NUIPoint& out) const;
    bool getBringOverButtonCenter(const std::string& id, AestraUI::NUIPoint& out) const;

    /// Called after every refresh of the rows, so things that mirror the versions (the title-bar chip) stay current.
    void setOnRefreshed(std::function<void()> cb) { m_onRefreshed = std::move(cb); }

    /// The project's name, shown beside the branch chip.
    void setProjectNameProvider(std::function<std::string()> provider) { m_projectNameProvider = std::move(provider); }

    /** @brief Restore a recovery snapshot after safely saving the current take. */
    void setOnRestoreSnapshot(std::function<bool(const std::string& path)> cb) {
        m_onRestoreSnapshot = std::move(cb);
    }

    /** @brief Rebuild rows from the providers. Call after any take operation. */
    void refreshTakes();

    // --- Introspection + programmatic actions -------------------------------
    // The mouse handlers route through these; tests drive them directly.

    /** @brief Number of version rows currently held (manifest order). */
    int getTakeCount() const { return static_cast<int>(m_takeRows.size()); }
    /** @brief Version entry for a row (row order = manifest order). */
    const TakeManager::TakeEntry& getTakeAt(int index) const { return m_takeRows[static_cast<size_t>(index)].take; }
    /** @brief Lineage depth of a version. */
    int getTakeDepthAt(int index) const { return m_takeRows[static_cast<size_t>(index)].depth; }
    /** @brief Number of recovery snapshot rows currently held. */
    int getSnapshotCount() const { return static_cast<int>(m_snapshotRows.size()); }
    /** @brief Selected version row index, or -1. */
    int getSelectedTake() const { return m_selectedTake; }
    /** @brief Selected snapshot row index, or -1. */
    int getSelectedSnapshot() const { return m_selectedSnapshot; }
    /** @brief The version the dock shows: the selected one, else the open one, or -1. */
    int getDockVersion() const;
    /** @brief Status line shown at the bottom of the panel (empty when clear). */
    const std::string& getStatusText() const { return m_statusText; }
    /** @brief True while an inline rename edit is active. */
    bool isRenameActive() const { return m_renameActive; }
    /** @brief Current rename edit buffer. */
    const std::string& getRenameBuffer() const { return m_renameBuffer; }
    /** @brief Window-space centre of a version's node on the timeline; false when it is not laid out. */
    bool getTimelineNodeCenter(int row, AestraUI::NUIPoint& out) const;

    /** @brief Join the one selection (Selection System Spec slice 3): a version or snapshot picked here is the
     *  active selection, and selecting in any other surface clears this panel's. Null leaves the panel standalone. */
    void setSelectionModel(SelectionModel* model);
    /** @brief The model id of a version row (by take id) and of a snapshot row (by path). */
    static uint64_t takeSelectionKey(const std::string& takeId);
    static uint64_t snapshotSelectionKey(const std::string& path);
    /** @brief Select a version (clears any snapshot selection). -1 clears. */
    void selectTake(int index);
    /** @brief Select a snapshot row (clears any version selection). -1 clears. */
    void selectSnapshot(int index);

    /** @brief Create a new version from the current state. */
    bool requestCreateTake();
    /** @brief Save the current state to a new branch. */
    bool requestSaveToNewBranch();
    /** @brief Save the current state into the open version. */
    bool requestSaveActiveTake();
    /** @brief Open the selected version. */
    bool requestOpenSelected();
    /** @brief Duplicate the selected version (stays on the current one). */
    bool requestDuplicateSelected();
    /** @brief Branch from the selected version and switch to the branch. */
    bool requestBranchSelected();
    /** @brief Delete the selected version (refused for the open one). */
    bool requestDeleteSelected();
    /** @brief Restore the selected recovery snapshot. */
    bool requestRestoreSelectedSnapshot();
    /** @brief Start inline rename for the selected version. */
    void beginRenameSelected();
    /** @brief Commit the inline rename buffer. */
    bool commitRename();
    /** @brief Abandon the inline rename. */
    void cancelRename();

private:
    static constexpr float BAR_HEIGHT = 52.0f;
    static constexpr float LEGEND_HEIGHT = 34.0f;
    static constexpr float STATUS_HEIGHT = 18.0f;
    static constexpr float STEP_ROW_HEIGHT = 30.0f;
    static constexpr float SNAPSHOT_ROW_HEIGHT = 24.0f;
    static constexpr size_t MAX_SNAPSHOT_ROWS = 4;

    struct TakeRow {
        TakeManager::TakeEntry take;
        int depth{0};
    };

    struct DockButton {
        std::string id;
        std::string label;
        AestraUI::NUIRect rect;
        bool primary{false};
        bool danger{false};
    };

    struct Layout {
        AestraUI::NUIRect bar;
        AestraUI::NUIRect branchButton;
        AestraUI::NUIRect saveButton;
        AestraUI::NUIRect timeline;
        AestraUI::NUIRect legend;
        AestraUI::NUIRect dock;
        VersionsDock::Result column;      ///< the dock's parts, stacked and scrolled (VersionsDock)
        AestraUI::NUIRect bounceCard;     ///< the version's bounce, under its name (empty when it has none)
        AestraUI::NUIRect bouncePlay;
        AestraUI::NUIRect stepsList;      ///< the open version's step rows, inside the detail part
        bool showSteps{false};            ///< the steps list is on screen (clicks only land on rows you can see)
        bool unsavedTimeline{false};      ///< never saved: the history is the unsaved timeline, not an empty panel
        AestraUI::NUIRect snapshotHeader;
        AestraUI::NUIRect snapshotList;
        AestraUI::NUIRect statusLine;
        std::vector<DockButton> buttons;
        VersionsTimeline::Result nodes;
    };

    Layout computeLayout() const;
    void rebuildRows();
    int snapshotRowAt(const AestraUI::NUIPoint& point, const Layout& layout) const;
    int stepRowAt(const AestraUI::NUIPoint& point, const Layout& layout) const;
    /// The dock part that holds the version's details: the steps, an older version's notes and log, or an autosave's note.
    enum class DetailKind { None, Steps, OlderVersion, Autosave };
    DetailKind detailKind() const;
    /// The wrapped copy of the detail part and the steps' note, measured with the renderer each frame so the
    /// column knows their real height (computeLayout falls back to an estimate before the first frame).
    struct DetailText {
        std::vector<std::string> notes;     ///< an older version's notes, one per line
        std::vector<std::string> logLines;  ///< its read-only log, wrapped
        std::vector<std::string> forkLines; ///< the alts that started from it, wrapped
        std::vector<std::string> body;      ///< the autosave's note, wrapped
        std::vector<std::string> hint;      ///< the steps' note, wrapped
    };
    DetailText buildDetailText(AestraUI::NUIRenderer* renderer, float width) const;
    /// Closing the panel stops the bounce it started, so nothing plays on with no panel to say where it comes from.
    void onClosed() override;
    /// Plays or stops a bounce through the app, and remembers it as the one this panel started.
    void toggleBounce(const std::string& path);

    float detailHeight(const DetailText& text, DetailKind kind) const;
    std::string measureKey(DetailKind kind, float width) const;
    bool runDockAction(const std::string& id);
    void setStatus(const std::string& text);
    bool invokeAction(const std::function<bool()>& action, const char* failureMessage);
    static AestraUI::NUIColor laneColor(int lane);

    TakesProvider m_takesProvider;
    SnapshotsProvider m_snapshotsProvider;
    StepsProvider m_stepsProvider;
    std::function<std::optional<BounceCard>(const TakeManager::TakeEntry&)> m_bounceProvider;
    std::function<bool(const std::string&)> m_onToggleBounce;
    std::string m_startedBounce; ///< the bounce this panel last started playing; closing stops it if it still plays
    std::function<bool(const std::string&)> m_onBounce;
    std::function<void()> m_onRefreshed;
    std::function<std::optional<BringOverCard>(const std::string&)> m_bringProvider;
    std::function<bool(const std::string&, const std::vector<BringOverCard::Row>&)> m_onBringOver;
    std::optional<BringOverCard> m_bring;
    std::string m_bringTakeId;
    AestraUI::NUIRect bringArea() const;
    int m_bouncePending{0};  ///< frames to draw the "bouncing" status before the render blocks the UI
    std::function<bool(const std::string&)> m_bouncePlaying;
    std::unordered_map<std::string, BounceCard> m_bounces;  ///< by version id, rebuilt with the rows
    std::function<UnsavedInfo()> m_unsavedProvider;
    std::function<std::string()> m_projectNameProvider;

    std::function<bool()> m_onCreateTake;
    std::function<bool()> m_onSaveToNewBranch;
    std::function<bool()> m_onSaveActiveTake;
    std::function<OpenVersionResult(const std::string&)> m_onOpenTake;
    std::function<bool(const std::string&, const std::string&)> m_onRenameTake;
    std::function<bool(const std::string&)> m_onDuplicateTake;
    std::function<bool(const std::string&)> m_onDeleteTake;
    std::function<bool(const std::string&)> m_onBranchTake;
    std::function<bool(const std::string&)> m_onRestoreSnapshot;
    std::function<void(const StepEntry&)> m_onStepActivated;

    std::vector<TakeRow> m_takeRows;
    std::vector<SnapshotEntry> m_snapshotRows;
    std::vector<StepEntry> m_steps;
    UnsavedInfo m_unsaved;
    float m_timelineScroll{0.0f};
    bool m_timelineScrollPlaced{false};  ///< the first layout scrolls so the open version is in view
    unsigned m_stepTick{0};
    void updateUnsaved();
    std::string m_manifestError;
    bool m_multipleBranches{false};

    int m_selectedTake{-1};
    int m_selectedSnapshot{-1};
    SelectionModel* m_selectionModel{nullptr};
    Subscription m_selectionSub;
    bool m_pushingSelection{false};
    void pushSelection(Reason reason);
    void onSelectionModelChanged();
    int m_hoveredStep{-1};
    int m_hoveredSnapshot{-1};
    std::string m_hoveredButton;
    float m_dockScroll{0.0f};          ///< the dock column's scroll (VersionsDock clamps it)
    mutable float m_measuredDetail{-1.0f};  ///< the detail part's height as last measured with the renderer
    mutable std::string m_measuredFor;      ///< what that measurement was of (kind, version and width)
    std::string m_statusText;

    bool m_renameActive{false};
    std::string m_renameBuffer;
    std::string m_renameTakeId;
};

} // namespace Audio
} // namespace Aestra
