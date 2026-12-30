// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "RoutingDestinationMenu.h"

#include "ChannelDisplayName.h"
#include "MixerViewModel.h"
#include "TrackColorPalette.h"

#include <vector>

namespace AestraUI {

std::shared_ptr<NUIContextMenu> RoutingDestinationMenu::build(const Aestra::MixerViewModel& viewModel) const {
    auto menu = std::make_shared<NUIContextMenu>();
    menu->setCloseOnSelection(true);
    auto add = [&](uint32_t id, const std::string& name, int colorIndex) {
        auto item = std::make_shared<NUIContextMenuItem>(name, current ? NUIContextMenuItem::Type::Radio
                                                                       : NUIContextMenuItem::Type::Normal);
        if (colorIndex >= 0) {
            const uint32_t c = trackPaintARGB(paletteIndexToARGB(colorIndex));
            item->setSwatch(NUIColor(((c >> 16) & 0xFF) / 255.0f, ((c >> 8) & 0xFF) / 255.0f, (c & 0xFF) / 255.0f, 1.0f));
        }
        if (current) {
            item->setRadioGroup("destination");
            item->setChecked(id == *current);
        }
        item->setOnClick([pick = onPick, id]() {
            if (pick) pick(id);
        });
        menu->addItem(item);
    };

    std::vector<const Aestra::ChannelViewModel*> buses, tracks;
    for (const auto& d : viewModel.getAvailableDestinations(source)) {
        if (d.id == 0) {
            if (offerMaster) add(0, "Master", -1);
            continue;
        }
        const auto* ch = viewModel.getChannelById(d.id);
        if (!ch) continue;
        (ch->role == Aestra::ChannelViewModel::Role::Track ? tracks : buses).push_back(ch);
    }
    const bool named = !buses.empty() && !tracks.empty();
    if (menu->getItemCount() > 0 && !named && !(buses.empty() && tracks.empty())) menu->addSeparator();
    auto group = [&](const char* name, const std::vector<const Aestra::ChannelViewModel*>& channels) {
        if (named) menu->addHeader(name);
        for (const auto* ch : channels) add(ch->id, channelDisplayName(ch->id, ch->name), ch->trackColorIndex);
    };
    group("Buses and returns", buses);
    group("Tracks", tracks);
    if (!newLabel.empty() && onNew) {
        if (menu->getItemCount() > 0) menu->addSeparator();
        menu->addItem(newLabel, onNew);
    }
    return menu;
}

} // namespace AestraUI
