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
    {
        // CodeRabbit (#1512): the renderer stops decoding at a cut multi-byte character, so a prefix ending inside
        // one measures SHORT (the dots after it are not counted) and bisection could accept a label that does not
        // fit. Measure the way the renderer does, and check the result against a true width at every limit.
        auto rendererLike = [](const std::string& s) { // 6px per code point, stops at an incomplete sequence
            float w = 0.0f;
            for (size_t i = 0; i < s.size();) {
                const unsigned char c = static_cast<unsigned char>(s[i]);
                const size_t len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : 4;
                if (i + len > s.size())
                    break;
                bool ok = true;
                for (size_t k = 1; k < len; ++k)
                    if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80)
                        ok = false;
                if (!ok)
                    break;
                w += 6.0f;
                i += len;
            }
            return w;
        };
        auto trueWidth = [](const std::string& s) {
            float w = 0.0f;
            for (unsigned char c : s)
                if ((c & 0xC0) != 0x80)
                    w += 6.0f;
            return w;
        };
        const std::string name = "Caf\xC3\xA9 \xC3\xA9t\xC3\xA9 Reverb";
        bool fits = true;
        std::string bad;
        for (float limit = 0.0f; limit <= 100.0f; limit += 1.0f) {
            const std::string out = fitToWidth(name, limit, rendererLike);
            if (trueWidth(out) > limit) {
                fits = false;
                bad = out + " @" + std::to_string(static_cast<int>(limit));
                break;
            }
        }
        check(fits, "with multi-byte names a shortened label truly fits at every width" +
                        (bad.empty() ? std::string() : ": " + bad));
    }
    if (g_failures) {
        std::cout << g_failures << " text fit check(s) failed\n";
        return 1;
    }
    std::cout << "All text fit checks passed\n";
    return 0;
}
