// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The File menu's import/export group, with the audio import and the two MIDI file verbs. Kept out of AestraApp.cpp (size pin).
#include "AestraApp.h"

#include "AestraLog.h"
#include "Core/AestraContent.h"
#include "Settings/InAppFilePicker.h"
#include "../AestraUI/Base/NUIContextMenu.h"

#include <filesystem>
#include <functional>
#include <string>
#include <utility>

// File > Import and File > Export, each a submenu, so the File menu stays one screen of actions (menu rule 6).
void AestraApp::addImportExportMenu(AestraUI::NUIContextMenu& menu) {
    auto importMenu = std::make_shared<AestraUI::NUIContextMenu>();
    auto exportMenu = std::make_shared<AestraUI::NUIContextMenu>();
    // One way in for both: Aestra's own picker first, and its Browse… for a file somewhere unusual.
    const auto importFrom = [this](const char* title, Aestra::FilePicking::Kind kind, std::string filter,
                                   std::function<void(const std::string&)> bringIn) {
        // Import and export wait while a system window is open, as they did when they used it: an Open still pending
        // there could switch the project before this picker answers.
        if (systemPickerOpen()) {
            Aestra::Log::warning("Cannot import: a file picker is already open");
            return;
        }
        const auto import = [this, bringIn = std::move(bringIn)](const std::string& path) { if (!path.empty() && m_content) bringIn(path); };
        // A system window opened since this sheet did (its Open could replace the project) wins: this import waits.
        const auto importHere = [this, import](const std::string& path) {
            if (systemPickerOpen()) {
                Aestra::Log::warning("Cannot import: a file picker is already open");
                return;
            }
            import(path);
        };
        Aestra::FilePickerRequest request{title, kind, "Import", {}, importHere, {}, {}};
        request.onBrowse = [this, title, filter = std::move(filter), import]() {
            pickFileAsync([title, filter](Aestra::IPlatformUtils& utils) { return utils.openFileDialog(title, filter); }, import);
        };
        Aestra::InAppFilePicker::openOrBrowse(std::move(request));
    };
    // First, because it is what people look for here (a Discord user could not find how to import an MP3, 27 Dec 2026).
    importMenu->addItem("Audio file...", [this, importFrom]() {
        static constexpr char kFilter[] = "Audio\0*.wav;*.flac;*.mp3;*.ogg;*.oga;*.opus;*.aif;*.aiff;*.aifc;*.m4a;*.aac\0All Files\0*.*\0";
        importFrom("Import an audio file", Aestra::FilePicking::Kind::Audio, std::string(kFilter, sizeof(kFilter) - 1),
                   [this](const std::string& path) { m_content->addSoundWhereYouAre(path); });
    });
    importMenu->addItem("MIDI file...", [this, importFrom]() {
        static constexpr char kFilter[] = "MIDI File\0*.mid;*.midi\0All Files\0*.*\0";
        importFrom("Import a MIDI file", Aestra::FilePicking::Kind::Midi, std::string(kFilter, sizeof(kFilter) - 1),
                   [this](const std::string& path) { m_content->importMidiFile(path); });
    });
    exportMenu->addItem("Audio...", [this]() { startExport(); });
    exportMenu->addItem("Selected pattern as MIDI...", [this]() {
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
