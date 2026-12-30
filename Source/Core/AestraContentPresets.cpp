// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The preset bar's link to the project (FD-72): which track a plugin is on, so Save can suggest "Lead Vox Plate"
// and the browser can put vocal presets first on a vocal track, and where its undo steps go.

#include "AestraContent.h"

#include "../AestraUI/Widgets/PluginUIController.h"

#include "Models/TrackManager.h"
#include "ProjectPresetsJson.h"

#include <algorithm>
#include <thread>

using namespace Aestra;

namespace {

/// The name of what the plugin is on: a mixer channel's insert, the master's, or an instrument unit.
std::string trackNameFor(const Audio::TrackManager& tm, const Audio::IPluginInstance* plugin) {
    auto inChain = [plugin](const Audio::MixerChannel* ch) {
        if (!ch) return false;
        const auto& chain = ch->getEffectChain();
        for (size_t i = 0; i < chain.slotCount(); ++i)
            if (chain.getPlugin(i).get() == plugin) return true;
        return false;
    };
    for (size_t i = 0; i < tm.getChannelCount(); ++i)
        if (const auto* ch = tm.getChannel(i); inChain(ch)) return ch->getName();
    if (inChain(tm.getMasterChannel())) return "Master";
    const auto& units = tm.getUnitManager();
    for (const auto id : units.getAllUnitIDs())
        if (units.getUnitPlugin(id).get() == plugin)
            if (const auto* unit = units.getUnit(id)) return unit->name;
    return {};
}

/// The colour of the mixer channel @p plugin is inserted on, or the one its sound plays into; -1 on Master or nowhere.
int colorIndexFor(const Audio::TrackManager& tm, const Audio::IPluginInstance* plugin) {
    const auto holds = [plugin](const Audio::MixerChannel& ch) {
        const auto& chain = ch.getEffectChain();
        for (size_t i = 0; i < chain.slotCount(); ++i)
            if (chain.getPlugin(i).get() == plugin) return true;
        return false;
    };
    for (size_t i = 0; i < tm.getChannelCount(); ++i)
        if (const auto* ch = tm.getChannel(i); ch && holds(*ch)) return ch->getTrackColorIndex();
    const auto& units = tm.getUnitManager();
    for (const auto id : units.getAllUnitIDs())
        if (const auto* unit = units.getUnitPlugin(id).get() == plugin ? units.getUnit(id) : nullptr)
            if (const auto ch = tm.getChannelById(unit->targetMixerChannelId)) return ch->getTrackColorIndex();
    return -1;
}

/// "Channel 1 · Insert 2" for a plugin in a mixer chain; the unit's name for an instrument; nothing otherwise.
std::string whereFor(const Audio::TrackManager& tm, const Audio::IPluginInstance* plugin, const std::string& name) {
    if (name.empty()) return {};
    auto slotIn = [plugin](const Audio::MixerChannel* ch) -> int {
        if (!ch) return 0;
        const auto& chain = ch->getEffectChain();
        for (size_t i = 0; i < chain.slotCount(); ++i)
            if (chain.getPlugin(i).get() == plugin) return static_cast<int>(i) + 1;
        return 0;
    };
    int slot = 0;
    for (size_t i = 0; i < tm.getChannelCount() && slot == 0; ++i) slot = slotIn(tm.getChannel(i));
    if (slot == 0) slot = slotIn(tm.getMasterChannel());
    return slot > 0 ? name + " \xC2\xB7 Insert " + std::to_string(slot) : name; // the one separator style (polish pass)
}

/// The parameters of @p plugin that an automation curve moves.
std::vector<uint32_t> automatedParams(Audio::TrackManager& tm, const Audio::IPluginInstance* plugin) {
    std::vector<uint32_t> ids;
    uint64_t instance = 0;
    auto look = [&](const Audio::MixerChannel* ch) {
        if (!ch || !plugin) return;
        const auto& chain = ch->getEffectChain();
        for (size_t i = 0; i < chain.slotCount(); ++i)
            if (chain.getPlugin(i).get() == plugin) instance = chain.getSlotInstanceId(i);
    };
    for (size_t i = 0; i < tm.getChannelCount() && instance == 0; ++i) look(tm.getChannel(i));
    if (instance == 0) look(tm.getMasterChannel());
    if (instance == 0) return ids;
    auto& playlist = tm.getPlaylistModel();
    for (const auto& laneId : playlist.getLaneIDs())
        if (const auto* lane = playlist.getLane(laneId))
            for (const auto& curve : lane->automationCurves)
                if (curve.deviceInstanceId == instance) ids.push_back(curve.paramId);
    return ids;
}

} // namespace

