// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UnitRow.h"

#include "Commands/AddChannelAndRouteCommand.h"
#include "Commands/SetUnitMixerChannelCommand.h"
#include "TrackManager.h"

#include <memory>

namespace AestraUI {

// "+ Add Channel" in the Arsenal router (split out of UnitRow.cpp to keep it under the file-size ratchet).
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
