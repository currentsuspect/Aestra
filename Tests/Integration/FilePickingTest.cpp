// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Aestra's own file picker (FilePicking.h): what each kind of picker lists, what Enter and the main button hand
// back, where it opens. The sheet only draws these rules, so this is the picker's behaviour.

#include "../../Source/Core/AuditionFiles.h"
#include "../../Source/Core/FilePicking.h"
#include "../Support/TestTempDirectory.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

void require(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        std::exit(1);
    }
}

} // namespace

int main() {
    namespace FP = Aestra::FilePicking;
    using Kind = FP::Kind;
    using Action = FP::Activation::Action;
    const Aestra::Tests::ScopedTempDirectory tempDirScope{"FilePicking"};
    const auto dir = tempDirScope.path() / "files";
    std::filesystem::create_directories(dir / "Drums");
    std::filesystem::create_directories(dir / "album sketches");
    std::filesystem::create_directories(dir / ".cache");
    const auto touch = [&](const char* name) { std::ofstream(dir / name) << "x"; };
    touch("Verse Chords.MID"); touch("hook.midi"); touch("kick 01.wav"); touch("snare.FLAC");
    touch("song.aes"); touch("notes.txt"); touch(".hidden.mid");

    // What each picker lists: folders to move through, then only the files it is for.
    {
        const auto midi = FP::list(dir.string(), Kind::Midi);
        require(midi.size() == 4, "A MIDI picker lists the two folders and the two MIDI files, nothing hidden or else");
        require(midi[0].folder && midi[0].name == "album sketches" && midi[1].folder && midi[1].name == "Drums",
                "Folders come first, in name order whatever their case");
        require(midi[2].name == "hook.midi" && midi[3].name == "Verse Chords.MID", "MIDI files follow, any case of extension");

        const auto audio = FP::list(dir.string(), Kind::Audio);
        require(audio.size() == 4 && audio[2].name == "kick 01.wav" && audio[3].name == "snare.FLAC",
                "A sound picker lists the folders and the sounds");
        require(audio[2].bytes == 1, "A sound carries its size");

        const auto folders = FP::list(dir.string(), Kind::Folder);
        require(folders.size() == 2 && folders[0].folder && folders[1].folder, "A folder picker lists folders only");

        require(FP::list((dir / "not there").string(), Kind::Audio).empty(), "A folder that is not there lists as empty");
    }

    // Audition's Files page lists through the same rules, so the two never disagree on what a sound is.
    {
        const auto viaAudition = Aestra::AuditionFiles::list(dir.string());
        const auto viaPicker = FP::list(dir.string(), Kind::Audio);
        require(viaAudition.size() == viaPicker.size(), "Audition and the picker list the same rows");
        for (size_t i = 0; i < viaPicker.size(); ++i)
            require(viaAudition[i].path == viaPicker[i].path, "Audition and the picker list them in the same order");
    }

    // Search: every word, any part of the name, any case.
    {
        const auto rows = FP::list(dir.string(), Kind::Midi);
        require(FP::filter(rows, "").size() == rows.size(), "An empty search keeps everything");
        const auto chords = FP::filter(rows, "CHORDS verse");
        require(chords.size() == 1 && chords[0].name == "Verse Chords.MID", "Every word must match, in any order");
        require(FP::filter(rows, "sketch").size() == 1, "Folders are searched too");
        require(FP::filter(rows, "zzz").empty(), "No match, no rows");
    }

    // Enter and the main button.
    {
        const FP::Entry folder{"Drums", (dir / "Drums").string(), true, 0};
        const FP::Entry midiFile{"hook.midi", (dir / "hook.midi").string(), false, 1};
        const std::string here = dir.string();

        auto a = FP::activate(Kind::Midi, &midiFile, here);
        require(a.action == Action::Pick && a.path == midiFile.path, "Enter on a MIDI file picks it");
        a = FP::activate(Kind::Midi, &folder, here);
        require(a.action == Action::Enter && a.path == folder.path, "Enter on a folder goes into it");
        a = FP::activate(Kind::Midi, nullptr, here);
        require(a.action == Action::None, "A file picker with nothing chosen hands nothing back");
        a = FP::activate(Kind::Folder, &folder, here);
        require(a.action == Action::Enter, "In a folder picker, Enter on a folder still goes into it");
        a = FP::activate(Kind::Folder, nullptr, here);
        require(a.action == Action::Pick && a.path == here, "A folder picker with nothing chosen picks the folder you are in");

        require(FP::folderToUse(&folder, here) == folder.path, "Use this folder takes the folder you chose in the list");
        require(FP::folderToUse(nullptr, here) == here, "Use this folder takes the folder you are in when none is chosen");

        // A folder picker that also offers sounds (the Arsenal's Load this folder / Load this sound).
        const FP::Entry sound{"kick 01.wav", (dir / "kick 01.wav").string(), false, 1};
        require(FP::listKind(Kind::Folder, true) == Kind::Audio, "A folder picker with sounds lists like a sound picker");
        require(FP::listKind(Kind::Folder, false) == Kind::Folder, "A plain folder picker lists folders only");
        a = FP::activate(Kind::Folder, &sound, here, true);
        require(a.action == Action::Pick && a.path == sound.path, "Enter on a sound in a folder picker with sounds picks the sound");
        a = FP::activate(Kind::Folder, nullptr, here, true);
        require(a.action == Action::Pick && a.path == here, "With nothing chosen it still picks the folder you are in");
        require(FP::folderToUse(&sound, here) == here, "Load this folder with a sound chosen loads the folder you are in");
    }

    // A click on a sound only plays it, from the start, every time; a double click never picks it (owner, 16 Dec 2026).
    {
        const FP::Entry folder{"Drums", (dir / "Drums").string(), true, 0};
        const FP::Entry sound{"kick 01.wav", (dir / "kick 01.wav").string(), false, 1};
        const FP::Entry midiFile{"hook.midi", (dir / "hook.midi").string(), false, 1};
        for (bool dbl : {false, true}) {
            const auto c = FP::click(Kind::Audio, false, false, sound, dbl);
            require(c.play && !c.activate, "A click or a double click on a sound plays it and picks nothing");
            const auto k = FP::click(Kind::Folder, true, false, sound, dbl);
            require(k.play && !k.activate, "The same in a folder picker that lists sounds");
        }
        auto c = FP::click(Kind::Audio, false, false, folder, true);
        require(!c.play && c.activate, "A double click on a folder still goes into it");
        c = FP::click(Kind::Audio, false, false, folder, false);
        require(!c.play && !c.activate, "A single click on a folder only chooses it");
        c = FP::click(Kind::Midi, false, false, midiFile, true);
        require(!c.play && c.activate, "A double click on a MIDI file still picks it");
        c = FP::click(Kind::Audio, false, true, sound, true);
        require(!c.play && c.activate, "While saving, a double click on a file is not a preview");
    }

    // Places and where a picker opens.
    {
        const auto places = FP::places(dir.string(), "/definitely/not/home", (dir / "Drums").string(),
                                       {{"Samples", (dir / "album sketches").string()}, {"Dup", dir.string()}});
        require(places.size() == 3, "Places that do not exist are left out, and a folder shows once");
        require(places[0].name == "Project" && places[1].name == "Aestra" && places[2].name == "Samples",
                "The project, the Aestra folder, then the browser's own places");

        require(FP::startFolder((dir / "Drums").string(), dir.string(), places) == (dir / "Drums").string(),
                "A picker asked to start somewhere starts there");
        require(FP::startFolder("", (dir / "album sketches").string(), places) == (dir / "album sketches").string(),
                "Otherwise it opens where the last picker of its kind was");
        require(FP::startFolder((dir / "gone").string(), (dir / "gone too").string(), places) == places[0].path,
                "Folders that are gone fall back to the first place");
        require(FP::startFolder("", "", {}).empty(), "No places, no folder");
    }

    // Saving: projects listed, the name typed, the ending added once, and names that can't be files refused.
    {
        const auto projects = FP::list(dir.string(), Kind::Project);
        bool onlyProjects = !projects.empty(), hasSong = false;
        for (const auto& e : projects) {
            onlyProjects = onlyProjects && (e.folder || FP::isProject(e.path));
            hasSong = hasSong || e.name == "song.aes";
        }
        require(onlyProjects && hasSong, "A save lists folders and projects only");
        const std::string here = dir.string();
        require(FP::saveTarget(here, "Demo", "aes") == (dir / "Demo.aes").string(), "A typed name gets .aes");
        require(FP::saveTarget(here, "Demo.AES", "aes") == (dir / "Demo.AES").string(), "A name that ends in .aes keeps it");
        require(FP::saveTarget(here, "  Demo  ", "aes") == (dir / "Demo.aes").string(), "Spaces around a name are dropped");
        require(FP::saveTarget(here, "v1.2", "aes") == (dir / "v1.2.aes").string(), "A dot inside a name is not an ending");
        require(FP::saveTarget(here, "Hook", "mid") == (dir / "Hook.mid").string(), "MIDI exports get .mid");
        require(FP::saveTarget(here, "song.aestra", "aes") == (dir / "song.aestra").string() &&
                    FP::saveTarget(here, "Old.MADPROJ", "aes") == (dir / "Old.MADPROJ").string() &&
                    FP::saveTarget(here, "Take.midi", "mid") == (dir / "Take.midi").string(),
                "A project or MIDI file with another ending it keeps is saved over, not saved beside with a second ending");
        require(FP::saveTarget(here, "notes.aestra.txt", "aes") == (dir / "notes.aestra.txt.aes").string(),
                "Only the ending counts");
        // The MIDI writer adds .mid by the same rule the sheet uses, so the file the sheet checks before replacing is
        // exactly the file written, also for a name that is only the ending (PR #1604 review).
        for (const char* typed : {"Hook", "Hook.mid", ".mid", ".MID", "..mid", "v1.2", "Hook.MID", "Take.midi"}) {
            const std::string target = FP::saveTarget(here, typed, "mid");
            require(FP::withMidiExtension(target) == target, "The MIDI writer writes the exact file the sheet chose");
        }
        require(FP::withMidiExtension((dir / "Hook").string()) == (dir / "Hook.mid").string(),
                "A path from the system picker with no ending gets .mid");
        require(FP::withMidiExtension((dir / "Hook.txt").string()) == (dir / "Hook.txt").string(),
                "A path with another ending is written as given, as before");
        require(FP::saveTarget(here, "   ", "aes").empty(), "A blank name saves nothing");
        require(FP::saveTarget(here, "..", "aes").empty(), "A name of .. saves nothing");
        require(FP::saveTarget(here, "a/b", "aes").empty() && FP::saveTarget(here, "a\\b", "aes").empty(),
                "A name with a folder separator saves nothing");
        require(FP::saveTarget(here, "what?", "aes").empty() && FP::saveTarget(here, "a:b", "aes").empty(),
                "A name Windows refuses saves nothing");
        require(FP::saveTarget(here, std::string("a\tb"), "aes").empty(), "A control character saves nothing");
        require(FP::saveTarget("", "Demo", "aes").empty(), "No folder, no file");
        require(FP::saveTarget(here, ".aes", "aes") == (dir / ".aes").string() &&
                    FP::saveTarget(here, ".MID", "mid") == (dir / ".MID").string(),
                "A name that is only the ending does not get it twice");
        require(FP::saveTarget(here, "CON", "aes").empty() && FP::saveTarget(here, "nul.aes", "aes").empty() &&
                    FP::saveTarget(here, "Com1", "aes").empty() && FP::saveTarget(here, "lpt9", "mid").empty(),
                "A name Windows keeps for a device saves nothing, in any case and with an ending");
        require(FP::saveTarget(here, "Console", "aes") == (dir / "Console.aes").string() &&
                    FP::saveTarget(here, "COM10", "aes") == (dir / "COM10.aes").string() &&
                    FP::saveTarget(here, "Null mix", "aes") == (dir / "Null mix.aes").string(),
                "Names that only start like a device name are fine");
        require(FP::saveName("/music/Album/Song.aes", "aes") == "Song", "The name field shows a project without .aes");
        require(FP::saveName("Song.AES", "aes") == "Song", "in any case");
        require(FP::saveName(".aes", "aes") == ".aes", "A file that is only the ending keeps it");
        require(std::string(FP::kindNoun(Kind::Project)) == "projects", "A project picker speaks of projects");
    }

    // Save as and Save a copy save whichever project is open when the picker answers, so they wait while a system
    // picker (File > Open > Browse) is still open: that Open could switch the project under the save (PR #1604
    // review). The app layer has no headless harness, so this pins the shape of the gate in its source.
    {
        std::ifstream in(AESTRA_SOURCE_DIR "/Source/App/FilePickerWiring.cpp");
        require(in.good(), "The picker wiring's source is readable");
        std::stringstream ss;
        ss << in.rdbuf();
        const std::string src = ss.str();
        for (const char* fn : {"void AestraApp::saveProjectAs(", "void AestraApp::saveProjectCopy("}) {
            const auto at = src.find(fn);
            require(at != std::string::npos, "The save function is in the wiring");
            const auto body = src.substr(at, src.find("openOrBrowse", at) - at);
            require(body.find("systemPickerOpen()") != std::string::npos,
                    "A save waits while a system picker is still open");
        }
    }

    // The pattern export writes through that rule.
    {
        std::ifstream in(AESTRA_SOURCE_DIR "/Source/Core/AestraContentMidiFile.cpp");
        require(in.good(), "The MIDI export's source is readable");
        std::stringstream ss;
        ss << in.rdbuf();
        const std::string src = ss.str();
        const auto at = src.find("bool AestraContent::exportActivePatternAsMidi(");
        require(at != std::string::npos, "The pattern export is in its source");
        const auto body = src.substr(at, src.find("writeBytesAtomic", at) - at);
        require(body.find("FilePicking::withMidiExtension(") != std::string::npos,
                "The pattern export adds .mid by the sheet's rule");
    }

    // MIDI import reads, and MIDI export writes, whichever project is open when the picker answers, so both wait
    // while a system picker is open too, as they did when they used it (PR #1604 review).
    {
        std::ifstream in(AESTRA_SOURCE_DIR "/Source/App/MidiFileMenu.cpp");
        require(in.good(), "The MIDI menu's source is readable");
        std::stringstream ss;
        ss << in.rdbuf();
        const std::string src = ss.str();
        for (const char* item : {"importMenu->addItem(\"MIDI file", "exportMenu->addItem(\"Selected pattern as MIDI"}) {
            const auto at = src.find(item);
            require(at != std::string::npos, "The MIDI menu item is in the menu's source");
            const auto body = src.substr(at, src.find("openOrBrowse", at) - at);
            require(body.find("systemPickerOpen()") != std::string::npos,
                    "MIDI import and export wait while a system picker is still open");
        }
    }

    std::cout << "[PASS] FilePickingTest\n";
    return 0;
}
