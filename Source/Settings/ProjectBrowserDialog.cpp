// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "ProjectBrowserDialog.h"

#include "../AestraUI/Base/NUITextInput.h"
#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Widgets/HistorySheet.h"
#include "../Components/TextFit.h"
#include "../Core/PathText.h"
#include "../Core/Preferences.h"

#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <system_error>

namespace Aestra {
namespace {

// The approved sheet (canvas WzMvyWuPJyuo5mj9jfQNYF): the same sheet as the close prompt and the recovery card.
constexpr float DIALOG_W = 840.0f;
constexpr float DIALOG_H = 568.0f;
constexpr float HEADER_H = 72.0f;   ///< title + search
constexpr float FOOTER_H = 72.0f;   ///< path + Browse… + Open
constexpr float RAIL_W = 220.0f;    ///< where the projects are
constexpr float LIST_HEAD_H = 36.0f;
constexpr float NOTE_H = 34.0f;
constexpr float ROW_H = 56.0f;
constexpr float PLACE_H = 34.0f;
constexpr float WHEN_W = 92.0f;     ///< the right column: last edited
constexpr float DOTS_W = 96.0f;     ///< the project's history at a glance

std::filesystem::path homeDir() {
#if defined(_WIN32)
    const char* home = std::getenv("USERPROFILE");
#else
    const char* home = std::getenv("HOME");
#endif
    if (home && *home)
        return std::filesystem::path(home);
    std::error_code ec;
    auto cwd = std::filesystem::current_path(ec);
    return ec ? std::filesystem::path(".") : cwd;
}

// The folder the library opens at (Documents/Aestra, as FileBrowser makes it). Reused, not hard-coded.
std::filesystem::path aestraContentRoot() {
    const std::filesystem::path docsPath = homeDir() / "Documents" / "Aestra";
    std::error_code ec;
    if (!std::filesystem::exists(docsPath, ec)) {
        std::filesystem::create_directories(docsPath, ec);
    }
    if (std::filesystem::exists(docsPath, ec))
        return docsPath;
    std::error_code cwdEc;
    auto cwd = std::filesystem::current_path(cwdEc);
    return cwdEc ? docsPath : cwd; // fallback, matching FileBrowser
}

std::tm localTime(std::time_t time) {
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &time);
#else
    localtime_r(&time, &tm);
#endif
    return tm;
}

/// "Today 19:40", "Yesterday", "9 Dec", "2 Dec 2025": when it was last edited, as a person says it.
std::string formatModifiedDate(std::filesystem::file_time_type t) {
    static const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        t - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
    const std::tm tm = localTime(std::chrono::system_clock::to_time_t(sctp));
    const std::tm today = localTime(std::time(nullptr));
    std::tm yesterdayTm = today;
    yesterdayTm.tm_mday -= 1;
    std::mktime(&yesterdayTm);
    char clock[8];
    std::snprintf(clock, sizeof clock, "%02d:%02d", tm.tm_hour, tm.tm_min);
    if (tm.tm_year == today.tm_year && tm.tm_yday == today.tm_yday) return std::string("Today ") + clock;
    if (tm.tm_year == yesterdayTm.tm_year && tm.tm_yday == yesterdayTm.tm_yday) return "Yesterday";
    const int month = std::clamp(tm.tm_mon, 0, 11);
    std::string out = std::to_string(tm.tm_mday) + " " + kMonths[month];
    if (tm.tm_year != today.tm_year) out += " " + std::to_string(tm.tm_year + 1900);
    return out;
}

bool isProjectRow(const ProjectBrowserRow& row) {
    return !row.isFolder;
}

} // namespace

ProjectBrowserDialog::ProjectBrowserDialog() {
    // Own m_isVisible shadows the base flag: start hidden at the base level too.
    setVisible(false);

    m_home = homeDir();
    m_aestraRoot = aestraContentRoot();
    m_currentFolder = m_aestraRoot;
    m_lastFolder = m_aestraRoot;

    m_search = std::make_shared<AestraUI::NUITextInput>();
    m_search->setVisible(false);
    // The field is drawn by the sheet (a filled pill with its glass); the input inside is bare text.
    m_search->setPlaceholderText("Search all your projects");
    m_search->setBackgroundVisible(false);
    m_search->setBorderWidth(0.0f);
    m_search->setJustification(AestraUI::NUITextInput::Justification::Left);
    m_search->setOnTextChange([this](const std::string& query) {
        m_query = query;
        m_selected = -1;
        m_lastClickedRow = -1;
        rebuild();
    });
    addChild(m_search);
}

