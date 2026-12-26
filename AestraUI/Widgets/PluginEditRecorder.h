// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {
class ICommand;
class IPluginInstance;
} // namespace Audio
} // namespace Aestra

namespace AestraUI {

/**
 * @brief Gives every plugin window undo (owner, 22 Dec 2026: "nodes can't undo or redo").
 *
 * The editors write parameters straight to the plugin, each in its own way. Rather than teach every knob, node and
 * menu about undo, the window compares the plugin's parameters once a frame and records what a gesture changed when
 * it ends: on the release of a drag or click, or when a scroll or key press has been quiet for a moment.
 *
 * What it must not record: a preset or A/B (the preset bar records those itself), an undo or redo, a change Muse
 * recorded, a parameter automation is driving, and a plugin still loading. Those move the starting point instead.
 */
class PluginEditRecorder {
public:
    struct Hooks {
        std::function<void(std::shared_ptr<Aestra::Audio::ICommand>)> record;
        std::function<uint64_t()> historyVersion; ///< changes whenever anything is recorded, undone or redone
        std::function<bool()> presetBusy;         ///< browsing presets or comparing A with B
        std::function<std::vector<uint32_t>()> automated; ///< parameters an automation curve drives
        std::function<void()> onWritten;          ///< an undo or redo wrote the plugin: redraw
    };

    PluginEditRecorder(std::weak_ptr<Aestra::Audio::IPluginInstance> plugin, Hooks hooks);
    ~PluginEditRecorder(); ///< records what is pending: closing the window must not lose the last scroll

    void update(double deltaTime, bool buttonHeld);
    /// Now, not after the quiet moment. The history calls it before anything else joins or leaves it, so steps stay in
    /// the order they were made. @p asLastSeen: up to the last frame only, because what is about to be recorded (a
    /// preset) has already changed the sound.
    void recordPending(bool asLastSeen = false);
    /// Where a knob stood before the gesture now going on, or nothing for one this window does not know.
    std::optional<float> before(uint32_t param) const;
    /// What just moved this knob was recorded into its curve: it is not an edit as well.
    void passOver(uint32_t param);

private:
    static constexpr double kQuiet = 0.3;  ///< seconds without change that end a scroll or a run of key presses

    bool read(std::vector<float>& into);
    bool historyMoved();
    bool presetBusy() const { return m_hooks.presetBusy && m_hooks.presetBusy(); }
    void startFrom(std::vector<float> values);
    void passOverAutomated();
    void recordUpTo(const std::vector<float>& values);

    std::weak_ptr<Aestra::Audio::IPluginInstance> m_plugin;
    Hooks m_hooks;
    std::vector<uint32_t> m_ids;
    std::vector<std::string> m_names;
    std::vector<float> m_start; ///< the sound before the gesture
    std::vector<float> m_last;  ///< the sound at the last frame
    std::vector<float> m_now;
    uint64_t m_version = 0;
    double m_quietFor = 0.0;
    bool m_wasHeld = false;
    bool m_wasBusy = false;
};

} // namespace AestraUI
