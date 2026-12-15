// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "DividerLayering.h"
#include "../Panels/WindowPanel.h"
#include "AestraPanelWindow.h"

namespace Aestra::DividerLayering {

/// The app's coverage rule: a floating panel covers its bounds, or only its title bar while minimized (it keeps its
/// expanded bounds but draws just the bar); a plugin window covers its bounds. Anything else (toasts, popups, the
/// full plugin list's own layer) is not a window and covers nothing (CodeRabbit, #1570).
inline std::optional<AestraUI::NUIRect> windowCoverage(const AestraUI::NUIComponent& c) {
    if (const auto* panel = dynamic_cast<const Aestra::Audio::WindowPanel*>(&c)) {
        auto b = panel->getBounds();
        if (panel->isMinimized()) b.height = panel->getTitleBarHeight();
        return b;
    }
    if (dynamic_cast<const AestraUI::AestraPanelWindow*>(&c)) return c.getBounds();
    return std::nullopt;
}

} // namespace Aestra::DividerLayering
