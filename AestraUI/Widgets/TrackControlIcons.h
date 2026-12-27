// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "../Core/NUIAppIcons.h"

// Mute/solo/record/monitor glyphs, authored on a 24x24 grid and shared by every
// surface that offers those controls — the mixer strips (UIMixerButtonRow) and the
// arrangement track headers (Source/Components/TrackUIComponent.cpp). They lived as
// byte-identical copies in both files, which made "one icon language" a promise the
// comments made and nothing enforced; a stroke-width nudge in one would silently
// drift from the other. One definition, one place to edit.
//
// Colours are `currentColor` on purpose: NUISVGRenderer tints by overwriting the RGB
// of every opaque pixel, so any literal colour here would be discarded anyway, and
// transparent regions (alpha 0) survive as holes.

namespace AestraUI {

inline constexpr const char* kMuteIconSvg =
    Icons::kMute;

inline constexpr const char* kSoloIconSvg =
    Icons::kSolo;

inline constexpr const char* kRecordIconSvg =
    Icons::kRecord;

// Track headers only — the mixer strips have no monitor toggle.
inline constexpr const char* kMonitorIconSvg =
    Icons::kMonitor;

// FD-14 scope §10: lane-stack glyph for the track-header lane count
// (three lane rows; drawn paths, so no font-glyph dependency).
inline constexpr const char* kLaneStackIconSvg =
    Icons::kLanes;

// FD-14 scope §10: expansion chevrons for the track header. Up = expanded
// (reveal lanes), down = collapsed (primary lane only).
inline constexpr const char* kChevronUpSvg =
    Icons::kChevronUp;
inline constexpr const char* kChevronDownSvg =
    Icons::kChevronDown;

} // namespace AestraUI
