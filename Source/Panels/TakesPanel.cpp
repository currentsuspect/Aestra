// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "../AestraUI/Core/NUISkin.h"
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
#include <utility>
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
// The dock's parts (VersionsDock stacks them).
constexpr float kHeaderHeight = 44.0f;      ///< the version's name and, under it, its lane and when
constexpr float kBounceCardHeight = 112.0f;
constexpr float kSectionHeading = 24.0f;    ///< a small heading over a list ("Steps in this version")
constexpr float kRescuedHeading = 26.0f;
constexpr float kHintSize = 10.5f, kHintLine = 16.0f;   ///< the steps' note
constexpr float kLogSize = 12.0f, kLogLine = 20.0f;     ///< an older version's log
constexpr float kNoteLine = 22.0f;                      ///< one of its notes
constexpr float kForkSize = 11.0f, kForkLine = 17.0f;   ///< the alts that started from it
constexpr float kBodySize = 11.5f, kBodyLine = 17.0f;   ///< an autosave's note
const char* const kStepsHint = "Click a step to go back to it. The steps above it stay as redo until you change something.";
const char* const kAutosaveNote = "Work the app kept on its own. Recovering it opens its state in place of the current one.";

/// @p text broken into lines no wider than @p width (no-bleed: copy never runs past its box). With no renderer
/// (layout before the first frame) the width of a line is estimated from its length.
std::vector<std::string> wrapLines(NUIRenderer* r, const std::string& text, float width, float size) {
    const auto measure = [&](const std::string& s) {
        return r ? r->measureText(s, size).width : static_cast<float>(s.size()) * size * 0.55f;
    };
    std::vector<std::string> lines;
    std::string line;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find(' ', pos);
        if (end == std::string::npos) end = text.size();
        const std::string word = text.substr(pos, end - pos);
        const std::string tryLine = line.empty() ? word : line + " " + word;
        if (!line.empty() && measure(tryLine) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = tryLine;
        }
        pos = end + 1;
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

/// @p text cut with an ellipsis so it fits @p width.
std::string fitText(NUIRenderer& r, std::string text, float width, float size) {
    if (r.measureText(text, size).width <= width) return text;
    while (text.size() > 1 && r.measureText(text + "\xE2\x80\xA6", size).width > width)
        AestraUI::HistorySheet::dropLastCharacter(text);  // one whole character, never a split byte
    return text + "\xE2\x80\xA6";
}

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
    float used = 0.0f;
    for (const auto& line : wrapLines(&r, text, width, size)) { r.drawText(line, {x, y + used}, size, color); used += lineH; }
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
    return layout.dock.contains(out);
}

TakesPanel::DockParts TakesPanel::getDockParts() const {
    const Layout layout = computeLayout();
    DockParts parts;
    parts.dock = layout.dock;
    parts.header = layout.column.parts[VersionsDock::Header];
    parts.bounce = layout.column.parts[VersionsDock::Bounce];
    parts.actions = layout.column.parts[VersionsDock::Actions];
    parts.detail = layout.column.parts[VersionsDock::Detail];
    parts.rescued = layout.column.parts[VersionsDock::Rescued];
    parts.scroll = layout.column.scroll;
    parts.maxScroll = layout.column.maxScroll;
    return parts;
}

void TakesPanel::scrollDock(float pixels) {
    if (m_renameActive)
        return; // the name being typed stays in view
    m_dockScroll = std::clamp(m_dockScroll + pixels, 0.0f, computeLayout().column.maxScroll);
    setDirty(true);
}

bool TakesPanel::getDockButtonCenter(const std::string& id, NUIPoint& out) const {
    const Layout layout = computeLayout();
    for (const auto& b : layout.buttons) {
        if (b.id != id) continue;
        out = {b.rect.x + b.rect.width * 0.5f, b.rect.y + b.rect.height * 0.5f};
        return layout.dock.contains(out);
    }
    return false;
}

bool TakesPanel::getSnapshotRowCenter(int index, NUIPoint& out) const {
    const Layout layout = computeLayout();
    if (index < 0 || index >= static_cast<int>(m_snapshotRows.size())) return false;
    out = {layout.snapshotList.x + layout.snapshotList.width * 0.5f,
           layout.snapshotList.y + (static_cast<float>(index) + 0.5f) * SNAPSHOT_ROW_HEIGHT};
    return layout.dock.contains(out);
}

