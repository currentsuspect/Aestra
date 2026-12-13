// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"

namespace Aestra::DividerLayering {

/**
 * @brief A docked browser divider is part of the workspace: it sits above the browser and the timeline, and BELOW
 *        floating windows (plugin editors, the mixer, the Arsenal). Owner, 13 Dec 2026: the divider drew across a
 *        floating Verb editor and took the press there. Where a visible floating window covers @p p, the divider is
 *        not there: it neither draws on top nor answers.
 *
 * Children of @p overlay that span the whole overlay are layers (a popup layer, a toast area), not windows, and are
 * skipped.
 */
inline bool coveredByFloating(const AestraUI::NUIComponent* overlay, const AestraUI::NUIPoint& p) {
    if (!overlay || !overlay->isVisible()) return false;
    const auto layer = overlay->getBounds();
    for (const auto& child : overlay->getChildren()) {
        if (!child || !child->isVisible()) continue;
        const auto b = child->getBounds();
        if (b.x <= layer.x && b.y <= layer.y && b.right() >= layer.right() && b.bottom() >= layer.bottom()) continue;
        if (b.contains(p)) return true;
    }
    return false;
}

} // namespace Aestra::DividerLayering
