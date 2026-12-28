// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// A message from the system itself, for when Aestra's own window cannot open.
#include "../../include/AestraPlatform.h"

#include <SDL2/SDL.h>
#include <csignal>
#include <fstream>
#include <unistd.h>

namespace Aestra {

void Platform::showPlainMessage(const std::string& title, const std::string& text, const std::string& details) {
    // No copy here: on Linux what a program copied is gone when it closes, and this one is closing.
    // The first line of the details says what the text says already.
    const std::string shown = text + "\n\n" + details.substr(details.find('\n') + 1);
    // SDL turns "please close" into an event, which a message box does not read: logging out would wait for a click.
    std::signal(SIGTERM, SIG_DFL);
    std::signal(SIGINT, SIG_DFL);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), shown.c_str(), nullptr);
}

std::string Platform::parentProgram() {
    std::ifstream in("/proc/" + std::to_string(getppid()) + "/comm");
    std::string name;
    std::getline(in, name);
    return name;
}

} // namespace Aestra
