// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// What the user reads when Aestra cannot start. It used to close without a word (comment on the beta 2 video, 28 Dec 2026).
#pragma once

#include <algorithm>
#include <string>

namespace Aestra {

struct StartFailure {
    std::string problem;   ///< a sentence; empty when nobody could say
    bool graphics = false; ///< it is about drawing, which the graphics driver does
    bool opened = false;   ///< it was already running: this is an unexpected end, not a failed start
    std::string version, system, logFile;
};

/// People paste the details in public: their home folder has their name in it.
inline std::string withoutHome(std::string text, const std::string& home) {
    if (home.size() < 2) return text;
    // On Windows C:\Users\Amina, c:\users\amina and C:/Users/Amina are the same folder.
    const bool windows = home[1] == ':';
    const auto same = [windows](char a, char b) {
        const auto plain = [](char c) { return c == '\\' ? '/' : c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
        return a == b || (windows && plain(a) == plain(b));
    };
    for (size_t at = 0;; ++at) {
        const auto found = std::search(text.begin() + static_cast<std::ptrdiff_t>(at), text.end(), home.begin(), home.end(), same);
        if (found == text.end()) return text;
        at = static_cast<size_t>(found - text.begin());
        text.replace(at, home.size(), "~");
    }
}

inline std::string messageFor(const StartFailure& f) {
    std::string text = f.opened ? "Aestra had to close." : "Aestra could not start.";
    if (!f.problem.empty()) text += "\n\n" + f.problem;
    if (f.graphics) text += "\n\nA newer graphics driver usually fixes this. Get it from the maker of your graphics card: Intel, NVIDIA or AMD.";
    return text + "\n\nThe log is here:\n" + f.logFile;
}

inline std::string detailsFor(const StartFailure& f, const std::string& home) {
    std::string text = std::string(f.opened ? "Aestra had to close" : "Aestra could not start") + "\nAestra: " + f.version + "\n";
    if (!f.system.empty()) text += "System: " + f.system + "\n";
    return text + "Problem: " + (f.problem.empty() ? "unknown" : withoutHome(f.problem, home)) + "\n";
}

/// After an update AestraUpdater starts Aestra and puts the old version back when the new one closes with an error. A window
/// waiting for a click would look like a good start, so there is none then.
inline bool startedByUpdater(const std::string& parentProgram) { return parentProgram.rfind("AestraUpdater", 0) == 0; }

} // namespace Aestra
