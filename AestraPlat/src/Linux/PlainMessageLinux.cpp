// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// A message from the system itself, for when Aestra's own window cannot open.
#include "../../include/AestraPlatform.h"

#include <SDL2/SDL.h>
#include <fstream>
#include <unistd.h>

namespace Aestra {

void Platform::showPlainMessage(const std::string& title, const std::string& text, const std::string& details) {
    // No copy here: on Linux what a program copied is gone when it closes, and this one is closing.
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), (text + "\n\n" + details).c_str(), nullptr);
}

std::string Platform::parentProgram() {
    std::ifstream in("/proc/" + std::to_string(getppid()) + "/comm");
    std::string name;
    std::getline(in, name);
    return name;
}

} // namespace Aestra
