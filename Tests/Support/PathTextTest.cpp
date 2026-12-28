// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PathTextTest (#1625): a path whose name the Windows ANSI code page cannot map must turn into text without
// throwing, keep its UTF-8 name, and still open through the path itself. Headless, so the Windows (MSVC) lane
// builds and runs it: that lane's code page is Windows-1252, where path::string() throws on this name.

#include "../../Source/Core/PathText.h"
#include "TestTempDirectory.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}
} // namespace

int main() {
    namespace fs = std::filesystem;
    // "Проекты 音楽" and "音楽 demo.aes", as UTF-8 bytes so the source encoding cannot matter.
    const std::string folderName = "\xD0\x9F\xD1\x80\xD0\xBE\xD0\xB5\xD0\xBA\xD1\x82\xD1\x8B \xE9\x9F\xB3\xE6\xA5\xBD";
    const std::string fileName = "\xE9\x9F\xB3\xE6\xA5\xBD demo.aes";

    const Aestra::Tests::ScopedTempDirectory scratch("aestra-path-text");
    const fs::path folder = scratch.path() / fs::u8path(folderName);
    std::error_code ec;
    fs::create_directories(folder, ec);
    {
        std::ofstream out(folder / fs::u8path(fileName), std::ios::binary);
        out << "x";
    }

    bool threw = false;
    std::string display, forApp, listedName;
    fs::path listed;
    try {
        display = Aestra::PathText::utf8(folder.filename());
        forApp = Aestra::PathText::nativeOrUtf8(folder);
        for (const auto& entry : fs::directory_iterator(folder, ec)) {
            listedName = Aestra::PathText::utf8(entry.path().filename());
            listed = entry.path();
        }
    } catch (...) {
        threw = true;
    }
    check(!threw, "turning a name outside the code page into text never throws");
    check(display == folderName, "the display name is the UTF-8 name");
    check(!forApp.empty(), "the app's string form is never empty");
    check(listedName == fileName, "the file inside is listed under its UTF-8 name");
    check(!listed.empty() && fs::exists(listed, ec), "the path kept from the listing opens");

    std::cout << (g_failures == 0 ? "ALL PASS\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}
