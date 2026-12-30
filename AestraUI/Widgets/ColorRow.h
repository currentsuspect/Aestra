// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIContextMenu.h"
#include "TrackColorPalette.h"

#include <functional>
#include <utility>
#include <vector>

namespace AestraUI {

/// The palette as squares at the foot of a right-click menu (owner, 30 Dec 2026: the colours themselves, not their names).
/// @p current is the palette index the thing wears now, -1 for none; @p onPick gets the palette index picked.
inline void addColorRow(NUIContextMenu& menu, int current, std::function<void(int)> onPick) {
    std::vector<NUIColor> colors;
    int chosen = -1;
    for (int k = 0; k < ASSIGNABLE_COUNT; ++k) { // the legacy violet slots are not offered
        const int i = ASSIGNABLE_ORDER[k];
        colors.push_back(NUIColor::fromARGB(trackPaintARGB(paletteIndexToARGB(i))));
        if (i == current) chosen = k;
    }
    menu.addSeparator();
    menu.addColors(std::move(colors), chosen, [onPick = std::move(onPick)](int k) { onPick(ASSIGNABLE_ORDER[k]); });
}

} // namespace AestraUI
