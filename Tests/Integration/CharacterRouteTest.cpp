// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Where a typed character goes (owner, 16 Dec 2026: the save window's Name field took no typing). A sheet blocks
// the root tree but keeps its own fields, so it gets the characters; dialogs with no field get none; and the
// platform bridge hands every character on rather than dropping them while the root is blocked.

#include "../../Source/Core/CharacterRoute.h"

#include <cstdlib>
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

    std::cout << "[PASS] CharacterRouteTest\n";
    return 0;
}
