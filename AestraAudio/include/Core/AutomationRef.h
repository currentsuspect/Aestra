// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AutomationCurve.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

/// What an automation lane edits (SPEC-033): the track's volume or pan, or one knob of one effect. The curve for a knob
/// is found by the effect's instance id and the knob's parameter id, never by where the effect sits in the chain.
struct AutomationRef {
    AutomationTarget target{AutomationTarget::Volume};
    uint64_t device{0}; ///< the effect's instance id (Custom only)
    uint32_t param{0};  ///< the knob's parameter id (Custom only)
    uint32_t channel{0}; ///< the mixer channel the curve plays to: the sound's, or the one the effect is on; 0 = the lane's own
    std::string name;   ///< what the lane is called ("EQ: Output"); not part of what it is
    float rest{0.0f};   ///< where the knob stood when it was chosen: a new curve starts there, so nothing jumps

    AutomationRef() = default;
    AutomationRef(AutomationTarget t) : target(t) {} // NOLINT(google-explicit-constructor): Volume and Pan are whole on their own
    static AutomationRef knob(uint64_t device, uint32_t param, std::string name, float rest) {
        AutomationRef ref(AutomationTarget::Custom);
        ref.device = device;
        ref.param = param;
        ref.name = std::move(name);
        ref.rest = rest;
        return ref;
    }
    static AutomationRef of(const AutomationCurve& curve) {
        if (curve.getAutomationTarget() != AutomationTarget::Custom) {
            AutomationRef ref(curve.getAutomationTarget());
            ref.channel = curve.mixerChannelId;
            return ref;
        }
        auto ref = knob(curve.deviceInstanceId, curve.paramId, curve.name, curve.getDefaultValue());
        ref.channel = curve.mixerChannelId;
        return ref;
    }

    bool isKnob() const { return target == AutomationTarget::Custom; }
    friend bool operator==(const AutomationRef& a, const AutomationRef& b) {
        if (a.target != b.target) return false;
        if (a.isKnob()) return a.device == b.device && a.param == b.param;
        return a.channel == b.channel || a.channel == 0 || b.channel == 0; // one lane can hold Pad volume and Bass volume
    }
    friend bool operator!=(const AutomationRef& a, const AutomationRef& b) { return !(a == b); }
};

/// Index of the lane's curve for @p ref, or -1 when it has none.
inline int automationCurveIndexFor(const std::vector<AutomationCurve>& curves, const AutomationRef& ref) {
    for (size_t i = 0; i < curves.size(); ++i)
        if (AutomationRef::of(curves[i]) == ref) return static_cast<int>(i);
    return -1;
}

/// A new, neutral curve for @p ref: unity volume, centre pan, or the knob where it stands.
inline AutomationCurve makeAutomationCurve(const AutomationRef& ref) {
    if (ref.isKnob()) {
        AutomationCurve curve(ref.name, ref.target);
        curve.deviceInstanceId = ref.device;
        curve.paramId = ref.param;
        curve.mixerChannelId = ref.channel;
        curve.setDefaultValue(ref.rest);
        return curve;
    }
    AutomationCurve curve(ref.target == AutomationTarget::Pan ? "Pan" : "Volume", ref.target);
    curve.mixerChannelId = ref.channel;
    curve.setDefaultValue(ref.target == AutomationTarget::Pan ? 0.0f : 1.0f);
    return curve;
}

/// The name an automation lane's header shows (V82-T1).
inline std::string automationTargetLabel(const AutomationRef& ref) {
    if (ref.isKnob()) return ref.name.empty() ? "Parameter" : ref.name;
    if (ref.target == AutomationTarget::Volume) return "Volume";
    return ref.target == AutomationTarget::Pan ? "Pan" : "Parameter";
}

} // namespace Audio
} // namespace Aestra
