// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Pins the pure decisions in AestraPlat/include/WindowMaximizePolicy.h: a window already maximised is never asked
// to maximise again (each request costs ~1 s on X11), a saved-maximised window that is not yet maximised still is.

#include "../../AestraPlat/include/WindowMaximizePolicy.h"

#include <iostream>
#include <string>

using namespace Aestra::WindowMaximize;

namespace {
int g_failures = 0;
void expect(bool ok, const std::string& msg) {
    if (!ok) { std::cerr << "[FAIL] " << msg << "\n"; ++g_failures; }
}
struct MaxCase { const char* name; bool stateMax; bool winMax; bool want; };
} // namespace

int main() {
    const MaxCase maxCases[] = {
        {"saved maximised, window not yet maximised -> call", true, false, true},
        {"saved maximised, born maximised -> skip the second request", true, true, false},
        {"saved normal, window not maximised -> nothing to do", false, false, false},
        {"saved normal, window maximised -> restore path, not maximize", false, true, false},
    };
    for (const auto& c : maxCases)
        expect(shouldCallMaximize(c.stateMax, c.winMax) == c.want, std::string("shouldCallMaximize: ") + c.name);

    struct CreateCase { const char* name; bool start; bool x11; bool wl; bool want; };
    const CreateCase createCases[] = {
        {"saved maximised, plain X11 session -> request", true, true, false, true},
        {"saved maximised, XWayland -> skip (compositor places it)", true, true, true, false},
        {"saved maximised, native Wayland -> request (unchanged)", true, false, true, true},
        {"saved maximised, other driver, no Wayland -> request", true, false, false, true},
        {"saved normal, plain X11 -> no request", false, true, false, false},
        {"saved normal, XWayland -> no request", false, true, true, false},
    };
    for (const auto& c : createCases)
        expect(shouldRequestMaximizeAtCreate(c.start, c.x11, c.wl) == c.want,
               std::string("shouldRequestMaximizeAtCreate: ") + c.name);

    // A saved-maximised window created floating under XWayland: resizing it must update the size that is saved, or
    // the next launch opens at the old size. A window that is really maximised keeps its restore bounds (#655).
    struct BoundsCase { const char* name; bool tracked; bool heldBack; bool flag; bool fullscreen; bool want; };
    const BoundsCase boundsCases[] = {
        {"normal window -> remember", false, false, false, false, true},
        {"maximise held back at create (XWayland), floating -> remember", true, true, false, false, true},
        {"really maximised (tracked) -> keep the old bounds", true, false, false, false, false},
        {"maximised by the window manager (flag) -> keep", false, false, true, false, false},
        {"held back, then maximised by the compositor (flag) -> keep", true, true, true, false, false},
        {"fullscreen -> keep", false, false, false, true, false},
        {"held back but fullscreen -> keep", true, true, false, true, false},
    };
    for (const auto& c : boundsCases)
        expect(shouldRememberRestoreBounds(c.tracked, c.heldBack, c.flag, c.fullscreen) == c.want,
               std::string("shouldRememberRestoreBounds: ") + c.name);

    if (g_failures == 0) std::cout << "WindowMaximizePolicyTest: all passed\n";
    return g_failures == 0 ? 0 : 1;
}
