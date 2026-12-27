// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Where a window that is not maximised opens, decided apart from the window system so it is unit-tested.
//
// Why: a new install opens 1280 x 720 at (100, 100). On a 1366 x 768 laptop that put the close button past the right edge
// and the bottom of the window behind the taskbar. A size saved on a bigger screen did the same.
#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace Aestra::WindowPlacement {

struct Rect {
    int x = 0, y = 0, width = 0, height = 0;
};

/// @p window moved, and only then shrunk, so that all of it is inside @p area (a screen less its taskbar).
inline Rect inside(Rect window, const Rect& area) {
    if (area.width <= 0 || area.height <= 0) return window;
    window.width = std::min(window.width, area.width);
    window.height = std::min(window.height, area.height);
    window.x = std::clamp(window.x, area.x, area.x + (area.width - window.width));
    window.y = std::clamp(window.y, area.y, area.y + (area.height - window.height));
    return window;
}

/// Which of @p screens a window belongs to: the one the most of it is on, or the nearest when it is on none. -1 for none.
inline int screenFor(const Rect& window, const std::vector<Rect>& screens) {
    int best = -1;
    long long bestArea = 0, bestGap = 0;
    for (size_t i = 0; i < screens.size(); ++i) {
        const Rect& s = screens[i];
        const auto overlap = [](long long a, long long aLen, long long b, long long bLen) { // negative: the gap between them
            return std::min(a + aLen, b + bLen) - std::max(a, b);
        };
        const long long w = overlap(window.x, window.width, s.x, s.width), h = overlap(window.y, window.height, s.y, s.height);
        const long long area = w > 0 && h > 0 ? w * h : 0;
        const long long gap = std::max(0LL, -w) + std::max(0LL, -h);
        if (best < 0 || area > bestArea || (area == 0 && bestArea == 0 && gap < bestGap)) {
            best = static_cast<int>(i);
            bestArea = area;
            bestGap = gap;
        }
    }
    return best;
}

} // namespace Aestra::WindowPlacement
