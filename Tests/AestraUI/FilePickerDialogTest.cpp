// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// FilePickerDialogTest: Aestra's own file picker (owner, 16 Dec 2026: opening a MIDI file or picking a sound should
// stay inside Aestra). Sounds play as you click or arrow onto them; Enter picks; Esc cancels; Browse… hands over to
// the system picker without also cancelling; a folder picker's main button uses the folder you are in; no text
// escapes the sheet; and a PendingFileDialog gets the answer when Aestra's picker is installed.

#include "NUIComponent.h"
#include "NUITextInput.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#define private public
#include "FilePickerDialog.h"
#undef private

#include "../../Tests/Support/NullRenderer.h"

using namespace Aestra;
using namespace AestraUI;
namespace fs = std::filesystem;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

struct RecordedText { std::string text; NUIPoint position; float fontSize; };

class RecordingRenderer : public Aestra::Testing::NullRenderer {
public:
    std::vector<RecordedText> texts;
    void drawText(const std::string& text, const NUIPoint& position, float fontSize, const NUIColor&) override {
        texts.push_back(RecordedText{text, position, fontSize});
    }
};

void touch(const fs::path& p) { std::ofstream(p, std::ios::binary) << "x"; }

NUIKeyEvent key(NUIKeyCode code) {
    NUIKeyEvent e;
    e.keyCode = code;
    e.pressed = true;
    return e;
}

NUIMouseEvent click(NUIPoint at) {
    NUIMouseEvent e;
    e.position = at;
    e.button = NUIMouseButton::Left;
    e.pressed = true;
    return e;
}

NUIPoint centre(const NUIRect& r) { return {r.x + r.width * 0.5f, r.y + r.height * 0.5f}; }

std::string canon(const fs::path& p) {
    std::error_code ec;
    return fs::weakly_canonical(p, ec).string();
}

} // namespace

