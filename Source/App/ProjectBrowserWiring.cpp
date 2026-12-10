// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Wiring for the File > Open Project browser (#19, slice 1). Kept out of
// AestraApp.cpp, which is at its size pin.
#include "AestraApp.h"
#include "Core/AestraWindowManager.h"
#include "Settings/ProjectBrowserDialog.h"

void AestraApp::buildProjectBrowserDialog() {
    auto dialog = std::make_shared<Aestra::ProjectBrowserDialog>();
    dialog->setOnOpen([this](const std::string& path) { openProjectFromPath(path); });
    m_windowManager->setProjectBrowserDialog(std::move(dialog));
}

void AestraWindowManager::showProjectBrowserDialog() {
    if (m_projectBrowserDialog)
        m_projectBrowserDialog->show();
}
