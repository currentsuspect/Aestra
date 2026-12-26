// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// A third-party plugin that crashes takes only its own helper process with it. Here the app says so, once, and brings the
// plugin back when the user asks: the button on the message, on its mixer slot, or on its row in the Arsenal. Never by
// itself: a plugin that crashes on its own settings would crash again, and again.
#include "AestraContent.h"

#include "../AestraUI/Widgets/PluginUIController.h"
#include "../Components/MixerViewModel.h"
#include "../Panels/ArsenalPanel.h"
#include "../Panels/MixerPanel.h"
#include "AestraLog.h"
#include "PlaybackGraphController.h"
#include "PluginStoppedNotice.h"
#include "Plugin/PluginManager.h"
#include "TrackManager.h"

#include <algorithm>
#include <utility>

using namespace Aestra::Audio;

namespace {
constexpr double kLookSeconds = 0.25;

/// Where a crashed plugin sits: a mixer slot (channel) or a unit in the Arsenal.
struct StoppedPlugin {
    std::shared_ptr<IPluginInstance> plugin;
    MixerChannel* channel = nullptr;
    size_t slot = 0;
    UnitID unit = 0;
};

std::vector<StoppedPlugin> stoppedPlugins(TrackManager& tracks) {
    std::vector<StoppedPlugin> found;
    const auto look = [&](MixerChannel* channel) {
        if (!channel) return;
        auto& chain = channel->getEffectChain();
        for (size_t i = 0; i < chain.slotCount(); ++i)
            if (auto plugin = chain.getPlugin(i); plugin && plugin->isCrashed()) found.push_back({std::move(plugin), channel, i, 0});
    };
    for (size_t i = 0; i < tracks.getChannelCount(); ++i) look(tracks.getChannel(i));
    look(tracks.getMasterChannel());
    auto& units = tracks.getUnitManager();
    for (const UnitID id : units.getAllUnitIDs())
        if (auto plugin = units.getUnitPlugin(id); plugin && plugin->isCrashed()) found.push_back({std::move(plugin), nullptr, 0, id});
    return found;
}

bool contains(const std::vector<std::weak_ptr<IPluginInstance>>& list, const std::shared_ptr<IPluginInstance>& plugin) {
    return std::any_of(list.begin(), list.end(), [&](const auto& known) { return known.lock() == plugin; });
}
} // namespace

void AestraContent::wirePluginRestart() {
    if (m_sequencerPanel)
        m_sequencerPanel->setOnRestartPlugin([this](UnitID id) {
            if (auto plugin = m_trackManager ? m_trackManager->getUnitManager().getUnitPlugin(id) : nullptr) restartPlugins({plugin});
        });
    if (m_mixerPanel && m_mixerPanel->getViewModel())
        m_mixerPanel->getViewModel()->onRestartInsert = [this](MixerChannel& channel, size_t slot) {
            if (auto plugin = channel.getEffectChain().getPlugin(slot)) restartPlugins({plugin});
        };
}

void AestraContent::updateStoppedPlugins(double dt) {
    m_stoppedLookSeconds += dt;
    if (m_stoppedLookSeconds < kLookSeconds || !m_trackManager) return;
    m_stoppedLookSeconds = 0.0;

    const auto stopped = stoppedPlugins(*m_trackManager);
    m_stoppedTold.erase(std::remove_if(m_stoppedTold.begin(), m_stoppedTold.end(), [](const auto& known) { return known.expired(); }),
                        m_stoppedTold.end());
    if (std::all_of(stopped.begin(), stopped.end(), [this](const auto& s) { return contains(m_stoppedTold, s.plugin); })) return;
    // A message that stays (the audio device is gone) would turn this one away: it waits until that one is closed.
    if (m_notificationToast && m_notificationToast->lastingShowing()) return showStoppedState();

    // Something new. While the last message is still up, the new one speaks for its plugins too.
    if (!m_notificationToast || !m_notificationToast->actionShowing()) m_stoppedOnToast.clear();
    std::vector<Aestra::PluginStoppedNotice::Stopped> names;
    std::vector<std::weak_ptr<IPluginInstance>> listed;
    for (const auto& s : stopped) {
        const bool known = contains(m_stoppedTold, s.plugin);
        if (!known) {
            m_stoppedTold.push_back(s.plugin);
            // What the plugin drew died with it: its window is an empty frame, often right over the slot's Restart.
            if (m_pluginController) m_pluginController->closeEditorsOf(s.plugin);
        }
        if (known && !contains(m_stoppedOnToast, s.plugin)) continue;
        names.push_back({s.plugin->getInfo().name, s.channel ? s.channel->getName() : std::string{}});
        listed.push_back(s.plugin);
    }
    m_stoppedOnToast = listed;

    auto notice = Aestra::PluginStoppedNotice::notice(names);
    AestraUI::ActionToastSpec spec;
    spec.text = std::move(notice.text);
    spec.primaryLabel = std::move(notice.button);
    const auto amber = AestraUI::NUIThemeManager::getInstance().getColor("warning");
    const auto byte = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    spec.dotRgb = byte(amber.r) << 16 | byte(amber.g) << 8 | byte(amber.b);
    spec.onPrimary = [this, listed] {
        std::vector<std::shared_ptr<IPluginInstance>> plugins;
        for (const auto& known : listed)
            if (auto plugin = known.lock()) plugins.push_back(std::move(plugin));
        restartPlugins(plugins);
    };
    showActionToast(std::move(spec));
    showStoppedState();
}

void AestraContent::showStoppedState() {
    if (m_mixerPanel) m_mixerPanel->refreshChannels();
    if (m_sequencerPanel) m_sequencerPanel->repaint();
}

void AestraContent::restartPlugins(const std::vector<std::shared_ptr<IPluginInstance>>& plugins) {
    if (!m_trackManager) return;
    auto& manager = PluginManager::getInstance();
    std::string failed;
    for (const auto& s : stoppedPlugins(*m_trackManager)) {
        if (std::find(plugins.begin(), plugins.end(), s.plugin) == plugins.end()) continue;
        const std::string name = s.plugin->getInfo().name;
        if (m_pluginController) m_pluginController->closeEditorsOf(s.plugin); // they show the plugin that is gone

        auto& units = m_trackManager->getUnitManager();
        auto fresh = manager.createInstanceById(s.channel ? s.plugin->getInfo().id : units.getUnitPluginId(s.unit));
        const bool back = s.channel ? s.channel->getEffectChain().restartPlugin(s.slot, fresh)
                                    : units.restartPlugin(s.unit, fresh);
        if (back) Aestra::Log::info("[PluginHost] Restarted " + name);
        else {
            Aestra::Log::warning("[PluginHost] Could not restart " + name);
            failed = name;
        }
    }
    if (m_playbackGraphController) m_playbackGraphController->requestRebuild(TrackManager::GraphDirtyReason::EffectChainChanged);
    if (!failed.empty()) showToast(failed + " did not start again. Its settings are safe in the project.");
    showStoppedState();
}
