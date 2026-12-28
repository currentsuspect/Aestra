// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIContextMenu.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace Aestra {
class MixerViewModel;
}

namespace AestraUI {

/**
 * @brief The one "where should it go" list: the mixer's Add a send and Add a sidechain, a send's destination, and the routing
 *        graph's output and send menus all open it.
 *
 * Every channel @p source may feed without a loop, each with its colour: buses and returns first (the usual answer), then
 * tracks. @p current is ticked.
 */
struct RoutingDestinationMenu {
    uint32_t source{0};
    std::optional<uint32_t> current;
    bool offerMaster{false};                 ///< an output may go to Master; a send may not
    std::function<void(uint32_t target)> onPick;
    std::string newLabel;                    ///< e.g. "New return"; empty hides the row
    std::function<void()> onNew;

    std::shared_ptr<NUIContextMenu> build(const Aestra::MixerViewModel& viewModel) const;
};

} // namespace AestraUI
