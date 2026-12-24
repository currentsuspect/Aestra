// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// KnobsInHand.h — SPEC-033 KA-2: the plugin knobs somebody is holding. Live playback leaves those alone, so the hand and
// the curve do not fight over one knob. There is one hand, so there is one list. Written by the UI thread, read by the
// audio thread without waiting. An offline render does not look: what is held on screen is no part of an export.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace Aestra {
namespace Audio {

class KnobsInHand {
public:
    static void hold(uint64_t device, uint32_t param) {
        if (device == 0 || held(device, param)) return;
        for (auto& knob : list()) {
            if (knob.device.load(std::memory_order_relaxed) != 0) continue;
            knob.param.store(param, std::memory_order_relaxed);
            knob.device.store(device, std::memory_order_release);
            return;
        }
    }
    static void letGo(uint64_t device, uint32_t param) {
        for (auto& knob : list())
            if (knob.device.load(std::memory_order_relaxed) == device && knob.param.load(std::memory_order_relaxed) == param)
                knob.device.store(0, std::memory_order_release);
    }
    static bool held(uint64_t device, uint32_t param) noexcept {
        for (const auto& knob : list())
            if (knob.device.load(std::memory_order_acquire) == device && knob.param.load(std::memory_order_relaxed) == param)
                return device != 0;
        return false;
    }

private:
    struct Knob {
        std::atomic<uint64_t> device{0}; ///< the effect's instance id; 0 = free
        std::atomic<uint32_t> param{0};
    };
    static std::array<Knob, 4>& list() noexcept { // a dot on the EQ's graph is two knobs
        static std::array<Knob, 4> knobs;
        return knobs;
    }
};

} // namespace Audio
} // namespace Aestra
