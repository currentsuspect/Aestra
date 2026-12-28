// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// On Windows the system draws the pointer from Aestra's own glyphs, so it moves without waiting for a frame (beta report,
// 28 Dec 2026: a laggy pointer on a 165 Hz screen). These are the pictures it is given.

#include "NUICursorInk.h"

#include <iostream>

using namespace AestraUI;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << "\n";
    if (!ok) ++g_failures;
}
} // namespace

int main() {
    // Red must arrive as red: Windows wants the bytes the other way round, and turns them itself.
    const auto red = NUISVGRenderer::toRGBA(
        R"(<svg viewBox="0 0 24 24" xmlns="http://www.w3.org/2000/svg"><rect x="0" y="0" width="12" height="24" fill="#ff2010"/></svg>)", 24);
    check(red.size() == 24 * 24 * 4, "a glyph is as many pixels as asked");
    const auto pixel = [](const std::vector<unsigned char>& p, int x, int y) { return &p[static_cast<size_t>(y * 24 + x) * 4]; };
    if (red.size() == 24 * 24 * 4) {
        const auto* in = pixel(red, 4, 12);
        check(in[0] == 0xff && in[1] == 0x20 && in[2] == 0x10 && in[3] == 0xff, "red first, then green, blue and alpha");
        check(pixel(red, 20, 12)[3] == 0, "and clear where nothing is drawn");
    }
    check(NUISVGRenderer::toRGBA("not a picture", 24).empty(), "nonsense gives no picture");

    const Aestra::CursorPicture* given = nullptr;
    check(!NUICursorHandover::give(kNuiSplitCursorSvg, {12.0f, 12.0f}, 24), "without a taker the cursor is painted as before");
    {
        const NUICursorHandover handover([&given](const Aestra::CursorPicture& picture) { given = &picture; });
        for (int i = 0; i < kNUICursorStyleCount; ++i) {
            const auto style = static_cast<NUICursorStyle>(i);
            if (!nuiCursorSvg(style)) continue;
            given = nullptr;
            const bool taken = NUICursorHandover::give(nuiCursorSvg(style), nuiCursorHotspot(style), 24);
            bool drawn = false;
            if (given)
                for (size_t p = 3; p < given->rgba.size(); p += 4) drawn = drawn || given->rgba[p] == 255;
            const auto hotspot = nuiCursorHotspot(style);
            check(taken && drawn && given->width == 24 && given->hotX == std::lround(hotspot.x) && given->hotY == std::lround(hotspot.y),
                  "cursor style " + std::to_string(i) + " has a picture and its point");
        }
        NUICursorHandover::give(kNuiSplitCursorSvg, {12.0f, 12.0f}, 24);
        const auto* first = given;
        NUICursorHandover::give(kNuiMuteCursorSvg, {12.0f, 12.0f}, 24);
        check(given != first, "another tool is another picture");
        NUICursorHandover::give(kNuiSplitCursorSvg, {12.0f, 12.0f}, 24);
        check(given == first, "the same one is the same picture, so the pointer is not set again");
    }
    check(!NUICursorHandover::give(kNuiSplitCursorSvg, {12.0f, 12.0f}, 24), "and afterwards cursors are painted again");

    std::cout << (g_failures ? "FAILED\n" : "Cursor handover tests passed\n");
    return g_failures ? 1 : 0;
}