TakesPanel::DetailKind TakesPanel::detailKind() const {
    if (m_selectedSnapshot >= 0 && m_selectedSnapshot < static_cast<int>(m_snapshotRows.size())) return DetailKind::Autosave;
    if (m_takeRows.empty()) return m_manifestError.empty() ? DetailKind::Steps : DetailKind::None;  // the unsaved timeline
    const int shown = getDockVersion();
    if (shown < 0) return DetailKind::None;
    return m_takeRows[static_cast<size_t>(shown)].take.active ? DetailKind::Steps : DetailKind::OlderVersion;
}

std::string TakesPanel::measureKey(DetailKind kind, float width) const {
    const int shown = getDockVersion();
    std::string key = std::to_string(static_cast<int>(kind)) + "|" + std::to_string(static_cast<int>(width)) + "|";
    if (kind == DetailKind::OlderVersion && shown >= 0) {
        const auto& v = m_takeRows[static_cast<size_t>(shown)].take;
        key += v.id + "|" + std::to_string(v.steps.size()) + "|" + std::to_string(v.notes.size()) + "|" + std::to_string(m_takeRows.size());
    }
    return key;
}

TakesPanel::DetailText TakesPanel::buildDetailText(NUIRenderer* renderer, float width) const {
    DetailText text;
    switch (detailKind()) {
    case DetailKind::Steps:
        text.hint = wrapLines(renderer, kStepsHint, width, kHintSize);
        break;
    case DetailKind::Autosave:
        text.body = wrapLines(renderer, kAutosaveNote, width, kBodySize);
        break;
    case DetailKind::OlderVersion: {
        // An older version: its notes and its read-only log. Going back into it means opening it.
        const auto& v = m_takeRows[static_cast<size_t>(getDockVersion())].take;
        for (const auto& n : v.notes) text.notes.push_back(n.text);
        std::string line;
        for (const auto& s : v.steps) line += (line.empty() ? "" : " \xc2\xb7 ") + s.label;
        if (line.empty()) line = "This version was saved before steps were recorded.";
        text.logLines = wrapLines(renderer, line, width, kLogSize);
        std::string forks;
        for (const auto& c : m_takeRows) // branches that started from this version
            if (c.take.parentId == v.id && c.take.branch != v.branch) forks += (forks.empty() ? "" : ", ") + (c.take.branch.empty() ? c.take.name : c.take.branch);
        if (!forks.empty()) text.forkLines = wrapLines(renderer, "Alts from here: " + forks + ". Open this version to work inside it.", width, kForkSize);
        break;
    }
    case DetailKind::None:
        break;
    }
    return text;
}

