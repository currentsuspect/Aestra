// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// A song or setting saved by a Windows build from before UTF-8 still finds its files (review, #1716): the path was written in
// the PC's regional code page, where "José" is Jos\xE9.
#include "AestraJSON.h"
#include "IO/PathUtils.h"
#include "OldWindowsText.h"

#include <iostream>

int main() {
    using namespace Aestra;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        std::cout << (ok ? "PASS: " : "FAIL: ") << label << "\n";
        failures += ok ? 0 : 1;
    };
    const std::string now = "C:/Users/Jos\xC3\xA9/kick.wav", old = "C:/Users/Jos\xE9/kick.wav";
    check(isUtf8(now) && isUtf8("") && isUtf8("\xF0\x9F\x94\xA5") && isUtf8("plain"), "UTF-8 is known as UTF-8");
    check(!isUtf8(old) && !isUtf8("Jos\xC3") && !isUtf8("\xFF") && !isUtf8("\xC3("), "other text is not");

    const std::string song = "{\"path\": \"" + old + "\", \"" + old + "\": 1, \"new\": \"" + now + "\"}";
    check(JSON::parse(song)["path"].asString() == old, "without a reader, text is left as it is");
#ifdef _WIN32
    if (oldWindowsCodePage() != 1252) {
        std::cout << "this PC's code page is not Western: the rest is skipped\n";
        return failures == 0 ? 0 : 1;
    }
    check(GetACP() == CP_UTF8, "premise: this program asked for UTF-8, as the app does");
    oldTextReader() = &readOldWindowsText;
    check(Audio::makeUnicodePath(old) == Audio::makeUnicodePath(now), "a sample is looked for under its real name");
#else
    oldTextReader() = [](const std::string& text) { // Western, letter by letter
        std::string out;
        for (const char c : text) {
            const auto u = static_cast<unsigned char>(c);
            if (u < 0x80) {
                out += c;
                continue;
            }
            out += static_cast<char>(0xC0 | (u >> 6));
            out += static_cast<char>(0x80 | (u & 0x3F));
        }
        return out;
    };
#endif
    const JSON read = JSON::parse(song);
    check(read["path"].asString() == now, "an old path is read as what it says");
    check(read.has(now), "also where it is a key");
    check(read["new"].asString() == now, "a new one is left alone");
    return failures == 0 ? 0 : 1;
}
