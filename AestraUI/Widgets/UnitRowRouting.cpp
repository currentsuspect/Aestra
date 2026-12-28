// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UnitRow.h"

#include "Commands/AddChannelAndRouteCommand.h"
#include "Commands/SetUnitMixerChannelCommand.h"
#include "TrackManager.h"

#include <algorithm>
#include <memory>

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