void ProjectBrowserDialog::show() {
    m_isVisible = true;
    setVisible(true);
    m_search->setVisible(true);

    m_query.clear();
    if (m_search->getText() != "")
        m_search->setText(""); // triggers rebuild when it differs
    m_selected = -1;
    m_hovered = -1;
    m_hoveredPlace = -1;
    m_scroll = 0;
    m_lastClickedRow = -1;

    // Where the projects are, found by looking (bounded: two levels under the Aestra folder, plus recent folders).
    m_places = discoverPlaces(m_aestraRoot, m_home, Preferences::instance().recentFiles);
    if (!m_shownOnce) {
        // Opens on Recent if there are any recent projects, otherwise on the Aestra folder.
        if (!m_places.empty() && m_places.front().count > 0) {
            m_view = View::Recent;
            m_placeIndex = 0;
        } else {
            m_view = View::Folder;
            m_placeIndex = m_places.size() > 1 ? 1 : 0;
            m_currentFolder = m_aestraRoot;
            m_lastFolder = m_aestraRoot;
        }
        m_shownOnce = true;
    } else if (m_view == View::Folder && m_currentFolder.empty()) {
        m_currentFolder = m_lastFolder.empty() ? m_aestraRoot : m_lastFolder;
    }

    rebuild();
    m_search->setFocused(true);
}

void ProjectBrowserDialog::hide() {
    m_isVisible = false;
    setVisible(false);
    if (m_search) {
        m_search->setFocused(false);
        m_search->setVisible(false);
    }
    m_hovered = -1;
    m_hoveredPlace = -1;
    m_lastClickedRow = -1;
}

void ProjectBrowserDialog::rebuild() {
    if (!m_query.empty()) {
        // Search finds projects wherever they are: every place, once each.
        m_error.clear();
        std::vector<ProjectBrowserRow> all = recentRows(Preferences::instance().recentFiles, m_home);
        for (const auto& place : m_places) {
            if (place.recent) continue;
            std::string err;
            for (auto& row : listProjectFolder(place.folder, err, m_home))
                if (!row.isFolder) all.push_back(std::move(row));
        }
        std::vector<ProjectBrowserRow> unique;
        for (auto& row : all) {
            bool dup = false;
            for (const auto& u : unique) if (u.location() == row.location()) { dup = true; break; }
            if (!dup) unique.push_back(std::move(row));
        }
        m_rows = filterRows(unique, m_query);
    } else if (m_view == View::Recent) {
        m_rows = recentRows(Preferences::instance().recentFiles, m_home);
        m_error.clear();
    } else {
        m_rows = listProjectFolder(m_currentFolder, m_error, m_home);
    }
    clampSelection();
    ensureSelectionVisible();
    setDirty(true);
}

void ProjectBrowserDialog::selectPlace(int index) {
    if (index < 0 || index >= static_cast<int>(m_places.size())) return;
    m_placeIndex = index;
    m_query.clear();
    if (m_search) m_search->setText("");
    m_lastClickedRow = -1;
    if (m_places[static_cast<size_t>(index)].recent) {
        m_view = View::Recent;
        m_scroll = 0;
        m_selected = -1;
    } else {
        setCurrentFolder(m_places[static_cast<size_t>(index)].folder);
    }
    rebuild();
}

void ProjectBrowserDialog::setCurrentFolder(const std::filesystem::path& folder) {
    std::error_code ec;
    const auto resolved = std::filesystem::weakly_canonical(folder, ec);
    m_currentFolder = ec ? folder : resolved;
    m_lastFolder = m_currentFolder;
    m_view = View::Folder;
    m_selected = -1;
    m_scroll = 0;
    m_lastClickedRow = -1;
}

void ProjectBrowserDialog::enterFolder(const std::filesystem::path& folder) {
    setCurrentFolder(folder);
    m_query.clear();
    if (m_search)
        m_search->setText("");
    rebuild();
}

void ProjectBrowserDialog::goUp() {
    if (m_view != View::Folder)
        return;
    const auto parent = m_currentFolder.parent_path();
    if (parent.empty() || parent == m_currentFolder)
        return;
    setCurrentFolder(parent);
    m_query.clear();
    if (m_search)
        m_search->setText("");
    rebuild();
}

