// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// StartFailureTest: a start that fails says why (comment on the beta 2 video, 28 Dec 2026).
#include "App/StartFailure.h"

#include <iostream>

using namespace Aestra;

int main() {
    int failures = 0;
    const auto check = [&failures](bool ok, const char* what) {
        std::cout << (ok ? "PASS: " : "FAIL: ") << what << std::endl;
        if (!ok) ++failures;
    };
    const auto has = [](const std::string& text, const char* part) { return text.find(part) != std::string::npos; };

    StartFailure f;
    f.problem = "Aestra draws with OpenGL 3.3. This computer offers: GDI Generic (Microsoft Corporation), OpenGL 1.1.0.";
    f.graphics = true;
    f.version = "0.9.0-beta.2";
    f.system = "Windows 11 (build 22631)";
    f.logFile = "C:\\Users\\Amina\\AppData\\Local\\Aestra\\logs\\a.log";
    check(has(messageFor(f), "could not start") && has(messageFor(f), "OpenGL 1.1.0"), "the message says what is wrong");
    check(has(messageFor(f), "graphics driver") && has(messageFor(f), "a.log"), "what to do about it, and where the log is");
    const std::string details = detailsFor(f, "C:\\Users\\Amina");
    check(has(details, "0.9.0-beta.2") && has(details, "Windows 11") && has(details, "GDI Generic"), "the details have what a report needs");
    check(!has(details, "Amina"), "and no log path, which has the user's name in it");

    f.problem = "cannot open C:\\Users\\Amina\\x and C:\\Users\\Amina\\y";
    f.graphics = false;
    check(has(detailsFor(f, "C:\\Users\\Amina"), "cannot open ~\\x and ~\\y"), "nor in an error text");
    check(!has(messageFor(f), "graphics driver"), "another problem: no advice about graphics");
    check(withoutHome("a/b", "/") == "a/b" && withoutHome("a/b", "") == "a/b", "no home folder: the text stays as it is");
    check(withoutHome("C:/Users/Amina/x.aes, c:\\users\\amina\\y", "C:\\Users\\Amina") == "~/x.aes, ~\\y", "Windows: the same folder written another way");
    check(withoutHome("/home/Amina/x /home/amina/y", "/home/amina") == "/home/Amina/x ~/y", "elsewhere another case is another folder");
    f.opened = true;
    check(has(messageFor(f), "had to close") && !has(messageFor(f), "could not start"), "an end while it was running is called that");
    f.problem.clear();
    check(has(detailsFor(f, ""), "Problem: unknown"), "an unknown problem says so");

    check(startedByUpdater("AestraUpdater.exe") && startedByUpdater("AestraUpdater"), "started by the updater: no window in its way");
    check(!startedByUpdater("explorer.exe") && !startedByUpdater(""), "started by the user: the message is shown");
    return failures == 0 ? 0 : 1;
}
