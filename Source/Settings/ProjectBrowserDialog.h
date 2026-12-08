// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../AestraUI/Core/NUIComponent.h"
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
 * Aestra Projects, Home. Right side: a path bar with Up, a live search box,
 * and a list of folders then projects. Folders first, name + modified; in
 * Recent, name + parent folder. Double click / Enter on a folder enters it;
 * on a project opens it. Esc closes. Search filters the current list only.
 * Only project extensions (FileFilter::projectExtensions). No previews,
 * no rename/delete/copy; the files on disk stay ordinary.
 */
class ProjectBrowserDialog : public AestraUI::NUIComponent {
public:
    ProjectBrowserDialog();
    ~ProjectBrowserDialog() override = default;

    // NUIComponent interface
    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    bool onKeyEvent(const AestraUI::NUIKeyEvent& event) override;

    /// Printable character routed explicitly by the window manager while this modal owns input.
    bool onCharacter(unsigned int codepoint, AestraUI::NUIModifiers modifiers = AestraUI::NUIModifiers::None);

    void show();
    void hide();
    bool isDialogVisible() const { return m_isVisible; }

    /// Called with the chosen project path after the dialog hides.
    void setOnOpen(std::function<void(const std::string& path)> callback) { m_onOpen = std::move(callback); }

private:
    enum class View { Recent, Folder };
    enum class Place { Recent, AestraProjects, Home };

    void rebuild();
    void setCurrentFolder(const std::filesystem::path& folder);
    void enterFolder(const std::filesystem::path& folder);
    void goUp();
    void activateSelected();
    void openProject(const std::string& path);
    void moveSelection(int delta);
    void ensureSelectionVisible();
    void clampSelection();
    void calculateLayout();

    bool m_isVisible{false};
    View m_view{View::Recent};
    Place m_place{Place::Recent};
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
    AestraUI::NUIRect m_openRect;
    std::vector<AestraUI::NUIRect> m_placeRects;
    std::vector<AestraUI::NUIRect> m_rowRects; ///< visible rows; index = row - m_scroll
    int m_visibleRows{0};
    float m_rowHeight{24.0f};

    std::function<void(const std::string& path)> m_onOpen;
};

} // namespace Aestra
