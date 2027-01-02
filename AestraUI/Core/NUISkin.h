// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <string>

namespace AestraUI {

struct NUIColor;
struct NUIThemeProperties;

/**
 * @brief How things are shaped, apart from which colours they have (owner, 29 Dec 2026: skin and colours are separate choices).
 *
 * Classic is the look Aestra ships with. Tactile gives surfaces a lit edge and a soft shadow, cuts wells into them and makes
 * keys you want to press. Flat is Tactile without the depth: the same colours, the same shapes, no light and no shade.
 */
enum class NUISkin { Classic, Flat, Tactile };

namespace Skin {
namespace Detail { inline NUISkin g_current = NUISkin::Classic; inline float g_headerWidth = 246.0f; } // UI thread only, like the theme
inline NUISkin current() { return Detail::g_current; }
/// True for Flat and Tactile: the panels, wells and keys of the new look.
inline bool on() { return current() != NUISkin::Classic; }
/// What the renderer sends as a shape's blur: negative asks the shader for one-pixel edges. The lit lines of the new look are
/// a pixel wide, and Classic's softer edge smeared them over three.
inline float edgeBlur(float blur) { return on() ? -(blur > 0.01f ? blur : 0.01f) : blur; }
inline bool tactile() { return current() == NUISkin::Tactile; }
/// True when the new look also owns the greys: a dark theme. Light and high contrast keep the shapes they have.
bool dark();
/// The new look's track header column, set by dragging its edge (NUIThemeManager::setTrackHeaderWidth). Classic has its own.
inline constexpr float kHeaderMinWidth = 246.0f, kHeaderMaxWidth = 480.0f;
inline float headerWidth() { return Detail::g_headerWidth; }
/// Goes through NUIThemeManager::setSkin, which repaints; this only stores it.
void store(NUISkin skin);
NUISkin fromName(const std::string& name); ///< "flat", "tactile", anything else is Classic

/// Lays the new look's greys over a dark Monolith theme. Other colour themes keep theirs; Classic changes nothing.
void apply(NUIThemeProperties& theme);
/// Muse's violet dot (FD-68), the one violet of the new look.
NUIColor museDot();
/// A label as the skin writes it: capitals in Classic, "Sentence case" in the new look. @p text may be either.
std::string label(const std::string& text);
} // namespace Skin

} // namespace AestraUI