int main() {
    const auto root = fs::temp_directory_path() / "aestra-file-picker-dialog";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "Drums", ec);
    touch(root / "kick.wav");
    touch(root / "snare.WAV");
    touch(root / "song.mid");
    touch(root / "notes.txt");
    touch(root / "Drums" / "hat.wav");

    FilePickerDialog dialog;
    dialog.setBounds({0.0f, 0.0f, 1366.0f, 768.0f});
    std::vector<std::string> played;
    int stops = 0;
    dialog.setOnAudition([&](const std::string& path) { played.push_back(path); });
    dialog.setOnStopAudition([&]() { ++stops; });
    dialog.setPlacesProvider([&]() { return std::vector<FilePicking::Place>{{"Project", root.string()}}; });

    std::cout << "Sounds: listing, arrow to play, Space to stop, Enter to pick\n";
    {
        std::string picked;
        int cancels = 0;
        FilePickerRequest r{"Add a reference", FilePicking::Kind::Audio, "Add reference", root.string(),
                            [&](const std::string& p) { picked = p; }, [&]() { ++cancels; }, {}};
        dialog.open(std::move(r));
        check(dialog.isDialogVisible(), "the sheet opens");
        const auto& rows = dialog.rows();
        check(rows.size() == 3, "a folder and two sounds; no MIDI or text files");
        check(rows.size() == 3 && rows[0].folder && rows[0].name == "Drums", "folders come first");

        dialog.onKeyEvent(key(NUIKeyCode::Down));
        check(dialog.selectedRow() == 0 && played.empty(), "a folder is chosen without playing anything");
        dialog.onKeyEvent(key(NUIKeyCode::Down));
        check(dialog.selectedRow() == 1 && played.size() == 1 && played.back() == canon(root / "kick.wav"),
              "arrowing onto a sound plays it");
        dialog.onKeyEvent(key(NUIKeyCode::Space));
        check(dialog.auditioning().empty() && stops == 1, "Space stops the sound");
        dialog.onKeyEvent(key(NUIKeyCode::Space));
        check(dialog.auditioning() == canon(root / "kick.wav") && played.size() == 2, "Space plays it again");
        check(dialog.onCharacter(' '), "the space does not go into the search field");
        dialog.onKeyEvent(key(NUIKeyCode::Enter));
        check(picked == canon(root / "kick.wav"), "Enter picks the chosen sound");
        check(!dialog.isDialogVisible() && cancels == 0, "the sheet closes without a cancel");
        check(dialog.auditioning().empty() && stops == 2, "the sound stops when the sheet closes");
    }

    std::cout << "Clicking a sound plays it; a double click on a folder opens it; Backspace goes back up\n";
    {
        played.clear();
        FilePickerRequest r{"Add a reference", FilePicking::Kind::Audio, "Add reference", root.string(), {}, {}, {}};
        dialog.open(std::move(r));
        RecordingRenderer renderer;
        dialog.onRender(renderer);
        NUIPoint at;
        check(dialog.getRowCenter(2, at), "the second sound has a row on screen");
        dialog.onMouseEvent(click(at));
        check(dialog.selectedRow() == 2 && played.size() == 1 && played.back() == canon(root / "snare.WAV"),
              "a click chooses the sound and plays it");
        check(dialog.getRowCenter(0, at), "the folder has a row on screen");
        auto dbl = click(at);
        dbl.doubleClick = true;
        dialog.onMouseEvent(dbl);
        check(dialog.currentFolder() == canon(root / "Drums"), "a double click opens the folder");
        dialog.onKeyEvent(key(NUIKeyCode::Backspace));
        check(dialog.currentFolder() == canon(root), "Backspace with an empty search goes up");
        check(dialog.selectedRow() == 0, "and lands on the folder you came from");
        dialog.onKeyEvent(key(NUIKeyCode::Escape));
        check(!dialog.isDialogVisible(), "Esc closes the sheet");
    }

    std::cout << "MIDI: only MIDI files; Esc cancels; Browse… hands over without a cancel\n";
    {
        int cancels = 0, browses = 0;
        FilePickerRequest r{"Import a MIDI file", FilePicking::Kind::Midi, "Import", root.string(), {},
                            [&]() { ++cancels; }, [&]() { ++browses; }};
        dialog.open(r);
        check(dialog.rows().size() == 2 && dialog.rows()[1].name == "song.mid", "the folder and the MIDI file");
        dialog.onKeyEvent(key(NUIKeyCode::Escape));
        check(cancels == 1 && browses == 0, "Esc cancels");

        dialog.open(r);
        RecordingRenderer renderer;
        dialog.onRender(renderer);
        check(dialog.m_browseRect.width > 0.0f, "Browse… is shown when there is a system picker to hand over to");
        dialog.onMouseEvent(click(centre(dialog.m_browseRect)));
        check(browses == 1 && cancels == 1, "Browse… hands over to the system picker and does not cancel");
        check(!dialog.isDialogVisible(), "and the sheet closes");
    }

    std::cout << "Folders: the main button uses the folder you are in, or the one chosen\n";
    {
        std::string picked;
        FilePickerRequest r{"Choose a folder of sounds", FilePicking::Kind::Folder, "Use this folder", root.string(),
                            [&](const std::string& p) { picked = p; }, {}, {}};
        dialog.open(r);
        check(dialog.rows().size() == 1 && dialog.rows()[0].folder, "only folders are listed");
        RecordingRenderer renderer;
        dialog.onRender(renderer);
        check(dialog.m_browseRect.width <= 0.0f || !dialog.m_request.onBrowse, "no Browse… without a system picker");
        dialog.onMouseEvent(click(centre(dialog.m_mainRect)));
        check(picked == canon(root), "nothing chosen: the folder you are in");

        dialog.open(r);
        dialog.onKeyEvent(key(NUIKeyCode::Down));
        dialog.onRender(renderer);
        dialog.onMouseEvent(click(centre(dialog.m_mainRect)));
        check(picked == canon(root / "Drums"), "a chosen folder: that folder");
    }

    std::cout << "A new request cancels the one before\n";
    {
        int firstCancels = 0;
        dialog.open({"First", FilePicking::Kind::Audio, "Open", root.string(), {}, [&]() { ++firstCancels; }, {}});
        dialog.open({"Second", FilePicking::Kind::Midi, "Import", root.string(), {}, {}, {}});
        check(firstCancels == 1, "the first request hears a cancel");
        check(dialog.isDialogVisible() && dialog.m_request.title == "Second", "the second one is up");
        dialog.cancel();
    }

    std::cout << "No text escapes the sheet, with a very long name in a deep folder\n";
    {
        auto deep = root;
        for (int i = 0; i < 10; ++i) deep /= ("a-very-long-folder-name-" + std::to_string(i));
        fs::create_directories(deep, ec);
        touch(deep / (std::string(120, 'N') + ".wav"));
        dialog.open({"Find the missing sound", FilePicking::Kind::Audio, "Relink", deep.string(), {}, {}, [] {}});
        RecordingRenderer renderer;
        dialog.onRender(renderer);
        check(!renderer.texts.empty(), "the sheet drew text");
        const float left = dialog.m_dialogRect.x, right = dialog.m_dialogRect.right();
        for (const auto& t : renderer.texts) {
            const float w = renderer.measureText(t.text, t.fontSize).width;
            check(t.position.x >= left - 0.5f && t.position.x + w <= right + 0.5f, "inside the sheet: \"" + t.text.substr(0, 40) + "\"");
        }
        dialog.cancel();
        fs::remove_all(root / "a-very-long-folder-name-0", ec);  // back to Drums alone for the next part
    }

    std::cout << "A component's PendingFileDialog gets Aestra's picker's answer\n";
    {
        auto sheet = std::make_shared<FilePickerDialog>();
        sheet->setBounds({0.0f, 0.0f, 1366.0f, 768.0f});
        std::weak_ptr<FilePickerDialog> weak = sheet;
        InAppFilePicker::install([weak](FilePickerRequest& request) {
            auto s = weak.lock();
            if (!s) return false;
            s->open(std::move(request));
            return true;
        });
        PendingFileDialog pending;
        bool systemRan = false;
        const bool started = InAppFilePicker::pickInto(pending, {"Add a folder to Places", FilePicking::Kind::Folder, "Add to Places", root.string(), {}, {}, {}},
                                                       [&](IPlatformUtils&) { systemRan = true; return std::string(); });
        check(started && sheet->isDialogVisible() && pending.isPending(), "the sheet opens in place of the system picker");
        check(!pending.takeResult().has_value(), "no answer while it is open");
        sheet->onKeyEvent(key(NUIKeyCode::Down));
        sheet->onKeyEvent(key(NUIKeyCode::Enter));  // Enter on a folder opens it
        check(sheet->currentFolder() == canon(root / "Drums"), "Enter on a folder opens it");
        RecordingRenderer renderer;
        sheet->onRender(renderer);
        sheet->onMouseEvent(click(centre(sheet->m_mainRect)));
        const auto result = pending.takeResult();
        check(result.has_value() && *result == canon(root / "Drums"), "the folder comes back through the pending picker");
        check(!systemRan, "the system picker never ran");

        PendingFileDialog cancelled;
        InAppFilePicker::pickInto(cancelled, {"Choose", FilePicking::Kind::Folder, "Use", root.string(), {}, {}, {}},
                                  [](IPlatformUtils&) { return std::string(); });
        sheet->onKeyEvent(key(NUIKeyCode::Escape));
        const auto none = cancelled.takeResult();
        check(none.has_value() && none->empty(), "a cancel comes back empty, as the system picker's did");
        sheet.reset();
        check(!InAppFilePicker::open({"Gone", FilePicking::Kind::Audio, "Open", {}, {}, {}, {}}),
              "with the sheet gone, open() says so and the caller keeps its system picker");
        InAppFilePicker::install({});
    }

    fs::remove_all(root, ec);
    if (g_failures) {
        std::cout << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "All checks passed\n";
    return 0;
}
