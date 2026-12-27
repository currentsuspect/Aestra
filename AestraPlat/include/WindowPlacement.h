// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Where a window that is not maximised opens, decided apart from the window system so it is unit-tested.
//
// Why: a new install opens 1280 x 720 at (100, 100). On a 1366 x 768 laptop that put the close button past the right edge
// and the bottom of the window behind the taskbar. A size saved on a bigger screen did the same.
#pragma once

#include <algorithm>

namespace Aestra::WindowPlacement {

struct Rect {
    int x = 0, y = 0, width = 0, height = 0;
};

/// @p window moved, and only then shrunk, so that all of it is inside @p area (a screen less its taskbar).
inline Rect inside(Rect window, const Rect& area) {
    if (area.width <= 0 || area.height <= 0) return window;
    window.width = std::min(window.width, area.width);
    window.height = std::min(window.height, area.height);
    window.x = std::clamp(window.x, area.x, area.x + area.width - window.width);
    window.y = std::clamp(window.y, area.y, area.y + area.height - window.height);
    return window;
}

} // namespace Aestra::WindowPlacement
