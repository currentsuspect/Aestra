// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Wiring for the File > Open Project browser (#19, slice 1). Kept out of
// AestraApp.cpp, which is at its size pin.
#include "AestraApp.h"
#include "Core/AestraWindowManager.h"
#include "Settings/ProjectBrowserDialog.h"

void AestraApp::buildProjectBrowserDialog() {
    auto dialog = std::make_shared<Aestra::ProjectBrowserDialog>();
    dialog->setOnOpen([this](const std::string& path) { openProjectWithProgress(path); });
    // Browse…: a project somewhere the dialog didn't find. Any file: projects saved without an extension count too.
    dialog->setOnBrowse([this]() {
        const std::string filter("Aestra projects\0*.aes;*.aestra;*.madproj;*\0All files\0*\0",
                                 sizeof("Aestra projects\0*.aes;*.aestra;*.madproj;*\0All files\0*\0") - 1);
        pickFileAsync([filter](Aestra::IPlatformUtils& utils) { return utils.openFileDialog("Open a project", filter); },
                      [this](const std::string& picked) { if (!picked.empty()) openProjectWithProgress(picked); });
    });
    m_windowManager->setProjectBrowserDialog(std::move(dialog));
}

void AestraWindowManager::showProjectBrowserDialog() {
    if (m_projectBrowserDialog)
        m_projectBrowserDialog->show();
}