void ProjectBrowserDialog::activateSelected() {
    if (m_selected < 0 || static_cast<std::size_t>(m_selected) >= m_rows.size())
        return;
    const ProjectBrowserRow row = m_rows[static_cast<std::size_t>(m_selected)];
    if (row.isFolder) {
        enterFolder(row.location());
    } else {
        openProject(row);
    }
}

void ProjectBrowserDialog::openProject(const ProjectBrowserRow& row) {
    openProject(PathText::nativeOrUtf8(row.location()));
}

void ProjectBrowserDialog::openProject(const std::string& path) {
    hide();
    if (m_onOpen)
        m_onOpen(path);
}

void ProjectBrowserDialog::moveSelection(int delta) {
    if (m_rows.empty())
        return;
    if (m_selected < 0) {
        m_selected = delta < 0 ? static_cast<int>(m_rows.size()) - 1 : 0;
    } else {
        m_selected = std::clamp(m_selected + delta, 0, static_cast<int>(m_rows.size()) - 1);
    }
    ensureSelectionVisible();
    setDirty(true);
}

void ProjectBrowserDialog::ensureSelectionVisible() {
    if (m_selected < 0)
        return;
    if (m_visibleRows <= 0)
        m_visibleRows = 1;
    if (m_selected < m_scroll)
        m_scroll = m_selected;
    if (m_selected >= m_scroll + m_visibleRows)
        m_scroll = m_selected - m_visibleRows + 1;
    const int maxScroll = std::max(0, static_cast<int>(m_rows.size()) - m_visibleRows);
    m_scroll = std::clamp(m_scroll, 0, maxScroll);
}

void ProjectBrowserDialog::clampSelection() {
    if (m_rows.empty()) {
        m_selected = -1;
        m_scroll = 0;
        return;
    }
    if (m_selected >= static_cast<int>(m_rows.size()))
        m_selected = -1;
    if (m_scroll > 0) {
        const int maxScroll = std::max(0, static_cast<int>(m_rows.size()) - std::max(1, m_visibleRows));
        m_scroll = std::min(m_scroll, maxScroll);
    }
}

void ProjectBrowserDialog::calculateLayout() {
    namespace HS = AestraUI::HistorySheet;
    const auto bounds = getBounds();
    const float dialogW = std::min(DIALOG_W, std::max(360.0f, bounds.width - 32.0f));
    const float dialogH = std::min(DIALOG_H, std::max(300.0f, bounds.height - 32.0f));
    m_dialogRect = AestraUI::NUIRect(std::round(bounds.x + (bounds.width - dialogW) * 0.5f),
                                     std::round(bounds.y + (bounds.height - dialogH) * 0.5f), dialogW, dialogH);
    m_closeRect = HS::closeRect(m_dialogRect);

    // Header: the title, then search filling the rest up to the close cross.
    const float titleW = 150.0f;
    m_searchRect = AestraUI::NUIRect(m_dialogRect.x + 24.0f + titleW, m_dialogRect.y + 20.0f,
                                     std::max(80.0f, m_dialogRect.right() - 56.0f - (m_dialogRect.x + 24.0f + titleW)), 32.0f);

    // Body: the places rail on the left (it narrows with the sheet), the projects on the right.
    const float bodyY = m_dialogRect.y + HEADER_H, bodyBottom = m_dialogRect.bottom() - FOOTER_H;
    const float railW = std::min(RAIL_W, std::floor(dialogW * 0.3f));
    m_placeRects.clear();
    for (size_t i = 0; i < m_places.size(); ++i) {
        const float y = bodyY + 12.0f + 24.0f + static_cast<float>(i) * (PLACE_H + 2.0f);
        if (y + PLACE_H > bodyBottom - 8.0f) break;
        m_placeRects.push_back(AestraUI::NUIRect(m_dialogRect.x + 8.0f, y, railW - 16.0f, PLACE_H));
    }
    const float listX = m_dialogRect.x + railW + 1.0f;
    const float listW = m_dialogRect.right() - listX;
    m_upRect = AestraUI::NUIRect(listX + 12.0f, bodyY + 4.0f, 28.0f, LIST_HEAD_H - 8.0f);
    m_pathRect = AestraUI::NUIRect(listX + 20.0f, bodyY, std::max(0.0f, listW - 40.0f), LIST_HEAD_H);
    m_noteRect = AestraUI::NUIRect(listX + 20.0f, bodyBottom - NOTE_H, std::max(0.0f, listW - 40.0f), NOTE_H);
    m_listRect = AestraUI::NUIRect(listX + 8.0f, bodyY + LIST_HEAD_H, std::max(0.0f, listW - 16.0f),
                                   std::max(0.0f, bodyBottom - NOTE_H - (bodyY + LIST_HEAD_H)));

    m_rowHeight = ROW_H;
    m_visibleRows = std::max(1, static_cast<int>(m_listRect.height / m_rowHeight));
    m_rowRects.clear();
    const int rendered = std::max(0, std::min(static_cast<int>(m_rows.size()) - m_scroll, m_visibleRows));
    for (int i = 0; i < rendered; ++i)
        m_rowRects.push_back(AestraUI::NUIRect(m_listRect.x, m_listRect.y + static_cast<float>(i) * m_rowHeight,
                                               m_listRect.width, m_rowHeight - 2.0f));

    // Footer: the chosen project's path on the left, Browse… and Open on the right (stacked when too narrow).
    float answersH = 0.0f;
    const auto rects = HS::layoutAnswers(m_dialogRect, m_dialogRect.bottom() - 20.0f,
                                         {{"Open", HS::ButtonKind::Primary}, {"Browse...", HS::ButtonKind::Secondary}}, answersH);
    m_openRect = rects[0];
    m_browseRect = rects[1];
    m_cancelRect = AestraUI::NUIRect{};  // the close cross is the way out (every sheet has one, top right)

    if (m_search)
        m_search->setBounds(AestraUI::NUIRect(m_searchRect.x + 26.0f, m_searchRect.y, m_searchRect.width - 32.0f, m_searchRect.height));
}

