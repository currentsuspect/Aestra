// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/ICommand.h"
#include "Plugin/IValuesBesideParameters.h"
#include "Plugin/PluginHost.h"

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief One gesture in a plugin's window (a node dragged, a knob turned, a band deleted) as one undo step.
 *
 * Holds only the parameters the gesture moved, before and after, so undoing it leaves the rest of the sound alone.
 * The plugin is held weakly, as in ApplyPresetCommand: once it is really gone there is nothing to write to.
 */
class EditPluginParamsCommand : public ICommand {
public:
    struct Change {
        uint32_t id = 0; ///< a parameter, or a place in valuesBesideParameters()
        float before = 0.0f;
        float after = 0.0f;
        bool beside = false;
    };

    EditPluginParamsCommand(std::weak_ptr<IPluginInstance> plugin, std::vector<Change> changes, std::string label,
                            std::function<void()> onWritten = {})
        : m_plugin(std::move(plugin)), m_changes(std::move(changes)), m_label(std::move(label)),
          m_onWritten(std::move(onWritten)) {}

    void execute() override { write(true); }
    void undo() override { write(false); }
    void redo() override { write(true); }

    std::string getName() const override { return m_label; }
    size_t getSizeInBytes() const override { return sizeof(*this) + m_changes.size() * sizeof(Change); }
    bool changesProjectState() const override { return true; }
    std::string type() const override { return "edit_plugin_params"; }
    const std::vector<Change>& changes() const { return m_changes; }

private:
    void write(bool after) {
        auto plugin = m_plugin.lock();
        if (!plugin) return;
        auto* extra = dynamic_cast<IValuesBesideParameters*>(plugin.get());
        std::vector<float> beside = extra ? extra->valuesBesideParameters() : std::vector<float>{};
        bool besideChanged = false;
        for (const auto& c : m_changes) {
            const float value = after ? c.after : c.before;
            if (!c.beside) {
                plugin->setParameter(c.id, value);
                continue;
            }
            if (c.id >= beside.size()) continue;
            beside[c.id] = value;
            besideChanged = true;
        }
        if (besideChanged) extra->setValuesBesideParameters(beside);
        if (m_onWritten) m_onWritten();
    }

    std::weak_ptr<IPluginInstance> m_plugin;
    std::vector<Change> m_changes;
    std::string m_label;
    std::function<void()> m_onWritten;
};

} // namespace Audio
} // namespace Aestra
