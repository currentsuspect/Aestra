// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"

#include <functional>
#include <optional>

namespace Aestra::DividerLayering {

/// What one child of the overlay covers, or nothing (it is not a window: a toast strip, a layer).
using Coverage = std::function<std::optional<AestraUI::NUIRect>(const AestraUI::NUIComponent&)>;

/**
 * @brief A docked browser divider is part of the workspace: it sits above the browser and the timeline, and BELOW
 *        floating windows (plugin editors, the mixer, the Arsenal). Owner, 13 Dec 2026: the divider drew across a
 *        floating Verb editor and took the press there. Where a visible floating window covers @p p, the divider is
 *        not there: it neither draws on top nor answers. @p coverage says what each child covers; only windows count.
 */
inline bool coveredByFloating(const AestraUI::NUIComponent* overlay, const AestraUI::NUIPoint& p,
                              const Coverage& coverage) {
    if (!overlay || !overlay->isVisible() || !coverage) return false;
    for (const auto& child : overlay->getChildren()) {
        if (!child || !child->isVisible()) continue;
        if (const auto r = coverage(*child); r && r->contains(p)) return true;
    }
    return false;
}

} // namespace Aestra::DividerLayering