void ProjectBrowserDialog::onRender(AestraUI::NUIRenderer& renderer) {
    namespace HS = AestraUI::HistorySheet;
    if (!m_isVisible)
        return;

    calculateLayout();
    ensureSelectionVisible();
    calculateLayout();

    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    HS::drawSheet(renderer, getBounds(), m_dialogRect);
    HS::drawClose(renderer, m_closeRect, m_hoveredClose);
    renderer.drawText(ellipsizeEnd(renderer, "Open a project", 16.0f, 140.0f), {m_dialogRect.x + 24.0f, m_dialogRect.y + 27.0f}, 16.0f, theme.textPrimary);

    // Search: a filled field with its glass, the text input inside.
    AestraUI::Depth::bed(renderer, m_searchRect, AestraUI::Depth::Radius::button(m_searchRect.height), AestraUI::Depth::Cut::Shallow);
    const float gx = m_searchRect.x + 14.0f, gy = m_searchRect.y + m_searchRect.height * 0.5f - 1.0f;
    renderer.strokeCircle({gx, gy}, 4.0f, 1.4f, theme.textMuted);
    renderer.drawLine({gx + 3.0f, gy + 3.0f}, {gx + 6.5f, gy + 6.5f}, 1.4f, theme.textMuted);

    const float bodyY = m_dialogRect.y + HEADER_H, bodyBottom = m_dialogRect.bottom() - FOOTER_H;
    renderer.fillRect({m_dialogRect.x, bodyY - 1.0f, m_dialogRect.width, 1.0f}, theme.divider);
    renderer.fillRect({m_dialogRect.x, bodyBottom, m_dialogRect.width, 1.0f}, theme.divider);
    const float railW = std::min(RAIL_W, std::floor(m_dialogRect.width * 0.3f));
    renderer.fillRect({m_dialogRect.x + railW, bodyY, 1.0f, bodyBottom - bodyY}, theme.divider);

    // --- Where they are.
    renderer.drawText(AestraUI::Skin::label("WHERE THEY ARE"), {m_dialogRect.x + 18.0f, bodyY + 16.0f}, 10.0f, theme.textMuted);
    for (size_t i = 0; i < m_placeRects.size(); ++i) {
        const auto& r = m_placeRects[i];
        const auto& place = m_places[i];
        const bool current = static_cast<int>(i) == m_placeIndex && m_query.empty();
        if (current) renderer.fillRoundedRect(r, 3.0f, theme.selected);
        else if (static_cast<int>(i) == m_hoveredPlace) renderer.fillRoundedRect(r, 3.0f, theme.hover);
        const std::string count = std::to_string(place.count);
        const float cw = renderer.measureText(count, 11.0f).width;
        renderer.drawText(count, {r.right() - 10.0f - cw, std::round(renderer.calculateTextY(r, 11.0f))}, 11.0f, theme.textMuted);
        renderer.drawText(ellipsizeEnd(renderer, place.name, 12.0f, r.width - 30.0f - cw), {r.x + 10.0f, std::round(renderer.calculateTextY(r, 12.0f))},
                          12.0f, theme.textPrimary);
    }

    // --- The list heading: what you are looking at; in a folder, Up to the parent.
    const bool inFolder = m_view == View::Folder && m_query.empty();
    std::string heading = !m_query.empty() ? "Matches in all your projects"
                          : m_view == View::Recent ? "Recent projects"
                                                   : locationLabel(m_currentFolder, m_home);
    float headX = m_pathRect.x;
    if (inFolder) {
        if (m_hoveredUp) renderer.fillRoundedRect(m_upRect, 3.0f, theme.hover);
        renderer.drawTextCentered("\xE2\x80\xB9", m_upRect, 14.0f, theme.textSecondary);
        headX = m_upRect.right() + 6.0f;
    }
    const float editedW = renderer.measureText("Last edited", 11.0f).width;
    renderer.setClipRect(m_pathRect);
    renderer.drawText(ellipsizeMiddle(renderer, heading, 11.0f, m_pathRect.right() - headX - editedW - 16.0f),
                      {headX, std::round(renderer.calculateTextY(m_pathRect, 11.0f))}, 11.0f, theme.textSecondary);
    renderer.drawText("Last edited", {m_pathRect.right() - editedW, std::round(renderer.calculateTextY(m_pathRect, 11.0f))}, 11.0f, theme.textMuted);
    renderer.clearClipRect();

    // --- One row per project (folders that hold projects, in a folder).
    renderer.setClipRect(m_listRect);
    if (!m_error.empty()) {
        renderer.drawText(ellipsizeEnd(renderer, m_error, 12.0f, m_listRect.width - 24.0f), {m_listRect.x + 12.0f, m_listRect.y + 12.0f}, 12.0f, theme.textMuted);
    } else if (m_rows.empty()) {
        renderer.drawText(m_query.empty() ? "No projects here" : "No projects match", {m_listRect.x + 12.0f, m_listRect.y + 12.0f}, 12.0f, theme.textMuted);
    }
    for (size_t j = 0; j < m_rowRects.size(); ++j) {
        const int rowIndex = m_scroll + static_cast<int>(j);
        if (rowIndex < 0 || static_cast<size_t>(rowIndex) >= m_rows.size()) break;
        const auto& row = m_rows[static_cast<size_t>(rowIndex)];
        const auto& r = m_rowRects[j];
        const bool chosen = rowIndex == m_selected;
        // On the selected fill, quiet text uses the on-accent colour so it stays readable.
        const AestraUI::NUIColor quietInk = chosen ? theme.textOnPrimary.withAlpha(0.78f) : theme.textMuted;
        const AestraUI::NUIColor sideInk = chosen ? theme.textOnPrimary.withAlpha(0.9f) : theme.textSecondary;
        if (chosen) renderer.fillRoundedRect(r, 3.0f, theme.selected);
        else if (rowIndex == m_hovered) renderer.fillRoundedRect(r, 3.0f, theme.hover);

        float right = r.right() - 12.0f;
        if (!row.isFolder) {
            const std::string when = formatModifiedDate(row.modified);
            const float ww = renderer.measureText(when, 11.0f).width;
            renderer.drawText(when, {right - ww, std::round(renderer.calculateTextY(r, 11.0f))}, 11.0f, sideInk);
            right -= WHEN_W + 14.0f;
            // The project's history at a glance: a rule and a filled dot per saved version (up to six).
            if (r.width > 420.0f) {
                const float x0 = right - DOTS_W + 4.0f, x1 = right - 4.0f, cy = r.y + r.height * 0.5f;
                renderer.fillRect({x0, cy - 1.0f, x1 - x0, 2.0f}, chosen ? theme.textOnPrimary.withAlpha(0.35f) : theme.borderStrong);
                const int n = std::min(row.versions, 6);
                for (int k = 0; k < n; ++k) {
                    const float t = n == 1 ? 0.5f : static_cast<float>(k) / static_cast<float>(n - 1);
                    renderer.fillCircle({std::round(x0 + 4.0f + (x1 - x0 - 8.0f) * t), cy}, 4.0f, sideInk);
                }
                right -= DOTS_W + 14.0f;
            }
        } else {
            renderer.drawText("\xE2\x80\xBA", {right - 6.0f, std::round(renderer.calculateTextY(r, 14.0f))}, 14.0f, theme.textMuted);
            right -= 24.0f;
        }
        const float textX = r.x + 12.0f, textW = std::max(20.0f, right - textX);
        renderer.drawText(ellipsizeEnd(renderer, row.name, 14.0f, textW), {textX, r.y + 10.0f}, 14.0f, theme.textPrimary);
        std::string sub;
        if (row.isFolder) {
            sub = std::to_string(row.projectCount) + (row.projectCount == 1 ? " project" : " projects");
        } else {
            sub = row.where + " \xC2\xB7 " +
                  (row.versions == 0 ? std::string("no versions yet")
                                     : std::to_string(row.versions) + (row.versions == 1 ? " version" : " versions"));
        }
        renderer.drawText(ellipsizeEnd(renderer, sub, 11.0f, textW), {textX, r.y + 31.0f}, 11.0f, quietInk);
    }
    renderer.clearClipRect();
    {   // The note wraps inside its box (no bleed): two lines at most, the second cut only if the sheet is very narrow.
        auto lines = HS::wrap(renderer, "Versions, history and backups stay inside each project. Open one to see them in Versions.", m_noteRect.width, 11.0f);
        if (lines.size() > 2) { lines[1] = ellipsizeEnd(renderer, lines[1] + " " + lines[2], 11.0f, m_noteRect.width); lines.resize(2); }
        float ny = m_noteRect.bottom() - 6.0f - HS::lineHeight(11.0f) * static_cast<float>(lines.size());
        for (const auto& line : lines) { renderer.drawText(line, {m_noteRect.x, std::round(ny)}, 11.0f, theme.textMuted); ny += HS::lineHeight(11.0f); }
    }

    // --- Footer: where the chosen project lives, then Browse… and Open.
    const bool canOpen = m_selected >= 0 && static_cast<size_t>(m_selected) < m_rows.size() &&
                         isProjectRow(m_rows[static_cast<size_t>(m_selected)]);
    const std::string where = canOpen ? PathText::utf8(m_rows[static_cast<size_t>(m_selected)].location())
                              : m_view == View::Folder ? PathText::utf8(m_currentFolder) : std::string();
    const float pathRight = std::min(m_browseRect.x, m_openRect.x) - 16.0f;
    if (!where.empty() && pathRight > m_dialogRect.x + 60.0f && m_openRect.y == m_browseRect.y)
        renderer.drawText(ellipsizeMiddle(renderer, where, 11.0f, pathRight - (m_dialogRect.x + 24.0f)),
                          {m_dialogRect.x + 24.0f, std::round(renderer.calculateTextY(m_openRect, 11.0f))}, 11.0f, theme.textMuted);
    HS::drawButton(renderer, m_browseRect, "Browse...", HS::ButtonKind::Secondary, m_hoveredBrowse, false);
    HS::drawButton(renderer, m_openRect, "Open", canOpen ? HS::ButtonKind::Primary : HS::ButtonKind::Secondary, canOpen && m_hoveredOpen, false);

    if (m_search && m_search->isVisible())
        m_search->onRender(renderer);
}

