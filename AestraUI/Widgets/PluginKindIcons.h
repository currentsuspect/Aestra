// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// One glyph per plugin kind (PluginPaletteCatalog.h), for the plugin finder and anything else that names a kind.
// Approved by the founder 2026-11-29 (mockup: the Palette plugin finder).
//
// Drawn in NUIAppIcons.h with the rest of the family: thin square strokes and one solid accent on a 24-unit grid, legible
// at 14-16px, which is where the finder draws them. NUISVGRenderer tints every pixel one flat colour and ignores <text>.

#pragma once

#include "Helpers/PluginPaletteCatalog.h"
#include "../Core/NUIAppIcons.h"

#include <cstdint>

namespace AestraUI {
/// Dynamics: a level squeezed between two arrows.
inline constexpr const char* kPluginKindDynamicsSvg =
    Icons::kDynamics;
/// EQ: a bell with a band handle cut into it.
inline constexpr const char* kPluginKindEQSvg =
    Icons::kEQ;
/// Filter: a low-pass shoulder with a resonance bump.
inline constexpr const char* kPluginKindFilterSvg =
    Icons::kFilter;
/// Saturation: a wave clipped flat top and bottom.
inline constexpr const char* kPluginKindSaturationSvg =
    Icons::kSaturation;
/// Reverb: an impulse and its tail, cut with reflections.
inline constexpr const char* kPluginKindReverbSvg =
    Icons::kReverb;
/// Delay: the impulse repeating, smaller each time.
inline constexpr const char* kPluginKindDelaySvg =
    Icons::kDelay;
/// Modulation: an LFO.
inline constexpr const char* kPluginKindModulationSvg =
    Icons::kModulation;
/// Channel strip: a strip with a knob and a fader slot.
inline constexpr const char* kPluginKindChannelStripSvg =
    Icons::kChannelStrip;
/// Analysis: a screen with a spectrum cut out of it.
inline constexpr const char* kPluginKindAnalysisSvg =
    Icons::kAnalysis;
/// Utility: a gain knob.
inline constexpr const char* kPluginKindUtilitySvg =
    Icons::kUtility;
/// Multi-effect: three rack units.
inline constexpr const char* kPluginKindMultiEffectSvg =
    Icons::kMultiEffect;

/// The glyph for @p kind.
inline const char* pluginKindIconSvg(Aestra::Components::PluginKind kind) {
    using K = Aestra::Components::PluginKind;
    switch (kind) {
    case K::Dynamics:
        return kPluginKindDynamicsSvg;
    case K::EQ:
        return kPluginKindEQSvg;
    case K::Filter:
        return kPluginKindFilterSvg;
    case K::Saturation:
        return kPluginKindSaturationSvg;
    case K::Reverb:
        return kPluginKindReverbSvg;
    case K::Delay:
        return kPluginKindDelaySvg;
    case K::Modulation:
        return kPluginKindModulationSvg;
    case K::ChannelStrip:
        return kPluginKindChannelStripSvg;
    case K::Analysis:
        return kPluginKindAnalysisSvg;
    case K::Utility:
        return kPluginKindUtilitySvg;
    case K::MultiEffect:
        return kPluginKindMultiEffectSvg;
    }
    return kPluginKindUtilitySvg;
}

/// The kind's hue (0xRRGGBB), as in the approved full list: the glyph tint there and in the detail pane. Mid-tone so it
/// reads on a dark and a light theme; the finder keeps its glyphs muted and does not use these.
inline uint32_t pluginKindHue(Aestra::Components::PluginKind kind) {
    using K = Aestra::Components::PluginKind;
    switch (kind) {
    case K::Dynamics:
        return 0x74b25c;
    case K::EQ:
        return 0x46a592;
    case K::Filter:
        return 0x9ab04a;
    case K::Saturation:
        return 0xc98a4b;
    case K::Reverb:
        return 0x7f8fd0;
    case K::Delay:
        return 0x5aa0c8;
    case K::Modulation:
        return 0xc27ab0;
    case K::ChannelStrip:
        return 0xc2a15a;
    case K::Analysis:
        return 0x8a948d;
    case K::Utility:
        return 0x8a948d;
    case K::MultiEffect:
        return 0xc27a7a;
    }
    return 0x8a948d;
}

} // namespace AestraUI
