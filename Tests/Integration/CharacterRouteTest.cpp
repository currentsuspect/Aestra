// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Where a typed character goes (owner, 16 Dec 2026: the save window's Name field took no typing). A sheet blocks
// the root tree but keeps its own fields, so it gets the characters; dialogs with no field get none; and the
// platform bridge hands every character on rather than dropping them while the root is blocked.

#include "../../Source/Core/CharacterRoute.h"
#include "../../Source/Core/HeldKeys.h"
#include "../../AestraPlat/include/TypedText.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

void require(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        std::exit(1);
    }
}

} // namespace

int main() {
    namespace CR = Aestra::CharacterRoute;
    using To = CR::To;

    require(CR::route('a', true, false, false) == To::Sheet, "A sheet gets what you type");
    require(CR::route('a', true, true, false) == To::Sheet, "even over another dialog (the picker over missing audio)");
    require(CR::route('a', true, false, true) == To::Sheet, "and while other input is held");
    require(CR::route(' ', true, false, false) == To::Sheet, "Space reaches the sheet too");
    require(CR::route('a', false, true, false) == To::Nothing, "A dialog with no field to type in takes nothing");
    require(CR::route('a', false, false, true) == To::Nothing, "Held input takes nothing");
    require(CR::route('a', false, false, false) == To::Focused, "Otherwise the focused field gets it");
    require(CR::route('\t', true, false, false) == To::Nothing && CR::route(127, false, false, false) == To::Nothing,
            "Control characters go nowhere");
    // A letter past ASCII reaches a sheet, which says it can't take it yet; nothing else would keep it (PR #1604).
    require(CR::route(0xE9, true, false, false) == To::Sheet, "An accented letter reaches the sheet");
    require(CR::route(0xE9, false, false, false) == To::Nothing, "and nothing else, since no field keeps it");
    require(CR::route(0x85, true, false, false) == To::Nothing, "Control characters past ASCII go nowhere");

    // The Linux bridge hands on every character SDL types, accented letters included (it dropped them).
    std::vector<unsigned int> typed;
    Aestra::TypedText::forEachCharacter("Caf\xC3\xA9 \xE2\x82\xAC\xF0\x9F\x8E\xB5", [&](unsigned int cp) { typed.push_back(cp); });
    require(typed == std::vector<unsigned int>{'C', 'a', 'f', 0xE9, ' ', 0x20AC, 0x1F3B5},
            "Typed UTF-8 becomes its characters");
    typed.clear();
    Aestra::TypedText::forEachCharacter("a\xC3\x80\xA9" "b\xE2\x82", [&](unsigned int cp) { typed.push_back(cp); });
    require(typed == std::vector<unsigned int>{'a', 0xC0, 'b'}, "Broken bytes are skipped, the rest still arrives");

    // The bridge must hand characters on while the root is blocked; it used to drop them, which is the bug.
    std::ifstream in(AESTRA_SOURCE_DIR "/AestraUI/Platform/NUIPlatformBridge.cpp");
    require(in.good(), "The platform bridge's source is readable");
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string src = ss.str();
    const auto start = src.find("m_window->setCharCallback(");
    require(start != std::string::npos, "The bridge sets a character callback");
    const auto end = src.find("});", start);
    const std::string body = src.substr(start, end - start);
    require(body.find("m_rootInputBlockedCallback") == std::string::npos,
            "The bridge does not drop characters while the root is blocked");
    require(body.find("m_charCallback(codepoint)") != std::string::npos, "The bridge hands every character to the app");

    // A held key repeats its key-down with no release between: only a press after a release is fresh.
    Aestra::HeldKeys held;
    require(!held.press(13), "The first press of a key is fresh");
    require(held.press(13) && held.press(13), "Presses while it is still held are repeats");
    require(!held.press(32), "Another key is fresh while the first is held");
    held.release(13);
    require(!held.press(13), "After a release the next press is fresh again");
    held.clear();
    require(!held.press(13) && !held.press(32), "After focus is lost nothing counts as held");

    // A key a sheet took stays the sheet's until it comes up: holding Escape on the picker closes the picker, and its
    // repeats must not go on to close the Missing audio dialog under it (PR #1604 review).
    Aestra::HeldKeys owned;
    require(!owned.press(27), "Escape goes down");
    owned.claimForSheet(27);
    require(owned.repeatOfSheetKey(27, owned.press(27)), "Its repeats after the sheet closed act on nothing");
    require(!owned.repeatOfSheetKey(32, owned.press(32)), "Another key is not the sheet's");
    owned.release(27);
    require(!owned.repeatOfSheetKey(27, owned.press(27)), "A fresh Escape after letting go acts again");
    owned.claimForSheet(27);
    owned.clear();
    require(!owned.repeatOfSheetKey(27, owned.press(27)), "Losing focus forgets the sheet's keys too");

    // The window manager marks the sheet's key events with it and hands the sheet its releases too.
    std::ifstream wm(AESTRA_SOURCE_DIR "/Source/Core/AestraWindowManager.cpp");
    require(wm.good(), "The window manager's source is readable");
    std::stringstream wss;
    wss << wm.rdbuf();
    const std::string wsrc = wss.str();
    const auto sheetAt = wsrc.find("if (Aestra::ModalSheet* sheet = visibleSheet()) {\n            AestraUI::NUIKeyEvent event;");
    require(sheetAt != std::string::npos, "The window manager builds a key event for the sheet");
    const std::string sheetBody = wsrc.substr(sheetAt, wsrc.find("return; // Block all other key handling", sheetAt) - sheetAt);
    require(sheetBody.find("event.repeat = repeat;") != std::string::npos, "The sheet's key events say when they repeat");
    require(sheetBody.find("m_heldKeys.claimForSheet(key);") != std::string::npos, "A press the sheet takes is the sheet's");
    const auto after = wsrc.find("return; // Block all other key handling", sheetAt);
    require(wsrc.find("if (pressed && m_heldKeys.repeatOfSheetKey(key, repeat)) return;", after) == wsrc.find("if (pressed && m_heldKeys.repeatOfSheetKey", after) &&
                wsrc.find("if (pressed && m_heldKeys.repeatOfSheetKey(key, repeat)) return;", after) <
                    wsrc.find("m_missingAssetsDialog->onKeyEvent(event)", after),
            "A held sheet key is dropped before it reaches the Missing audio dialog");
    require(wsrc.find("m_heldKeys.clear()") != std::string::npos, "Losing focus forgets the held keys");

    // No headless harness opens the app's own pickers, so these pin the shape one layer down (PR #1604 review).
    const auto readSource = [](const char* rel) {
        std::ifstream in(std::string(AESTRA_SOURCE_DIR) + rel);
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    };
    // A relink answer counts only for the project and Missing audio list it was asked from.
    const std::string wiring = readSource("/Source/App/FilePickerWiring.cpp");
    const auto relinkAt = wiring.find("void AestraApp::relinkMissingAsset(");
    require(relinkAt != std::string::npos, "The relink request is readable");
    const std::string relink = wiring.substr(relinkAt, wiring.find("openOrBrowse(std::move(request))", relinkAt) - relinkAt);
    require(relink.find("m_documentGeneration.load(") != std::string::npos && relink.find("dialog->generation() == listAtOpen") != std::string::npos,
            "The relink request remembers the project and list it was opened for");
    require(relink.find("if (stillCurrent()) relinkMissingAssetFrom(entry, path);") != std::string::npos &&
                relink.find("if (stillCurrent()) dialog->markRelinkFailed(stored);") != std::string::npos &&
                relink.find("if (stillCurrent()) relinkMissingAssetFrom(entry, {});") != std::string::npos,
            "A pick, a cancel and Browse from an old project change nothing");
    // The sheet's MIDI import waits when a system window opened meanwhile.
    const std::string midi = readSource("/Source/App/MidiFileMenu.cpp");
    const auto hereAt = midi.find("const auto importHere = ");
    require(hereAt != std::string::npos && midi.find("if (systemPickerOpen())", hereAt) < midi.find("import(path);", hereAt) &&
                midi.find("\"Import\", {}, importHere,") != std::string::npos,
            "The sheet's import checks for a system picker before it imports");
    // The Linux bridge hands on every typed character, not only ASCII.
    const std::string linuxBridge = readSource("/AestraPlat/src/Linux/PlatformWindowLinux.cpp");
    require(linuxBridge.find("TypedText::forEachCharacter(e.text.text") != std::string::npos, "The Linux bridge decodes typed UTF-8");

    std::cout << "[PASS] CharacterRouteTest\n";
    return 0;
}
