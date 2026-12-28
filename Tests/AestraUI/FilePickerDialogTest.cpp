// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// FilePickerDialogTest: Aestra's own file picker (owner, 16 Dec 2026: opening a MIDI file or picking a sound should
// stay inside Aestra). Sounds play as you click or arrow onto them; Enter picks; Esc cancels; Browse… hands over to
// the system picker without also cancelling; a folder picker's main button uses the folder you are in; no text
// escapes the sheet; and a PendingFileDialog gets the answer when Aestra's picker is installed. Every click on a sound,
// a double click too, plays it again from the start and picks nothing (owner, 16 Dec 2026: "restarts, restarts,
// restarts until you click Load this sound or Load this folder"). Also the PR #1604 review follow-ups: a cancel that
// opens the picker again, the replace question per folder, the exact file a click chose, a held Space, and an
// accented letter in the name field.

#include "NUIComponent.h"
#include "NUIIcon.h"
#include "NUITextInput.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#define private public
#include "FilePickerDialog.h"
#include "../../Source/Core/PathText.h"
#undef private

#include "../../Tests/Support/NullRenderer.h"
#include "../../Tests/Support/TestTempDirectory.h"

using namespace Aestra;
using namespace AestraUI;
namespace fs = std::filesystem;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

struct RecordedText { std::string text; NUIPoint position; float fontSize; bool clipped; NUIRect clip; };

class RecordingRenderer : public Aestra::Testing::NullRenderer {
public:
    std::vector<RecordedText> texts;
    bool clipping = false;
    NUIRect clip;
    void setClipRect(const NUIRect& r) override { clipping = true; clip = r; }
    void clearClipRect() override { clipping = false; }
    void drawText(const std::string& text, const NUIPoint& position, float fontSize, const NUIColor&) override {
        texts.push_back(RecordedText{text, position, fontSize, clipping, clip});
    }
    int polylines = 0;  ///< lines drawn by hand; the play mark is an SVG now
    void drawPolyline(const NUIPoint*, int, float, const NUIColor&) override { ++polylines; }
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
    // A folder of its own for each run, removed when the test ends however it ends (PR #1604 review: a fixed name in
    // the shared temp folder could be another run's, or left behind).
    const Aestra::Tests::ScopedTempDirectory scratch("aestra-file-picker-dialog");
    const fs::path root = scratch.path();
    std::error_code ec;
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
        NUIKeyEvent heldSpace = key(NUIKeyCode::Space);
        heldSpace.repeat = true;
        dialog.onKeyEvent(heldSpace);
        dialog.onKeyEvent(heldSpace);
        check(dialog.auditioning() == canon(root / "kick.wav") && played.size() == 2 && stops == 1,
              "holding Space down neither stops nor restarts the sound");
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
        {
            auto again = click(at);
            again.doubleClick = true;
            dialog.onMouseEvent(again);
            check(dialog.isDialogVisible() && played.size() == 2 && played.back() == canon(root / "snare.WAV"),
                  "a double click on a sound plays it again from the start and picks nothing");
        }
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

    std::cout << "A sound's play mark is a filled triangle drawn from an SVG, not lines drawn by hand\n";
    {
        dialog.open({"Add a reference", FilePicking::Kind::Audio, "Add reference", root.string(), {}, {}, {}});
        RecordingRenderer renderer;
        dialog.onRender(renderer);
        check(dialog.rows().size() == 3, "a folder and two sounds are listed, each sound with its play mark");
        check(dialog.m_playIcon != nullptr, "the play mark is an SVG icon");
        check(renderer.polylines == 0, "no outline triangle is drawn by hand");
        dialog.cancel();
    }

