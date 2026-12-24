// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "PluginEditRecorder.h"

#include "Commands/EditPluginParamsCommand.h"
#include "Plugin/PluginHost.h"

#include <cmath>
#include <utility>

namespace AestraUI {

using Aestra::Audio::EditPluginParamsCommand;

PluginEditRecorder::PluginEditRecorder(std::weak_ptr<Aestra::Audio::IPluginInstance> plugin, Hooks hooks)
    : m_plugin(std::move(plugin)), m_hooks(std::move(hooks)) {
    if (m_hooks.historyVersion) m_version = m_hooks.historyVersion();
    if (read(m_now)) startFrom(m_now);
}

PluginEditRecorder::~PluginEditRecorder() { recordPending(); }

bool PluginEditRecorder::read(std::vector<float>& into) {
    auto plugin = m_plugin.lock();
    if (!plugin || plugin->isStillLoading()) return false;
    if (m_ids.empty())
        for (const auto& p : plugin->getParameters())
            if (!p.isReadOnly) {
                m_ids.push_back(p.id);
                m_names.push_back(p.name);
            }
    into.resize(m_ids.size());
    for (size_t i = 0; i < m_ids.size(); ++i) into[i] = plugin->getParameterApproximate(m_ids[i]);
    if (const auto* extra = dynamic_cast<const Aestra::Audio::IValuesBesideParameters*>(plugin.get())) {
        const std::vector<float> beside = extra->valuesBesideParameters(); // after the parameters, in their own order
        into.insert(into.end(), beside.begin(), beside.end());
    }
    return !into.empty();
}

bool PluginEditRecorder::historyMoved() {
    const uint64_t version = m_hooks.historyVersion ? m_hooks.historyVersion() : 0;
    return std::exchange(m_version, version) != version;
}

void PluginEditRecorder::startFrom(std::vector<float> values) {
    m_start = values;
    m_last = std::move(values);
    m_quietFor = 0.0;
}

/// Automation writes the same stored values a knob does. What it moves is not an edit.
void PluginEditRecorder::passOverAutomated() {
    if (!m_hooks.automated) return;
    for (const uint32_t id : m_hooks.automated())
        for (size_t i = 0; i < m_ids.size(); ++i)
            if (m_ids[i] == id) m_start[i] = m_last[i] = m_now[i];
}

std::optional<float> PluginEditRecorder::before(uint32_t param) const {
    for (size_t i = 0; i < m_ids.size() && i < m_start.size(); ++i)
        if (m_ids[i] == param) return m_start[i];
    return std::nullopt;
}

void PluginEditRecorder::passOver(uint32_t param) {
    const auto plugin = m_plugin.lock();
    if (!plugin) return;
    for (size_t i = 0; i < m_ids.size() && i < m_start.size(); ++i)
        if (m_ids[i] == param) m_start[i] = m_last[i] = plugin->getParameterApproximate(param);
}

void PluginEditRecorder::update(double deltaTime, bool buttonHeld) {
    const bool released = std::exchange(m_wasHeld, buttonHeld) && !buttonHeld;
    if (!read(m_now)) {
        m_start.clear(); // gone or still loading: start again from what it loads
        return;
    }
    const bool busy = presetBusy();
    if (busy && !std::exchange(m_wasBusy, busy)) recordPending(true); // an edit made just before the browse began
    m_wasBusy = busy;
    if (historyMoved() || busy || m_start.size() != m_now.size()) return startFrom(m_now);
    if (m_now != m_last) passOverAutomated();
    // Automation alone is quiet: a knob turned while it plays is still recorded once the knob stops.
    m_quietFor = m_now != m_last ? 0.0 : m_quietFor + deltaTime;
    m_last = m_now;
    if (!buttonHeld && (released || m_quietFor >= kQuiet)) recordUpTo(m_now);
}

void PluginEditRecorder::recordPending(bool asLastSeen) {
    if (m_start.empty()) return;
    if (asLastSeen) return recordUpTo(std::vector<float>(m_last));
    if (presetBusy() || !read(m_now) || m_now.size() != m_start.size()) return;
    if (historyMoved()) return startFrom(m_now); // a second Ctrl+Z before the next frame: the first is not an edit
    passOverAutomated();
    recordUpTo(m_now);
}

void PluginEditRecorder::recordUpTo(const std::vector<float>& values) {
    std::vector<EditPluginParamsCommand::Change> changes;
    std::string only;
    for (size_t i = 0; i < values.size(); ++i) {
        if (std::fabs(values[i] - m_start[i]) <= 1.0e-6f) continue;
        const bool beside = i >= m_ids.size();
        changes.push_back({beside ? static_cast<uint32_t>(i - m_ids.size()) : m_ids[i], m_start[i], values[i], beside});
        only = beside ? std::string() : m_names[i];
    }
    if (changes.empty()) return;
    auto plugin = m_plugin.lock();
    if (!plugin) return;
    std::string label = plugin->getInfo().name + (changes.size() == 1 && !only.empty() ? ": " + only : " edit");
    startFrom(values);
    if (m_hooks.record)
        m_hooks.record(std::make_shared<EditPluginParamsCommand>(m_plugin, std::move(changes), std::move(label),
                                                                 m_hooks.onWritten));
    if (m_hooks.historyVersion) m_version = m_hooks.historyVersion();
}

} // namespace AestraUI
