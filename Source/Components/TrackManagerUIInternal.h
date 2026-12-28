// © 2025 Aestra Studios All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Internal helpers shared by the TrackManagerUI* translation units (split
// out of the former monolithic TrackManagerUI.cpp). Not part of the public
// API — include only from TrackManagerUI*.cpp files, after TrackManagerUI.h.

#include "../AestraUI/Base/NUIContextMenu.h"
#include "TrackManagerUIMath.h" // kTimeline* constants + safeClampFloat (no widget deps)

#include <algorithm>
#include <cmath>
#include <memory>

// Remotery profiling stubs (disabled)
#define rmt_ScopedCPUSample(name, flags) ((void)0)
#define rmt_BeginCPUSample(name, flags) ((void)0)
#define rmt_EndCPUSample() ((void)0)

namespace Aestra {
namespace Audio {

/** @brief Remove a context menu from its current parent, if any. */
inline void detachContextMenu(const std::shared_ptr<AestraUI::NUIContextMenu>& menu) {
    AestraUI::NUIContextMenu::detach(menu);
}

inline void attachAndShowContextMenu(AestraUI::NUIComponent* owner, const std::shared_ptr<AestraUI::NUIContextMenu>& menu,
                              const AestraUI::NUIPoint& position) {
    AestraUI::NUIContextMenu::attachAndShow(owner, menu, position); // the kit's one way to pop a menu
}

} // namespace Audio
} // namespace Aestra
