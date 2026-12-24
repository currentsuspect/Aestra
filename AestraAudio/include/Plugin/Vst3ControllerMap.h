// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// VST3 plugins never see MIDI controllers: the pedal, the wheels and every CC are parameters, and the plugin says which
// (IMidiMapping on its controller). The host asks once, then turns each controller message into a value for that
// parameter. A host that skips this plays notes with no sustain pedal and no pitch wheel.

#include "Plugin/PluginHost.h"
#include "Plugin/Vst3ParamBridge.h"
#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"

#include <array>
#include <cstdint>

namespace Aestra {
namespace Audio {

class Vst3ControllerMap {
public:
    /// Ask the plugin. Main thread, while audio is not running it.
    void build(Steinberg::Vst::IEditController* controller) {
        clear();
        Steinberg::FUnknownPtr<Steinberg::Vst::IMidiMapping> mapping(controller);
        if (!mapping) return;
        for (size_t ch = 0; ch < m_ids.size(); ++ch) {
            for (size_t cc = 0; cc < m_ids[ch].size(); ++cc) {
                Steinberg::Vst::ParamID id = 0;
                if (mapping->getMidiControllerAssignment(0, static_cast<Steinberg::int16>(ch),
                                                         static_cast<Steinberg::Vst::CtrlNumber>(cc),
                                                         id) == Steinberg::kResultTrue)
                    m_ids[ch][cc] = id;
            }
        }
    }

    void clear() {
        for (auto& channel : m_ids) channel.fill(kNone);
    }

    Vst3ControllerMap() { clear(); }

    /// Audio thread: add this block's controller messages to the @p count parameter values in @p out, newest winning.
    /// Returns the new count, never above @p max.
    size_t append(const MidiBuffer& midi, ParamChange* out, size_t count, size_t max) const {
        for (size_t i = 0; i < midi.getEventCount(); ++i) {
            const auto& event = midi.getEvent(i);
            if (event.size < ((event.data[0] & 0xF0) == 0xD0 ? 2 : 3)) continue; // pressure has one data byte
            size_t controller = 0;
            double value = 0.0;
            const uint8_t d1 = event.data[1] & 0x7F;
            const uint8_t d2 = event.data[2] & 0x7F;
            switch (event.data[0] & 0xF0) {
            case 0xB0: controller = d1; value = d2 / 127.0; break;
            case 0xD0: controller = Steinberg::Vst::kAfterTouch; value = d1 / 127.0; break;
            case 0xE0: { // 14 bits; the centre must be exactly 0.5 or the plugin plays out of tune at rest
                const int bend = d1 | (d2 << 7);
                controller = Steinberg::Vst::kPitchBend;
                value = bend <= 8192 ? bend / 16384.0 : 0.5 + (bend - 8192) / (2.0 * 8191.0);
                break;
            }
            default: continue;
            }
            const uint32_t id = m_ids[event.data[0] & 0x0F][controller];
            if (id == kNone) continue;
            size_t at = 0;
            while (at < count && out[at].id != id) ++at;
            if (at == count) {
                if (count == max) continue;
                ++count;
            }
            out[at] = ParamChange{id, value};
        }
        return count;
    }

private:
    static constexpr uint32_t kNone = 0xFFFFFFFFu; // Steinberg's kNoParamId
    std::array<std::array<uint32_t, Steinberg::Vst::kCountCtrlNumber>, 16> m_ids;
};

} // namespace Audio
} // namespace Aestra
