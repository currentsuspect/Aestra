// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The View menu: a way to every workspace and every panel that needs neither the title-bar tabs nor the transport's
// keys (Audition hides those). It lists the workspaces you are not in, and says Show or Hide for each panel.
#include "AestraApp.h"

#include "../AestraUI/Base/NUIContextMenu.h"
#include "../Core/AestraWindowManager.h"
#include "UnifiedHUD.h"

using namespace Aestra;

void AestraApp::openViewMenu() {
    if (!m_content || !m_windowManager) return;
    auto menu = std::make_shared<AestraUI::NUIContextMenu>();
    const auto add = [&menu](const std::string& text, const char* keys, std::function<void()> action) {
        auto item = std::make_shared<AestraUI::NUIContextMenuItem>(text);
        if (keys) item->setShortcut(keys);
        item->setOnClick(std::move(action));
        menu->addItem(item);
    };

    menu->addHeader("Go to");
    for (size_t i = 0; i < WorkspaceFocusModel::kSegmentCount; ++i) {
        const ViewFocus focus = WorkspaceFocusModel::focusForSegmentIndex(i);
        if (focus != m_content->getViewFocus())
            add(WorkspaceFocusModel::kSegmentLabels[i], nullptr, [this, focus]() { m_content->chooseWorkspace(focus); });
    }

    menu->addHeader("Panels");
    const auto panel = [this, &add](const char* name, const char* keys, Audio::ViewType view) {
        add((m_content->isPanelInFront(view) ? "Hide " : "Show ") + std::string(name), keys, [this, view]() { m_content->choosePanel(view); });
    };
    panel("mixer", "F3", Audio::ViewType::Mixer);
    panel("Arsenal panel", "F6", Audio::ViewType::Sequencer);
    panel("piano roll", "F7", Audio::ViewType::PianoRoll);
    add(m_content->isBrowserVisible() ? "Hide sound browser" : "Show sound browser", "F4", [this]() { m_content->toggleFileBrowser(); });
    add(m_content->isViewOpen(Audio::ViewType::Takes) ? "Hide versions" : "Show versions", "Ctrl+H", [this]() { m_content->toggleTakesPanel(); });
    if (m_content->getViewFocus() != ViewFocus::RoutingMap)
        add("Show routing graph", nullptr, [this]() { m_content->showRoutingGraph(0); });
    menu->addSeparator();
    add("Gather panels", nullptr, [this]() { m_content->gatherPanels(); });
    add("Reset panel positions", nullptr, [this]() { m_content->resetPanelPositions(); });

    menu->addHeader("Window");
    add(m_windowManager->isFullScreen() ? "Exit full screen" : "Full screen", nullptr, [this]() { m_windowManager->toggleFullScreen(); });
    add("Performance stats", "F12", [this]() {
        if (auto hud = m_windowManager->getUnifiedHUD()) hud->setVisible(!hud->isVisible());
    });

    m_windowManager->showDropdownMenu(menu, 100.0f);
}
