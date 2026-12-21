// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Letters keep their gaps wherever a line of text starts (TextSpacing.h).
#include "../../AestraUI/Graphics/TextSpacing.h"

#include <cmath>
#include <iostream>

namespace TS = AestraUI::TextSpacing;

namespace {
int g_failures = 0;
void check(bool ok, const char* what) {
    std::cout << (ok ? "  ok   " : "  FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}
} // namespace

int main() {
    // Two letters from a 20 px sheet drawn at 11 px: 10 texels wide, 1 in from the pen, 12 to the next pen.
    constexpr float scale = 11.0f / 20.0f;
    bool even = true, edges = true;
    for (int i = 0; i < 100; ++i) {
        const float pen = 40.0f + i * 0.01f;
        const auto a = TS::place(pen, 1.0f, 10.0f, scale);
        const auto b = TS::place(pen + 12.0f * scale + TS::tracking(11.0f), 1.0f, 10.0f, scale);
        const float gap = (b.left + scale) - (a.right - scale); // ink to ink, without the spare texel on each side
        even = even && std::abs(gap - (2.0f * scale + TS::tracking(11.0f))) < 1e-3f;
        edges = edges && std::abs((a.right - a.left) / (a.texRight - a.texLeft) - scale) < 1e-4f;
    }
    check(even, "the gap between two letters is the same wherever the text starts");
    check(edges, "a letter is never stretched to fit the pixels");
    const auto space = TS::place(5.0f, 0.0f, 0.0f, scale);
    check(space.left == space.right, "a space draws nothing");

    check(TS::tracking(11.0f) > 0.25f && TS::tracking(12.0f) > TS::tracking(11.0f), "small text gets room");
    check(TS::tracking(16.0f) < TS::tracking(13.0f), "which fades as text grows");
    check(TS::tracking(18.0f) == 0.0f && TS::tracking(32.0f) == 0.0f, "headings keep the font's own fit");

    std::cout << (g_failures ? "TextSpacingTest FAILED\n" : "TextSpacingTest passed\n");
    return g_failures ? 1 : 0;
}
