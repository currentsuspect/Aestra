// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// The unit row's "Move to Synth / Move to Drums" item (#1400, FD-96): the first group is a guess from the sample's
// name, and the user corrects it here, one undo step. Audio units have nothing to move between.

#include "Commands/SetColorCommand.h"
#include "Commands/SetUnitGroupCommand.h"
#include "ColorRow.h"
#include "NUIContextMenu.h"
#include "TrackColorPalette.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <vector>

namespace AestraUI {

inline void addUnitGroupMoveItem(NUIContextMenu& menu, Aestra::Audio::TrackManager* tracks, Aestra::Audio::UnitID unitId,
                                 std::function<void(Aestra::Audio::UnitID)> onMoved) {
    using namespace Aestra::Audio;
    const auto* unit = tracks ? tracks->getUnitManager().getUnit(unitId) : nullptr;
    if (!unit || unit->type == UnitType::Audio) return;
    const UnitGroup to = unit->group == UnitGroup::Synth ? UnitGroup::Drums : UnitGroup::Synth;
    menu.addItem(to == UnitGroup::Synth ? "Move to Synth" : "Move to Drums", [tracks, unitId, to, onMoved]() {
        tracks->getCommandHistory().pushAndExecute(std::make_shared<SetUnitGroupCommand>(*tracks, unitId, to));
        if (onMoved) onMoved(unitId);
    });
    // Every sound at once, from its name: for racks from before the first guess, where everything sat under Drums.
    menu.addItem("Regroup all sounds by name", [tracks, onMoved]() {
        auto regroup = std::make_shared<RegroupUnitsByNameCommand>(*tracks);
        tracks->getCommandHistory().pushAndExecute(regroup);
        if (onMoved) onMoved(0);
    });
}

/// A row dropped under another group's header joins that group (Synth / Drums only; audio stays audio), one undo step.
inline bool moveUnitToDroppedGroup(Aestra::Audio::TrackManager& tracks, Aestra::Audio::UnitID unitId, Aestra::Audio::UnitGroup group) {
    using namespace Aestra::Audio;
    const auto* unit = tracks.getUnitManager().getUnit(unitId);
    if (!unit || unit->type == UnitType::Audio || unit->group == group) return false;
    if (group != UnitGroup::Synth && group != UnitGroup::Drums) return false;
    tracks.getCommandHistory().pushAndExecute(std::make_shared<SetUnitGroupCommand>(tracks, unitId, group));
    return true;
}

/// The palette at the foot of a sound's menu. A sound on a channel wears that channel's colour, so the channel gets it too;
/// on one of several selected sounds it colours them all. One undo step.
inline void addSoundColors(NUIContextMenu& menu, const std::shared_ptr<Aestra::Audio::TrackManager>& tracks,
                           std::vector<Aestra::Audio::UnitID> selected, Aestra::Audio::UnitID unitId) {
    using namespace Aestra::Audio;
    const auto* unit = tracks ? tracks->getUnitManager().getUnit(unitId) : nullptr;
    if (!unit) return;
    if (std::find(selected.begin(), selected.end(), unitId) == selected.end()) selected = {unitId};
    const auto* channel = unit->targetMixerChannelId != 0 ? tracks->getChannelById(unit->targetMixerChannelId) : nullptr;
    const int current = channel && channel->getTrackColorIndex() >= 0 ? channel->getTrackColorIndex() : nearestPaletteIndex(unit->color);
    addColorRow(menu, current, [tracks, selected](int index) {
        auto color = std::make_shared<SetColorCommand>(*tracks, index, paletteIndexToARGB(index));
        std::vector<uint32_t> channels; // several sounds can share one
        for (const UnitID id : selected) {
            const auto* u = tracks->getUnitManager().getUnit(id);
            if (!u) continue;
            color->unit(id);
            if (std::find(channels.begin(), channels.end(), u->targetMixerChannelId) == channels.end()) channels.push_back(u->targetMixerChannelId);
        }
        for (const uint32_t id : channels)
            if (id != 0) color->channel(id); // not the master: its colour is not this sound's
        tracks->getCommandHistory().pushAndExecute(color);
    });
}

} // namespace AestraUI
