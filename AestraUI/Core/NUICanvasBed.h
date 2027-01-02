// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIThemeSystem.h"

namespace AestraUI {

/// The bed a musical canvas (the timeline, the piano roll) is drawn on (owner, 5 Dec 2026). On a dark theme it is a warm
/// charcoal lifted off the outer bed, a step below the panels, so the canvas is never the darkest thing on screen and its
/// grid stops reading harsh. A light theme keeps its own near-white bed. One function, so both canvases always agree.
inline NUIColor canvasBed(const NUIColor& outerBed, const NUIColor& panelBody) {
    const auto luma = [](const NUIColor& c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; };
    const NUIColor bed = luma(outerBed) < luma(panelBody) ? NUIColor::lerp(outerBed, panelBody, 0.8f) : outerBed;
    return bed.withAlpha(1.0f);
}

/// The canvas bed for the current theme.
inline NUIColor canvasBed() {
    const auto& tm = NUIThemeManager::getInstance();
    if (Skin::on() && tm.getCurrentTheme().mode == 0) return tm.getCurrentTheme().timelineBed; // cut into the ground
    return canvasBed(tm.getColor("timelineBed"), tm.getColor("backgroundPrimary"));
}

} // namespace AestraUI
