// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "TakesPanel.h"
#include "../Core/SelectionId.h"
#include "../AestraUI/Core/NUIWheel.h"

#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Widgets/HistorySheet.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cmath>
#include <unordered_map>

using namespace AestraUI;

namespace Aestra {
namespace Audio {

namespace {
/// The lane's name as shown: the first lane is stored as "Main" and reads as the main mix.
std::string laneLabel(const std::string& branch) { return VersionsTimeline::laneLabel(branch); }
constexpr float kPad = 24.0f;
constexpr float kLaneColumn = 120.0f;  ///< the fixed column of branch names at the left of the timeline

uint64_t nowMs() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

/// The history line's dashes: the rule shared with the close prompt and the recovery card (HistorySheet.h).
void historyDash(NUIRenderer& r, NUIPoint start, NUIPoint end, const NUIColor& color) {
    AestraUI::HistorySheet::dash(r, start, end, color);
}

/// Draws @p text wrapped to @p width (no-bleed: copy never runs past its box). Returns the height used.
float drawWrapped(NUIRenderer& r, const std::string& text, float x, float y, float width, float size, const NUIColor& color) {
    const float lineH = std::round(size * 1.5f);
    std::string line;
    float used = 0.0f;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find(' ', pos);
        if (end == std::string::npos) end = text.size();
        const std::string word = text.substr(pos, end - pos);
        const std::string tryLine = line.empty() ? word : line + " " + word;
        if (!line.empty() && r.measureText(tryLine, size).width > width) {
            r.drawText(line, {x, y + used}, size, color);
            used += lineH;
            line = word;
        } else {
            line = tryLine;
        }
        pos = end + 1;
    }
    if (!line.empty()) { r.drawText(line, {x, y + used}, size, color); used += lineH; }
    return used;
}

// A fork: down from the parent, then an elbow along the child's lane.
void forkCurve(NUIRenderer& r, NUIPoint from, NUIPoint to, const NUIColor& color) {
    const float radius = std::min({18.0f, std::fabs(to.y - from.y), std::fabs(to.x - from.x)});
    const NUIPoint corner{from.x, to.y};
    NUIPoint prev = from;
    r.drawLine(prev, {from.x, to.y - radius}, 2.0f, color);
    prev = {from.x, to.y - radius};
    for (int i = 1; i <= 8; ++i) {
        const float t = static_cast<float>(i) / 8.0f;
        const float u = 1.0f - t;
        const NUIPoint p{u * u * from.x + 2.0f * u * t * corner.x + t * t * (from.x + radius),
                         u * u * (to.y - radius) + 2.0f * u * t * corner.y + t * t * to.y};
        r.drawLine(prev, p, 2.0f, color);
        prev = p;
    }
    r.drawLine(prev, to, 2.0f, color);
}
} // namespace

TakesPanel::TakesPanel() : WindowPanel("VERSIONS") {
    setMinimumPanelSize(760.0f, 400.0f);
}

NUIColor TakesPanel::laneColor(int lane) { return NUIColor::fromHex(VersionsTimeline::laneHex(lane)); }

void TakesPanel::refreshTakes() {
    rebuildRows();
    setDirty(true);
    if (m_onRefreshed) m_onRefreshed();
}

void TakesPanel::rebuildRows() {
    std::string previousSelectedId;
    if (m_selectedTake >= 0 && m_selectedTake < static_cast<int>(m_takeRows.size())) {
        previousSelectedId = m_takeRows[static_cast<size_t>(m_selectedTake)].take.id;
    }
    std::string previousSelectedSnapshotPath;
    if (m_selectedSnapshot >= 0 && m_selectedSnapshot < static_cast<int>(m_snapshotRows.size())) {
        previousSelectedSnapshotPath = m_snapshotRows[static_cast<size_t>(m_selectedSnapshot)].path;
    }

    m_takeRows.clear();
    m_snapshotRows.clear();
    m_manifestError.clear();

    if (m_takesProvider) {
        TakeManager::Manifest manifest = m_takesProvider();
        if (manifest.ok) {
            m_multipleBranches = manifest.branches().size() > 1;
            // Depth = length of the parent chain; guards against cycles/orphans.
            std::unordered_map<std::string, std::string> parentOf;
            for (const auto& take : manifest.takes) parentOf[take.id] = take.parentId;
            for (const auto& take : manifest.takes) {
                int depth = 0;
                std::string cursor = take.parentId;
                while (!cursor.empty() && depth < 8) {
                    auto it = parentOf.find(cursor);
                    if (it == parentOf.end()) break;
                    ++depth;
                    cursor = it->second;
                }
                m_takeRows.push_back({take, depth});
            }
        } else if (manifest.errorMessage != "No Takes manifest") {
            m_manifestError = manifest.errorMessage;
        }
    }

    if (m_snapshotsProvider) {
        auto snapshots = m_snapshotsProvider();
        if (snapshots.size() > MAX_SNAPSHOT_ROWS) snapshots.resize(MAX_SNAPSHOT_ROWS);
        m_snapshotRows = std::move(snapshots);
    }
    m_steps = m_stepsProvider ? m_stepsProvider() : std::vector<StepEntry>{};
    updateUnsaved();
    m_timelineScrollPlaced = false;
    m_bounces.clear();
    if (m_bounceProvider)
        for (const auto& row : m_takeRows)
            if (auto card = m_bounceProvider(row.take)) m_bounces[row.take.id] = std::move(*card);

    // Selection follows the version's identity, not its row index.
    m_selectedTake = -1;
    if (!previousSelectedId.empty()) {
        for (int i = 0; i < static_cast<int>(m_takeRows.size()); ++i)
            if (m_takeRows[static_cast<size_t>(i)].take.id == previousSelectedId) { m_selectedTake = i; break; }
    }
    m_selectedSnapshot = -1;
    if (!previousSelectedSnapshotPath.empty()) {
        for (int i = 0; i < static_cast<int>(m_snapshotRows.size()); ++i)
            if (m_snapshotRows[static_cast<size_t>(i)].path == previousSelectedSnapshotPath) { m_selectedSnapshot = i; break; }
    }
    // A selected version that is gone (deleted, another project) leaves no stale id in the model.
    if ((!previousSelectedId.empty() && m_selectedTake < 0) || (!previousSelectedSnapshotPath.empty() && m_selectedSnapshot < 0))
        pushSelection(Reason::Command);
    if (m_renameActive) {
        bool stillPresent = false;
        for (const auto& row : m_takeRows) if (row.take.id == m_renameTakeId) { stillPresent = true; break; }
        if (!stillPresent) cancelRename();
    }
}

int TakesPanel::getDockVersion() const {
    if (m_selectedTake >= 0 && m_selectedTake < static_cast<int>(m_takeRows.size())) return m_selectedTake;
    for (int i = 0; i < static_cast<int>(m_takeRows.size()); ++i)
        if (m_takeRows[static_cast<size_t>(i)].take.active) return i;
    return m_takeRows.empty() ? -1 : 0;
}

const TakesPanel::BounceCard* TakesPanel::getDockBounce() const {
    if (m_selectedSnapshot >= 0) return nullptr;
    const int shown = getDockVersion();
    if (shown < 0) return nullptr;
    const auto it = m_bounces.find(m_takeRows[static_cast<size_t>(shown)].take.id);
    return it == m_bounces.end() ? nullptr : &it->second;
}

bool TakesPanel::getBouncePlayCenter(NUIPoint& out) const {
    const Layout layout = computeLayout();
    if (layout.bounceCard.width <= 0.0f) return false;
    out = {layout.bouncePlay.x + layout.bouncePlay.width * 0.5f, layout.bouncePlay.y + layout.bouncePlay.height * 0.5f};
    return true;
}

/// Steps made since the open version was saved: the undo side of the history beyond what the version recorded.
void TakesPanel::updateUnsaved() {
    // The app owns this number (VersionEdits): it is the only side that knows which steps the open version
    // recorded and where the undo cursor stands. Counting here would be a second, disagreeing answer.
    // A panel with nothing plugged in has no evidence of edits: a clean, counted zero. Claiming otherwise makes
    // the renderer draw "Edited" over a pristine project.
    m_unsaved = m_unsavedProvider ? m_unsavedProvider() : UnsavedInfo{0, true};
    m_unsaved.steps = std::max(0, m_unsaved.steps);
}

TakesPanel::Layout TakesPanel::computeLayout() const {
    Layout layout;
    const auto bounds = getBounds();
    const float x = bounds.x, w = bounds.width;
    const float top = bounds.y + getTitleBarHeight();
    float bottom = bounds.bottom();

    if (!m_statusText.empty()) {
        bottom -= STATUS_HEIGHT;
        layout.statusLine = NUIRect(x, bottom, w, STATUS_HEIGHT);
    }

    layout.bar = NUIRect(x, top, w, BAR_HEIGHT);
    layout.saveButton = NUIRect(x + w - kPad - 112.0f, top + 12.0f, 112.0f, 28.0f);
    layout.branchButton = NUIRect(layout.saveButton.x - 8.0f - 128.0f, top + 12.0f, 128.0f, 28.0f);

    const float dockW = std::clamp(w * 0.30f, 340.0f, 540.0f);
    const float bodyTop = top + BAR_HEIGHT;
    layout.dock = NUIRect(x + w - dockW, bodyTop, dockW, std::max(0.0f, bottom - bodyTop));
    layout.legend = NUIRect(x, bottom - LEGEND_HEIGHT, w - dockW, LEGEND_HEIGHT);
    layout.timeline = NUIRect(x, bodyTop, w - dockW, std::max(0.0f, layout.legend.y - bodyTop));

    std::vector<TakeManager::TakeEntry> versions;
    versions.reserve(m_takeRows.size());
    for (const auto& r : m_takeRows) versions.push_back(r.take);
    layout.nodes = VersionsTimeline::layout(versions, layout.timeline, m_timelineScroll);

    // The dock: the version's header, then its steps (the open version) or its notes and log, then the actions.
    const int shown = getDockVersion();
    const float dx = layout.dock.x + kPad, dw = layout.dock.width - kPad * 2.0f;
    float buttonsBottom = layout.dock.bottom() - 20.0f;
    if (!m_snapshotRows.empty()) {
        const float h = static_cast<float>(m_snapshotRows.size()) * SNAPSHOT_ROW_HEIGHT;
        layout.snapshotList = NUIRect(layout.dock.x, layout.dock.bottom() - h - 8.0f, layout.dock.width, h);
        layout.snapshotHeader = NUIRect(layout.dock.x, layout.snapshotList.y - 24.0f, layout.dock.width, 22.0f);
        buttonsBottom = layout.snapshotHeader.y - 10.0f;
    }
    std::vector<std::pair<std::string, std::pair<std::string, int>>> defs; // id, label, flags (1 primary, 2 danger)
    if (m_selectedSnapshot >= 0) {
        defs = {{"restore", {"Recover this snapshot", 1}}};
    } else if (shown >= 0) {
        if (m_takeRows[static_cast<size_t>(shown)].take.active) {
            defs = {{"save", {"Save version", 1}}, {"newbranch", {"Save as an alt", 0}}, {"bounce", {m_bounces.count(m_takeRows[static_cast<size_t>(shown)].take.id) ? "Re-bounce" : "Bounce", 0}}};
        } else {
            defs = {{"open", {"Open this version", 1}}, {"branch", {"Try an alt from here", 0}}, {"bringover", {"Bring over...", 0}}, {"rename", {"Rename", 0}}, {"delete", {"Delete", 2}}};
        }
    }
    // Buttons wrap onto more rows when the dock is narrow; the last row sits at the bottom.
    const float charW = 7.0f;
    std::vector<DockButton> btns;
    std::vector<int> rowOf;
    int row = 0;
    float bx = dx;
    for (const auto& d : defs) {
        const float bw = d.second.first.size() * charW + 28.0f;
        if (bx + bw > dx + dw && bx > dx) { bx = dx; ++row; }
        btns.push_back({d.first, d.second.first, NUIRect(bx, 0.0f, bw, 30.0f), (d.second.second & 1) != 0, (d.second.second & 2) != 0});
        rowOf.push_back(row);
        bx += bw + 8.0f;
    }
    const float by = buttonsBottom - 30.0f - static_cast<float>(row) * 36.0f;
    for (size_t i = 0; i < btns.size(); ++i) btns[i].rect.y = by + static_cast<float>(rowOf[i]) * 36.0f;
    layout.buttons = std::move(btns);
    const bool hasBounce = getDockBounce() != nullptr;
    if (hasBounce) {
        layout.bounceCard = NUIRect(dx, layout.dock.y + 64.0f, dw, 112.0f);
        layout.bouncePlay = NUIRect(layout.bounceCard.x + 16.0f, layout.bounceCard.y + 12.0f, 34.0f, 34.0f);
    }
    const float listTop = layout.dock.y + 100.0f + (hasBounce ? 124.0f : 0.0f);
    // Room under the list for its two-line note.
    layout.stepsList = NUIRect(dx, listTop, dw, std::max(0.0f, by - 16.0f - listTop - 40.0f));
    layout.unsavedTimeline = m_takeRows.empty() && m_manifestError.empty() && m_selectedSnapshot < 0;
    layout.showSteps = layout.unsavedTimeline ||
                       (m_selectedSnapshot < 0 && shown >= 0 && m_takeRows[static_cast<size_t>(shown)].take.active);
    if (layout.unsavedTimeline) layout.saveButton = NUIRect(x + w - kPad - 144.0f, top + 12.0f, 144.0f, 28.0f); // "Save first version"
    if (layout.unsavedTimeline) layout.branchButton = NUIRect(layout.saveButton.x - 8.0f - 128.0f, top + 12.0f, 128.0f, 28.0f);
    return layout;
}

bool TakesPanel::getTimelineNodeCenter(int row, NUIPoint& out) const {
    const Layout layout = computeLayout();
    if (row < 0 || row >= static_cast<int>(layout.nodes.nodes.size())) return false;
    out = {layout.nodes.nodes[static_cast<size_t>(row)].x, layout.nodes.nodes[static_cast<size_t>(row)].y};
    return true;
}

int TakesPanel::snapshotRowAt(const NUIPoint& point, const Layout& layout) const {
    if (m_snapshotRows.empty() || !layout.snapshotList.contains(point)) return -1;
    const int index = static_cast<int>((point.y - layout.snapshotList.y) / SNAPSHOT_ROW_HEIGHT);
    return (index >= 0 && index < static_cast<int>(m_snapshotRows.size())) ? index : -1;
}

bool TakesPanel::getStepRowCenter(int index, NUIPoint& out) const {
    const Layout layout = computeLayout();
    if (!layout.showSteps || index < 0 || index >= static_cast<int>(m_steps.size())) return false;
    out = {layout.stepsList.x + layout.stepsList.width * 0.5f,
           layout.stepsList.y + (static_cast<float>(index) + 0.5f) * STEP_ROW_HEIGHT - m_stepScroll};
    return layout.stepsList.contains(out);
}

int TakesPanel::stepRowAt(const NUIPoint& point, const Layout& layout) const {
    if (!layout.showSteps || !layout.stepsList.contains(point)) return -1;
    const int index = static_cast<int>((point.y - layout.stepsList.y + m_stepScroll) / STEP_ROW_HEIGHT);
    return (index >= 0 && index < static_cast<int>(m_steps.size())) ? index : -1;
}

void TakesPanel::selectTake(int index) {
    if (index < -1 || index >= static_cast<int>(m_takeRows.size())) index = -1;
    if (m_renameActive && index != m_selectedTake) cancelRename();
    m_selectedTake = index;
    if (index >= 0) m_selectedSnapshot = -1;
    m_stepScroll = 0.0f;
    setDirty(true);
    pushSelection(Reason::Click);
}

void TakesPanel::selectSnapshot(int index) {
    if (index < -1 || index >= static_cast<int>(m_snapshotRows.size())) index = -1;
    if (m_renameActive) cancelRename();
    m_selectedSnapshot = index;
    if (index >= 0) m_selectedTake = -1;
    setDirty(true);
    pushSelection(Reason::Click);
}

void TakesPanel::setStatus(const std::string& text) {
    m_statusText = text;
    setDirty(true);
}

bool TakesPanel::invokeAction(const std::function<bool()>& action, const char* failureMessage) {
    if (!action) return false;
    setStatus("");
    const bool ok = action();
    if (!ok) setStatus(failureMessage);
    refreshTakes();
    return ok;
}

bool TakesPanel::requestCreateTake() {
    return invokeAction([this]() { return m_onCreateTake && m_onCreateTake(); }, "Could not save the version");
}

bool TakesPanel::requestSaveToNewBranch() {
    return invokeAction([this]() { return m_onSaveToNewBranch && m_onSaveToNewBranch(); }, "Could not save as an alt");
}

NUIRect TakesPanel::bringArea() const {
    const auto b = getBounds();
    return NUIRect(b.x, b.y + getTitleBarHeight(), b.width, b.height - getTitleBarHeight());
}

bool TakesPanel::requestBringOver() {
    const int row = getDockVersion();
    if (row < 0 || !m_bringProvider) return false;
    const auto& take = m_takeRows[static_cast<size_t>(row)].take;
    if (take.active) { setStatus("Open another version to bring things over from it"); return false; }
    auto card = m_bringProvider(take.id);
    if (!card) { setStatus("Could not read that version"); return false; }
    if (card->rows.empty()) { setStatus("That version has no tracks or patterns to bring over"); return false; }
    setStatus("");
    m_bringTakeId = take.id;
    m_bring = std::move(*card);
    setDirty(true);
    return true;
}

bool TakesPanel::confirmBringOver() {
    if (!m_bring || m_bring->checkedCount() == 0 || !m_onBringOver) return false;
    std::vector<BringOverCard::Row> chosen;
    for (const auto& r : m_bring->rows) if (r.checked) chosen.push_back(r);
    const std::string takeId = m_bringTakeId;
    const int count = static_cast<int>(chosen.size());
    m_bring.reset();
    const bool ok = invokeAction([&]() { return m_onBringOver(takeId, chosen); }, "Could not bring that over");
    if (ok) setStatus("Brought over " + std::to_string(count) + (count == 1 ? " item. Undo takes it back out." : " items. Undo takes them back out."));
    return ok;
}

bool TakesPanel::getBringOverRowCenter(int row, NUIPoint& out) const {
    if (!m_bring) return false;
    for (const auto& e : m_bring->layout(bringArea()).entries)
        if (!e.header && e.row == row) { out = {e.rect.x + 40.0f, e.rect.y + e.rect.height * 0.5f}; return true; }
    return false;
}

bool TakesPanel::getBringOverButtonCenter(const std::string& id, NUIPoint& out) const {
    if (!m_bring) return false;
    const auto l = m_bring->layout(bringArea());
    const NUIRect& r = id == "bring" ? l.bringButton : id == "listen" ? l.listenButton : l.cancelButton;
    if (r.width <= 0.0f) return false;
    out = {r.x + r.width * 0.5f, r.y + r.height * 0.5f};
    return true;
}

bool TakesPanel::requestBounce() {
    const int row = getDockVersion();
    if (row < 0 || !m_onBounce) return false;
    const std::string takeId = m_takeRows[static_cast<size_t>(row)].take.id;
    const bool ok = invokeAction([this, takeId]() { return m_onBounce(takeId); }, "Nothing to bounce: the timeline is empty");
    if (ok) setStatus("");
    return ok;
}

bool TakesPanel::requestSaveActiveTake() {
    return invokeAction([this]() { return m_onSaveActiveTake && m_onSaveActiveTake(); }, "Could not save the open version");
}

bool TakesPanel::requestOpenSelected() {
    const int row = getDockVersion();
    if (row < 0) return false;
    const std::string takeId = m_takeRows[static_cast<size_t>(row)].take.id;
    if (!m_onOpenTake) return false;
    setStatus("");
    const OpenVersionResult result = m_onOpenTake(takeId);
    // A prompt the user answered with Cancel is not a failure, so only a real one gets reported.
    if (result == OpenVersionResult::Failed) setStatus("Could not open the version");
    refreshTakes();
    return result == OpenVersionResult::Opened;
}

bool TakesPanel::requestDuplicateSelected() {
    const int row = getDockVersion();
    if (row < 0) return false;
    const std::string takeId = m_takeRows[static_cast<size_t>(row)].take.id;
    return invokeAction([this, takeId]() { return m_onDuplicateTake && m_onDuplicateTake(takeId); }, "Could not duplicate the version");
}

bool TakesPanel::requestBranchSelected() {
    const int row = getDockVersion();
    if (row < 0) return false;
    const std::string takeId = m_takeRows[static_cast<size_t>(row)].take.id;
    return invokeAction([this, takeId]() { return m_onBranchTake && m_onBranchTake(takeId); }, "Could not start an alt from the version");
}

bool TakesPanel::requestDeleteSelected() {
    const int row = getDockVersion();
    if (row < 0) return false;
    const auto& take = m_takeRows[static_cast<size_t>(row)].take;
    if (take.active) {
        setStatus("Open another version before deleting this one");
        return false;
    }
    const std::string takeId = take.id;
    return invokeAction([this, takeId]() { return m_onDeleteTake && m_onDeleteTake(takeId); }, "Could not delete the version");
}

bool TakesPanel::requestRestoreSelectedSnapshot() {
    if (m_selectedSnapshot < 0) return false;
    const std::string path = m_snapshotRows[static_cast<size_t>(m_selectedSnapshot)].path;
    return invokeAction([this, path]() { return m_onRestoreSnapshot && m_onRestoreSnapshot(path); }, "Could not restore snapshot");
}

void TakesPanel::beginRenameSelected() {
    const int row = getDockVersion();
    if (row < 0) return;
    const auto& take = m_takeRows[static_cast<size_t>(row)].take;
    m_selectedTake = row;
    pushSelection(Reason::Key);
    m_renameActive = true;
    m_renameTakeId = take.id;
    m_renameBuffer = take.name;
    // Printable characters are delivered through the focused-component text path, so claim focus for the edit.
    setFocused(true);
    setStatus("");
    setDirty(true);
}

bool TakesPanel::commitRename() {
    if (!m_renameActive) return false;
    const std::string takeId = m_renameTakeId;
    const std::string name = m_renameBuffer;
    m_renameActive = false;
    m_renameTakeId.clear();
    m_renameBuffer.clear();
    setFocused(false);
    if (name.empty()) {
        setStatus("A version needs a name");
        return false;
    }
    return invokeAction([this, takeId, name]() { return m_onRenameTake && m_onRenameTake(takeId, name); }, "Could not rename the version");
}

void TakesPanel::cancelRename() {
    m_renameActive = false;
    m_renameTakeId.clear();
    m_renameBuffer.clear();
    setFocused(false);
    setDirty(true);
}

bool TakesPanel::onKeyEvent(const NUIKeyEvent& event) {
    return handleKeyEvent(event);
}

bool TakesPanel::handleKeyEvent(const NUIKeyEvent& event) {
    if (m_bring && isVisible() && event.pressed) {
        if (event.keyCode == NUIKeyCode::Escape) closeBringOver();
        return true;  // the card owns the keyboard while it is open
    }
    if (!m_renameActive || !isVisible() || !event.pressed) return false;
    if (event.keyCode == NUIKeyCode::Enter) { commitRename(); return true; }
    if (event.keyCode == NUIKeyCode::Escape) { cancelRename(); return true; }
    if (event.keyCode == NUIKeyCode::Backspace) {
        if (!m_renameBuffer.empty()) { m_renameBuffer.pop_back(); setDirty(true); }
        return true;
    }
    if (event.character >= 32 && event.character != 127) {
        if (m_renameBuffer.size() < 128) { m_renameBuffer.push_back(event.character); setDirty(true); }
        return true;
    }
    return true; // while editing, swallow other presses so global shortcuts don't fire
}

bool TakesPanel::runDockAction(const std::string& id) {
    if (id == "save") return requestSaveActiveTake();
    if (id == "newbranch") return requestSaveToNewBranch();
    if (id == "bringover") return requestBringOver();
    if (id == "bounce") { m_bouncePending = 3; setStatus("Bouncing the mix. This takes a moment."); return true; }
    if (id == "open") return requestOpenSelected();
    if (id == "branch") return requestBranchSelected();
    if (id == "delete") return requestDeleteSelected();
    if (id == "restore") return requestRestoreSelectedSnapshot();
    if (id == "rename") { beginRenameSelected(); return true; }
    return false;
}

void TakesPanel::renderContent(NUIRenderer& renderer) {
    auto& theme = NUIThemeManager::getInstance();
    WindowPanel::renderContent(renderer);

    const auto bounds = getBounds();
    if (bounds.width <= 0 || bounds.height <= 0 || isMinimized()) return;

    if (m_stepsProvider && ++m_stepTick % 15 == 0) {  // the history changes while the panel is open; reading it is cheap
        auto fresh = m_stepsProvider();
        // Any field counts: menu Undo/Redo keeps the size and the newest step's label while flipping which
        // steps are applied, and a size/first-label guard kept the panel showing the pre-undo current step.
        bool changed = fresh.size() != m_steps.size();
        for (size_t i = 0; !changed && i < fresh.size(); ++i)
            changed = fresh[i].label != m_steps[i].label || fresh[i].undone != m_steps[i].undone ||
                      fresh[i].stackIndex != m_steps[i].stackIndex || fresh[i].atMs != m_steps[i].atMs;
        if (changed) { m_steps = std::move(fresh); updateUnsaved(); }
    }
    if (m_bouncePending > 0) {  // let the status reach the screen, then run the render that blocks the UI
        setDirty(true);
        if (--m_bouncePending == 0) requestBounce();
    }
    if (!m_timelineScrollPlaced) {  // open on the right-hand end, where the open version is
        m_timelineScroll = 1.0e9f;
        m_timelineScroll = computeLayout().nodes.maxScroll;
        m_timelineScrollPlaced = true;
    }
    const Layout layout = computeLayout();
    const NUIColor text = theme.getColor("textPrimary");
    const NUIColor muted = theme.getColor("textSecondary");
    const NUIColor quiet = theme.getColor("textMuted");
    const uint64_t now = nowMs();
    const int shown = getDockVersion();

    // One world with the close prompt and the recovery card (canvas 9DiuPEuniZKskvFKSMqJQJ, 13 Dec 2026): the bar and
    // the dock sit on the panel colour, the map on one flat bed that runs edge to edge (no sunk inner box), hairlines between.
    renderer.fillRect(NUIRect(bounds.x, layout.bar.y, bounds.width, bounds.bottom() - layout.bar.y), theme.getColor("backgroundPrimary"));
    renderer.fillRect(NUIRect(layout.timeline.x, layout.timeline.y, layout.timeline.width, layout.legend.bottom() - layout.timeline.y), theme.getColor("timelineBed"));
    renderer.fillRect(NUIRect(bounds.x, layout.timeline.y - 1.0f, bounds.width, 1.0f), theme.getColor("divider"));
    renderer.fillRect(NUIRect(layout.dock.x - 1.0f, layout.dock.y, 1.0f, layout.dock.height), theme.getColor("divider"));

    // --- Top bar: what this is, the project, the open branch; the two verbs you reach for most.
    int openRow = -1;
    for (int i = 0; i < static_cast<int>(m_takeRows.size()); ++i) if (m_takeRows[static_cast<size_t>(i)].take.active) openRow = i;
    const float barMid = layout.bar.y + 26.0f;
    renderer.drawText("Versions", {layout.bar.x + kPad, barMid - 16.0f * 0.62f}, 16.0f, text);
    float cx = layout.bar.x + kPad + renderer.measureText("Versions", 16.0f).width + 10.0f;
    const std::string project = m_projectNameProvider ? m_projectNameProvider() : std::string();
    if (!project.empty()) {
        renderer.drawText(project, {cx, barMid - 12.0f * 0.62f}, 12.0f, quiet);
        cx += renderer.measureText(project, 12.0f).width + 12.0f;
    }
    if (openRow >= 0) {
        const auto& open = m_takeRows[static_cast<size_t>(openRow)].take;
        const std::string branch = open.branch.empty() ? "Main" : open.branch;
        // The open lane as a field: a sunk pill with the lane's dot.
        const float bw = renderer.measureText(laneLabel(branch), 12.0f).width + 36.0f;
        const NUIRect chip{cx, barMid - 14.0f, bw, 28.0f};
        Depth::bed(renderer, chip, Depth::Radius::pill(chip.height));
        const int lane = static_cast<int>(std::find(layout.nodes.lanes.begin(), layout.nodes.lanes.end(), branch) - layout.nodes.lanes.begin());
        renderer.fillCircle({chip.x + 16.0f, barMid}, 4.0f, laneColor(lane));
        renderer.drawText(laneLabel(branch), {chip.x + 26.0f, barMid - 12.0f * 0.62f}, 12.0f, text);
    }
    const auto drawButton = [&](const NUIRect& r, const std::string& label, bool primary, bool danger, bool hot) {
        // Soft pills; Save version is the panel's one accent action.
        const NUIColor fill = primary ? theme.getColor(hot ? "hoverSelected" : "selected")
                                      : theme.getColor(hot ? "surfaceRaised" : "surfaceTertiary");
        renderer.fillRoundedRect(r, Depth::Radius::pill(r.height), fill);
        const float tw = renderer.measureText(label, 12.0f).width;
        renderer.drawText(label, {r.x + (r.width - tw) * 0.5f, std::round(renderer.calculateTextY(r, 12.0f))}, 12.0f,
                          primary ? theme.getColor("textOnPrimary") : danger ? theme.getColor("error") : text);
    };
    drawButton(layout.branchButton, "Try an alt from here", false, false, m_hoveredButton == "bar-branch");
    drawButton(layout.saveButton, layout.unsavedTimeline ? "Save first version" : "Save version", true, false, m_hoveredButton == "bar-save");

    // --- Timeline: lanes, links, nodes.
    renderer.setClipRect({layout.timeline.x + kLaneColumn, layout.timeline.y, std::max(0.0f, layout.timeline.width - kLaneColumn), layout.timeline.height});
    // Each lane runs from its first version to its last, in the lane's colour; forks join it to its parent.
    for (size_t l = 0; l < layout.nodes.lanes.size(); ++l) {
        float lo = 1e9f, hi = -1e9f;
        for (const auto& n : layout.nodes.nodes) if (n.lane == static_cast<int>(l)) { lo = std::min(lo, n.x); hi = std::max(hi, n.x); }
        if (hi > lo) renderer.drawLine({lo, layout.nodes.laneY[l]}, {hi, layout.nodes.laneY[l]}, 2.0f, laneColor(static_cast<int>(l)));
    }
    for (const auto& link : layout.nodes.links) {
        const auto& from = layout.nodes.nodes[static_cast<size_t>(link.from)];
        const auto& to = layout.nodes.nodes[static_cast<size_t>(link.to)];
        if (from.lane != to.lane) forkCurve(renderer, {from.x, from.y}, {to.x, to.y}, laneColor(to.lane));
    }
    const UnsavedInfo unsaved = m_unsaved;
    for (size_t i = 0; i < layout.nodes.nodes.size(); ++i) {
        const auto& n = layout.nodes.nodes[i];
        const auto& v = m_takeRows[i].take;
        const NUIColor c = laneColor(n.lane);
        const bool isShown = static_cast<int>(i) == shown;
        if (n.autosave) {  // an autosave: a small filled dot (every history mark is filled, owner 13 Dec)
            renderer.fillCircle({n.x, n.y}, 3.5f, muted);
            continue;
        }
        // A saved version: a lit cap you could pick up; the open one is bigger and carries a ring.
        const float r = n.open ? 10.0f : (isShown ? 9.0f : 7.0f);
        Depth::ObjectLook look;
        look.base = c;
        Depth::object(renderer, {n.x - r, n.y - r, r * 2.0f, r * 2.0f}, r, look);
        // The name over the lane at the top, under it on the lanes below, with the date beneath the name.
        const float labelY = n.lane == 0 ? n.y - 44.0f : n.y + 20.0f;
        const std::string name = v.name.empty() ? v.id : v.name;
        const float nw = renderer.measureText(name, 11.5f).width;
        renderer.drawText(name, {n.x - nw * 0.5f, labelY}, 11.5f, text);
        // The open version says so where the others give their time.
        const std::string when = n.open ? std::string("Open now")
                                        : VersionsTimeline::timeLabel(v.updatedAtMs ? v.updatedAtMs : v.createdAtMs, now);
        const float ww = renderer.measureText(when, 10.0f).width;
        renderer.drawText(when, {n.x - ww * 0.5f, labelY + 16.0f}, 10.0f, n.open ? theme.getColor("accentText") : quiet);
        if (n.open) {
            if (unsaved.steps > 0 || !unsaved.counted) { // the dashed tail: what has been done since the version was saved
                // A number only when it is exact: steps taken back leave no honest count, and the title bar
                // says "Edited" too. A clean, counted zero draws no tail.
                const std::string label = !unsaved.counted
                                              ? std::string("Edited")
                                              : std::to_string(unsaved.steps) +
                                                    (unsaved.steps == 1 ? " unsaved change" : " unsaved changes");
                const float lw = renderer.measureText(label, 11.0f).width;
                const float chipW = lw + 34.0f;
                const auto place = VersionsTimeline::placeTailAndChip(n.x, layout.timeline.x, layout.timeline.right(), chipW, n.y);
                const NUIPoint tailEnd{place.tailEndX, n.y};
                historyDash(renderer, {n.x + 14.0f, n.y}, tailEnd, theme.getColor("warning"));
                renderer.fillCircle(tailEnd, 6.0f, theme.getColor("primary")); // you are here
                const NUIRect chip{std::round(place.chipX), place.chipY, chipW, 28.0f};
                renderer.fillRoundedRect(chip, Depth::Radius::pill(chip.height), theme.getColor("surfaceTertiary"));
                renderer.fillCircle({chip.x + 14.0f, chip.y + 14.0f}, 3.5f, theme.getColor("warning"));
                renderer.drawText(label, {chip.x + 24.0f, chip.y + 8.0f}, 11.0f, text);
            } else {
                renderer.fillCircle({n.x, n.y}, 5.0f, theme.getColor("primary")); // you are here: the version itself
            }
        }
    }
    {   // The time axis: a rule near the bottom with the first version of each day under it.
        const float axisY = layout.timeline.bottom() - 34.0f;
        std::string lastDay;
        for (size_t i = 0; i < layout.nodes.nodes.size(); ++i) {
            const auto& v = m_takeRows[i].take;
            const std::string when = VersionsTimeline::timeLabel(v.createdAtMs, now);
            const std::string day = when.substr(0, when.find(" \xc2\xb7"));
            if (day.empty() || day == lastDay || layout.nodes.nodes[i].autosave) continue;
            lastDay = day;
            renderer.drawText(day, {layout.nodes.nodes[i].x - 12.0f, axisY + 10.0f}, 10.0f, quiet);
        }
    }
    const float unsavedLaneY = std::round(layout.timeline.y + layout.timeline.height * 0.42f);
    if (layout.unsavedTimeline) {
        // Never saved: the history is still here, as the unsaved timeline (owner, 13 Dec 2026). Started -> a tick per
        // step -> you are here; steps taken back stay as dim redo dashes after it. m_steps is newest first.
        const int n = static_cast<int>(m_steps.size());
        int done = 0;
        for (const auto& s : m_steps) if (!s.undone) ++done;
        const float x0 = layout.timeline.x + kLaneColumn + 28.0f, x1 = layout.timeline.right() - 56.0f;
        const auto at = [&](int oldest) { return x0 + (x1 - x0) * static_cast<float>(oldest + 1) / static_cast<float>(n + 1); };
        const float hereX = done > 0 ? at(done - 1) : x0;
        if (n > done) historyDash(renderer, {hereX, unsavedLaneY}, {at(n - 1) + 3.0f, unsavedLaneY}, theme.getColor("textDisabled"));
        if (done > 0) historyDash(renderer, {x0 + 6.0f, unsavedLaneY}, {hereX, unsavedLaneY}, theme.getColor("warning"));
        for (int j = 0; j < n; ++j)
            renderer.fillRect({std::round(at(j)) - 1.0f, unsavedLaneY - 6.0f, 2.0f, 12.0f}, j < done ? theme.getColor("warning") : theme.getColor("textDisabled"));
        renderer.fillCircle({x0, unsavedLaneY}, 6.0f, muted);
        const std::string started = n > 0 ? VersionsTimeline::clockLabel(m_steps.back().atMs) : std::string();
        renderer.drawText(started.empty() ? std::string("Started") : "Started " + started, {x0 - 6.0f, unsavedLaneY + 14.0f}, 10.0f, quiet);
        renderer.fillCircle({hereX, unsavedLaneY}, 7.0f, theme.getColor("primary"));
        const float hw = renderer.measureText("You are here", 10.0f).width;
        renderer.drawText("You are here", {hereX - hw * 0.5f, unsavedLaneY - 26.0f}, 10.0f, theme.getColor("accentText"));
        drawWrapped(renderer, "Everything you do is kept here, even before the first save. Save to make it your first version.",
                    x0, layout.legend.y - 44.0f, std::max(120.0f, layout.timeline.right() - x0 - kPad), 11.0f, quiet);
    } else if (m_takeRows.empty()) {
        const std::string hint = !m_manifestError.empty() ? ("Versions unavailable: " + m_manifestError)
                                                          : "No versions yet. Save one to start the timeline.";
        renderer.drawTextCentered(hint, layout.timeline, 12.0f, quiet);
    }
    renderer.clearClipRect();
    // The branch names stay put while the versions pan under them.
    renderer.fillRect({layout.timeline.x, layout.timeline.y, kLaneColumn, layout.timeline.height}, theme.getColor("timelineBed"));
    for (size_t i = 0; i < layout.nodes.lanes.size(); ++i) {
        const float y = layout.nodes.laneY[i];
        renderer.fillCircle({layout.timeline.x + 18.0f, y}, 3.5f, laneColor(static_cast<int>(i)));
        renderer.drawText(laneLabel(layout.nodes.lanes[i]), {layout.timeline.x + 28.0f, y - 11.0f * 0.62f}, 11.0f, muted);
    }

    if (layout.unsavedTimeline) {
        renderer.fillCircle({layout.timeline.x + 18.0f, unsavedLaneY - 6.0f}, 3.5f, theme.getColor("warning"));
        renderer.drawText("Unsaved timeline", {layout.timeline.x + 28.0f, unsavedLaneY - 6.0f - 11.0f * 0.62f}, 11.0f, text);
        renderer.drawText("Not a version yet", {layout.timeline.x + 28.0f, unsavedLaneY + 6.0f}, 10.0f, quiet);
    }

    // --- Legend.
    float lx = layout.legend.x + kPad;
    const float ly = layout.legend.y + 12.0f;
    renderer.fillCircle({lx + 5.0f, ly + 6.0f}, 5.0f, text);
    renderer.drawText("Saved version", {lx + 16.0f, ly}, 10.5f, quiet);
    lx += 16.0f + renderer.measureText("Saved version", 10.5f).width + 22.0f;
    renderer.fillCircle({lx + 3.5f, ly + 6.0f}, 3.5f, muted);
    renderer.drawText("Autosave", {lx + 13.0f, ly}, 10.5f, quiet);
    lx += 13.0f + renderer.measureText("Autosave", 10.5f).width + 22.0f;
    historyDash(renderer, {lx, ly + 6.0f}, {lx + 21.0f, ly + 6.0f}, theme.getColor("warning"));
    renderer.drawText("Unsaved steps", {lx + 28.0f, ly}, 10.5f, quiet);
    lx += 28.0f + renderer.measureText("Unsaved steps", 10.5f).width + 22.0f;
    renderer.fillCircle({lx + 6.0f, ly + 6.0f}, 6.0f, theme.getColor("primary"));
    renderer.drawText("You are here", {lx + 18.0f, ly}, 10.5f, quiet);

    // --- Dock.
    const float dx = layout.dock.x + kPad, dw = layout.dock.width - kPad * 2.0f;
    // The steps: every undo and redo of the open history, newest first. A click goes there; steps above the current
    // one stay as redo until something changes. Shared by the open version and the unsaved timeline.
    const auto drawSteps = [&](const std::string& heading) {
        renderer.drawText(heading, {dx, layout.stepsList.y - 22.0f}, 10.5f, muted);
        renderer.setClipRect(layout.stepsList);
        for (int i = 0; i < static_cast<int>(m_steps.size()); ++i) {
            const float ry = layout.stepsList.y + static_cast<float>(i) * STEP_ROW_HEIGHT - m_stepScroll;
            if (ry + STEP_ROW_HEIGHT < layout.stepsList.y || ry > layout.stepsList.bottom()) continue;
            const NUIRect row{layout.stepsList.x, ry + 1.0f, layout.stepsList.width, STEP_ROW_HEIGHT - 2.0f};
            const bool undone = m_steps[static_cast<size_t>(i)].undone;
            const bool current = !undone && (i == 0 || m_steps[static_cast<size_t>(i - 1)].undone);
            if (current) renderer.fillRoundedRect(row, 3.0f, theme.getColor("selected"));
            else if (i == m_hoveredStep) renderer.fillRoundedRect(row, 3.0f, theme.getColor("hover"));
            renderer.fillCircle({row.x + 12.0f, row.y + row.height * 0.5f}, 3.0f,
                                undone ? theme.getColor("textDisabled") : theme.getColor("warning"));
            float right = row.right() - 8.0f;
            if (const std::string clock = VersionsTimeline::clockLabel(m_steps[static_cast<size_t>(i)].atMs); !clock.empty()) {
                const float cw = renderer.measureText(clock, 10.0f).width;
                renderer.drawText(clock, {right - cw, std::round(renderer.calculateTextY(row, 10.0f))}, 10.0f, quiet);
                right -= cw + 10.0f;
            }
            const char* tag = current ? "You are here" : undone ? "Redo" : nullptr;
            if (tag) {
                const float tw = renderer.measureText(tag, 9.5f).width;
                renderer.drawText(tag, {right - tw, std::round(renderer.calculateTextY(row, 9.5f))}, 9.5f,
                                  current ? labelOnSelected(text) : quiet);
                right -= tw + 10.0f;
            }
            // The label is cut with an ellipsis before the tag and the time, never under them.
            std::string label = m_steps[static_cast<size_t>(i)].label;
            const float room = right - (row.x + 24.0f);
            if (renderer.measureText(label, 12.0f).width > room) {
                while (label.size() > 1 && renderer.measureText(label + "\xE2\x80\xA6", 12.0f).width > room)
                    AestraUI::HistorySheet::dropLastCharacter(label);  // one whole character, never a split byte
                label += "\xE2\x80\xA6";
            }
            renderer.drawText(label, {row.x + 24.0f, std::round(renderer.calculateTextY(row, 12.0f))}, 12.0f,
                              undone ? quiet : (current || i == m_hoveredStep) ? text : muted);
        }
        if (m_steps.empty()) renderer.drawTextCentered("Nothing done yet", layout.stepsList, 12.0f, quiet);
        renderer.clearClipRect();
        drawWrapped(renderer, "Click a step to go back to it. The steps above it stay as redo until you change something.",
                    dx, layout.stepsList.bottom() + 10.0f, dw, 10.5f, quiet);
    };
    if (m_selectedSnapshot >= 0 && m_selectedSnapshot < static_cast<int>(m_snapshotRows.size())) {
        renderer.fillCircle({dx + 5.0f, layout.dock.y + 36.0f}, 5.0f, theme.getColor("warning"));
        renderer.drawText("Autosave", {dx + 20.0f, layout.dock.y + 27.0f}, 17.0f, text);
        renderer.drawText(m_snapshotRows[static_cast<size_t>(m_selectedSnapshot)].label, {dx, layout.dock.y + 58.0f}, 11.5f, muted);
        renderer.drawText("Work the app kept on its own. Recovering it opens its state in place of the current one.",
                          {dx, layout.dock.y + 86.0f}, 11.5f, muted.withAlpha(0.85f));
    } else if (layout.unsavedTimeline) {
        const float titleY = layout.dock.y + 26.0f;
        renderer.fillCircle({dx + 5.0f, titleY + 9.0f}, 5.0f, theme.getColor("warning"));
        renderer.drawText("Unsaved timeline", {dx + 18.0f, titleY}, 15.0f, text);
        const int stepCount = static_cast<int>(m_steps.size());
        renderer.drawText("Not saved yet  \xc2\xb7  " + std::to_string(stepCount) + (stepCount == 1 ? " step" : " steps"),
                          {dx + 18.0f, titleY + 22.0f}, 10.5f, quiet);
        drawSteps("Steps on the unsaved timeline");
    } else if (shown >= 0) {
        const auto& v = m_takeRows[static_cast<size_t>(shown)].take;
        const int lane = static_cast<int>(std::find(layout.nodes.lanes.begin(), layout.nodes.lanes.end(), v.branch.empty() ? "Main" : v.branch) - layout.nodes.lanes.begin());
        const NUIColor c = laneColor(lane);
        const float titleY = layout.dock.y + 26.0f;
        // Heading: the lane's dot and the name; under it, quietly, the lane, whether it is open, and when.
        renderer.fillCircle({dx + 5.0f, titleY + 9.0f}, 5.0f, c);
        const bool renaming = m_renameActive && m_renameTakeId == v.id;
        const std::string title = renaming ? m_renameBuffer + "|" : (v.name.empty() ? v.id : v.name);
        renderer.drawText(title, {dx + 18.0f, titleY}, 15.0f, text);
        const std::string when = VersionsTimeline::timeLabel(v.updatedAtMs ? v.updatedAtMs : v.createdAtMs, now);
        renderer.drawText(laneLabel(v.branch) + (v.active ? "  \xc2\xb7  open  \xc2\xb7  " : "  \xc2\xb7  saved  \xc2\xb7  ") + when,
                          {dx + 18.0f, titleY + 22.0f}, 10.5f, quiet);

        if (const auto* bounce = getDockBounce()) {  // the bounce: play it, see its shape and loudness
            const NUIRect& c = layout.bounceCard;
            Depth::bed(renderer, c, Depth::Radius::medium);
            const bool playing = m_bouncePlaying && m_bouncePlaying(bounce->path);
            const NUIRect& pb = layout.bouncePlay;
            renderer.fillCircle({pb.x + pb.width * 0.5f, pb.y + pb.height * 0.5f}, pb.width * 0.5f, theme.getColor(m_hoveredButton == "bounce-play" ? "hoverSelected" : "selected"));
            const NUIPoint pc{pb.x + pb.width * 0.5f, pb.y + pb.height * 0.5f};
            if (playing) {
                renderer.fillRect({pc.x - 6.0f, pc.y - 6.0f, 4.0f, 12.0f}, NUIColor::white());
                renderer.fillRect({pc.x + 2.0f, pc.y - 6.0f, 4.0f, 12.0f}, NUIColor::white());
            } else {
                for (int col = 0; col < 11; ++col) {  // a play triangle, one column at a time
                    const float half = 7.0f * (1.0f - static_cast<float>(col) / 11.0f);
                    renderer.fillRect({pc.x - 4.0f + static_cast<float>(col), pc.y - half, 1.0f, half * 2.0f}, NUIColor::white());
                }
            }
            renderer.drawText("Bounce  \xc2\xb7  " + VersionBounce::lengthLabel(bounce->info.seconds), {pb.right() + 12.0f, pb.y + 9.0f}, 12.0f, text);
            char lufs[24];
            std::snprintf(lufs, sizeof lufs, "%.1f LUFS", bounce->info.lufs);
            const float lw = renderer.measureText(lufs, 11.0f).width;
            renderer.drawText(lufs, {c.right() - 16.0f - lw, pb.y + 10.0f}, 11.0f, theme.getColor("accentCyan"));
            const float barsX = c.x + 16.0f, barsW = c.width - 32.0f, mid = c.y + 82.0f;
            const size_t n = bounce->info.peaks.size();
            const float slot = barsW / static_cast<float>(std::max<size_t>(n, 1));
            for (size_t i = 0; i < n; ++i) {
                const float h = std::max(2.0f, bounce->info.peaks[i] * 44.0f);
                renderer.fillRect({barsX + slot * static_cast<float>(i), mid - h * 0.5f, std::max(1.0f, slot - 2.0f), h}, theme.getColor("accentCyan").withAlpha(0.75f));
            }
        }
        if (v.active) {
            drawSteps("Steps in this version");
        } else {
            // An older version: its notes and its read-only log. Going back into it means opening it.
            float y = layout.stepsList.y - 26.0f;
            if (!v.notes.empty()) {
                renderer.drawText("Notes on this version", {dx, y}, 10.5f, muted);
                y += 20.0f;
                for (const auto& n : v.notes) { renderer.drawText(n.text, {dx, y}, 12.0f, text); y += 22.0f; }
                y += 10.0f;
            }
            renderer.drawText("Steps in this version", {dx, y}, 10.5f, muted);
            y += 22.0f;
            std::string line;
            for (const auto& s : v.steps) line += (line.empty() ? "" : "  \xc2\xb7  ") + s.label;
            if (line.empty()) line = "This version was saved before steps were recorded.";
            // Wrap the log at the dock width on the separator or a space.
            float lineW = 0.0f; std::string cur;
            size_t pos = 0;
            while (pos < line.size() && y < layout.buttons.front().rect.y - 40.0f) {
                size_t end = line.find(' ', pos);
                if (end == std::string::npos) end = line.size();
                const std::string word = line.substr(pos, end - pos) + " ";
                const float ww2 = renderer.measureText(word, 12.0f).width;
                if (lineW + ww2 > dw && !cur.empty()) { renderer.drawText(cur, {dx, y}, 12.0f, muted); y += 20.0f; cur.clear(); lineW = 0.0f; }
                cur += word; lineW += ww2; pos = end + 1;
            }
            if (!cur.empty()) { renderer.drawText(cur, {dx, y}, 12.0f, muted); y += 28.0f; }
            std::string forks;
            for (const auto& c : m_takeRows) // branches that started from this version
                if (c.take.parentId == v.id && c.take.branch != v.branch) forks += (forks.empty() ? "" : ", ") + (c.take.branch.empty() ? c.take.name : c.take.branch);
            if (!forks.empty()) renderer.drawText("Alts from here: " + forks + ". Open this version to work inside it.", {dx, y}, 11.0f, muted.withAlpha(0.75f));
        }
    }
    // One accent action in the panel (Save version, top right): the dock's buttons are soft pills.
    for (const auto& b : layout.buttons) drawButton(b.rect, b.label, false, b.danger, m_hoveredButton == b.id);

    // Recovery snapshots (the app's automatic saves), when there are any.
    if (!m_snapshotRows.empty()) {
        renderer.drawText("Rescued sessions", {dx, layout.snapshotHeader.y + 6.0f}, 10.5f, muted);
        for (int i = 0; i < static_cast<int>(m_snapshotRows.size()); ++i) {
            const NUIRect row{dx - 8.0f, layout.snapshotList.y + static_cast<float>(i) * SNAPSHOT_ROW_HEIGHT + 1.0f, dw + 16.0f, SNAPSHOT_ROW_HEIGHT - 2.0f};
            if (i == m_selectedSnapshot) renderer.fillRoundedRect(row, 6.0f, theme.getColor("selected"));
            else if (i == m_hoveredSnapshot) renderer.fillRoundedRect(row, 6.0f, theme.getColor("hover"));
            const bool chosen = i == m_selectedSnapshot;
            renderer.fillCircle({dx + 4.0f, row.y + row.height * 0.5f}, 3.5f, chosen ? labelOnSelected(theme.getColor("warning")) : theme.getColor("warning"));
            renderer.drawText(m_snapshotRows[static_cast<size_t>(i)].label, {dx + 18.0f, std::round(renderer.calculateTextY(row, 11.0f))}, 11.0f, chosen ? labelOnSelected(muted) : muted);
        }
    }

    if (!m_statusText.empty()) {
        renderer.fillRect(layout.statusLine, theme.getColor("warning").withAlpha(0.14f));
        renderer.drawText(m_statusText, {bounds.x + 16.0f, layout.statusLine.y + 3.0f}, 10.0f, theme.getColor("warning"));
    }
    if (m_bring) m_bring->draw(renderer, bringArea(), m_hoveredButton);
}

bool TakesPanel::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible()) return false;
    if (isMinimized()) return WindowPanel::onMouseEvent(event);

    if (m_bring) {  // the card is modal over the panel: it takes every mouse event
        const auto l = m_bring->layout(bringArea());
        if (event.type == NUIMouseEventType::Move) {
            m_hoveredButton.clear();
            if (l.bringButton.contains(event.position)) m_hoveredButton = "bring";
            if (l.listenButton.width > 0.0f && l.listenButton.contains(event.position)) m_hoveredButton = "listen";
            if (l.cancelButton.contains(event.position)) m_hoveredButton = "cancel";
            setDirty(true);
        } else if (event.type == NUIMouseEventType::Scroll && l.list.contains(event.position)) {
            m_bring->scrollBy(bringArea(), -event.wheelDelta * AestraUI::kWheelNotchPx);
            setDirty(true);
        } else if (event.pressed && event.button == NUIMouseButton::Left) {
            if (l.cancelButton.contains(event.position)) closeBringOver();
            else if (l.bringButton.contains(event.position)) confirmBringOver();
            else if (l.listenButton.width > 0.0f && l.listenButton.contains(event.position)) { if (m_onToggleBounce && !m_bring->listenPath.empty()) m_onToggleBounce(m_bring->listenPath); setDirty(true); }
            else if (const int row = m_bring->rowAt(l, event.position); row >= 0) { m_bring->toggle(row); setDirty(true); }
            else if (!l.card.contains(event.position)) closeBringOver();
        }
        return bringArea().contains(event.position) || WindowPanel::onMouseEvent(event);
    }

    const Layout layout = computeLayout();

    if (event.type == NUIMouseEventType::Move) {
        m_hoveredStep = stepRowAt(event.position, layout);
        m_hoveredSnapshot = snapshotRowAt(event.position, layout);
        m_hoveredButton.clear();
        if (layout.branchButton.contains(event.position)) m_hoveredButton = "bar-branch";
        if (layout.saveButton.contains(event.position)) m_hoveredButton = "bar-save";
        for (const auto& b : layout.buttons) if (b.rect.contains(event.position)) m_hoveredButton = b.id;
        if (layout.bounceCard.width > 0.0f && layout.bouncePlay.contains(event.position)) m_hoveredButton = "bounce-play";
    }

    if (event.type == NUIMouseEventType::Scroll && layout.timeline.contains(event.position) && layout.nodes.maxScroll > 0.0f) {
        m_timelineScroll = std::clamp(m_timelineScroll - event.wheelDelta * AestraUI::kWheelNotchPx, 0.0f, layout.nodes.maxScroll);
        setDirty(true);
        return true;
    }
    if (event.type == NUIMouseEventType::Scroll && layout.stepsList.contains(event.position)) {
        const float contentH = static_cast<float>(m_steps.size()) * STEP_ROW_HEIGHT;
        m_stepScroll = std::clamp(m_stepScroll - event.wheelDelta * AestraUI::kWheelNotchPx, 0.0f, std::max(0.0f, contentH - layout.stepsList.height));
        setDirty(true);
        return true;
    }

    if (event.pressed && event.button == NUIMouseButton::Left) {
        if (layout.saveButton.contains(event.position)) { requestCreateTake(); return true; }
        if (layout.branchButton.contains(event.position)) {
            // Branch from the version in the dock (selected, else the open one).
            requestBranchSelected();
            return true;
        }
        for (const auto& b : layout.buttons)
            if (b.rect.contains(event.position)) { runDockAction(b.id); return true; }
        if (layout.bounceCard.width > 0.0f && layout.bouncePlay.contains(event.position)) {
            if (const auto* bounce = getDockBounce(); bounce && m_onToggleBounce) m_onToggleBounce(bounce->path);
            setDirty(true);
            return true;
        }

        const int node = event.position.x < layout.timeline.x + kLaneColumn ? -1 : VersionsTimeline::nodeAt(layout.nodes, event.position);
        if (node >= 0) {
            selectTake(node);
            if (event.type == NUIMouseEventType::DoubleClick && !m_takeRows[static_cast<size_t>(node)].take.active) requestOpenSelected();
            return true;
        }
        const int snap = snapshotRowAt(event.position, layout);
        if (snap >= 0) { selectSnapshot(snap); return true; }
        const int step = stepRowAt(event.position, layout);
        if (step >= 0 && m_onStepActivated) {
            m_onStepActivated(m_steps[static_cast<size_t>(step)]);
            refreshTakes();
            return true;
        }
        if (layout.timeline.contains(event.position)) { selectTake(-1); return true; }
    }
    return WindowPanel::onMouseEvent(event);
}

