// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// How far a floating panel (a plugin editor, the mixer) may be moved. Header-only and free of UI types so it can be
// table-tested without a window.

#pragma once

#include <algorithm>

namespace AestraUI::PanelReach {

struct Pos {
    float x, y;
};

/// The handle that must stay on screen: this much of the title bar, measured from either end.
inline constexpr float kGrabW = 96.0f;

/// Where a panel at (x, y), `w` x `h`, with a title bar `titleH` tall, may sit inside the area
/// [areaX, areaX + areaW] x [areaY, areaY + areaH]. What has to stay reachable is the title bar, not the whole
/// panel (owner, 13 Dec 2026: the old rule kept every panel 14 px inside the area, so a plugin could never go lower
/// than its own height above the bottom, "a thin layer you cannot go beyond"). So the panel can go down until only
/// its title bar shows, and sideways until kGrabW of its title bar is left; its top never goes above the area.
inline Pos keepTitleBarReachable(float x, float y, float w, float h, float titleH, float areaX, float areaY,
                                 float areaW, float areaH) {
    (void)h;
    const float grab = std::min(kGrabW, w);
    const float minX = areaX - (w - grab);
    const float maxX = std::max(minX, areaX + areaW - grab);
    const float minY = areaY;
    const float maxY = std::max(minY, areaY + areaH - titleH);
    return {std::clamp(x, minX, maxX), std::clamp(y, minY, maxY)};
}

} // namespace AestraUI::PanelReach