    std::cout << "A folder picker that also lists sounds: clicks only play; two buttons say what loads\n";
    {
        played.clear();
        std::string picked;
        int picks = 0;
        FilePickerRequest r{"Load sounds into Sampler", FilePicking::Kind::Folder, "Load this folder", root.string(),
                            [&](const std::string& p) { picked = p; ++picks; }, {}, {}};
        r.soundLabel = "Load this sound";
        r.hint = "Click a sound to hear it. Nothing loads until you press Load this folder or Load this sound.";
        dialog.open(r);
        check(dialog.rows().size() == 3, "the folder and its sounds are listed");
        RecordingRenderer renderer;
        dialog.onRender(renderer);
        check(dialog.m_soundRect.width > 0.0f, "a Load this sound button is shown");
        bool hintShown = false;
        for (const auto& t : renderer.texts) hintShown = hintShown || t.text.rfind("Click a sound to hear it", 0) == 0;
        check(hintShown, "the line under the list says a click only plays");
        dialog.onMouseEvent(click(centre(dialog.m_soundRect)));
        check(picks == 0 && dialog.isDialogVisible(), "Load this sound does nothing with no sound chosen");
        NUIPoint at;
        check(dialog.getRowCenter(1, at), "the first sound has a row on screen");
        dialog.onMouseEvent(click(at));
        auto dbl = click(at);
        dbl.doubleClick = true;
        dialog.onMouseEvent(dbl);
        check(picks == 0 && played.size() == 2 && dialog.isDialogVisible(), "clicks and double clicks only play the sound");
        dialog.onRender(renderer);
        dialog.onMouseEvent(click(centre(dialog.m_soundRect)));
        check(picks == 1 && picked == canon(root / "kick.wav"), "Load this sound hands back the chosen sound");

        dialog.open(r);
        dialog.onRender(renderer);
        dialog.onMouseEvent(click(centre(dialog.m_mainRect)));
        check(picks == 2 && picked == canon(root), "Load this folder hands back the folder you are in");

        // A narrow window stacks the three buttons; the footer grows so none covers a row.
        r.onBrowse = []() {};
        dialog.setBounds({0.0f, 0.0f, 400.0f, 500.0f});
        dialog.open(r);
        dialog.onRender(renderer);
        check(dialog.m_soundRect.y > dialog.m_mainRect.y, "the buttons stack on a narrow window");
        const float buttonsTop = std::min({dialog.m_mainRect.y, dialog.m_soundRect.y, dialog.m_browseRect.y});
        bool covered = false;
        for (const auto& row : dialog.m_rowRects) covered = covered || row.bottom() > buttonsTop;
        check(!dialog.m_rowRects.empty() && !covered, "no button covers a row");
        dialog.cancel();
        dialog.setBounds({0.0f, 0.0f, 1366.0f, 768.0f});
    }

    std::cout << "A new request cancels the one before\n";
    {
        int firstCancels = 0;
        dialog.open({"First", FilePicking::Kind::Audio, "Open", root.string(), {}, [&]() { ++firstCancels; }, {}});
        dialog.open({"Second", FilePicking::Kind::Midi, "Import", root.string(), {}, {}, {}});
        check(firstCancels == 1, "the first request hears a cancel");
        check(dialog.isDialogVisible() && dialog.m_request.title == "Second", "the second one is up");
        dialog.cancel();

        // The cancel of the request being replaced opens the picker again (PR #1604 review): every request still
        // hears an answer, and the one that opened last is the one up.
        int secondCancels = 0, thirdCancels = 0;
        dialog.open({"First", FilePicking::Kind::Audio, "Open", root.string(), {},
                     [&]() { dialog.open({"Third", FilePicking::Kind::Folder, "Use", root.string(), {},
                                          [&]() { ++thirdCancels; }, {}}); }, {}});
        dialog.open({"Second", FilePicking::Kind::Midi, "Import", root.string(), {}, [&]() { ++secondCancels; }, {}});
        check(secondCancels == 1 && thirdCancels == 0, "a cancel that opens the picker again replaces the second request, which hears a cancel");
        check(dialog.isDialogVisible() && dialog.m_request.title == "Third" && dialog.rows().size() == 1 && dialog.rows()[0].folder,
              "the request opened last is up, listing what it asked for");
        dialog.cancel();
        check(thirdCancels == 1 && !dialog.isDialogVisible(), "and it hears its own cancel");
    }

