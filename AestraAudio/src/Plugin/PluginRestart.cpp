// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Restarting a plugin that stopped working: a fresh copy takes the crashed one's place, with its last good settings.
//
// To the user it is the same plugin, so everything around it stays: its place in the chain, its identity (automation is
// addressed to that), its power key and its dry/wet. Inserting it anew would have reset all of them.

#include "Models/UnitManager.h"
#include "Plugin/EffectChain.h"

#include <memory>
#include <utility>

namespace Aestra {
namespace Audio {

bool EffectChain::restartPlugin(size_t slotIndex, PluginInstancePtr fresh) {
    if (reportRealtimeMisuse("EffectChain::restartPlugin") || !fresh || slotIndex >= slotCount()) return false;
    auto& slot = at(slotIndex);
    if (!slot.plugin || !slot.plugin->isCrashed()) return false;

    if (m_maxBlockSize > 0 && m_sampleRate > 0.0 && !fresh->initialize(m_sampleRate, m_maxBlockSize)) return false;
    // Settings it refuses leave the crashed plugin where it is: running on defaults, the next save would write those over
    // the song's (#1014).
    if (slot.lastGoodInstanceId == slot.instanceId && !slot.lastGoodPluginState.empty() &&
        !fresh->loadState(slot.lastGoodPluginState))
        return false;
    fresh->activate();
    if (fresh->isCrashed()) return false; // it would not switch on
    (void)fresh->getInfo(); // off the audio thread, as insertPlugin() does (#432)

    slot.plugin = std::move(fresh);
    slot.faultState = std::make_shared<EffectSlotFaultState>();
    publishSnapshot();
    announceLatency();
    return true;
}

bool UnitManager::restartPlugin(UnitID id, std::shared_ptr<IPluginInstance> fresh) {
    auto* unit = getUnit(id);
    if (!unit || !fresh || !unit->plugin || !unit->plugin->isCrashed()) return false;

    if (!fresh->initialize(sampleRate(), blockSize())) return false;
    const bool haveLastGood = unit->lastGoodFrom.lock() == unit->plugin && !unit->lastGoodState.empty();
    const std::vector<uint8_t> settings = haveLastGood ? unit->lastGoodState : unit->pluginState;
    if (!settings.empty() && !fresh->loadState(settings)) return false;
    if (unit->enabled || unit->isEnabled) fresh->activate();
    if (fresh->isCrashed()) return false; // it would not switch on

    unit->plugin = std::move(fresh);
    unit->pluginState = settings;
    unit->lastGoodState = settings;
    unit->lastGoodFrom = unit->plugin;
    unit->lastGoodReading = nextPluginReading();
    publishSnapshot();
    return true;
}

} // namespace Audio
} // namespace Aestra