bool ProjectBrowserDialog::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    if (!m_isVisible)
        return false;

    calculateLayout();

    const AestraUI::NUIPoint p = event.position;
    const bool leftPress = event.pressed && event.button == AestraUI::NUIMouseButton::Left;

    if (event.wheelDelta != 0.0f && m_listRect.contains(p)) {
        const int maxScroll = std::max(0, static_cast<int>(m_rows.size()) - std::max(1, m_visibleRows));
        const int step = event.wheelDelta > 0.0f ? -1 : 1;
        m_scroll = std::clamp(m_scroll + step, 0, maxScroll);
        setDirty(true);
        return true;
    }

    // Search box first.
    const bool inSearch = m_searchRect.contains(p);
    if (m_search) {
        const bool searchHandled = m_search->onMouseEvent(event);
        if (searchHandled && inSearch)
            return true;
    }

    if (leftPress && !inSearch && m_search)
        m_search->setFocused(false);

    // Hover tracking.
    m_hoveredClose = m_closeRect.contains(p);
    m_hoveredCancel = false;
    m_hoveredOpen = m_openRect.contains(p);
    m_hoveredBrowse = m_browseRect.contains(p);
    m_hoveredUp = m_view == View::Folder && m_query.empty() && m_upRect.contains(p);
    m_hoveredPlace = -1;
    for (int i = 0; i < static_cast<int>(m_placeRects.size()); ++i)
        if (m_placeRects[static_cast<std::size_t>(i)].contains(p)) {
            m_hoveredPlace = i;
            break;
        }
    m_hovered = -1;
    for (int i = 0; i < static_cast<int>(m_rowRects.size()); ++i) {
        if (m_rowRects[static_cast<std::size_t>(i)].contains(p)) {
            m_hovered = m_scroll + i;
            break;
        }
    }

    if (leftPress) {
        if (m_hoveredClose) {
            hide();
            return true;
        }
        if (m_hoveredBrowse) {
            hide();
            if (m_onBrowse) m_onBrowse();
            return true;
        }
        if (m_closeRect.contains(p)) {
            hide();
            return true;
        }

        if (m_openRect.contains(p)) {
            if (m_selected >= 0 && static_cast<std::size_t>(m_selected) < m_rows.size() &&
                !m_rows[static_cast<std::size_t>(m_selected)].isFolder) {
                m_lastClickedRow = -1;
                // m_openRect press: open selected project.
                const ProjectBrowserRow row = m_rows[static_cast<std::size_t>(m_selected)];
                openProject(row);
            }
            return true;
        }

        if (m_hoveredUp) {
            goUp();
            return true;
        }

        if (m_hoveredPlace >= 0) {
            selectPlace(m_hoveredPlace);
            return true;
        }

        if (m_hovered >= 0) {
            const int row = m_hovered;
            const auto now = std::chrono::steady_clock::now();
            bool doubleClick = event.doubleClick;
            if (m_lastClickedRow == row && (now - m_lastClickTime) < std::chrono::milliseconds(500))
                doubleClick = true;

            m_selected = row;
            m_lastClickedRow = row;
            m_lastClickTime = now;

            if (doubleClick) {
                m_lastClickedRow = -1;
                activateSelected();
            }
            setDirty(true);
            return true;
        }
    }

    // Modal: block everything else while visible.
    return true;
}

