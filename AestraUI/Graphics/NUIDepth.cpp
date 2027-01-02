// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "NUIDepth.h"
#include "../Widgets/CapLook.h"

#include "../Core/NUISkin.h"
#include "../Core/NUIThemeSystem.h"
#include "NUIRenderer.h"

#include <algorithm>
#include <cmath>

namespace AestraUI {
namespace Depth {

namespace {

const NUIThemeProperties& theme() { return NUIThemeManager::getInstance().getCurrentTheme(); }

NUIColor mix(const NUIColor& a, const NUIColor& b, float t) { return NUIColor::lerp(a, b, std::clamp(t, 0.0f, 1.0f)); }

// The light and the shade that lift or sink a surface are the theme's own (neuHi / neuLo, opaque): white and black in the
// plain themes, slate light and slate black in Ink dark, so the family has no neutral grey in it.
NUIColor lightInk() { return theme().neuHi.withAlpha(1.0f); }
NUIColor shadeInk() { return theme().neuLo.withAlpha(1.0f); }
NUIColor scaledAlpha(const NUIColor& c, float k) { return c.withAlpha(std::clamp(c.a * k, 0.0f, 1.0f)); }

} // namespace

namespace {

// The new look (NUISkin.h). One light from above: a 1px lit top edge, a 1px bright lip under a well, a short soft shadow
// under what stands up. Flat keeps the shapes and the colours and drops all of that.

/// The lip light catches under a well: the same shape one pixel lower, so the line follows the corners. The well covers the rest.
void lip(NUIRenderer& r, const NUIRect& rect, float radius, float alpha) {
    r.fillRoundedRect({rect.x, rect.y + 1.0f, rect.width, rect.height}, radius, NUIColor::white().withAlpha(alpha));
}

void skinWell(NUIRenderer& r, const NUIRect& rect, float radius, const NUIColor& fill, Cut cut) {
    if (!Skin::tactile()) {
        r.fillRoundedRect(rect, radius, fill);
        r.strokeRoundedRect({rect.x - 1.0f, rect.y - 1.0f, rect.width + 2.0f, rect.height + 2.0f}, radius + 0.5f, 1.0f,
                            NUIColor::white().withAlpha(0.08f));
        return;
    }
    r.strokeRoundedRect({rect.x - 1.0f, rect.y - 1.0f, rect.width + 2.0f, rect.height + 2.0f}, radius + 0.5f, 1.0f,
                        NUIColor::white().withAlpha(cut == Cut::Slot ? 0.04f : 0.05f));
    if (fill.a >= 1.0f) r.setCovered(rect, radius);
    lip(r, rect, radius, cut == Cut::Slot ? 0.12f : 0.19f);
    r.clearCovered();
    r.fillRoundedRect(rect, radius, fill);
    r.drawInnerShadow(rect, radius, 1.5f, 3.0f, NUIColor::black(), true);
}

/// What stands up from a surface: @p top and @p bottom are its face, lit on the top edge.
void skinRaised(NUIRenderer& r, const NUIRect& rect, float radius, const NUIColor& top, const NUIColor& bottom, float light,
                float drop, float blur, float shade) {
    if (!Skin::tactile()) {
        r.fillRoundedRect(rect, radius, NUIColor::lerp(top, bottom, 0.5f));
        return;
    }
    if (top.a >= 1.0f && bottom.a >= 1.0f) r.setCovered(rect, radius);
    r.drawShadow(rect, 0.0f, drop, blur, NUIColor::black().withAlpha(shade));
    r.clearCovered();
    if (top.r == bottom.r && top.g == bottom.g && top.b == bottom.b) r.fillRoundedRect(rect, radius, top);
    else r.fillRoundedRectVertical(rect, radius, top, bottom);
    r.drawInnerShadow(rect, radius, 1.0f, 0.5f, NUIColor::white().withAlpha(light), true);
}

bool darkSkin() { return Skin::on() && theme().mode == 0; }

} // namespace

void panel(NUIRenderer& renderer, const NUIRect& rect, float radius) {
    const NUIColor& fill = theme().backgroundSecondary;
    if (darkSkin()) skinRaised(renderer, rect, radius, fill, fill, 0.08f, 1.0f, 4.0f, 0.6f);
    else renderer.fillRoundedRect(rect, radius, fill);
}

NUIRect panelInside(const NUIRect& b) { return {b.x + 2.0f, b.y + 2.0f, b.width - 5.0f, b.height - 5.0f}; }

void panelEdge(NUIRenderer& r, const NUIRect& bounds, float radius) {
    const NUIRect b(std::round(bounds.x), std::round(bounds.y), std::round(bounds.width), std::round(bounds.height)), in = panelInside(b);
    const NUIColor ground = theme().backgroundPrimary;
    // A square corner sits inside a 4px ring around the round one, so the ring and four strips cover whatever ran past it.
    r.strokeRoundedRect({in.x - 2.0f, in.y - 2.0f, in.width + 4.0f, in.height + 4.0f}, radius + 2.0f, 4.0f, ground);
    r.fillRect({b.x, b.y, b.width, in.y - b.y}, ground);
    r.fillRect({b.x, in.bottom(), b.width, b.bottom() - in.bottom()}, ground);
    r.fillRect({b.x, b.y, in.x - b.x, b.height}, ground);
    r.fillRect({in.right(), b.y, b.right() - in.right(), b.height}, ground);
    if (Skin::tactile()) r.drawInnerShadow(in, radius, 1.0f, 0.5f, NUIColor::white().withAlpha(0.08f), true);
}

void beginWindow(NUIRenderer& r, const NUIRect& bounds, float radius) {
    if (!darkSkin()) return;
    const NUIRect b(std::round(bounds.x), std::round(bounds.y), std::round(bounds.width), std::round(bounds.height));
    r.fillRoundedRect(b, radius + 2.0f, theme().backgroundPrimary); // the thin dark line that keeps it apart from what it covers
    r.setRoundClip(panelInside(b), radius);
}

void endWindow(NUIRenderer& r, const NUIRect& bounds, float radius) {
    if (!darkSkin()) return;
    r.clearRoundClip();
    const NUIRect b(std::round(bounds.x), std::round(bounds.y), std::round(bounds.width), std::round(bounds.height));
    if (Skin::tactile()) r.drawInnerShadow(panelInside(b), radius, 1.0f, 0.5f, NUIColor::white().withAlpha(0.08f), true);
}

void card(NUIRenderer& renderer, const NUIRect& rect, float radius, bool selected) {
    const auto& t = theme();
    const NUIColor& fill = selected ? t.controlSelected : t.surfaceTertiary;
    if (darkSkin()) skinRaised(renderer, rect, radius, fill, fill, 0.086f, 1.0f, 3.0f, 0.6f);
    else renderer.fillRoundedRect(rect, radius, fill);
    if (selected) renderer.strokeRoundedRect(rect, radius, 1.4f, t.selectionEdge);
}

void key(NUIRenderer& renderer, const NUIRect& rect, float radius, bool hovered) {
    const NUIColor k = theme().surfaceRaised; // #3b3a39: the face runs 12 above it to 7 under it
    const float up = hovered ? 0.075f : 0.047f, down = hovered ? 0.008f : 0.027f;
    if (darkSkin())
        skinRaised(renderer, rect, radius, {k.r + up, k.g + up, k.b + up, 1.0f},
                   Skin::tactile() ? NUIColor(k.r - down, k.g - down, k.b - down, 1.0f) : NUIColor(k.r - up + (hovered ? 0.04f : 0.0f), k.g - up + (hovered ? 0.04f : 0.0f), k.b - up + (hovered ? 0.04f : 0.0f), 1.0f),
                   0.15f, 1.5f, 2.5f, 0.67f);
    else renderer.fillRoundedRect(rect, radius, k);
}

void listRow(NUIRenderer& renderer, const NUIRect& rect, bool chosen, bool hovered, float classicRadius) {
    if (!chosen && !hovered) return;
    if (darkSkin() && chosen) key(renderer, {rect.x, rect.y + 1.0f, rect.width, rect.height - 2.0f}, 7.0f);
    else if (darkSkin()) renderer.fillRoundedRect({rect.x, rect.y + 1.0f, rect.width, rect.height - 2.0f}, 7.0f, theme().hover);
    else renderer.fillRoundedRect(rect, classicRadius, chosen ? theme().selected : theme().hover);
}

const NUIColor& rowInk(bool chosen, const NUIColor& rest, const NUIColor& onSelected) {
    return chosen && !darkSkin() ? onSelected : rest;
}

void lightKey(NUIRenderer& renderer, const NUIRect& rect, float radius, bool hovered) {
    const float up = hovered ? 0.04f : 0.0f;
    if (radius > 12.0f && Skin::tactile()) { // drawShadow's corners are fixed at 8 px: a disc brings its own shadow
        for (float grow : {3.0f, 2.0f, 1.0f})
            renderer.fillRoundedRect({rect.x - grow, rect.y - grow + 2.0f, rect.width + grow * 2.0f, rect.height + grow * 2.0f}, radius + grow,
                                     NUIColor::black().withAlpha(0.22f));
        renderer.fillRoundedRectVertical(rect, radius, {0.867f + up, 0.855f + up, 0.839f + up, 1.0f}, {0.725f + up, 0.714f + up, 0.694f + up, 1.0f});
        return;
    }
    skinRaised(renderer, rect, radius, {0.867f + up, 0.855f + up, 0.839f + up, 1.0f}, {0.725f + up, 0.714f + up, 0.694f + up, 1.0f},
               0.5f, 1.5f, 2.5f, 0.67f);
}

void toggle(NUIRenderer& renderer, const NUIRect& track, bool on) {
    const float r = track.height * 0.5f, d = track.height - 4.0f;
    if (on) renderer.fillRoundedRect(track, r, {0.56f, 0.55f, 0.54f, 1.0f});
    else bed(renderer, track, r, Cut::Slot);
    const NUIRect knob{on ? track.right() - d - 2.0f : track.x + 2.0f, track.y + 2.0f, d, d};
    if (on) lightKey(renderer, knob, d * 0.5f);
    else object(renderer, knob, d * 0.5f);
}

void button(NUIRenderer& renderer, const NUIRect& rect, bool hovered, const NUIColor& classic) {
    if (darkSkin()) key(renderer, rect, 7.0f, hovered);
    else renderer.fillRect(rect, classic);
}

void pad(NUIRenderer& renderer, const NUIRect& rect, float radius, const NUIColor& fill) {
    if (!Skin::tactile()) return renderer.fillRoundedRect(rect, radius, fill);
    // No cast shadow: 64 pads a row, 30 rows. The well behind is black, so a shadow would not show anyway.
    renderer.fillRoundedRectVertical(rect, radius, {fill.r + 0.022f, fill.g + 0.022f, fill.b + 0.022f, 1.0f},
                                     {fill.r - 0.022f, fill.g - 0.022f, fill.b - 0.022f, 1.0f});
    renderer.fillRect({rect.x + radius, rect.y, std::max(0.0f, rect.width - radius * 2.0f), 1.0f}, NUIColor::white().withAlpha(0.10f));
}

void bed(NUIRenderer& renderer, const NUIRect& rect, float radius, Cut cut) {
    if (darkSkin()) return skinWell(renderer, rect, radius, theme().timelineBed, cut);
    bed(renderer, rect, radius, theme().backgroundPrimary, cut);
}

void bed(NUIRenderer& renderer, const NUIRect& rect, float radius, const NUIColor& fill, Cut cut) {
    const auto& t = theme();
    if (darkSkin()) return skinWell(renderer, rect, radius, fill, cut);
    renderer.fillRoundedRect(rect, radius, fill);
    // Spec values: Shallow = inset 2 2 4 neuLo / -1 -1 3 neuHi; Deep = 3 3 6 / -2 -2 5; Slot = 1 2 3 / -1 -1 1.
    switch (cut) {
    case Cut::Shallow:
        renderer.drawInnerShadow(rect, radius, 2.0f, 2.0f, t.neuLo);
        renderer.drawInnerShadow(rect, radius, -1.0f, 1.5f, t.neuHi);
        break;
    case Cut::Deep:
        renderer.drawInnerShadow(rect, radius, 3.0f, 3.0f, t.neuLo);
        renderer.drawInnerShadow(rect, radius, -2.0f, 2.5f, t.neuHi);
        break;
    case Cut::Slot:
        renderer.drawInnerShadow(rect, radius, 1.5f, 1.5f, t.neuLo);
        renderer.drawInnerShadow(rect, radius, -1.0f, 0.5f, t.neuHi);
        break;
    }
    if (t.neuEdge.a > 0.0f)
        renderer.strokeRoundedRect(rect, radius, 1.0f, t.neuEdge);
}

void object(NUIRenderer& renderer, const NUIRect& rect, float radius, const ObjectLook& look) {
    const auto& t = theme();
    if (darkSkin()) {
        const auto lit = [](const NUIColor& c, float d) { return NUIColor(std::clamp(c.r + d, 0.0f, 1.0f), std::clamp(c.g + d, 0.0f, 1.0f), std::clamp(c.b + d, 0.0f, 1.0f), 1.0f); };
        const float lift = look.held ? 1.6f : 1.0f;
        if (Skin::tactile()) skinRaised(renderer, rect, radius, lit(look.base, 0.047f), lit(look.base, -0.027f), 0.15f, 1.5f * lift, 2.5f * lift, 0.67f);
        else renderer.fillRoundedRect(rect, radius, look.held ? lit(look.base, 0.04f) : look.base);
        return;
    }
    // Cast shadow first: 0 5 8 -2 neuLo and 0 1 2 neuLo at rest; deeper and further when held.
    const float lift = look.held ? 2.0f : 1.0f;
    NUIRect cast = rect;
    cast.x += 1.0f;
    cast.width -= 2.0f;
    renderer.drawShadow(cast, 0.0f, 2.5f * lift, 3.0f * lift, scaledAlpha(t.neuLo, 0.75f));
    renderer.drawShadow(rect, 0.0f, 1.0f, 1.0f, scaledAlpha(t.neuLo, 0.6f));

    NUIRect face = rect;
    if (look.held) {
        // A 5% lift: grow about the centre, as the spec's scale(1.05) does.
        const float gx = rect.width * 0.025f, gy = rect.height * 0.025f;
        face = NUIRect{rect.x - gx, rect.y - gy, rect.width + gx * 2.0f, rect.height + gy * 2.0f};
    }
    const NUIColor top = mix(look.base, lightInk(), look.lightTop);
    const NUIColor bottom = mix(look.base, shadeInk(), look.shadeBottom);
    renderer.fillRoundedRectVertical(face, radius, top, bottom);
    // Lit top edge and shaded bottom edge (inset 0 1px 0 white 24%, inset 0 -1px 0 black 32%).
    renderer.drawInnerShadow(face, radius, 1.0f, 0.5f, lightInk().withAlpha(0.24f), true);
    renderer.drawInnerShadow(face, radius, -1.0f, 0.5f, shadeInk().withAlpha(0.32f), true);
}

void object(NUIRenderer& renderer, const NUIRect& rect, float radius, bool held) {
    ObjectLook look;
    look.base = theme().surfaceRaised;
    look.held = held;
    object(renderer, rect, radius, look);
}

void floatingCard(NUIRenderer& renderer, const NUIRect& rect, float radius, const NUIColor& fill, float lift) {
    const auto& t = theme();
    // 0 8 18 -6 shadow and 0 1 3 shadow for menus; a dialog (lift 2) is 0 24 48 -12 and 0 2 8.
    NUIRect cast = rect;
    const float inset = 6.0f * lift;
    cast.x += inset;
    cast.width = std::max(0.0f, cast.width - inset * 2.0f);
    renderer.drawShadow(cast, 0.0f, 8.0f * lift, 9.0f * lift, t.shadow);
    renderer.drawShadow(rect, 0.0f, 1.0f * lift, 1.5f * lift, t.shadow);
    renderer.fillRoundedRect(rect, radius, fill);
    if (t.neuEdge.a > 0.0f)
        renderer.strokeRoundedRect(rect, radius, 1.0f, t.neuEdge);
}

void sliderSlot(NUIRenderer& renderer, const NUIRect& track, float t, float origin, bool enabled, const NUIColor* travel) {
    const auto& th = theme();
    const NUIRect slot{track.x, std::round(track.y + track.height * 0.5f - 3.0f), track.width, 6.0f};
    bed(renderer, slot, 3.0f, th.meterBackground, Cut::Slot);
    const float a = slot.x + slot.width * std::clamp(std::min(t, origin), 0.0f, 1.0f);
    const float b = slot.x + slot.width * std::clamp(std::max(t, origin), 0.0f, 1.0f);
    if (b - a >= 1.0f)
        renderer.fillRoundedRect({a, slot.y + 1.0f, b - a, slot.height - 2.0f}, 2.0f, !enabled ? th.textDisabled : travel ? *travel : th.primary);
    if (origin > 0.0f && origin < 1.0f) {
        const float x = std::round(slot.x + slot.width * origin) + 0.5f;
        renderer.drawLine({x, slot.y - 3.0f}, {x, slot.bottom() + 3.0f}, 1.0f, th.textMuted);
    }
}

void sliderCap(NUIRenderer& renderer, const NUIPoint& centre, bool held) {
    const auto& th = theme();
    const NUIRect cap{std::round(centre.x - 11.0f), std::round(centre.y - 8.0f), 22.0f, 16.0f};
    object(renderer, cap, darkSkin() ? 4.0f : 3.0f, held);
    if (darkSkin()) return renderer.fillRoundedRect({cap.x + 10.0f, cap.y + 4.0f, 2.0f, cap.height - 8.0f}, 1.0f, th.textPrimary);
    // Grip ridges either side of the centre line, and the line itself.
    for (float dx : {-6.0f, -4.0f, 4.0f, 6.0f})
        renderer.drawLine({cap.x + 11.0f + dx, cap.y + 4.0f}, {cap.x + 11.0f + dx, cap.bottom() - 4.0f}, 1.0f,
                          shadeInk().withAlpha(0.26f));
    renderer.fillRect({cap.x + 10.0f, cap.y + 2.0f, 2.0f, cap.height - 4.0f}, th.textPrimary);
}

void faderCap(NUIRenderer& renderer, const NUIRect& cap, bool master, bool held) {
    const auto& th = theme();
    ObjectLook look;
    look.base = master ? NUIColor::lerp(th.backgroundPrimary, th.textPrimary, 0.8f) : th.surfaceRaised;
    look.held = held;
    const float radius = master ? 4.0f : 3.0f;
    if (darkSkin()) { // the new look: a plain key with one line, no ridges
        object(renderer, cap, 5.0f, look);
        const float w = std::min(16.0f, cap.width - 6.0f);
        renderer.fillRect({std::round(cap.x + (cap.width - w) * 0.5f), std::round(cap.y + cap.height * 0.5f) - 1.0f, w, 2.0f}, th.textPrimary);
        return;
    }
    object(renderer, cap, radius, look);
    // Grip ridges above and below the centre line: a dark groove with a lit lip under it.
    const float inset = std::max(2.0f, cap.width * 0.2f);
    const float cy = std::round(cap.y + cap.height * 0.5f);
    for (float dy : {-6.0f, -4.0f, 4.0f, 6.0f}) {
        if (std::fabs(dy) + 1.0f >= cap.height * 0.5f)
            continue;
        renderer.fillRect({cap.x + inset, cy + dy, cap.width - inset * 2.0f, 1.0f}, shadeInk().withAlpha(0.26f));
        renderer.fillRect({cap.x + inset, cy + dy + 1.0f, cap.width - inset * 2.0f, 1.0f},
                          lightInk().withAlpha(0.10f));
    }
    const float lineH = master ? 3.0f : 2.0f;
    renderer.fillRect({cap.x + 2.0f, cy - lineH * 0.5f, cap.width - 4.0f, lineH}, master ? th.primary : th.textPrimary);
}

void consoleCap(NUIRenderer& renderer, const NUIRect& cap, bool master, bool held) {
    if (darkSkin()) return faderCap(renderer, cap, false, held); // the new look has one cap: a plain key with one line
    const auto& th = theme();
    // Shadow cast down into the slot: 0 7 10 -3 neuLo and 0 1 2 neuLo (the spread of -3 pulls the first in).
    const float lift = held ? 1.4f : 1.0f;
    const NUIRect spread{cap.x + 3.0f, cap.y + 3.0f, std::max(0.0f, cap.width - 6.0f), std::max(0.0f, cap.height - 6.0f)};
    renderer.drawShadow(spread, 0.0f, 7.0f * lift, 10.0f, th.neuLo);
    renderer.drawShadow(cap, 0.0f, 1.0f, 2.0f, th.neuLo);

    // The dished face: a 5-stop gradient the renderer's two-stop fill cannot give, so it is laid down a row at a time
    // (CapLook.h), pulled in at the corners to keep the radius.
    const CapLook::Rgb base{th.surfaceRaised.r, th.surfaceRaised.g, th.surfaceRaised.b};
    const int rows = static_cast<int>(std::round(cap.height));
    for (int row = 0; row < rows; ++row) {
        const CapLook::Rgb c = CapLook::faceColour(base, (static_cast<float>(row) + 0.5f) / static_cast<float>(rows));
        const float inset = CapLook::cornerInset(row, static_cast<float>(rows), CapLook::kRadius);
        renderer.fillRect({cap.x + inset, cap.y + static_cast<float>(row), cap.width - inset * 2.0f, 1.0f},
                          NUIColor(c.r, c.g, c.b, 1.0f));
    }
    // Inset top highlight (0 1 0 white 22%) and the index line across the middle.
    renderer.fillRect({cap.x + CapLook::kRadius, cap.y, cap.width - CapLook::kRadius * 2.0f, 1.0f},
                      NUIColor::white().withAlpha(0.22f));
    const float cy = std::round(cap.y + cap.height * 0.5f);
    renderer.fillRect({cap.x, cy - CapLook::kIndexH * 0.5f, cap.width, CapLook::kIndexH},
                      master ? th.primary : th.textPrimary);
}

void knobCap(NUIRenderer& renderer, const NUIPoint& centre, float radius, float angle, bool held, bool enabled) {
    const auto& th = theme();
    const float r = held ? radius * 1.06f : radius;
    const NUIRect disc{centre.x - r, centre.y - r, r * 2.0f, r * 2.0f};
    ObjectLook look;
    look.base = th.surfaceRaised;
    look.held = held;
    object(renderer, disc, r, look);
    const NUIColor ink = enabled ? th.textPrimary : th.textDisabled;
    renderer.drawLine({centre.x + std::cos(angle) * r * 0.25f, centre.y + std::sin(angle) * r * 0.25f},
                      {centre.x + std::cos(angle) * (r - 2.0f), centre.y + std::sin(angle) * (r - 2.0f)}, 2.0f, ink);
}

void emptyWell(NUIRenderer& renderer, const NUIRect& area) {
    const NUIRect well{area.x + 8.0f, area.y + 8.0f, std::max(0.0f, area.width - 16.0f),
                       std::max(0.0f, area.height - 16.0f)};
    if (!well.isEmpty())
        bed(renderer, well, Radius::medium, Cut::Shallow);
}

void hoverFill(NUIRenderer& renderer, const NUIRect& rect, float radius, const NUIColor& color) {
    if (rect.width <= 0.0f || rect.height <= 0.0f) return;
    const float r = std::clamp(radius, 0.0f, std::min(rect.width, rect.height) * 0.5f);
    if (r <= 0.0f) renderer.fillRect(rect, color); // a sharp component: its own shape is a rectangle
    else renderer.fillRoundedRect(rect, r, color);
}

void restingPanel(NUIRenderer& renderer, const NUIRect& rect, float radius, const NUIColor& fill) {
    if (darkSkin()) return skinRaised(renderer, rect, radius, fill, fill, 0.086f, 1.0f, 3.0f, 0.6f);
    const auto& t = theme();
    renderer.drawShadow(rect, 0.0f, 2.0f, 4.0f, scaledAlpha(t.neuLo, 0.5f));
    renderer.fillRoundedRect(rect, radius, fill);
}

void focusRing(NUIRenderer& renderer, const NUIRect& rect, float radius, float gap) {
    // The stroke is centred on its path, so a 2px ring 2px off the control sits on a path gap + 1 out.
    const float out = gap + 1.0f;
    const NUIRect ring{rect.x - out, rect.y - out, rect.width + out * 2.0f, rect.height + out * 2.0f};
    renderer.strokeRoundedRect(ring, radius > 0.0f ? radius + out : 0.0f, 2.0f, theme().focusRing);
}

void glassReflection(NUIRenderer& renderer, const NUIRect& rect, float radius) {
    const auto& t = theme();
    // Reflection: the spec's 158deg band, glassHi fading to 30% by 36% of the way, then a crisp edge. The renderer
    // has no angled gradient, so the band is a vertical ramp over the top 36% with that crisp lower edge.
    const NUIRect band{rect.x, rect.y, rect.width, std::max(1.0f, rect.height * 0.36f)};
    renderer.fillRoundedRectVertical(band, std::min(radius, band.height * 0.5f), t.glassHi, scaledAlpha(t.glassHi, 0.3f));
}

void glassRim(NUIRenderer& renderer, const NUIRect& rect, float radius) {
    const auto& t = theme();
    // Lit top edge, the faint pane edge, and shade where the glass meets its bezel at the top and bottom.
    renderer.drawInnerShadow(rect, radius, 1.0f, 0.5f, t.glassEdge, true);
    renderer.strokeRoundedRect(rect, radius, 1.0f, scaledAlpha(t.glassEdge, 0.35f));
    renderer.drawInnerShadow(rect, radius, 3.0f, 6.0f, t.glassShade, true);
    renderer.drawInnerShadow(rect, radius, -2.0f, 5.0f, t.glassShade, true);
}

} // namespace Depth
} // namespace AestraUI
