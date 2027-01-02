// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UnitRow.h"

#include "Commands/AddChannelAndRouteCommand.h"
#include "Commands/SetUnitMixerChannelCommand.h"
#include "Models/ChannelKind.h"
#include "TrackColorPalette.h"
#include "TrackManager.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace AestraUI {

// "+ Add Channel" in the Arsenal router (split out of UnitRow.cpp to keep it under the file-size ratchet).
void UnitRow::showControlHints(const NUIMouseEvent& event) {
    const NUIRect row = getBounds();
    if (m_isDragging || (m_viewport.height > 0.0f && !m_viewport.contains(event.position))) {
        hideRemoteTooltip(this);
        return;
    }
    // The same control block onMouseEvent hands to handleControlClick, in the row's own coordinates.
    const auto pills = controlPillRects({42.0f, 0.0f, std::max(0.0f, controlFloorForDensity(row.width) - 48.0f), row.height});
    const auto at = [&row](NUIRect r) { return NUIRect{row.x + r.x, row.y + r.y, r.width, r.height}; };
    showHints(event, {{at(pills[1]), "Mute"},
                      {at(pills[2]), "Solo"},
                      {at(pills[0]), "Mixer channel\nClick to choose where this sound goes"},
                      {at({6.0f, 6.0f, 32.0f, row.height - 12.0f}), "Drag to move this sound"}});
}

void UnitRow::addMixerRouteItems(NUIContextMenu& menu) {
    using Aestra::Audio::ChannelKind;
    const auto item = [this](uint32_t id, const std::string& label, int paletteIndex) {
        auto row = std::make_shared<NUIContextMenuItem>(label, NUIContextMenuItem::Type::Checkbox); // tick in the shared slot
        row->setChecked(id == m_mixerChannelId);
        row->setOnClick([this, id]() { routeToMixerChannel(id); });
        if (paletteIndex >= 0) row->setSwatch(NUIColor::fromARGB(trackPaintARGB(paletteIndexToARGB(paletteIndex)))); // the channel's own colour
        return row;
    };
    menu.addItem(item(Aestra::Audio::MASTER_MIXER_CHANNEL_ID, "Master", -1));

    // A sound is offered the sounds' channels and the groups. The tracks' are one step further in.
    const auto kinds = Aestra::Audio::channelKinds(*m_trackManager);
    std::vector<std::shared_ptr<NUIContextMenuItem>> sounds, groups;
    auto tracks = std::make_shared<NUIContextMenu>();
    for (size_t i = 0; i < m_trackManager->getChannelCount(); ++i) {
        const auto* channel = m_trackManager->getChannel(i);
        if (!channel) continue;
        const uint32_t id = channel->getChannelId();
        const auto it = kinds.find(id);
        const ChannelKind kind = it == kinds.end() ? ChannelKind::Open : it->second;
        auto row = item(id, std::to_string(i + 1) + " · " + channel->getName(),
                        resolveTrackColorIndex(channel->getTrackColorIndex(), channel->getColor(), i));
        if (kind == ChannelKind::Track) tracks->addItem(row);
        else (kind == ChannelKind::Group ? groups : sounds).push_back(row);
    }
    if (!sounds.empty()) menu.addHeader("Sounds");
    for (const auto& row : sounds) menu.addItem(row);
    if (!groups.empty()) menu.addHeader("Buses and returns");
    for (const auto& row : groups) menu.addItem(row);
    if (tracks->getItemCount() > 0) {
        menu.addSeparator();
        menu.addSubmenu("Through a track", tracks);
    }
}

void UnitRow::routeToNewMixerChannel() {
    if (!m_trackManager || !m_manager.getUnit(m_unitId)) {
        return;
    }

    // Create a new mixer channel and route this unit to it in one undoable step.
    m_trackManager->getCommandHistory().pushAndExecute(std::make_shared<Aestra::Audio::AddChannelAndRouteCommand>(
        *m_trackManager, [this](uint32_t channelId) {
            return std::make_shared<Aestra::Audio::SetUnitMixerChannelCommand>(*m_trackManager, m_unitId, channelId);
        }));
    m_trackManager->markModified();
    updateState();
    invalidateVisuals();
}

} // namespace AestraUI
