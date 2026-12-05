// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Where a popup hangs from the control that opened it. Header-only and free of UI types so it can be
// table-tested without a window.

#pragma once

#include <algorithm>

namespace AestraUI::PopupPlacement {

/// Left edge for a popup `width` wide, hung from a trigger spanning [triggerLeft, triggerRight] and kept
/// inside [viewLeft, viewRight]. The popup lines its left edge up with the trigger's; when that runs past
/// the view, it lines its right edge up with the trigger's instead, so it opens toward the room there is
/// and stays under what was clicked. A view narrower than the popup pins it to the view's left edge.
inline float hangX(float triggerLeft, float triggerRight, float width, float viewLeft, float viewRight) {
    float x = triggerLeft;
    if (x + width > viewRight)
        x = triggerRight - width;
    x = std::min(x, viewRight - width);
    return std::max(x, viewLeft);
}

} // namespace AestraUI::PopupPlacement