float TakesPanel::detailHeight(const DetailText& text, DetailKind kind) const {
    switch (kind) {
    case DetailKind::Steps:
        return kSectionHeading + static_cast<float>(std::max<size_t>(m_steps.size(), 1)) * STEP_ROW_HEIGHT + 10.0f +
               static_cast<float>(text.hint.size()) * kHintLine;
    case DetailKind::Autosave:
        return static_cast<float>(text.body.size()) * kBodyLine;
    case DetailKind::OlderVersion: {
        float h = 0.0f;
        if (!text.notes.empty()) h += kSectionHeading + static_cast<float>(text.notes.size()) * kNoteLine + 10.0f;
        h += kSectionHeading + static_cast<float>(text.logLines.size()) * kLogLine;
        if (!text.forkLines.empty()) h += 8.0f + static_cast<float>(text.forkLines.size()) * kForkLine;
        return h;
    }
    case DetailKind::None:
        break;
    }
    return 0.0f;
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

    // The dock: one column that scrolls as a whole (VersionsDock). The version's name, its bounce, what you can do
    // with it, its steps (or its notes and log), then the rescued sessions. Each part takes the room it needs, so on a
    // short panel the column scrolls instead of the parts landing on top of each other.
    const int shown = getDockVersion();
    const float dw = std::max(0.0f, layout.dock.width - VersionsDock::kSideInset * 2.0f);
    layout.unsavedTimeline = m_takeRows.empty() && m_manifestError.empty() && m_selectedSnapshot < 0;
    layout.showSteps = layout.unsavedTimeline ||
                       (m_selectedSnapshot < 0 && shown >= 0 && m_takeRows[static_cast<size_t>(shown)].take.active);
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
    // Buttons wrap onto more rows when the dock is narrow.
    const float charW = 7.0f;
    std::vector<DockButton> btns;
    std::vector<int> rowOf;
    int row = 0;
    float bx = 0.0f;
    for (const auto& d : defs) {
        const float bw = std::min(dw, d.second.first.size() * charW + 28.0f);
        if (bx + bw > dw && bx > 0.0f) { bx = 0.0f; ++row; }
        btns.push_back({d.first, d.second.first, NUIRect(bx, 0.0f, bw, 30.0f), (d.second.second & 1) != 0, (d.second.second & 2) != 0});
        rowOf.push_back(row);
        bx += bw + 8.0f;
    }
    const bool hasBounce = getDockBounce() != nullptr;
    const DetailKind kind = detailKind();
    float detailH = 0.0f;
    if (kind != DetailKind::None) {
        const std::string key = measureKey(kind, dw);
        detailH = (key == m_measuredFor && m_measuredDetail >= 0.0f) ? m_measuredDetail : detailHeight(buildDetailText(nullptr, dw), kind);
    }

    VersionsDock::Input in;
    in.dock = layout.dock;
    in.scroll = m_dockScroll;
    in.heights[VersionsDock::Header] = (m_selectedSnapshot >= 0 || layout.unsavedTimeline || shown >= 0) ? kHeaderHeight : 0.0f;
    in.heights[VersionsDock::Bounce] = hasBounce ? kBounceCardHeight : 0.0f;
    in.heights[VersionsDock::Actions] = btns.empty() ? 0.0f : 30.0f + static_cast<float>(row) * 36.0f;
    in.heights[VersionsDock::Detail] = detailH;
    in.heights[VersionsDock::Rescued] = m_snapshotRows.empty() ? 0.0f : kRescuedHeading + static_cast<float>(m_snapshotRows.size()) * SNAPSHOT_ROW_HEIGHT;
    layout.column = VersionsDock::layout(in);

    const NUIRect& actions = layout.column.parts[VersionsDock::Actions];
    for (size_t i = 0; i < btns.size(); ++i) {
        btns[i].rect.x += actions.x;
        btns[i].rect.y = actions.y + static_cast<float>(rowOf[i]) * 36.0f;
    }
    layout.buttons = std::move(btns);
    if (hasBounce) {
        layout.bounceCard = layout.column.parts[VersionsDock::Bounce];
        layout.bouncePlay = NUIRect(layout.bounceCard.x + 16.0f, layout.bounceCard.y + 12.0f, 34.0f, 34.0f);
    }
    if (layout.showSteps) {
        const NUIRect& detail = layout.column.parts[VersionsDock::Detail];
        const float rows = static_cast<float>(std::max<size_t>(m_steps.size(), 1));
        layout.stepsList = NUIRect(detail.x, detail.y + kSectionHeading, detail.width, rows * STEP_ROW_HEIGHT);
    }
    if (!m_snapshotRows.empty()) {
        const NUIRect& rescued = layout.column.parts[VersionsDock::Rescued];
        layout.snapshotHeader = NUIRect(layout.dock.x, rescued.y, layout.dock.width, kRescuedHeading - 2.0f);
        layout.snapshotList = NUIRect(layout.dock.x, rescued.y + kRescuedHeading, layout.dock.width,
                                      static_cast<float>(m_snapshotRows.size()) * SNAPSHOT_ROW_HEIGHT);
    }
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
    if (m_snapshotRows.empty() || !layout.dock.contains(point) || !layout.snapshotList.contains(point)) return -1;
    const int index = static_cast<int>((point.y - layout.snapshotList.y) / SNAPSHOT_ROW_HEIGHT);
    return (index >= 0 && index < static_cast<int>(m_snapshotRows.size())) ? index : -1;
}

bool TakesPanel::getStepRowCenter(int index, NUIPoint& out) const {
    const Layout layout = computeLayout();
    if (!layout.showSteps || index < 0 || index >= static_cast<int>(m_steps.size())) return false;
    out = {layout.stepsList.x + layout.stepsList.width * 0.5f,
           layout.stepsList.y + (static_cast<float>(index) + 0.5f) * STEP_ROW_HEIGHT};
    return layout.dock.contains(out);  // scrolled out of the dock: not on screen
}

