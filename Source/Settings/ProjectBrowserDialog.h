// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "ModalSheet.h"
#include "ProjectBrowserModel.h"

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace AestraUI {
class NUITextInput;
}

namespace Aestra {

/**
 * @brief Modal "Open Project" browser (issue 19, slice 1).
 *
 * Replaces the OS file picker for File > Open Project. Left column: Recent,
 * the folders that hold projects, found by looking (ProjectBrowserModel). Right side: one row per project (name,
 * where it lives, its versions, a small history line, last edited); a project's versions, history and backups are
 * part of its row, never rows of their own (owner, 13 Dec 2026). Search finds projects in every place. Double click
 * or Enter opens; Esc and the close cross close; Browse… hands over to the system picker. No rename/delete/copy.
 */
class ProjectBrowserDialog : public ModalSheet {
public:
    ProjectBrowserDialog();
    ~ProjectBrowserDialog() override = default;

    // NUIComponent interface
    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    bool onKeyEvent(const AestraUI::NUIKeyEvent& event) override;

    /// Printable character routed explicitly by the window manager while this modal owns input.
    bool onCharacter(unsigned int codepoint, AestraUI::NUIModifiers modifiers = AestraUI::NUIModifiers::None) override;

    void show();
    void hide();
    bool isDialogVisible() const override { return m_isVisible; }

    /// Called with the chosen project path after the dialog hides.
    void setOnOpen(std::function<void(const std::string& path)> callback) { m_onOpen = std::move(callback); }
    /// "Browse…": the system file picker, for a project somewhere the dialog didn't find (the dialog hides first).
    void setOnBrowse(std::function<void()> callback) { m_onBrowse = std::move(callback); }

private:
    enum class View { Recent, Folder };

    void rebuild();
    void setCurrentFolder(const std::filesystem::path& folder);
    void enterFolder(const std::filesystem::path& folder);
    void goUp();
    void activateSelected();
    void openProject(const std::string& path);
    void openProject(const ProjectBrowserRow& row);
    void moveSelection(int delta);
    void ensureSelectionVisible();
    void clampSelection();
    void calculateLayout();

    bool m_isVisible{false};
    View m_view{View::Recent};
    std::vector<ProjectPlace> m_places;   ///< found at show(): Recent, then folders that hold projects
    int m_placeIndex{0};
    std::filesystem::path m_currentFolder;
    std::filesystem::path m_lastFolder;
    std::filesystem::path m_aestraRoot;
    std::filesystem::path m_home;
    bool m_shownOnce{false};

    std::string m_query;
    std::vector<ProjectBrowserRow> m_rows;
    std::string m_error;
    int m_selected{-1};
    int m_hovered{-1};
    int m_hoveredPlace{-1};
    int m_scroll{0};
    bool m_hoveredUp{false};
    bool m_hoveredBrowse{false};
    bool m_hoveredCancel{false};
    bool m_hoveredOpen{false};
    bool m_hoveredClose{false};

    int m_lastClickedRow{-1};
    std::chrono::steady_clock::time_point m_lastClickTime{};

    std::shared_ptr<AestraUI::NUITextInput> m_search;

    // Layout, recalculated for render + hit testing.
    AestraUI::NUIRect m_dialogRect;
    AestraUI::NUIRect m_closeRect;
    AestraUI::NUIRect m_listRect;
    AestraUI::NUIRect m_pathRect;
    AestraUI::NUIRect m_upRect;
    AestraUI::NUIRect m_searchRect;
    AestraUI::NUIRect m_cancelRect;
    AestraUI::NUIRect m_browseRect;
    AestraUI::NUIRect m_noteRect;   ///< the line under the list: versions and history live inside each project
    AestraUI::NUIRect m_openRect;
    std::vector<AestraUI::NUIRect> m_placeRects;
    std::vector<AestraUI::NUIRect> m_rowRects; ///< visible rows; index = row - m_scroll
    int m_visibleRows{0};
    float m_rowHeight{24.0f};

    std::function<void(const std::string& path)> m_onOpen;
    std::function<void()> m_onBrowse;
    void selectPlace(int index);
};

} // namespace Aestra
