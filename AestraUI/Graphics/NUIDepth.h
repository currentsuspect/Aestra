// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "ButtonShape.h"
#include "NUITypes.h"

namespace AestraUI {

class NUIRenderer;
struct NUIThemeProperties;

/**
 * @brief The Design Spec's three depths, drawn once so every part obeys the same light (FD-79).
 *
 * Light comes from above. A **bed** is sunk: darker than what surrounds it, shaded on its top-left inner edge with
 * a faint highlight opposite. A **surface** is flat: a plain fill, no shadow, no outline. An **object** is a thing
 * you grab: lit on top, shaded underneath, casting a soft shadow down; grabbing it lifts it a little more.
 * Floating cards (menus, the preset fold, toasts, tooltips, dialogs) are objects too.
 *
 * Every helper here is a handful of SDF quads, so none of it costs a blur pass per frame.
 */
namespace Depth {

/// How deep a bed is cut. Wells for fields and switch tracks are Shallow; transport keys held down and the
/// mixer bed are Deep; meter and fader slots are Slot.
enum class Cut { Shallow, Deep, Slot };

/// A sunk well filled with @p fill (backgroundPrimary when @p fill is omitted). High contrast adds the inner edge
/// that keeps the control findable.
void bed(NUIRenderer& renderer, const NUIRect& rect, float radius, Cut cut = Cut::Shallow);
void bed(NUIRenderer& renderer, const NUIRect& rect, float radius, const NUIColor& fill, Cut cut = Cut::Shallow);

/// The new look's surfaces (NUISkin.h). Under the Classic skin each is a plain fill, so a caller may use them freely.
/// A panel stands on the ground (the browser, a window, the top bar).
void panel(NUIRenderer& renderer, const NUIRect& rect, float radius);
/// A docked panel's own edge in the new look, drawn after its content: rounded, with the ground showing around it.
void panelEdge(NUIRenderer& renderer, const NUIRect& bounds, float radius = 9.0f);
/// A window that floats over others: its round shape, cut clean so what is behind shows at the corners. Everything drawn
/// between the two calls is kept inside it. Classic draws nothing here.
void beginWindow(NUIRenderer& renderer, const NUIRect& bounds, float radius = 9.0f);
void endWindow(NUIRenderer& renderer, const NUIRect& bounds, float radius = 9.0f);
NUIRect panelInside(const NUIRect& bounds); ///< what is left of @p bounds inside that edge
/// A card stands on a panel (a track header, a strip, an inspector row); @p selected lightens it and draws the ring.
void card(NUIRenderer& renderer, const NUIRect& rect, float radius, bool selected = false);
/// A key you press: M, S, a step, a stop button.
void key(NUIRenderer& renderer, const NUIRect& rect, float radius, bool hovered = false);

/// A row of a list (a project, a file, a place, a step): the chosen one is a key, the one under the pointer is tinted.
/// Classic lays `selected` or `hover`, @p classicRadius round.
void listRow(NUIRenderer& renderer, const NUIRect& rect, bool chosen, bool hovered, float classicRadius = 3.0f);
/// Words on a listRow: @p rest, or @p onSelected when Classic's bone fill is under them. The new look's key is dark, so
/// its words stay as they were.
const NUIColor& rowInk(bool chosen, const NUIColor& rest, const NUIColor& onSelected);

/// A step pad at rest, @p fill its colour: a small key, close to the well it sits in.
/// The one light key of a group (Save, Play, the chosen side): bone, dark ink. New look only.
void lightKey(NUIRenderer& renderer, const NUIRect& rect, float radius, bool hovered = false);
/// A square-cornered button of the older panels: a key in the new look, a plain @p classic rectangle otherwise.
void button(NUIRenderer& renderer, const NUIRect& rect, bool hovered, const NUIColor& classic);
void pad(NUIRenderer& renderer, const NUIRect& rect, float radius, const NUIColor& fill);

/// What an object is drawn with: its base colour and whether it is held (grabbed, lifted).
struct ObjectLook {
    NUIColor base;
    bool held = false;
    float lightTop = 0.16f;    ///< white mixed into the top of the cap
    float shadeBottom = 0.24f; ///< black mixed into its bottom
};
/// A cap, thumb or knob face sitting on whatever is beneath it.
void object(NUIRenderer& renderer, const NUIRect& rect, float radius, const ObjectLook& look);
/// The default object: surfaceRaised, not held.
void object(NUIRenderer& renderer, const NUIRect& rect, float radius, bool held = false);

/// A hover or pressed fill that follows the shape of the thing hovered (owner, 21 Nov: the hovers were plain rectangles that
/// ignored the rounded pills, chips and panels under them, so their corners poked out). @p radius is the hovered component's own
/// corner radius (clamped to half its shorter side, so a capsule stays a capsule). Every hover and pressed fill goes through
/// this, or fillRoundedRect with the component's radius; none uses fillRect over a rounded component (HoverShapeGuardTest).
/// The new look's switch: a well with a bone knob on grey when on, a dark knob when off. @p track is 22 x 12.
void toggle(NUIRenderer& renderer, const NUIRect& track, bool on);
void hoverFill(NUIRenderer& renderer, const NUIRect& rect, float radius, const NUIColor& color);

/// A surface resting on a bed (Design Spec, Mixer: a strip on the mixer bed): a flat fill of @p fill, set apart by
/// a soft shadow under it, never by a line.
void restingPanel(NUIRenderer& renderer, const NUIRect& rect, float radius, const NUIColor& fill);

/// Design Spec, Empty state (locked): the sunk well (8px round) a panel shows where its content would be, inset
/// 8px inside @p area.
void emptyWell(NUIRenderer& renderer, const NUIRect& area);

/// A floating card: menus, folds, tooltips, toasts and dialogs. @p lift scales the shadow (1 for menus,
/// 2 for a dialog over the dimmed window).
void floatingCard(NUIRenderer& renderer, const NUIRect& rect, float radius, const NUIColor& fill, float lift = 1.0f);

/// The one outline everywhere: 2px of focusRing, 2px off the control, on keyboard focus only.
void focusRing(NUIRenderer& renderer, const NUIRect& rect, float radius, float gap = 2.0f);

/// The fixed pane of glass over a read-only display (graphs, VU faces, scopes).
/// Never over a control, the timeline, clips or the mixer's bar meters.
/// Two halves: draw the reflection before what is behind the glass and the rim after it. On light themes the reflection
/// is nearly opaque white, and drawn over text it hides it.
void glassReflection(NUIRenderer& renderer, const NUIRect& rect, float radius);
void glassRim(NUIRenderer& renderer, const NUIRect& rect, float radius);

/// Design Spec, Slider (locked): a fader on its side. A 6px sunk slot across @p track (centred vertically), the
/// travelled part in primary from the left, or from @p origin for a bipolar value (pan, width), with a 1px centre tick.
/// @p t and @p origin are 0..1 along the slot. @p enabled false draws the travel in textDisabled.
void sliderSlot(NUIRenderer& renderer, const NUIRect& track, float t, float origin = 0.0f, bool enabled = true, const NUIColor* travel = nullptr);
/// The slider's cap: the fader cap turned 90 degrees, 22 by 16, lit on top, vertical grip ridges and one
/// textPrimary centre line; @p held lifts it.
void sliderCap(NUIRenderer& renderer, const NUIPoint& centre, bool held = false);

/// Design Spec, Mixer (locked): a fader cap you could pick up. Lit on top, grip ridges, one centre line, a shadow cast
/// down into the slot; @p held lifts it. A channel cap is surfaceRaised with a textPrimary line; the master cap is
/// mixed from textPrimary (silver on dark themes, graphite on light) with a primary line, so it always reads as the
/// master.
void faderCap(NUIRenderer& renderer, const NUIRect& cap, bool master, bool held = false);

/// Design Spec, Mixer (board p-mixer2, locked): the dished fader cap, 24 by 34 (CapLook.h): a five-stop gradient of
/// surfaceRaised, a lit top edge, a shadow cast into the slot and a 2px index line across the middle (textPrimary on a
/// channel, primary on the master). @p cap should be CapLook::kW by kH; @p held deepens the shadow.
void consoleCap(NUIRenderer& renderer, const NUIRect& cap, bool master, bool held = false);

/// Design Spec, Knob (locked): the cap is a lit disc of @p radius at @p centre, shaded underneath and casting a soft
/// shadow, with a textPrimary pointer at @p angle (radians). The pointer turns; the light does not. @p held lifts it.
void knobCap(NUIRenderer& renderer, const NUIPoint& centre, float radius, float angle, bool held = false,
             bool enabled = true);

/// The radius scale (Design Spec rule 4). Clips, the timeline and plugin windows are sharp.
namespace Radius {
inline constexpr float sharp = 0.0f;
inline constexpr float small = 3.0f;   ///< fader caps, key tags
inline constexpr float medium = 8.0f;  ///< transport keys, strips, rows inside a card
inline constexpr float large = 12.0f;  ///< floating cards
/// Every control you press: see ButtonShape.h.
inline constexpr float button(float h) { return buttonRadius(h); }
/// A pill on a rect of height @p h: slider grooves, toggles, lamps. Not buttons.
inline float pill(float h) { return h * 0.5f; }
} // namespace Radius

} // namespace Depth
} // namespace AestraUI