bool ProjectBrowserDialog::onKeyEvent(const AestraUI::NUIKeyEvent& event) {
    if (!m_isVisible)
        return false;
    if (!event.pressed)
        return true;

    using KC = AestraUI::NUIKeyCode;

    switch (event.keyCode) {
    case KC::Escape:
        hide();
        return true;
    case KC::Enter:
        activateSelected();
        return true;
    case KC::Up:
        moveSelection(-1);
        return true;
    case KC::Down:
        moveSelection(1);
        return true;
    case KC::Backspace:
        if (m_search && m_search->getText().empty()) {
            goUp();
        } else if (m_search) {
            m_search->onKeyEvent(event);
        }
        return true;
    case KC::Left:
    case KC::Right:
    case KC::Delete:
    case KC::Home:
    case KC::End:
        if (m_search)
            m_search->onKeyEvent(event);
        return true;
    default:
        break;
    }

    // Unhandled keys belong to the focused search field when it has focus.
    // Nothing reaches components underneath while this modal is visible.
    if (m_search && m_search->isFocused())
        m_search->onKeyEvent(event);
    return true;
}

bool ProjectBrowserDialog::onCharacter(unsigned int codepoint, AestraUI::NUIModifiers modifiers) {
    if (!m_isVisible || !m_search || !m_search->isFocused())
        return true; // still consumed by this modal
    if (codepoint < 32 || codepoint > 126)
        return true;

    AestraUI::NUIKeyEvent event;
    event.keyCode = AestraUI::NUIKeyCode::Unknown;
    event.character = static_cast<char>(codepoint);
    event.pressed = true;
    event.modifiers = modifiers;
    m_search->onKeyEvent(event);
    return true;
}

} // namespace Aestra