void AestraContent::wirePluginPresets() {
    if (!m_pluginController) return;
    m_pluginController->setPresetContextProvider(
        [this](const std::shared_ptr<Audio::IPluginInstance>& plugin)
            -> std::optional<AestraUI::PluginUIController::PresetContext> {
            if (!plugin || !m_trackManager) return std::nullopt;
            AestraUI::PluginUIController::PresetContext context;
            context.trackName = trackNameFor(*m_trackManager, plugin.get());
            context.where = whereFor(*m_trackManager, plugin.get(), context.trackName);
            context.colorIndex = colorIndexFor(*m_trackManager, plugin.get());
            std::weak_ptr<Audio::TrackManager> weakTm = m_trackManager;
            // Set here because the project does not exist yet when this wiring runs.
            m_trackManager->getCommandHistory().setOnBeforeChange(
                [weak = std::weak_ptr<AestraUI::PluginUIController>(m_pluginController),
                 ui = std::this_thread::get_id()](bool stepping) {
                    if (std::this_thread::get_id() != ui) return;
                    if (auto controller = weak.lock()) controller->recordPendingEdits(!stepping);
                });
            context.record = [weakTm](std::shared_ptr<Audio::ICommand> command) {
                if (auto tm = weakTm.lock()) tm->getCommandHistory().pushExecuted(std::move(command));
            };
            context.historyVersion = [weakTm]() -> uint64_t {
                auto tm = weakTm.lock();
                return tm ? tm->getCommandHistory().mutationCount() : 0;
            };
            context.automated = [weakTm, weakPlugin = std::weak_ptr<Audio::IPluginInstance>(plugin)] {
                auto tm = weakTm.lock();
                return tm ? automatedParams(*tm, weakPlugin.lock().get()) : std::vector<uint32_t>{};
            };
            context.knobMenu = [this, weakPlugin = std::weak_ptr<Audio::IPluginInstance>(plugin)](uint32_t param, const AestraUI::NUIPoint& at) {
                showKnobMenu(weakPlugin.lock(), param, at);
            };
            // "This project only": kept on the project model and written into the project file (FD-72).
            context.projectPresets = [weakTm](const std::string& pluginId) {
                std::vector<Audio::Presets::Preset> out;
                if (auto tm = weakTm.lock())
                    for (const auto& p : tm->projectPresets())
                        if (p.pluginId == pluginId) out.push_back(p);
                return out;
            };
            context.saveToProject = [weakTm](const Audio::Presets::Preset& preset) {
                auto tm = weakTm.lock();
                if (!tm) return false;
                auto& kept = tm->projectPresets();
                // The same name for the same plugin is the same preset: saving again updates it in place.
                auto same = std::find_if(kept.begin(), kept.end(), [&](const Audio::Presets::Preset& p) {
                    return p.pluginId == preset.pluginId && p.name == preset.name;
                });
                if (same != kept.end()) *same = preset;
                else if (kept.size() < kMaxProjectPresets) kept.push_back(preset);
                else return false;
                tm->markModified(); // it lives in the project, so the project has changed
                return true;
            };
            return context;
        });
}