int TakesPanel::stepRowAt(const NUIPoint& point, const Layout& layout) const {
    if (!layout.showSteps || !layout.dock.contains(point) || !layout.stepsList.contains(point)) return -1;
    const int index = static_cast<int>((point.y - layout.stepsList.y) / STEP_ROW_HEIGHT);
    return (index >= 0 && index < static_cast<int>(m_steps.size())) ? index : -1;
}

void TakesPanel::selectTake(int index) {
    if (index < -1 || index >= static_cast<int>(m_takeRows.size())) index = -1;
    if (m_renameActive && index != m_selectedTake) cancelRename();
    m_selectedTake = index;
    if (index >= 0) m_selectedSnapshot = -1;
    m_dockScroll = 0.0f;  // the dock starts at the version's name
    setDirty(true);
    pushSelection(Reason::Click);
}

void TakesPanel::selectSnapshot(int index) {
    if (index < -1 || index >= static_cast<int>(m_snapshotRows.size())) index = -1;
    if (m_renameActive) cancelRename();
    m_selectedSnapshot = index;
    if (index >= 0) m_selectedTake = -1;
    m_dockScroll = 0.0f;  // the dock starts at the autosave's name, with Recover right under it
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

void TakesPanel::toggleBounce(const std::string& path) {
    if (!m_onToggleBounce)
        return;
    m_startedBounce = m_onToggleBounce(path) ? path : std::string();
}

void TakesPanel::onClosed() {
    // Only the bounce this panel started, and only while it still plays: a toggle on anything else would start it.
    const std::string started = std::exchange(m_startedBounce, std::string());
    if (!started.empty() && m_bouncePlaying && m_bouncePlaying(started) && m_onToggleBounce)
        m_onToggleBounce(started); // it is the one playing, so the toggle stops it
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
    m_dockScroll = 0.0f; // the name being typed is at the top of the dock, and stays there until the edit ends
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
    Layout measured = computeLayout();
    // The dock's wrapped copy is measured with the renderer, so its part gets its real height; when that differs from
    // the estimate the layout is taken again before anything is drawn.
    const DetailKind detail = detailKind();
    const float detailW = std::max(0.0f, measured.dock.width - VersionsDock::kSideInset * 2.0f);
    const DetailText detailText = buildDetailText(&renderer, detailW);
    if (detail != DetailKind::None) {
        const std::string key = measureKey(detail, detailW);
        const float h = detailHeight(detailText, detail);
        if (key != m_measuredFor || h != m_measuredDetail) {
            m_measuredFor = key;
            m_measuredDetail = h;
            measured = computeLayout();
        }
    }
    m_dockScroll = measured.column.scroll;  // a shorter column (fewer steps, a narrower panel) pulls the scroll back
    const Layout& layout = measured;
    const NUIColor text = theme.getColor("textPrimary");
    const NUIColor muted = theme.getColor("textSecondary");
    const NUIColor quiet = theme.getColor("textMuted");
    const uint64_t now = nowMs();
    const int shown = getDockVersion();

    // One world with the close prompt and the recovery card (canvas 9DiuPEuniZKskvFKSMqJQJ, 13 Dec 2026): the bar and
    // the dock sit on the panel colour, the map on one flat bed that runs edge to edge (no sunk inner box), hairlines between.
    renderer.fillRect(NUIRect(bounds.x, layout.bar.y, bounds.width, bounds.bottom() - layout.bar.y), theme.getColor(AestraUI::Skin::dark() ? "backgroundSecondary" : "backgroundPrimary"));
    const bool skin = AestraUI::Skin::dark();
    const NUIRect map{layout.timeline.x, layout.timeline.y, layout.timeline.width, layout.legend.bottom() - layout.timeline.y};
    if (skin) { // the map is a well with the panel round it
        Depth::bed(renderer, {map.x + 8.0f, map.y, map.width - 8.0f, map.height - 8.0f}, 8.0f);
    } else {
        renderer.fillRect(map, theme.getColor("timelineBed"));
        renderer.fillRect(NUIRect(bounds.x, layout.timeline.y - 1.0f, bounds.width, 1.0f), theme.getColor("divider"));
        renderer.fillRect(NUIRect(layout.dock.x - 1.0f, layout.dock.y, 1.0f, layout.dock.height), theme.getColor("divider"));
    }

    // --- Top bar: what this is, the project, the open branch; the two verbs you reach for most.
    int openRow = -1;
    for (int i = 0; i < static_cast<int>(m_takeRows.size()); ++i) if (m_takeRows[static_cast<size_t>(i)].take.active) openRow = i;
    const float barMid = layout.bar.y + 26.0f;
    renderer.drawText("Versions", {layout.bar.x + kPad, renderer.labelTop(barMid, 16.0f, barMid - 16.0f * 0.62f)}, 16.0f, text);
    float cx = layout.bar.x + kPad + renderer.measureText("Versions", 16.0f).width + 10.0f;
    const std::string project = m_projectNameProvider ? m_projectNameProvider() : std::string();
    if (!project.empty()) {
        renderer.drawText(project, {cx, renderer.labelTop(barMid, 12.0f, barMid - 12.0f * 0.62f)}, 12.0f, quiet);
        cx += renderer.measureText(project, 12.0f).width + 12.0f;
    }
    if (openRow >= 0) {
        const auto& open = m_takeRows[static_cast<size_t>(openRow)].take;
        const std::string branch = open.branch.empty() ? "Main" : open.branch;
        // The open lane as a field: a sunk pill with the lane's dot.
        const float bw = renderer.measureText(laneLabel(branch), 12.0f).width + 36.0f;
        const NUIRect chip{cx, barMid - 14.0f, bw, 28.0f};
        Depth::bed(renderer, chip, Depth::Radius::button(chip.height));
        const int lane = static_cast<int>(std::find(layout.nodes.lanes.begin(), layout.nodes.lanes.end(), branch) - layout.nodes.lanes.begin());
        renderer.fillCircle({chip.x + 16.0f, barMid}, 4.0f, laneColor(lane));
        renderer.drawText(laneLabel(branch), {chip.x + 26.0f, renderer.labelTop(barMid, 12.0f, barMid - 12.0f * 0.62f)}, 12.0f, text);
    }
    const auto drawButton = [&](const NUIRect& r, const std::string& label, bool primary, bool danger, bool hot) {
        // Soft pills; Save version is the panel's one accent action.
        const NUIColor fill = primary ? theme.getColor(hot ? "hoverSelected" : "selected")
                                      : theme.getColor(hot ? "surfaceRaised" : "surfaceTertiary");
        if (skin && primary) Depth::lightKey(renderer, r, Depth::Radius::button(r.height), hot);
        else if (skin) Depth::key(renderer, r, Depth::Radius::button(r.height), hot);
        else renderer.fillRoundedRect(r, Depth::Radius::button(r.height), fill);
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
                if (skin) Depth::card(renderer, chip, Depth::Radius::button(chip.height));
                else renderer.fillRoundedRect(chip, Depth::Radius::button(chip.height), theme.getColor("surfaceTertiary"));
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
        renderer.drawText("You are here", {std::max(layout.timeline.x + kLaneColumn + 6.0f, hereX - hw * 0.5f), unsavedLaneY - 26.0f}, 10.0f, theme.getColor("accentText"));
        drawWrapped(renderer, "Everything you do is kept here, even before the first save. Save to make it your first version.",
                    x0, layout.legend.y - 44.0f, std::max(120.0f, layout.timeline.right() - x0 - kPad), 11.0f, quiet);
    } else if (m_takeRows.empty()) {
        const std::string hint = !m_manifestError.empty() ? ("Versions unavailable: " + m_manifestError)
                                                          : "No versions yet. Save one to start the timeline.";
        renderer.drawTextCentered(hint, layout.timeline, 12.0f, quiet);
    }
    renderer.clearClipRect();
    // The branch names stay put while the versions pan under them.
    const float inset = skin ? 10.0f : 0.0f; // clear of the well's round corner
    renderer.fillRect({layout.timeline.x + inset, layout.timeline.y + inset, kLaneColumn - inset, layout.timeline.height - inset * 2.0f}, theme.getColor("timelineBed"));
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
    const float ly = layout.legend.y + (Skin::dark() ? 6.0f : 12.0f);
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

    // --- Dock: one column (VersionsDock) clipped to the dock, so a part scrolled past its edge never draws outside it.
    const NUIRect& headerPart = layout.column.parts[VersionsDock::Header];
    const NUIRect& detailPart = layout.column.parts[VersionsDock::Detail];
    const NUIRect& rescuedPart = layout.column.parts[VersionsDock::Rescued];
    const float dx = headerPart.width > 0.0f ? headerPart.x : layout.dock.x + VersionsDock::kSideInset;
    const float dw = std::max(0.0f, layout.dock.width - VersionsDock::kSideInset * 2.0f);
    const auto visible = [&](float top, float height) { return top + height >= layout.dock.y && top <= layout.dock.bottom(); };
    renderer.setClipRect(layout.dock);
    // The steps: every undo and redo of the open history, newest first. A click goes there; steps above the current
    // one stay as redo until something changes. Shared by the open version and the unsaved timeline.
    const auto drawSteps = [&](const std::string& heading) {
        renderer.drawText(heading, {dx, detailPart.y + 4.0f}, 10.5f, muted);
        for (int i = 0; i < static_cast<int>(m_steps.size()); ++i) {
            const float ry = layout.stepsList.y + static_cast<float>(i) * STEP_ROW_HEIGHT;
            if (!visible(ry, STEP_ROW_HEIGHT)) continue;
            const NUIRect row{layout.stepsList.x, ry + 1.0f, layout.stepsList.width, STEP_ROW_HEIGHT - 2.0f};
            const bool undone = m_steps[static_cast<size_t>(i)].undone;
            const bool current = !undone && (i == 0 || m_steps[static_cast<size_t>(i - 1)].undone);
            Depth::listRow(renderer, row, current, i == m_hoveredStep);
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
            const std::string label = fitText(renderer, m_steps[static_cast<size_t>(i)].label, right - (row.x + 24.0f), 12.0f);
            renderer.drawText(label, {row.x + 24.0f, std::round(renderer.calculateTextY(row, 12.0f))}, 12.0f,
                              undone ? quiet : (current || i == m_hoveredStep) ? text : muted);
        }
        if (m_steps.empty()) renderer.drawTextCentered("Nothing done yet", layout.stepsList, 12.0f, quiet);
        float hy = layout.stepsList.bottom() + 10.0f;
        for (const auto& line : detailText.hint) { renderer.drawText(line, {dx, hy}, kHintSize, quiet); hy += kHintLine; }
    };
    // The heading of the dock: a dot, a name cut to fit, and a quiet line under it.
    const auto drawHeader = [&](const NUIColor& dot, const std::string& name, const std::string& meta) {
        const float titleY = headerPart.y;
        renderer.fillCircle({dx + 5.0f, titleY + 9.0f}, 5.0f, dot);
        renderer.drawText(fitText(renderer, name, dw - 18.0f, 15.0f), {dx + 18.0f, titleY}, 15.0f, text);
        renderer.drawText(fitText(renderer, meta, dw - 18.0f, 10.5f), {dx + 18.0f, titleY + 24.0f}, 10.5f, quiet);
    };
    if (detail == DetailKind::Autosave) {
        drawHeader(theme.getColor("warning"), "Autosave", m_snapshotRows[static_cast<size_t>(m_selectedSnapshot)].label);
        float y = detailPart.y;
        for (const auto& line : detailText.body) { renderer.drawText(line, {dx, y}, kBodySize, muted.withAlpha(0.85f)); y += kBodyLine; }
    } else if (layout.unsavedTimeline) {
        const int stepCount = static_cast<int>(m_steps.size());
        drawHeader(theme.getColor("warning"), "Unsaved timeline",
                   "Not saved yet \xc2\xb7 " + std::to_string(stepCount) + (stepCount == 1 ? " step" : " steps"));
        drawSteps("Steps on the unsaved timeline");
    } else if (shown >= 0) {
        const auto& v = m_takeRows[static_cast<size_t>(shown)].take;
        const int lane = static_cast<int>(std::find(layout.nodes.lanes.begin(), layout.nodes.lanes.end(), v.branch.empty() ? "Main" : v.branch) - layout.nodes.lanes.begin());
        // Heading: the lane's dot and the name; under it, quietly, the lane, whether it is open, and when.
        const bool renaming = m_renameActive && m_renameTakeId == v.id;
        const std::string title = renaming ? m_renameBuffer + "|" : (v.name.empty() ? v.id : v.name);
        const std::string when = VersionsTimeline::timeLabel(v.updatedAtMs ? v.updatedAtMs : v.createdAtMs, now);
        drawHeader(laneColor(lane), title, laneLabel(v.branch) + (v.active ? " \xc2\xb7 open \xc2\xb7 " : " \xc2\xb7 saved \xc2\xb7 ") + when);

        if (const auto* bounce = getDockBounce()) {  // the bounce: play it, see its shape and loudness
            const NUIRect& c = layout.bounceCard;
            Depth::bed(renderer, c, Depth::Radius::medium);
            const bool playing = m_bouncePlaying && m_bouncePlaying(bounce->path);
            const NUIRect& pb = layout.bouncePlay;
            if (skin) Depth::key(renderer, pb, pb.width * 0.5f, m_hoveredButton == "bounce-play");
            else renderer.fillCircle({pb.x + pb.width * 0.5f, pb.y + pb.height * 0.5f}, pb.width * 0.5f, theme.getColor(m_hoveredButton == "bounce-play" ? "hoverSelected" : "selected"));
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
            char lufs[24];
            std::snprintf(lufs, sizeof lufs, "%.1f LUFS", bounce->info.lufs);
            const float lw = renderer.measureText(lufs, 11.0f).width;
            renderer.drawText(lufs, {c.right() - 16.0f - lw, pb.y + 10.0f}, 11.0f, theme.getColor("accentCyan"));
            const std::string length = fitText(renderer, "Bounce \xc2\xb7 " + VersionBounce::lengthLabel(bounce->info.seconds),
                                               c.right() - 16.0f - lw - 12.0f - (pb.right() + 12.0f), 12.0f);
            renderer.drawText(length, {pb.right() + 12.0f, pb.y + 9.0f}, 12.0f, text);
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
            float y = detailPart.y;
            if (!detailText.notes.empty()) {
                renderer.drawText("Notes on this version", {dx, y + 4.0f}, 10.5f, muted);
                y += kSectionHeading;
                for (const auto& n : detailText.notes) { renderer.drawText(fitText(renderer, n, dw, 12.0f), {dx, y}, 12.0f, text); y += kNoteLine; }
                y += 10.0f;
            }
            renderer.drawText("Steps in this version", {dx, y + 4.0f}, 10.5f, muted);
            y += kSectionHeading;
            for (const auto& line : detailText.logLines) { renderer.drawText(line, {dx, y}, kLogSize, muted); y += kLogLine; }
            if (!detailText.forkLines.empty()) {
                y += 8.0f;
                for (const auto& line : detailText.forkLines) { renderer.drawText(line, {dx, y}, kForkSize, muted.withAlpha(0.75f)); y += kForkLine; }
            }
        }
    }
    // One accent action in the panel (Save version, top right): the dock's buttons are soft pills.
    for (const auto& b : layout.buttons)
        if (visible(b.rect.y, b.rect.height)) drawButton(b.rect, b.label, false, b.danger, m_hoveredButton == b.id);

    // Rescued sessions (the app's automatic saves), when there are any: their own part, after the version's.
    if (!m_snapshotRows.empty()) {
        renderer.fillRect(NUIRect(dx, rescuedPart.y - VersionsDock::kGap * 0.5f, dw, 1.0f), theme.getColor("divider"));
        renderer.drawText("Rescued sessions", {dx, layout.snapshotHeader.y + 6.0f}, 10.5f, muted);
        for (int i = 0; i < static_cast<int>(m_snapshotRows.size()); ++i) {
            const NUIRect row{dx - 8.0f, layout.snapshotList.y + static_cast<float>(i) * SNAPSHOT_ROW_HEIGHT + 1.0f, dw + 16.0f, SNAPSHOT_ROW_HEIGHT - 2.0f};
            if (!visible(row.y, row.height)) continue;
            Depth::listRow(renderer, row, i == m_selectedSnapshot, i == m_hoveredSnapshot, 6.0f);
            const bool chosen = i == m_selectedSnapshot;
            renderer.fillCircle({dx + 4.0f, row.y + row.height * 0.5f}, 3.5f, chosen ? labelOnSelected(theme.getColor("warning")) : theme.getColor("warning"));
            renderer.drawText(fitText(renderer, m_snapshotRows[static_cast<size_t>(i)].label, dw - 18.0f, 11.0f),
                              {dx + 18.0f, std::round(renderer.calculateTextY(row, 11.0f))}, 11.0f, chosen ? labelOnSelected(muted) : muted);
        }
    }
    // When the column is taller than the dock, a thin bar on its right edge shows where you are in it.
    if (layout.column.maxScroll > 0.0f && layout.dock.height > 0.0f) {
        const float track = layout.dock.height - 16.0f;
        const float thumb = std::max(28.0f, track * layout.dock.height / layout.column.contentHeight);
        const float ty = layout.dock.y + 8.0f + (track - thumb) * (layout.column.scroll / layout.column.maxScroll);
        renderer.fillRoundedRect(NUIRect(layout.dock.right() - 7.0f, ty, 3.0f, thumb), 1.5f, theme.getColor("textMuted").withAlpha(0.45f));
    }
    renderer.clearClipRect();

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
            else if (l.listenButton.width > 0.0f && l.listenButton.contains(event.position)) { if (!m_bring->listenPath.empty()) toggleBounce(m_bring->listenPath); setDirty(true); }
            else if (const int row = m_bring->rowAt(l, event.position); row >= 0) { m_bring->toggle(row); setDirty(true); }
            else if (!l.card.contains(event.position)) closeBringOver();
        }
        return bringArea().contains(event.position) || WindowPanel::onMouseEvent(event);
    }

    const Layout layout = computeLayout();

    if (event.type == NUIMouseEventType::Move) {
        std::vector<Hint> hints{{layout.saveButton, "Save version\nKeeps the song as it is now, so you can come back to it"},
                                {layout.branchButton, "Try an alt\nSaves, then gives you a copy to experiment on"}};
        if (layout.dock.contains(event.position)) {
            const auto what = [](const std::string& id) -> const char* {
                if (id == "save") return "Save version\nKeeps the song as it is now, so you can come back to it";
                if (id == "newbranch") return "Save as an alt\nSaves your changes beside this version, not on top of it";
                if (id == "bounce") return "Bounce\nMakes an audio file of this version, to hear without opening it";
                if (id == "open") return "Open\nSwitches the song to this version";
                if (id == "branch") return "Try an alt\nSaves, then gives you a copy to experiment on";
                if (id == "bringover") return "Bring over\nPicks parts of this version to add to the open one";
                if (id == "rename") return "Rename";
                if (id == "delete") return "Delete this version";
                if (id == "restore") return "Recover\nOpens the song as Aestra saved it by itself";
                return nullptr;
            };
            for (const auto& b : layout.buttons)
                if (const char* text = what(b.id)) hints.push_back({b.rect, text});
            if (layout.bounceCard.width > 0.0f) hints.push_back({layout.bouncePlay, "Play or stop the bounce"});
        }
        showHints(event, hints);
        m_hoveredStep = stepRowAt(event.position, layout);
        m_hoveredSnapshot = snapshotRowAt(event.position, layout);
        m_hoveredButton.clear();
        if (layout.branchButton.contains(event.position)) m_hoveredButton = "bar-branch";
        if (layout.saveButton.contains(event.position)) m_hoveredButton = "bar-save";
        const bool inDock = layout.dock.contains(event.position);  // parts scrolled past the dock's edge take no hover
        for (const auto& b : layout.buttons) if (inDock && b.rect.contains(event.position)) m_hoveredButton = b.id;
        if (inDock && layout.bounceCard.width > 0.0f && layout.bouncePlay.contains(event.position)) m_hoveredButton = "bounce-play";
    }

    if (event.type == NUIMouseEventType::Scroll && layout.timeline.contains(event.position) && layout.nodes.maxScroll > 0.0f) {
        m_timelineScroll = std::clamp(m_timelineScroll - event.wheelDelta * AestraUI::kWheelNotchPx, 0.0f, layout.nodes.maxScroll);
        setDirty(true);
        return true;
    }
    if (event.type == NUIMouseEventType::Scroll && layout.dock.contains(event.position)) {
        // The whole dock scrolls as one column: the version, its bounce and actions, its steps, then the rescued
        // sessions. While a name is being typed it holds still, so the edit never scrolls out of sight.
        if (m_renameActive)
            return true;
        m_dockScroll = std::clamp(m_dockScroll - event.wheelDelta * AestraUI::kWheelNotchPx, 0.0f, layout.column.maxScroll);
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
        const bool inDock = layout.dock.contains(event.position);  // a part scrolled out of the dock cannot be clicked
        for (const auto& b : layout.buttons)
            if (inDock && b.rect.contains(event.position)) { runDockAction(b.id); return true; }
        if (inDock && layout.bounceCard.width > 0.0f && layout.bouncePlay.contains(event.position)) {
            if (const auto* bounce = getDockBounce()) toggleBounce(bounce->path);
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
