// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The File menu's import/export group, with the two MIDI file verbs. Kept out of AestraApp.cpp (size pin).
#include "AestraApp.h"

#include "AestraLog.h"
#include "Core/AestraContent.h"
#include "Settings/InAppFilePicker.h"
#include "../AestraUI/Base/NUIContextMenu.h"

#include <filesystem>

// File > Import and File > Export, each a submenu, so the File menu stays one screen of actions (menu rule 6).
void AestraApp::addImportExportMenu(AestraUI::NUIContextMenu& menu) {
    auto importMenu = std::make_shared<AestraUI::NUIContextMenu>();
    auto exportMenu = std::make_shared<AestraUI::NUIContextMenu>();
    importMenu->addItem("MIDI file\xE2\x80\xA6", [this]() {
        // Import and export wait while a system window is open, as they did when they used it: an Open still pending
        // there could switch the project before this picker answers.
        if (systemPickerOpen()) {
            Aestra::Log::warning("Cannot import MIDI: a file picker is already open");
            return;
        }
        // Aestra's own picker (Browse… keeps the system one for a file somewhere unusual).
        const auto import = [this](const std::string& path) { if (!path.empty() && m_content) m_content->importMidiFile(path); };
        // A system window opened since this sheet did (its Open could replace the project) wins: this import waits.
        const auto importHere = [this, import](const std::string& path) {
            if (systemPickerOpen()) {
                Aestra::Log::warning("Cannot import MIDI: a file picker is already open");
                return;
            }
            import(path);
        };
        Aestra::FilePickerRequest request{"Import a MIDI file", Aestra::FilePicking::Kind::Midi, "Import", {}, importHere, {}, {}};
        request.onBrowse = [this, import]() {
            const std::string filter = std::string("MIDI File\0*.mid;*.midi\0All Files\0*.*\0",
                                                   sizeof("MIDI File\0*.mid;*.midi\0All Files\0*.*\0") - 1);
            pickFileAsync([filter](Aestra::IPlatformUtils& utils) { return utils.openFileDialog("Import MIDI File", filter); }, import);
        };
        Aestra::InAppFilePicker::openOrBrowse(std::move(request));
    });
    exportMenu->addItem("Audio\xE2\x80\xA6", [this]() { startExport(); });
    exportMenu->addItem("Selected pattern as MIDI\xE2\x80\xA6", [this]() {
        if (!m_content) return;
        if (systemPickerOpen()) {
            Aestra::Log::warning("Cannot export MIDI: a file picker is already open");
            return;
        }
        const auto exportTo = [this](const std::string& path) {
            if (!path.empty() && m_content) m_content->exportActivePatternAsMidi(path);
        };
        Aestra::FilePickerRequest request{"Export the pattern as MIDI", Aestra::FilePicking::Kind::Midi, "Export", {}, exportTo, {}, {}};
        request.save = true;
        request.saveName = "Pattern";
        request.saveExtension = "mid";
        const std::string project = m_documentState.canonicalPath();
        if (!project.empty()) request.startFolder = std::filesystem::path(project).parent_path().string();
        request.onBrowse = [this, exportTo]() {
            Aestra::IPlatformUtils::SaveFileDialogOptions options;
            options.title = "Export Selected Pattern as MIDI";
            options.filter = std::string("MIDI File\0*.mid\0All Files\0*.*\0", sizeof("MIDI File\0*.mid\0All Files\0*.*\0") - 1);
            options.defaultExtension = "mid";
            pickFileAsync([options](Aestra::IPlatformUtils& utils) { return utils.saveFileDialog(options); }, exportTo);
        };
        Aestra::InAppFilePicker::openOrBrowse(std::move(request));
    });
    menu.addSubmenu("Import", importMenu);
    menu.addSubmenu("Export", exportMenu);
}
