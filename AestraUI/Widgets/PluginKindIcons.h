// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// One glyph per plugin kind (PluginPaletteCatalog.h), for the plugin finder and anything else that names a kind.
// Approved by the founder 2026-11-29 (mockup: the Palette plugin finder).
//
// House rules (NUISVGRenderer tints every opaque pixel one flat colour and ignores <text>): one solid
// silhouette per glyph, detail as fill-rule="evenodd" cut-outs set on the path, no strokes, no holes that
// overlap. Drawn on a 24-unit grid; legible at 14-16px, which is where the finder draws them.

#pragma once

#include "Helpers/PluginPaletteCatalog.h"

#include <cstdint>

namespace AestraUI {
/// Dynamics: a level squeezed between two arrows.
inline constexpr const char* kPluginKindDynamicsSvg =
    R"(<svg viewBox="0 0 24 24" fill="currentColor"><path fill-rule="evenodd" d="M6 3h12l-6 5.5z M4.5 10.5h15a1.5 1.5 0 0 1 0 3h-15a1.5 1.5 0 0 1 0-3z M6 21h12l-6-5.5z"/></svg>)";
/// EQ: a bell with a band handle cut into it.
inline constexpr const char* kPluginKindEQSvg =
    R"(<svg viewBox="0 0 24 24" fill="currentColor"><path fill-rule="evenodd" d="M2 19C6.5 19 7.2 6 12 6s5.5 13 10 13z M12 10a1.8 1.8 0 1 0 0 3.6a1.8 1.8 0 1 0 0-3.6z"/></svg>)";
/// Filter: a low-pass shoulder with a resonance bump.
inline constexpr const char* kPluginKindFilterSvg =
    R"(<svg viewBox="0 0 24 24" fill="currentColor"><path fill-rule="evenodd" d="M2 19V11.5a1 1 0 0 1 1-1h7.5C12.5 10.5 13.6 6 15.4 6c2.2 0 3 9 6.1 13z"/></svg>)";
/// Saturation: a wave clipped flat top and bottom.
inline constexpr const char* kPluginKindSaturationSvg =
    R"(<svg viewBox="0 0 24 24" fill="currentColor"><path fill-rule="evenodd" d="M2 12C2 8 3.5 5 6 5h2c2.5 0 4 3 4 7z M12 12c0 4 1.5 7 4 7h2c2.5 0 4-3 4-7z"/></svg>)";
/// Reverb: an impulse and its tail, cut with reflections.
inline constexpr const char* kPluginKindReverbSvg =
    R"(<svg viewBox="0 0 24 24" fill="currentColor"><path fill-rule="evenodd" d="M3.5 4h1a1.5 1.5 0 0 1 1.5 1.5v13a1.5 1.5 0 0 1-1.5 1.5h-1A1.5 1.5 0 0 1 2 18.5v-13A1.5 1.5 0 0 1 3.5 4z M8.5 4.5C9.6 9.2 13.2 11.3 22 11.6v.8C13.2 12.7 9.6 14.8 8.5 19.5z M11.1 9.2h1v5.6h-1z M14.4 10.6h.9v2.8h-.9z"/></svg>)";
/// Delay: the impulse repeating, smaller each time.
inline constexpr const char* kPluginKindDelaySvg =
    R"(<svg viewBox="0 0 24 24" fill="currentColor"><path fill-rule="evenodd" d="M4 4a1.5 1.5 0 0 1 1.5 1.5v13a1.5 1.5 0 0 1-3 0v-13A1.5 1.5 0 0 1 4 4z M9.8 6.5a1.3 1.3 0 0 1 1.3 1.3v8.4a1.3 1.3 0 0 1-2.6 0V7.8a1.3 1.3 0 0 1 1.3-1.3z M15.35 8.5a1.15 1.15 0 0 1 1.15 1.15v4.7a1.15 1.15 0 0 1-2.3 0v-4.7a1.15 1.15 0 0 1 1.15-1.15z M20.5 10a1 1 0 0 1 1 1v2a1 1 0 0 1-2 0v-2a1 1 0 0 1 1-1z"/></svg>)";
/// Modulation: an LFO.
inline constexpr const char* kPluginKindModulationSvg =
    R"(<svg viewBox="0 0 24 24" fill="currentColor"><path fill-rule="evenodd" d="M2.01 11.44 L2.37 10.55 L2.74 9.67 L3.11 8.83 L3.50 8.03 L3.90 7.29 L4.34 6.63 L4.84 6.03 L5.46 5.52 L6.27 5.17 L7.22 5.13 L8.07 5.43 L8.73 5.92 L9.25 6.50 L9.69 7.15 L10.10 7.88 L10.49 8.66 L10.87 9.50 L11.24 10.37 L11.60 11.26 L11.96 12.14 L12.31 12.98 L12.65 13.77 L12.98 14.48 L13.30 15.07 L13.59 15.53 L13.82 15.83 L13.95 15.95 L13.89 15.93 L13.67 15.90 L13.50 15.94 L13.52 15.92 L13.70 15.73 L13.96 15.37 L14.26 14.85 L14.59 14.21 L14.93 13.46 L15.27 12.65 L15.63 11.79 L15.99 10.90 L16.35 10.02 L16.72 9.16 L17.10 8.34 L17.50 7.58 L17.92 6.88 L18.39 6.26 L18.95 5.71 L19.68 5.28 L20.60 5.10 A1.50 1.50 0 0 1 20.60 8.10 L20.80 8.06 L20.82 8.06 L20.66 8.22 L20.42 8.55 L20.12 9.04 L19.80 9.66 L19.46 10.38 L19.12 11.18 L18.76 12.04 L18.41 12.92 L18.04 13.80 L17.67 14.67 L17.30 15.50 L16.90 16.27 L16.49 16.98 L16.03 17.62 L15.49 18.19 L14.80 18.65 L13.91 18.89 L12.97 18.78 L12.20 18.39 L11.61 17.86 L11.13 17.25 L10.70 16.56 L10.30 15.82 L9.92 15.01 L9.54 14.15 L9.18 13.27 L8.82 12.39 L8.46 11.52 L8.12 10.69 L7.77 9.94 L7.45 9.27 L7.14 8.73 L6.87 8.33 L6.67 8.10 L6.61 8.05 L6.74 8.09 L6.98 8.08 L7.07 8.05 L6.98 8.13 L6.76 8.39 L6.48 8.82 L6.17 9.40 L5.84 10.08 L5.50 10.85 L5.15 11.69 L4.79 12.56 A1.50 1.50 0 0 1 2.01 11.44 z"/></svg>)";
/// Channel strip: a strip with a knob and a fader slot.
inline constexpr const char* kPluginKindChannelStripSvg =
    R"(<svg viewBox="0 0 24 24" fill="currentColor"><path fill-rule="evenodd" d="M8.5 2h7A2.5 2.5 0 0 1 18 4.5v15a2.5 2.5 0 0 1-2.5 2.5h-7A2.5 2.5 0 0 1 6 19.5v-15A2.5 2.5 0 0 1 8.5 2z M12 4.6a2.3 2.3 0 1 0 0 4.6a2.3 2.3 0 1 0 0-4.6z M11 11.5h2v3.3h-2z M11 17h2v2.8h-2z"/></svg>)";
/// Analysis: a screen with a spectrum cut out of it.
inline constexpr const char* kPluginKindAnalysisSvg =
    R"(<svg viewBox="0 0 24 24" fill="currentColor"><path fill-rule="evenodd" d="M5 4h14a3 3 0 0 1 3 3v10a3 3 0 0 1-3 3H5a3 3 0 0 1-3-3V7a3 3 0 0 1 3-3z M5 17.5V14.5L8 10l2.2 3.2L13 8l3 4.5 1.5-1.5L19 12.2v5.3z"/></svg>)";
/// Utility: a gain knob.
inline constexpr const char* kPluginKindUtilitySvg =
    R"(<svg viewBox="0 0 24 24" fill="currentColor"><path fill-rule="evenodd" d="M12 4a8.5 8.5 0 1 0 0 17a8.5 8.5 0 1 0 0-17z M12 6.2a1 1 0 0 0-1 1V12a1 1 0 0 0 2 0V7.2a1 1 0 0 0-1-1z"/></svg>)";
/// Multi-effect: three rack units.
inline constexpr const char* kPluginKindMultiEffectSvg =
    R"(<svg viewBox="0 0 24 24" fill="currentColor"><path fill-rule="evenodd" d="M4.2 3h15.6A1.2 1.2 0 0 1 21 4.2v3.6A1.2 1.2 0 0 1 19.8 9H4.2A1.2 1.2 0 0 1 3 7.8V4.2A1.2 1.2 0 0 1 4.2 3z M6 5.1a.9.9 0 1 0 0 1.8a.9.9 0 1 0 0-1.8z M13.5 5.3h5v1.4h-5z M4.2 9.75h15.6A1.2 1.2 0 0 1 21 10.95v3.6a1.2 1.2 0 0 1-1.2 1.2H4.2A1.2 1.2 0 0 1 3 14.55v-3.6a1.2 1.2 0 0 1 1.2-1.2z M6 11.85a.9.9 0 1 0 0 1.8a.9.9 0 1 0 0-1.8z M13.5 12.05h5v1.4h-5z M4.2 16.5h15.6A1.2 1.2 0 0 1 21 17.7v3.6a1.2 1.2 0 0 1-1.2 1.2H4.2A1.2 1.2 0 0 1 3 21.3v-3.6a1.2 1.2 0 0 1 1.2-1.2z M6 18.6a.9.9 0 1 0 0 1.8a.9.9 0 1 0 0-1.8z M13.5 18.8h5v1.4h-5z"/></svg>)";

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
        return 0xb07ac2;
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
