// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "ProjectBrowserDialog.h"

#include "../AestraUI/Base/NUITextInput.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../Components/TextFit.h"
#include "../Core/Preferences.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <system_error>

namespace Aestra {
namespace {

constexpr float DIALOG_W = 720.0f;
constexpr float DIALOG_H = 480.0f;
constexpr float TITLE_H = 34.0f;
constexpr float LEFT_W = 170.0f;
constexpr float BOTTOM_H = 48.0f;
constexpr float BAR_H = 30.0f;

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

std::string formatModifiedDate(std::filesystem::file_time_type t) {
    static const char* kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        t - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
    const std::time_t time = std::chrono::system_clock::to_time_t(sctp);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &time);
#else
    localtime_r(&time, &tm);
#endif
    const int month = std::clamp(tm.tm_mon, 0, 11);
    return std::to_string(tm.tm_mday) + " " + kMonths[month] + " " + std::to_string(tm.tm_year + 1900);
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
    m_search->setPlaceholderText("Search");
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

    if (!m_shownOnce) {
        // Opens on Recent if there are any recent projects, otherwise on Aestra Projects.
        if (!recentRows(Preferences::instance().recentFiles).empty()) {
            m_view = View::Recent;
            m_place = Place::Recent;
        } else {
            m_view = View::Folder;
            m_place = Place::AestraProjects;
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
    if (m_view == View::Recent) {
        m_rows = recentRows(Preferences::instance().recentFiles);
        m_error.clear();
    } else {
        m_rows = listProjectFolder(m_currentFolder, m_error);
    }
    m_rows = filterRows(m_rows, m_query);
    clampSelection();
    ensureSelectionVisible();
    setDirty(true);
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
        enterFolder(row.path);
    } else {
        openProject(row.path);
    }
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
    const auto bounds = getBounds();
    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();

    const float pad = theme.spacingM > 0.0f ? theme.spacingM : 8.0f;
    const float dialogW = std::min(DIALOG_W, std::max(320.0f, bounds.width));
    const float dialogH = std::min(DIALOG_H, std::max(240.0f, bounds.height));
    const float dialogX = (bounds.width - dialogW) * 0.5f;
    const float dialogY = (bounds.height - dialogH) * 0.5f;
    m_dialogRect = AestraUI::NUIRect(dialogX, dialogY, dialogW, dialogH);

    m_closeRect =
        AestraUI::NUIRect(m_dialogRect.right() - pad - 24.0f, dialogY + (TITLE_H - 22.0f) * 0.5f, 22.0f, 22.0f);

    const float leftX = dialogX + pad;
    const float leftY = dialogY + TITLE_H + pad;
    const float contentBottom = m_dialogRect.bottom() - BOTTOM_H - pad;
    const float leftW = std::min(LEFT_W, dialogW * 0.3f);

    m_placeRects.clear();
    const float placeH = 30.0f;
    for (int i = 0; i < 3; ++i) {
        m_placeRects.push_back(AestraUI::NUIRect(leftX, leftY + i * (placeH + 4.0f), leftW - pad, placeH));
    }

    const float rightX = leftX + leftW + pad;
    const float rightW = std::max(0.0f, m_dialogRect.right() - pad - rightX);

    m_upRect = AestraUI::NUIRect(rightX, leftY, 52.0f, BAR_H);
    m_pathRect = AestraUI::NUIRect(rightX + 52.0f + 6.0f, leftY, std::max(0.0f, rightW - 52.0f - 6.0f), BAR_H);
    m_searchRect = AestraUI::NUIRect(rightX, leftY + BAR_H + 8.0f, rightW, BAR_H);

    const float listY = m_searchRect.bottom() + 8.0f;
    const float listH = std::max(0.0f, contentBottom - listY);
    m_listRect = AestraUI::NUIRect(rightX, listY, rightW, listH);

    m_rowHeight = 24.0f;
    m_visibleRows = std::max(1, static_cast<int>(m_listRect.height / m_rowHeight));

    m_rowRects.clear();
    const int rendered = std::max(0, std::min(static_cast<int>(m_rows.size()) - m_scroll, m_visibleRows));
    for (int i = 0; i < rendered; ++i) {
        m_rowRects.push_back(AestraUI::NUIRect(m_listRect.x + 2.0f, listY + i * m_rowHeight, m_listRect.width - 4.0f,
                                               m_rowHeight - 2.0f));
    }

    const float buttonW = 84.0f;
    const float buttonH = theme.layout.dialogActionHeight > 0.0f ? theme.layout.dialogActionHeight : 28.0f;
    m_openRect = AestraUI::NUIRect(m_dialogRect.right() - pad - buttonW, m_dialogRect.bottom() - pad - buttonH, buttonW,
                                   buttonH);
    m_cancelRect = AestraUI::NUIRect(m_openRect.x - 8.0f - buttonW, m_openRect.y, buttonW, buttonH);

    if (m_search)
        m_search->setBounds(m_searchRect);
}

void ProjectBrowserDialog::onRender(AestraUI::NUIRenderer& renderer) {
    if (!m_isVisible)
        return;

    calculateLayout();
    ensureSelectionVisible();
    calculateLayout();

    const auto bounds = getBounds();
    const auto& theme = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    const float pad = theme.spacingM > 0.0f ? theme.spacingM : 8.0f;

    renderer.fillRect(AestraUI::NUIRect(0, 0, bounds.width, bounds.height), theme.overlay);
    renderer.fillRoundedRect(m_dialogRect, theme.radiusL, theme.backgroundSecondary); // a dialog is a card
    renderer.strokeRoundedRect(m_dialogRect, theme.radiusL, theme.layout.dividerWidth, theme.borderStrong);

    renderer.drawText(ellipsizeEnd(renderer, "Open Project", theme.fontSizeL, m_dialogRect.width - pad * 2.0f),
                      AestraUI::NUIPoint(m_dialogRect.x + pad, m_dialogRect.y + (TITLE_H - theme.fontSizeL) * 0.5f),
                      theme.fontSizeL, theme.textPrimary);
    // Close button (X).
    renderer.fillRoundedRect(m_closeRect, theme.radiusS, m_hoveredClose ? theme.hover : theme.buttonBgDefault);
    renderer.drawTextCentered("X", m_closeRect, theme.fontSizeM, theme.textSecondary);
    renderer.fillRect(
        AestraUI::NUIRect(m_dialogRect.x, m_dialogRect.y + TITLE_H, m_dialogRect.width, theme.layout.dividerWidth),
        theme.divider);

    // Left column: places.
    const char* kPlaces[] = {"Recent", "Aestra Projects", "Home"};
    const Place kPlaceIds[] = {Place::Recent, Place::AestraProjects, Place::Home};
    for (int i = 0; i < 3; ++i) {
        const auto& r = m_placeRects[static_cast<std::size_t>(i)];
        const bool hovered = m_hoveredPlace == i;
        const bool placeSelected =
            i == 0 ? (m_view == View::Recent) : (m_view == View::Folder && m_place == kPlaceIds[i]);
        if (placeSelected) {
            renderer.fillRoundedRect(r, theme.radiusS, theme.selected);
        } else if (hovered) {
            renderer.fillRoundedRect(r, theme.radiusS, theme.hover);
        }
        renderer.drawText(ellipsizeEnd(renderer, kPlaces[i], theme.fontSizeM, r.width - 16.0f),
                          AestraUI::NUIPoint(r.x + 8.0f, r.y + (r.height - theme.fontSizeM) * 0.5f), theme.fontSizeM,
                          placeSelected ? theme.textPrimary : theme.textSecondary);
    }

    // Right side: path bar + Up, search, list.
    const bool upEnabled = m_view == View::Folder && m_currentFolder.has_parent_path();
    renderer.fillRoundedRect(m_upRect, theme.radiusS,
                             upEnabled ? (m_hoveredUp ? theme.buttonBgHover : theme.buttonBgDefault) : theme.disabled);
    renderer.drawTextCentered("Up", m_upRect, theme.fontSizeS, upEnabled ? theme.textPrimary : theme.textDisabled);

    renderer.fillRoundedRect(m_pathRect, theme.radiusS, theme.inputBgDefault);
    const std::string pathText = m_view == View::Recent ? std::string("Recent") : m_currentFolder.string();
    renderer.setClipRect(m_pathRect);
    renderer.drawText(
        ellipsizeMiddle(renderer, pathText, theme.fontSizeS, m_pathRect.width - 16.0f),
        AestraUI::NUIPoint(m_pathRect.x + 8.0f, m_pathRect.y + (m_pathRect.height - theme.fontSizeS) * 0.5f),
        theme.fontSizeS, theme.textSecondary);
    renderer.clearClipRect();

    renderer.fillRoundedRect(m_listRect, theme.radiusM, theme.inputBgDefault);
    renderer.setClipRect(m_listRect);

    if (!m_error.empty()) {
        renderer.drawText(ellipsizeEnd(renderer, m_error, theme.fontSizeS, m_listRect.width - 2 * pad),
                          AestraUI::NUIPoint(m_listRect.x + pad, m_listRect.y + pad), theme.fontSizeS, theme.textMuted);
    } else if (m_rows.empty()) {
        renderer.drawText(ellipsizeEnd(renderer, m_query.empty() ? "No projects here" : "No matches", theme.fontSizeS,
                                       m_listRect.width - 2 * pad),
                          AestraUI::NUIPoint(m_listRect.x + pad, m_listRect.y + pad), theme.fontSizeS, theme.textMuted);
    } else {
        const bool inRecent = m_view == View::Recent;
        for (std::size_t j = 0; j < m_rowRects.size(); ++j) {
            const int rowIndex = m_scroll + static_cast<int>(j);
            if (rowIndex < 0 || static_cast<std::size_t>(rowIndex) >= m_rows.size())
                break;
            const auto& row = m_rows[static_cast<std::size_t>(rowIndex)];
            const auto& r = m_rowRects[j];
            const bool selected = rowIndex == m_selected;
            const bool hovered = rowIndex == m_hovered;
            if (selected) {
                renderer.fillRoundedRect(r, theme.radiusS, theme.selected);
            } else if (hovered) {
                renderer.fillRoundedRect(r, theme.radiusS, theme.hover); // slightly lighter row background only
            }

            std::string right;
            if (inRecent) {
                const auto parent = std::filesystem::path(row.path).parent_path();
                right = parent.filename().string();
                if (right.empty())
                    right = parent.string();
            } else if (!row.isFolder) {
                right = formatModifiedDate(row.modified);
            }

            const float rightW = 110.0f;
            const std::string fittedRight =
                right.empty() ? std::string() : ellipsizeEnd(renderer, right, theme.fontSizeS, rightW);
            const float nameMaxW = r.width - 16.0f - (right.empty() ? 0.0f : rightW + 12.0f);
            renderer.drawText(ellipsizeEnd(renderer, row.name, theme.fontSizeM, nameMaxW),
                              AestraUI::NUIPoint(r.x + 8.0f, r.y + (m_rowHeight - theme.fontSizeM) * 0.5f - 2.0f),
                              theme.fontSizeM, theme.textPrimary);

            if (!fittedRight.empty()) {
                const float rightX = r.right() - 8.0f - renderer.measureText(fittedRight, theme.fontSizeS).width;
                renderer.drawText(fittedRight,
                                  AestraUI::NUIPoint(rightX, r.y + (m_rowHeight - theme.fontSizeS) * 0.5f - 2.0f),
                                  theme.fontSizeS, theme.textMuted);
            }
            // Folders first; project name shown without extension; folder name shown plainly.
        }
    }
    renderer.clearClipRect();

    // Bottom right: Cancel / Open.
    renderer.fillRoundedRect(m_cancelRect, theme.radiusM,
                             m_hoveredCancel ? theme.buttonBgHover : theme.buttonBgDefault);
    renderer.drawTextCentered("Cancel", m_cancelRect, theme.fontSizeM, theme.textSecondary);

    const bool canOpen = m_selected >= 0 && static_cast<std::size_t>(m_selected) < m_rows.size() &&
                         isProjectRow(m_rows[static_cast<std::size_t>(m_selected)]);
    renderer.fillRoundedRect(m_openRect, theme.radiusM,
                             canOpen ? (m_hoveredOpen ? theme.primaryHover : theme.primary) : theme.disabled);
    renderer.drawTextCentered("Open", m_openRect, theme.fontSizeM, canOpen ? theme.textOnPrimary : theme.textDisabled);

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
    m_hoveredCancel = m_cancelRect.contains(p);
    m_hoveredOpen = m_openRect.contains(p);
    m_hoveredUp = m_upRect.contains(p);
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
        if (m_cancelRect.contains(p)) {
            hide();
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
                openProject(row.path);
            }
            return true;
        }

        if (m_upRect.contains(p)) {
            goUp();
            return true;
        }

        if (m_hoveredPlace >= 0) {
            m_query.clear();
            if (m_search)
                m_search->setText("");
            m_lastClickedRow = -1;
            if (m_hoveredPlace == 0) {
                m_view = View::Recent;
                m_place = Place::Recent;
                m_scroll = 0;
                m_selected = -1;
            } else if (m_hoveredPlace == 1) {
                m_place = Place::AestraProjects;
                setCurrentFolder(m_aestraRoot);
            } else {
                m_place = Place::Home;
                setCurrentFolder(m_home);
            }
            rebuild();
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
