// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/ICommand.h"
#include "Models/UnitManager.h"
#include "Plugin/SamplerPlugin.h"

#include <memory>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief Command to load an audio sample into a unit (undoable)
 *
 * Undo restores the unit's previous sample path (possibly none) through the
 * same UnitManager::setUnitAudioClip path, so the sampler plugin state and
 * preview waveform stay consistent in both directions.
 */
class LoadSampleCommand : public ICommand {
public:
    LoadSampleCommand(UnitManager& unitManager, UnitID unitId, const std::string& path)
        : m_unitManager(unitManager), m_unitId(unitId), m_path(path) {}

    /**
     * Keep the instrument the row plays now, so undo can give it back. Loading a sample puts a sampler on the row: undo
     * used to leave that sampler, empty, and the synth that was there (with its patch) was gone. Call before the sample
     * is applied; execute() does it itself.
     */
    void capturePrevious() {
        const UnitInfo* unit = m_unitManager.getUnit(m_unitId);
        if (!unit) return;
        m_captured = true;
        m_previousPluginId = unit->pluginId;
        m_previousPlugin = unit->plugin;
        m_previousType = unit->type;
        m_previousGroup = unit->group;
        m_rowFolder = unit->soundFolder;
        m_rowSet = unit->soundSet;
        m_previousDuration = unit->audioDurationSeconds;
        m_previousWaveform = unit->audioPreviewWaveform;
        m_previousSamplerState.clear(); // a sampler is reused for the new sample, so its settings are kept, not it
        if (std::dynamic_pointer_cast<Plugins::SamplerPlugin>(unit->plugin))
            m_previousSamplerState = unit->plugin->saveState();
    }

    /** Record an asynchronously applied load as one undoable command without decoding the sample twice. */
    void markExecuted(const std::string& previousPath, const std::string& previousName, bool previousEnabled) {
        m_previousPath = previousPath;
        m_previousName = previousName;
        m_previousEnabled = previousEnabled;
        if (const auto* unit = m_unitManager.getUnit(m_unitId)) {
            m_newName = unit->name;
            m_newEnabled = unit->isEnabled || unit->enabled;
        }
        m_executed = true;
    }

    /**
     * Loading a folder of sounds (a kit) also changes what the unit's arrows walk: @p newFolder becomes its kit folder
     * and its sound set is cleared. Undo puts the previous folder and set back with the previous sample, so one undo
     * takes the whole load back. Call before markExecuted (the unit already holds the new values).
     */
    void setSoundSource(const std::string& previousFolder, const std::string& previousSet, const std::string& newFolder) {
        m_changesSource = true;
        m_previousFolder = previousFolder;
        m_previousSet = previousSet;
        m_newFolder = newFolder;
    }

    void execute() override {
        if (m_executed) return;
        const UnitInfo* unit = m_unitManager.getUnit(m_unitId);
        if (!unit) return;
        capturePrevious();
        m_previousPath = unit->audioClipPath;
        m_previousName = unit->name;
        m_previousEnabled = unit->isEnabled || unit->enabled;
        m_unitManager.setUnitAudioClip(m_unitId, m_path);
        if (!m_newName.empty()) m_unitManager.setUnitName(m_unitId, m_newName);
        m_unitManager.setUnitEnabled(m_unitId, m_newEnabled);
        if (m_changesSource) {
            m_unitManager.setUnitSoundFolder(m_unitId, m_newFolder);
            m_unitManager.setUnitSoundSet(m_unitId, {});
        }
        m_executed = true;
    }

    void undo() override {
        if (!m_executed) return;
        restoreSound();
        restoreRow();
        m_unitManager.setUnitName(m_unitId, m_previousName);
        m_unitManager.setUnitEnabled(m_unitId, m_previousEnabled);
        if (m_changesSource) {
            m_unitManager.setUnitSoundFolder(m_unitId, m_previousFolder);
            m_unitManager.setUnitSoundSet(m_unitId, m_previousSet);
        }
        m_executed = false;
    }

    void redo() override {
        if (m_executed) return;
        execute();
    }

    std::string getName() const override { return "Load Sample"; }
    size_t getSizeInBytes() const override { return sizeof(*this); }
    bool changesProjectState() const override { return true; }
    bool isUndoable() const override { return m_executed; }

private:
    /// A sample on a plugin's row makes it a sampler row: undo makes it the plugin's again.
    void restoreRow() {
        UnitInfo* unit = m_unitManager.getUnit(m_unitId);
        if (!unit || !m_captured || unit->type == m_previousType) return;
        m_unitManager.setUnitType(m_unitId, m_previousType);
        m_unitManager.setUnitGroup(m_unitId, m_previousGroup);
        m_unitManager.setUnitSoundFolder(m_unitId, m_rowFolder);
        m_unitManager.setUnitSoundSet(m_unitId, m_rowSet);
    }

    void restoreSound() {
        UnitInfo* unit = m_unitManager.getUnit(m_unitId);
        if (!unit) return;
        if (m_captured && unit->plugin != m_previousPlugin) {
            unit->audioClipPath = m_previousPath;
            unit->audioDurationSeconds = m_previousDuration;
            unit->audioPreviewWaveform = m_previousWaveform;
            m_unitManager.attachPlugin(m_unitId, m_previousPluginId, m_previousPlugin);
            return;
        }
        m_unitManager.setUnitAudioClip(m_unitId, m_previousPath);
        if (!m_previousPath.empty() && !m_previousSamplerState.empty())
            m_unitManager.setUnitPluginState(m_unitId, m_previousSamplerState);
    }

    UnitManager& m_unitManager;
    UnitID m_unitId;
    bool m_captured{false};
    std::string m_previousPluginId;
    std::shared_ptr<IPluginInstance> m_previousPlugin;
    std::vector<uint8_t> m_previousSamplerState;
    UnitType m_previousType{UnitType::Sampler};
    UnitGroup m_previousGroup{UnitGroup::Unknown};
    std::string m_rowFolder;
    std::string m_rowSet;
    double m_previousDuration{0.0};
    decltype(UnitInfo::audioPreviewWaveform) m_previousWaveform;
    std::string m_path;
    std::string m_previousPath;
    std::string m_previousName;
    std::string m_newName;
    bool m_previousEnabled{false};
    bool m_newEnabled{true};
    bool m_executed = false;
    bool m_changesSource = false;
    std::string m_previousFolder;
    std::string m_previousSet;
    std::string m_newFolder;
};

} // namespace Audio
} // namespace Aestra
