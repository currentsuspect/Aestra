// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Questions the app asks a sandboxed plugin's helper (its edits, its latency): kept apart from the hand-off
// (OutOfProcessPluginInstance.cpp, at its size cap).

#include "Plugin/OutOfProcessPluginInstance.h"

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <sstream>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

std::vector<OutOfProcessPluginInstance::ParameterEdit> OutOfProcessPluginInstance::takeEditedParameters() {
    std::vector<ParameterEdit> edits;
    if (!m_editorOpen.load(std::memory_order_acquire)) return edits; // edits only come from the window
    std::string response;
    if (!sendCommand("EDITS", &response) || response.rfind("OK EDITS", 0) != 0) return edits;
    std::istringstream in(response.substr(8));
    std::string token;
    while (in >> token) {
        const size_t colon = token.find(':');
        if (colon == std::string::npos) continue;
        ParameterEdit e;
        e.id = static_cast<uint32_t>(std::strtoul(token.c_str(), nullptr, 10));
        e.value = std::strtof(token.c_str() + colon + 1, nullptr);
        edits.push_back(e);
    }
    return edits;
}

void OutOfProcessPluginInstance::readInitReply(const std::string& response) {
    m_pansNotesTogether.store(response == "OK INIT NOTES-PAN-TOGETHER", std::memory_order_release);
    refreshPluginLatency();
}

void OutOfProcessPluginInstance::refreshPluginLatency() {
    std::string response;
    uint32_t latency = 0;
    if (sendCommand("LATENCY", &response) && response.rfind("OK LATENCY ", 0) == 0) {
        try {
            // A hostile or broken helper must not be able to claim an absurd delay: more than ten seconds at 192 kHz
            // is not a latency, it is garbage, and PDC would delay every other track by it.
            const unsigned long parsed = std::stoul(response.substr(11));
            latency = static_cast<uint32_t>(std::min<unsigned long>(parsed, 1920000UL));
        } catch (const std::exception&) {
            latency = 0;
        }
    }
    m_pluginLatency.store(latency, std::memory_order_release);
}

} // namespace Audio
} // namespace Aestra
