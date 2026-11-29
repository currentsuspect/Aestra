// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// TextFit::fitToWidth: a label shortened to a width ends in "...", fits, keeps as much as it can, and never
// splits a UTF-8 character. Measures with a fixed 6px per byte so every expectation is exact.

#include "../../AestraUI/Helpers/TextFit.h"

#include <iostream>
#include <string>

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << "\n";
    if (!ok)
        ++g_failures;
}
float px(const std::string& s) {
    return 6.0f * static_cast<float>(s.size());
}
} // namespace

int main() {
    using AestraUI::TextFit::fitToWidth;
    check(fitToWidth("Gate", 24.0f, px) == "Gate", "a label that fits is untouched");
    const std::string longName = "Sidechain Multiband Dynamics Processor"; // 38 bytes, 228px
    const std::string cut = fitToWidth(longName, 120.0f, px);
    check(px(cut) <= 120.0f, "a shortened label fits: '" + cut + "'");
    check(cut == "Sidechain Multiba...", "it keeps the longest prefix that fits");
    check(fitToWidth("Multiband Compressor", 78.0f, px) == "Multiband...", "no space left before the dots");
    check(fitToWidth("Gate", 12.0f, px).empty(), "nothing when not even the dots fit");
    const std::string utf8 = "Caf\xC3\xA9 Reverb"; // é is two bytes
    const std::string u = fitToWidth(utf8, 42.0f, px);
    check(u == "Caf...", "a two-byte character is dropped whole, not split: '" + u + "'");
    if (g_failures) {
        std::cout << g_failures << " text fit check(s) failed\n";
        return 1;
    }
    std::cout << "All text fit checks passed\n";
    return 0;
}
