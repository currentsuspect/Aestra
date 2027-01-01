// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// V82-H5: the sandbox helper's parameter commands, as reply strings (VST3 here; the CLAP module has its own, same format).
//   PARAMS          -> OK <n> <id>:<flags>:<steps>:<default>:<name>:<short>:<unit> ...   (text fields hex-encoded)
//   GETPARAM <id>   -> OK GETPARAM <normalized> <display hex>
//   EDITS           -> OK EDITS <id>:<normalized> ... [DIRTY]   (knobs moved in the plugin's window since the last EDITS;
//                      DIRTY: the plugin said its state changed some other way, a preset chosen in its window for one)
// flags: 1 automatable, 2 bypass, 4 read-only.

#ifdef AESTRA_HAS_VST3
#include "Plugin/VST3Host.h"
#endif

#include "AestraThreading.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace AestraHelper {

inline std::string hexOf(const std::string& text) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(text.size() * 2);
    for (const unsigned char c : text) {
        out.push_back(digits[c >> 4]);
        out.push_back(digits[c & 0x0F]);
    }
    return out;
}

/// Edits the plugin's window reported, waiting for the app to ask. Bounded: an app that never asks cannot grow it.
/// The plugin reports on the audio thread and `take()` runs on the app's thread, so this is a single-producer
/// single-consumer handoff: `add()` never blocks and holds no lock; `take()` collapses to one entry per id,
/// only the latest value, keeping first-occurrence order, exactly as a mutex version updating in place would.
class EditLog {
public:
    void add(uint32_t id, double value) { (void)m_pending.push(std::make_pair(id, value)); }
    /// The plugin said its state changed, without a knob to name. Any thread.
    void markStateDirty() { m_stateDirty.store(true, std::memory_order_release); }
    std::string take() {
        std::vector<std::pair<uint32_t, double>> drained;
        std::pair<uint32_t, double> item;
        while (m_pending.pop(item)) drained.push_back(item);
        std::vector<std::pair<uint32_t, double>> collapsed;
        for (const auto& e : drained) {
            bool seen = false;
            for (auto& c : collapsed)
                if (c.first == e.first) {
                    c.second = e.second; // only the latest matters
                    seen = true;
                    break;
                }
            if (!seen) collapsed.push_back(e);
        }
        std::string out = "OK EDITS";
        char buf[64];
        for (const auto& e : collapsed) {
            std::snprintf(buf, sizeof buf, " %u:%.9g", e.first, e.second);
            out += buf;
        }
        if (m_stateDirty.exchange(false, std::memory_order_acq_rel)) out += " DIRTY";
        return out;
    }

private:
    std::atomic<bool> m_stateDirty{false};
    // producer: the audio thread. consumer: the app thread. preallocated, lock-free, bounded.
    Aestra::LockFreeRingBuffer<std::pair<uint32_t, double>, 8192> m_pending;
};

#ifdef AESTRA_HAS_VST3
inline std::string paramsReply(Aestra::Audio::VST3PluginInstance& plugin) {
    const auto params = plugin.getParameters();
    std::string out = "OK " + std::to_string(params.size());
    char buf[96];
    for (const auto& p : params) {
        const int flags = (p.isAutomatable ? 1 : 0) | (p.isBypass ? 2 : 0) | (p.isReadOnly ? 4 : 0);
        std::snprintf(buf, sizeof buf, " %u:%d:%u:%.9g:", p.id, flags, p.stepCount, static_cast<double>(p.defaultValue));
        out += buf;
        out += hexOf(p.name) + ":" + hexOf(p.shortName) + ":" + hexOf(p.unit);
    }
    return out;
}

inline std::string getParamReply(Aestra::Audio::VST3PluginInstance& plugin, uint32_t id) {
    char buf[48];
    std::snprintf(buf, sizeof buf, "OK GETPARAM %.9g ", static_cast<double>(plugin.getParameter(id)));
    return std::string(buf) + hexOf(plugin.getParameterDisplay(id));
}

#endif // AESTRA_HAS_VST3

} // namespace AestraHelper