// Selection System Spec slice 3: a picked version or snapshot is the one selection. Rows are keyed by the version's id
// and the snapshot's path (never a row index), so a refresh that reorders rows names the same selection.
uint64_t TakesPanel::takeSelectionKey(const std::string& takeId) { return selectionIdFromString(takeId, 'T'); }
uint64_t TakesPanel::snapshotSelectionKey(const std::string& path) { return selectionIdFromString(path, 'S'); }

void TakesPanel::setSelectionModel(SelectionModel* model) {
    if (model == m_selectionModel) return;
    m_selectionSub.reset();
    m_selectionModel = model;
    if (!m_selectionModel) return;
    m_selectionSub = m_selectionModel->subscribe([this](const SelectionChange&) { onSelectionModelChanged(); });
    onSelectionModelChanged();
}

void TakesPanel::pushSelection(Reason reason) {
    if (!m_selectionModel) return;
    uint64_t id = 0;
    if (m_selectedTake >= 0 && m_selectedTake < static_cast<int>(m_takeRows.size()))
        id = takeSelectionKey(m_takeRows[static_cast<size_t>(m_selectedTake)].take.id);
    else if (m_selectedSnapshot >= 0 && m_selectedSnapshot < static_cast<int>(m_snapshotRows.size()))
        id = snapshotSelectionKey(m_snapshotRows[static_cast<size_t>(m_selectedSnapshot)].path);
    const auto& active = m_selectionModel->active();
    m_pushingSelection = true;
    if (id != 0) m_selectionModel->select(SelectionSurface::Takes, {id}, SelectMode::Replace, reason);
    else if (active && active->surface == SelectionSurface::Takes) m_selectionModel->clear(reason);
    m_pushingSelection = false;
}

void TakesPanel::onSelectionModelChanged() {
    if (m_pushingSelection || !m_selectionModel) return;
    const auto& active = m_selectionModel->active();
    if (active && active->surface == SelectionSurface::Takes) return;  // ours; the rows already show it
    // Another surface took the selection (or it was cleared): no version or snapshot stays selected (decision 1).
    if (m_selectedTake < 0 && m_selectedSnapshot < 0) return;
    if (m_renameActive) cancelRename();
    m_selectedTake = -1;
    m_selectedSnapshot = -1;
    setDirty(true);
}

} // namespace Audio
} // namespace Aestra