    std::cout << "No text escapes the sheet, with a very long name in a deep folder\n";
    {
        auto deep = root;
        for (int i = 0; i < 10; ++i) deep /= ("a-very-long-folder-name-" + std::to_string(i));
        fs::create_directories(deep, ec);
        const std::string longName = std::string(120, 'N') + ".wav";
        touch(deep / longName);
        // The test means something only if the long folder and name are really there and on screen (PR #1604 review).
        check(fs::is_directory(deep, ec) && fs::is_regular_file(deep / longName, ec), "the deep folder and the long-named sound exist");
        dialog.open({"Find the missing sound", FilePicking::Kind::Audio, "Relink", deep.string(), {}, {}, [] {}});
        check(dialog.currentFolder() == canon(deep), "the picker opened the deep folder");
        check(dialog.rows().size() == 1 && dialog.rows()[0].name == longName, "and lists the long-named sound");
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

    std::cout << "Saving: the name field, the .aes ending, bad names, and asking before replacing a file\n";
    {
        touch(root / "Old song.aes");
        std::vector<std::string> saved;
        int cancels = 0;
        FilePickerRequest r{"Save project", FilePicking::Kind::Project, "Save", root.string(),
                            [&](const std::string& p) { saved.push_back(p); }, [&]() { ++cancels; }, [] {}};
        r.save = true;
        r.saveName = "Untitled";
        r.saveExtension = "aes";
        dialog.open(r);
        check(dialog.saving() && dialog.typedName() == "Untitled", "the name field starts with the project's name");
        check(dialog.m_name->isFocused() && !dialog.m_search->isFocused(), "and has the keyboard, not the search");
        check(dialog.rows().size() == 2 && dialog.rows()[1].name == "Old song.aes", "the folder and the projects in it");

        for (char c : std::string("Demo")) dialog.onCharacter(static_cast<unsigned int>(c));
        check(dialog.typedName() == "Demo", "typing replaces the suggested name");
        played.clear();
        dialog.onKeyEvent(key(NUIKeyCode::Enter));
        check(saved.size() == 1 && saved.back() == (fs::path(dialog.m_dir) / "Demo.aes").string(),
              "Enter saves into the folder shown, with .aes added");
        check(!dialog.isDialogVisible() && cancels == 0, "the sheet closes without a cancel");

        dialog.open(r);
        dialog.m_name->setText("   ");
        dialog.onKeyEvent(key(NUIKeyCode::Enter));
        check(saved.size() == 1 && dialog.isDialogVisible() && !dialog.saveNote().empty(), "a blank name saves nothing and says why");
        dialog.m_name->setText("a/b");
        dialog.pressSave();
        check(saved.size() == 1 && dialog.saveNote().find("can't") != std::string::npos, "a name with a slash is refused");
        fs::create_directories(root / "Bounces.aes", ec);
        dialog.m_name->setText("Bounces");
        dialog.pressSave();
        check(saved.size() == 1 && dialog.saveNote().find("folder") != std::string::npos,
              "a name that would land on a folder is refused");
        fs::remove_all(root / "Bounces.aes", ec);
        dialog.m_name->setText("con");
        dialog.pressSave();
        check(saved.size() == 1 && dialog.saveNote().find("Windows keeps") != std::string::npos,
              "a name Windows keeps for a device is refused, and the note says why");

        RecordingRenderer renderer;
        dialog.onRender(renderer);
        NUIPoint at;
        check(dialog.getRowCenter(1, at), "the project has a row on screen");
        dialog.onMouseEvent(click(at));
        check(dialog.typedName() == "Old song" && played.empty(), "clicking a project takes its name and plays nothing");
        dialog.onMouseEvent(click(centre(dialog.m_mainRect)));
        check(saved.size() == 1 && dialog.isDialogVisible() && dialog.saveNote().rfind("Press Save again to replace", 0) == 0 &&
                  dialog.saveNote().find("Old song.aes") != std::string::npos,
              "Save on a name that is already here asks first, with what to do before the long part");
        dialog.onMouseEvent(click(centre(dialog.m_mainRect)));
        check(saved.size() == 2 && saved.back() == (fs::path(dialog.m_dir) / "Old song.aes").string() && !dialog.isDialogVisible(),
              "a second Save replaces it");

        // A held Enter repeats its key-down: the repeat of the press that asked must not answer it (PR #1604 review).
        dialog.open(r);
        dialog.m_name->setText("Old song");
        dialog.onKeyEvent(key(NUIKeyCode::Enter));
        check(saved.size() == 2 && dialog.saveNote().find("again to replace") != std::string::npos, "Enter on a name that is already here asks first");
        NUIKeyEvent held = key(NUIKeyCode::Enter);
        held.repeat = true;
        dialog.onKeyEvent(held);
        dialog.onKeyEvent(held);
        check(saved.size() == 2 && dialog.isDialogVisible(), "holding Enter down does not replace the file");
        dialog.onKeyEvent(key(NUIKeyCode::Enter));
        check(saved.size() == 3 && saved.back() == (fs::path(dialog.m_dir) / "Old song.aes").string() && !dialog.isDialogVisible(),
              "a fresh press of Enter replaces it");
        saved.pop_back();

        dialog.open(r);
        dialog.m_name->setText("Old song");
        dialog.pressSave();
        dialog.m_name->setText(" Old song");  // the same file, but the name was edited after the question
        dialog.pressSave();
        check(saved.size() == 2 && dialog.isDialogVisible(), "changing the name asks again before replacing");

        // The question answers for the folder it was asked in (PR #1604 review): go to another folder and back, and
        // Save asks again rather than replacing.
        dialog.m_name->setText("Old song");
        dialog.pressSave();
        check(!dialog.saveNote().empty() && !dialog.m_replaceTarget.empty(), "asked about replacing");
        dialog.setFolder((root / "Drums").string());
        check(dialog.saveNote().empty() && dialog.m_replaceTarget.empty(), "another folder puts the question away");
        dialog.setFolder(root.string());
        dialog.m_name->setText("Old song");
        dialog.pressSave();
        check(saved.size() == 2 && dialog.isDialogVisible() && dialog.saveNote().find("again to replace") != std::string::npos,
              "back in the first folder, Save asks again before replacing");

        // A typed letter past plain ASCII says it can't be taken yet, rather than vanish (PR #1604 review).
        dialog.m_name->setText("Caf");
        dialog.onCharacter(0xE9);
        check(dialog.typedName() == "Caf" && dialog.saveNote().find("Accented letters") != std::string::npos,
              "an accented letter in the name says it can't be typed yet");
        check(dialog.saveNote().find("Browse") != std::string::npos, "and points to Browse");

        dialog.m_name->setText(std::string(200, 'L'));
        renderer.texts.clear();
        dialog.onRender(renderer);
        const float left = dialog.m_dialogRect.x, right = dialog.m_dialogRect.right();
        bool inside = !renderer.texts.empty();
        for (const auto& t : renderer.texts) {
            // A text field scrolls a long name and clips it to itself; what shows is what counts.
            const float w = renderer.measureText(t.text, t.fontSize).width;
            const float from = t.clipped ? std::max(t.position.x, t.clip.x) : t.position.x;
            const float to = t.clipped ? std::min(t.position.x + w, t.clip.right()) : t.position.x + w;
            inside = inside && from >= left - 0.5f && to <= right + 0.5f;
        }
        check(inside, "no text escapes the sheet while saving");
        check(dialog.m_nameRect.right() <= std::min(dialog.m_mainRect.x, dialog.m_browseRect.x) + 0.5f,
              "the name field stops before the buttons");
        dialog.onKeyEvent(key(NUIKeyCode::Escape));
        check(cancels == 1 && !dialog.m_name->isVisible(), "Esc cancels and puts the name field away");
        fs::remove(root / "Old song.aes", ec);

        // Clicking a file and saving replaces that exact file, whatever case or ending it has (PR #1604 review: the
        // ".AES" project was left and a new "Song.aes" written beside it on a case-sensitive disk).
        for (const std::string file : {std::string("Song.AES"), std::string("Old.madproj")}) {
            touch(root / file);
            dialog.open(r);
            dialog.onRender(renderer);
            int row = -1;
            for (size_t i = 0; i < dialog.rows().size(); ++i)
                if (dialog.rows()[i].name == file) row = static_cast<int>(i);
            check(row >= 0 && dialog.getRowCenter(row, at), file + " has a row on screen");
            dialog.onMouseEvent(click(at));
            dialog.pressSave();
            dialog.pressSave();
            check(saved.size() == 3 && fs::path(saved.back()).filename() == file && !dialog.isDialogVisible(),
                  "two Saves after clicking " + file + " replace that file");
            if (saved.size() == 3) saved.pop_back();
            fs::remove(root / file, ec);
        }
    }

    std::cout << "Playing: a sound that ends by itself; Space after choosing a folder; leaving the folder\n";
    {
        bool engineSaysPlaying = true;
        dialog.setIsAuditioning([&]() { return engineSaysPlaying; });
        played.clear();
        stops = 0;
        dialog.open({"Add a reference", FilePicking::Kind::Audio, "Add reference", root.string(), {}, {}, {}});
        RecordingRenderer renderer;
        dialog.onRender(renderer);
        NUIPoint at;
        check(dialog.getRowCenter(1, at), "the first sound has a row on screen");
        dialog.onMouseEvent(click(at));
        check(played.size() == 1 && dialog.auditioning() == canon(root / "kick.wav"), "a click plays the sound");
        engineSaysPlaying = false;  // it reached its end, or its time limit
        dialog.onRender(renderer);
        check(dialog.auditioning().empty(), "a sound that ends by itself is no longer marked as playing");
        engineSaysPlaying = true;
        dialog.m_lastClickedRow = -1;  // a later click, not the second half of a double click
        dialog.onMouseEvent(click(at));
        check(played.size() == 2 && stops == 0, "the next click on it plays it again");
        dialog.m_lastClickedRow = -1;
        dialog.onMouseEvent(click(at));  // still playing: a click starts it again, as in a browser
        check(played.size() == 3 && stops == 0 && dialog.auditioning() == canon(root / "kick.wav"),
              "a click on the sound that is playing starts it again from the start");
        dialog.onMouseEvent(click(at));  // the second half of a double click
        check(played.size() == 4 && dialog.isDialogVisible(), "so does every click after it, double clicks included");
        engineSaysPlaying = false;
        dialog.onKeyEvent(key(NUIKeyCode::Space));
        check(played.size() == 5 && stops == 0, "and so does Space, once it has ended");
        engineSaysPlaying = true;

        dialog.onKeyEvent(key(NUIKeyCode::Up));  // onto the Drums folder: the sound keeps playing
        check(dialog.selectedRow() == 0 && !dialog.auditioning().empty(), "choosing a folder leaves the sound playing");
        dialog.onKeyEvent(key(NUIKeyCode::Space));
        check(dialog.auditioning().empty() && stops == 1, "Space stops it with a folder chosen");

        dialog.onKeyEvent(key(NUIKeyCode::Down));
        check(!dialog.auditioning().empty(), "arrowing back onto the sound plays it");
        dialog.onKeyEvent(key(NUIKeyCode::Up));
        dialog.onKeyEvent(key(NUIKeyCode::Enter));
        check(dialog.currentFolder() == canon(root / "Drums") && dialog.auditioning().empty() && stops == 2,
              "opening another folder stops the sound");
        dialog.cancel();
        dialog.setIsAuditioning({});
    }

    std::cout << "The wheel scrolls away from the chosen row, and stays there\n";
    {
        const auto many = root / "Many";
        fs::create_directories(many, ec);
        for (int i = 0; i < 60; ++i) touch(many / ("take" + std::to_string(100 + i) + ".wav"));
        dialog.open({"Add a reference", FilePicking::Kind::Audio, "Add reference", many.string(), {}, {}, {}});
        RecordingRenderer renderer;
        dialog.onRender(renderer);
        dialog.onKeyEvent(key(NUIKeyCode::Down));
        dialog.onRender(renderer);
        NUIPoint at;
        check(dialog.selectedRow() == 0 && dialog.getRowCenter(0, at), "the first row is chosen and on screen");
        NUIMouseEvent wheel;
        wheel.position = centre(dialog.m_listRect);
        wheel.wheelDelta = -1.0f;
        for (int i = 0; i < 3; ++i) dialog.onMouseEvent(wheel);
        dialog.onRender(renderer);
        check(dialog.m_scroll == 3 && !dialog.getRowCenter(0, at), "after three wheel steps the list stays scrolled");
        dialog.onKeyEvent(key(NUIKeyCode::Down));
        dialog.onRender(renderer);
        check(dialog.selectedRow() == 1 && dialog.getRowCenter(1, at), "arrowing brings the chosen row back into view");
        dialog.cancel();
        fs::remove_all(many, ec);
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

    {
        std::cout << "a folder and sound named outside the Windows code page are listed (#1625)\n";
        const std::string folderName = "\xD0\x9F\xD1\x80\xD0\xBE\xD0\xB5\xD0\xBA\xD1\x82\xD1\x8B \xE9\x9F\xB3\xE6\xA5\xBD";
        const std::string soundName = "\xE9\x9F\xB3\xE6\xA5\xBD kick.wav";
        const fs::path uni = root / fs::u8path(folderName);
        fs::create_directories(uni, ec);
        touch(uni / fs::u8path(soundName));
        bool threw = false;
        std::vector<FilePicking::Entry> top, inner;
        try {
            top = FilePicking::list(root.string(), FilePicking::Kind::Audio);
            inner = FilePicking::list(PathText::nativeOrUtf8(uni), FilePicking::Kind::Audio);
        } catch (...) {
            threw = true;
        }
        check(!threw, "listing never throws");
        const auto folderRow = std::find_if(top.begin(), top.end(), [&](const auto& e) { return e.folder && e.name == folderName; });
        check(folderRow != top.end() && fs::is_directory(folderRow->fsPath, ec), "the folder shows under its UTF-8 name and its row is the folder itself");
        check(inner.size() == 1 && inner[0].name == soundName && fs::exists(inner[0].fsPath, ec),
              "the sound shows under its UTF-8 name and its row opens");
    }

    std::cout << "A name for a new folder (Collect and save) is never a question about replacing\n";
    {
        touch(root / "Collected.aes");
        fs::create_directories(root / "Collected", ec);
        FilePickerDialog dialog;
        dialog.setBounds(NUIRect(0, 0, 1366, 768));
        std::string made;
        FilePickerRequest r;
        r.kind = FilePicking::Kind::Project;
        r.actionLabel = "Collect";
        r.startFolder = root.string();
        r.save = r.newFolder = true;
        r.saveName = "Collected";
        r.hint = "Makes a folder.";
        r.onPick = [&](const std::string& path) { made = path; };
        dialog.open(r);
        RecordingRenderer renderer;
        dialog.onRender(renderer);
        check(std::any_of(renderer.texts.begin(), renderer.texts.end(), [](const auto& t) { return t.text == "Makes a folder."; }), "it says what the button does");
        dialog.pressSave();
        check(!dialog.isDialogVisible() && fs::path(made).filename() == "Collected", "one press is enough, though a song and a folder have that name");
    }

    if (g_failures) {
        std::cout << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "All checks passed\n";
    return 0;
}
