// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "../Core/NUISkin.h"
#include "PluginEditorKit.h"
#include "../Graphics/NUIDepth.h"

#include "NUIRenderer.h"
#include "NUISegmentedControl.h"
#include "NUISlidingIndicator.h"
#include "NUIThemeSystem.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <tuple>
#include <cctype>
#include <vector>
#include <cmath>
#include <string>
#include <utility>

namespace AestraUI {
namespace EditorKit {

void drawArc(NUIRenderer& renderer, NUIPoint center, float radius, float startAngle, float endAngle, float thickness,
             NUIColor color) {
    if (endAngle < startAngle)
        std::swap(startAngle, endAngle);
    if (endAngle - startAngle <= 0.001f)
        return;
    std::array<NUIPoint, 49> pts{};
    const float div = static_cast<float>(pts.size() - 1);
    for (size_t i = 0; i < pts.size(); ++i) {
        const float t = static_cast<float>(i) / div;
        const float a = startAngle + (endAngle - startAngle) * t;
        pts[i] = {center.x + std::cos(a) * radius, center.y + std::sin(a) * radius};
    }
    renderer.drawPolyline(pts.data(), static_cast<int>(pts.size()), thickness, color);
}

void drawKnob(NUIRenderer& renderer, const NUIRect& rect, float value, const char* label, const std::string& valueText,
              NUIColor accent, NUIColor insetSurface, const KnobLook& look) {
    auto& theme = NUIThemeManager::getInstance();
    const NUIPoint c = rect.center();
    const float r = rect.width * 0.5f - 4.0f;
    const float angle = kKnobStart + value * kKnobSweep;
    const float arcWidth = look.large ? 4.0f : 3.0f;

    renderer.fillCircle(c, r + 4.0f, insetSurface);
    renderer.strokeCircle(c, r + 4.0f, 1.0f, editorInk(0.060f));

    drawArc(renderer, c, r - 3.0f, kKnobStart, kKnobStart + kKnobSweep, arcWidth, editorNeutral(0.199f, 1.0f));
    if (look.bipolar) {
        // Fill from the top-centre detent toward the value. Always the thin arc:
        // that is what every bipolar knob drew before the kit existed.
        const float centerAngle = kKnobStart + 0.5f * kKnobSweep;
        drawArc(renderer, c, r - 3.0f, std::min(centerAngle, angle), std::max(centerAngle, angle), 3.0f,
                accent.withAlpha(0.92f));
    } else {
        drawArc(renderer, c, r - 3.0f, kKnobStart, angle, arcWidth, accent.withAlpha(0.92f));
    }

    const float needleLen = r - (look.large ? 14.0f : look.smallNeedleInset);
    const NUIPoint tip(c.x + std::cos(angle) * needleLen, c.y + std::sin(angle) * needleLen);
    renderer.drawLine(c, tip, 2.0f, accent.withAlpha(0.85f));
    renderer.fillCircle(tip, look.large ? 3.5f : 2.5f, accent);

    const float wellR = r * (look.large ? 0.34f : look.smallWellRatio);
    renderer.fillCircle(c, wellR, editorNeutral(0.045f, 0.96f));
    renderer.strokeCircle(c, wellR, 1.2f, accent.withAlpha(0.36f));

    renderer.drawTextCentered(label, NUIRect(rect.x, rect.bottom() + 4.0f, rect.width, 14.0f), 10.5f,
                              theme.getColor("textPrimary").withAlpha(0.95f));
    const float pad = look.valueLabelPad;
    renderer.drawTextCentered(valueText, NUIRect(rect.x - pad, rect.bottom() + 19.0f, rect.width + pad * 2.0f, 13.0f),
                              look.large ? 10.0f : 9.0f, accent.withAlpha(0.96f));
}


// ---------------------------------------------------------------------------------------------------------------
// Ember control kit (FD-73)
// ---------------------------------------------------------------------------------------------------------------

namespace {

struct KnobGeometry {
    float disc;
    float cell;
    float track;
};

KnobGeometry knobGeometry(KnobSize size) {
    switch (size) {
    case KnobSize::Large: return {56.0f, 80.0f, 3.0f};
    case KnobSize::Small: return {28.0f, 56.0f, 2.0f};
    case KnobSize::Medium: break;
    }
    return {40.0f, 64.0f, 2.0f};
}

NUIRect textRect(float x, float centreY, float width, float height = 20.0f) {
    return NUIRect(x, centreY - height * 0.5f, width, height);
}

} // namespace

std::optional<NUIColor>& panelAccent() {
    static std::optional<NUIColor> accent; // UI thread only
    return accent;
}

PanelAccent::PanelAccent(const std::optional<NUIColor>& colour) : m_before(panelAccent()) {
    panelAccent() = Skin::dark() ? colour : std::nullopt;
}
PanelAccent::~PanelAccent() { panelAccent() = m_before; }

EmberColors emberColors() {
    auto& tm = NUIThemeManager::getInstance();
    const auto& t = tm.getCurrentTheme();
    EmberColors c;
    c.well = tm.getColor("timelineBed");
    c.body = Skin::dark() ? t.backgroundSecondary : t.backgroundPrimary; // the new look: a window is one panel, wells cut into it
    c.panel = t.backgroundSecondary;
    c.control = t.surfaceTertiary;
    c.raised = t.surfaceRaised;
    c.border = t.border;
    c.edge = tm.getColor("controlEdge");
    c.ink = t.textPrimary;
    c.inkSoft = t.textSecondary;
    c.inkMuted = t.textMuted;
    c.inkOff = t.textDisabled;
    c.primary = t.primary;
    c.primaryHover = t.primaryHover;
    c.secondary = t.secondary;
    c.selected = tm.getColor("controlSelected");
    c.guide = tm.getColor("controlGuide");
    c.meter = panelAccent().value_or(t.meterSafe);
    c.travel = panelAccent().value_or(t.primary);
    c.warn = t.meterWarn;
    c.gridMajor = t.divider;
    c.gridMinor = t.backgroundSecondary;
    return c;
}

float emberKnobCellWidth(KnobSize size) { return knobGeometry(size).cell; }
float emberKnobDiscSize(KnobSize size) { return knobGeometry(size).disc; }
float emberKnobCellHeight(KnobSize size) { return knobGeometry(size).disc + 38.0f; }

void drawTextLeft(NUIRenderer& renderer, const std::string& text, float x, float centreY, float size, NUIColor color) {
    renderer.drawTextCentered(text, textRect(x, centreY, renderer.measureText(text, size).width), size, color);
}

void drawTextRight(NUIRenderer& renderer, const std::string& text, float rightX, float centreY, float size,
                   NUIColor color) {
    const float w = renderer.measureText(text, size).width;
    renderer.drawTextCentered(text, textRect(rightX - w, centreY, w), size, color);
}

float drawCaps(NUIRenderer& renderer, const std::string& text, float x, float centreY, float size, NUIColor color) {
    const std::string upper = Skin::label(text);
    if (Skin::on()) { // small letters need no tracking, and a point more to read as large as the capitals did
        const float w = renderer.measureText(upper, size + 1.0f).width;
        renderer.drawTextCentered(upper, textRect(x, centreY, w), size + 1.0f, color);
        return w;
    }
    const float tracking = size * 0.12f;
    float cursor = 0.0f;
    for (size_t i = 0; i < upper.size(); ++i) {
        // Position from the width of everything before it, so the font's own pair spacing is kept.
        const float before = renderer.measureText(upper.substr(0, i), size).width;
        const std::string glyph(1, upper[i]);
        const float w = renderer.measureText(glyph, size).width;
        const float gx = x + before + tracking * static_cast<float>(i);
        if (upper[i] != ' ') renderer.drawTextCentered(glyph, textRect(gx, centreY, w), size, color);
        cursor = before + w + tracking * static_cast<float>(i + 1);
    }
    return cursor;
}

void drawSectionHeader(NUIRenderer& renderer, float x, float y, float width, const std::string& label) {
    const auto c = emberColors();
    const float tw = drawCaps(renderer, label, x, y + 6.0f, 10.0f, c.inkMuted);
    renderer.fillRect(NUIRect(x + tw + 8.0f, y + 6.0f, std::max(0.0f, width - tw - 8.0f), 1.0f), c.border);
}

namespace {
float wellRadius(const NUIRect& r) { return Skin::dark() ? std::min(6.0f, std::min(r.width, r.height) * 0.3f) : Depth::Radius::sharp; }

/// The small dark window a value reads in (new look): sized to its text, never narrower than @p minWidth.
void valueWell(NUIRenderer& renderer, const NUIPoint& centre, const std::string& text, float size, float minWidth) {
    if (!Skin::dark() || text.empty()) return;
    const float w = std::max(minWidth, renderer.measureText(text, size).width + 14.0f);
    Depth::bed(renderer, {std::round(centre.x - w * 0.5f), std::round(centre.y - 9.0f), w, 18.0f}, 5.0f, Depth::Cut::Slot);
}
std::vector<NUIRect>& pendingGlass() {
    static std::vector<NUIRect> wells; // UI thread only, like every draw call
    return wells;
}
} // namespace

void drawWell(NUIRenderer& renderer, const NUIRect& rect) {
    Depth::bed(renderer, rect, wellRadius(rect), emberColors().well, Depth::Cut::Slot);
    if (Skin::dark()) return; // a clean dark screen: no reflection over it
    Depth::glassReflection(renderer, rect, Depth::Radius::sharp);
    pendingGlass().push_back(rect);
}

void drawPendingGlass(NUIRenderer& renderer) {
    for (const NUIRect& r : pendingGlass())
        Depth::glassRim(renderer, r, Depth::Radius::sharp);
    pendingGlass().clear();
}

void discardPendingGlass() { pendingGlass().clear(); }

void drawEmberKnob(NUIRenderer& renderer, const NUIPoint& cell, KnobSize size, float value, const std::string& label,
                   const std::string& valueText, ControlState state, bool bipolar, bool bypassed) {
    const auto c = emberColors();
    const auto& theme = NUIThemeManager::getInstance().getCurrentTheme();
    const KnobGeometry g = knobGeometry(size);
    const bool lit = state == ControlState::Hover || state == ControlState::Drag;
    const bool disabled = state == ControlState::Disabled;
    const float v = std::clamp(value, 0.0f, 1.0f);
    const NUIPoint ctr(cell.x + g.cell * 0.5f, cell.y + g.disc * 0.5f);
    const float r = g.disc * 0.5f - g.track * 0.5f - 1.0f;
    const float angle = kKnobStart + v * kKnobSweep;

    drawArc(renderer, ctr, r, kKnobStart, kKnobStart + kKnobSweep, g.track, theme.meterBackground); // the sunk ring
    const NUIColor arc = (disabled || bypassed) ? c.inkOff : lit ? (panelAccent() ? c.travel.lightened(0.12f) : c.primaryHover) : c.travel;
    if (bipolar) {
        drawArc(renderer, ctr, r, kKnobStart + kKnobSweep * 0.5f, angle, g.track + 1.0f, arc);
        // Detent tick above the arc's top-centre.
        renderer.drawLine({ctr.x, ctr.y - r - g.track * 0.5f - 1.0f}, {ctr.x, ctr.y - r - g.track * 0.5f - 5.0f}, 1.0f,
                          c.inkMuted);
    } else {
        drawArc(renderer, ctr, r, kKnobStart, angle, g.track + 1.0f, arc);
    }

    const float rd = r - g.track * 0.5f - (size == KnobSize::Large ? 5.0f : 4.0f);
    // Design Spec, Knob (locked): a lit cap sitting in the sunk ring, lifting while it is turned.
    Depth::knobCap(renderer, ctr, rd, angle, state == ControlState::Drag, !disabled);

    const float labelSize = size == KnobSize::Small ? 10.0f : 11.0f;
    renderer.drawTextCentered(label, textRect(cell.x, cell.y + g.disc + 13.0f, g.cell, 14.0f), labelSize,
                              lit ? c.ink : c.inkSoft);
    if (state == ControlState::Drag) {
        const float w = std::max(g.cell, renderer.measureText(valueText, 12.0f).width + 16.0f);
        const NUIRect pill(ctr.x - w * 0.5f, cell.y + g.disc + 20.0f, w, 20.0f);
        renderer.fillRect(pill, c.selected);
        renderer.strokeRect(pill, 1.0f, c.primary);
        renderer.drawTextCentered(valueText, pill, 12.0f, c.ink);
    } else {
        valueWell(renderer, {ctr.x, cell.y + g.disc + 29.0f}, valueText, 12.0f, size == KnobSize::Small ? 40.0f : 52.0f);
        renderer.drawTextCentered(valueText, textRect(cell.x - 4.0f, cell.y + g.disc + 29.0f, g.cell + 8.0f, 16.0f),
                                  12.0f, disabled ? c.inkMuted : c.ink);
    }
}

namespace {
// Every segment switch drawn without its own indicator slides on one of these (polish pass): keyed by where it is
// drawn, advanced by the time since it was last drawn (capped, so an idle editor still starts a slide smoothly), and
// forgotten when it has not been drawn for a while. A window that moves gets a fresh key, so its thumbs snap once.
struct AutoSlide {
    NUISlidingIndicator indicator;
    std::chrono::steady_clock::time_point lastDrawn;
};
std::map<std::tuple<int, int, int, int>, AutoSlide>& autoSlides() {
    static std::map<std::tuple<int, int, int, int>, AutoSlide> slides;
    return slides;
}
std::chrono::steady_clock::time_point g_lastSlideMoving{};

float autoSlidePosition(const NUIRect& rect, int count, int selected) {
    using Clock = std::chrono::steady_clock;
    const auto now = Clock::now();
    auto& slides = autoSlides();
    for (auto it = slides.begin(); it != slides.end();)
        it = now - it->second.lastDrawn > std::chrono::seconds(5) ? slides.erase(it) : std::next(it);
    auto& slide = slides[{static_cast<int>(std::lround(rect.x)), static_cast<int>(std::lround(rect.y)),
                          static_cast<int>(std::lround(rect.width)), count}];
    const double dt = slide.indicator.isInitialized()
                          ? std::min(1.0 / 30.0, std::chrono::duration<double>(now - slide.lastDrawn).count())
                          : 0.0;
    slide.lastDrawn = now;
    slide.indicator.sync(static_cast<float>(selected), dt, NUISegmentedControl::kIndicatorSpeed);
    if (std::abs(slide.indicator.position() - static_cast<float>(selected)) > NUISlidingIndicator::kSettleEpsilon)
        g_lastSlideMoving = now;
    return slide.indicator.position();
}
} // namespace

bool segmentsSliding() {
    // A thumb was still on its way within the last few frames: every open editor window keeps drawing, so none is
    // left frozen part-way (one window reading the state never clears it for another).
    return std::chrono::steady_clock::now() - g_lastSlideMoving < std::chrono::milliseconds(60);
}

void drawSegmented(NUIRenderer& renderer, const NUIRect& rect, const std::string* labels, int count, int selected,
                   int hovered, bool bypassed, const SegmentGlyph& glyph, float position) {
    if (count <= 0) return;
    if (position < 0.0f && selected >= 0 && selected < count) position = autoSlidePosition(rect, count, selected);
    const auto c = emberColors();
    // Design Spec, Segment switch (locked): a sunk pill track with 3px of padding and no outline; the choice sits on
    // a lit thumb. Unchosen labels are muted; the chosen one and the one under the pointer are full ink. Hover is
    // quiet: no fill. The thumb slides: position (segment-index space, e.g. NUISlidingIndicator) when >= 0,
    // otherwise it snaps to selected.
    Depth::bed(renderer, rect, Depth::Radius::button(rect.height), Depth::Cut::Shallow);
    constexpr float kPad = 3.0f;
    const float cellW = rect.width / static_cast<float>(count);
    const float pos = position >= 0.0f ? std::clamp(position, 0.0f, static_cast<float>(count - 1)) : static_cast<float>(selected);
    const float pi0 = std::floor(pos);
    const int ti0 = std::min(count - 1, static_cast<int>(pi0));
    const int ti1 = std::min(count - 1, ti0 + 1);
    const float frac = pos - pi0;
    const bool drawThumb = selected >= 0 && selected < count;
    if (drawThumb) {
        const float tx0 = std::round(rect.x + cellW * static_cast<float>(ti0)) + kPad + (std::round(rect.x + cellW * static_cast<float>(ti1)) - std::round(rect.x + cellW * static_cast<float>(ti0))) * frac;
        const float thumbW = cellW - kPad * 2.0f;
        const NUIRect thumb(tx0, rect.y + kPad, thumbW, rect.height - kPad * 2.0f);
        Depth::ObjectLook look;
        look.base = bypassed ? c.control : c.raised;
        Depth::object(renderer, thumb, Depth::Radius::button(thumb.height), look);
    }
    for (int i = 0; i < count; ++i) {
        const float x0 = std::round(rect.x + cellW * static_cast<float>(i));
        const float x1 = std::round(rect.x + cellW * static_cast<float>(i + 1));
        const NUIRect cell(x0, rect.y, x1 - x0, rect.height);
        const bool on = i == selected;
        const bool hot = i == hovered;
        const NUIColor ink = (on || hot) ? c.ink : c.inkMuted;
        if (glyph) {
            glyph(renderer, i, cell.x + 10.0f, rect.y + rect.height * 0.5f, ink);
            // 11 px so "Saw Down" fits beside its mark instead of being cut short.
            renderer.drawTextCentered(labels[i], NUIRect(cell.x + 28.0f, cell.y, cell.width - 28.0f, cell.height), 11.0f,
                                      ink);
        } else {
            renderer.drawTextCentered(labels[i], cell, 12.0f, ink);
        }
    }
}

void drawToggleButton(NUIRenderer& renderer, const NUIRect& rect, const std::string& label, bool on, bool hovered,
                      bool bypassed) {
    const auto c = emberColors();
    if (Skin::dark()) { // the new look: a small switch and its name
        Depth::toggle(renderer, {rect.x + 1.0f, std::round(rect.y + rect.height * 0.5f - 5.5f), 20.0f, 11.0f}, on);
        drawCaps(renderer, label, rect.x + 27.0f, rect.y + rect.height * 0.5f, 11.0f, (on || hovered) && !bypassed ? c.ink : c.inkSoft);
        return;
    }
    // A key (Design Spec, Key toggle): flat at rest, sunk while engaged; never an outline.
    if (on)
        Depth::bed(renderer, rect, Depth::Radius::button(rect.height), Depth::Cut::Deep);
    else
        Depth::hoverFill(renderer, rect, Depth::Radius::button(rect.height), hovered ? c.raised : c.body); // the same shape as the sunk state
    const NUIRect mark(rect.x + 8.0f, rect.y + rect.height * 0.5f - 3.0f, 6.0f, 6.0f);
    if (on) renderer.fillRect(mark, bypassed ? c.inkOff : c.primary);
    else renderer.strokeRect(mark, 1.0f, c.inkMuted);
    drawCaps(renderer, label, rect.x + 20.0f, rect.y + rect.height * 0.5f, 11.0f, (on || hovered) ? c.ink : c.inkSoft);
}

void drawPushButton(NUIRenderer& renderer, const NUIRect& rect, const std::string& label, bool hovered) {
    const auto c = emberColors();
    // A soft pill in a dense row (Design Spec, Button): surfaceTertiary, lightening one step on hover, no edge.
    auto& tm = NUIThemeManager::getInstance();
    if (Skin::dark()) Depth::key(renderer, rect, 6.0f, hovered);
    else renderer.fillRoundedRect(rect, Depth::Radius::button(rect.height),
                             hovered ? tm.getColor("surfaceRaised") : tm.getColor("surfaceTertiary"));
    renderer.drawTextCentered(label, rect, 12.0f, hovered || Skin::dark() ? c.ink : c.inkSoft);
}

EmberSliderGeometry emberSliderGeometry(const NUIRect& rect, float labelWidth) {
    return {rect.x + labelWidth + 8.0f, rect.right() - 72.0f};
}

void drawEmberSlider(NUIRenderer& renderer, const NUIRect& rect, float labelWidth, const std::string& label,
                     float value, const std::string& valueText, ControlState state, bool bypassed, float origin) {
    const auto c = emberColors();
    const bool lit = state == ControlState::Hover || state == ControlState::Drag;
    const float v = std::clamp(value, 0.0f, 1.0f);
    const float cy = rect.y + rect.height * 0.5f;
    const EmberSliderGeometry g = emberSliderGeometry(rect, labelWidth);
    const float tx = g.x0 + (g.x1 - g.x0) * v;

    drawTextLeft(renderer, label, rect.x, cy, 11.0f, lit ? c.ink : c.inkSoft);
    // Design Spec, Slider (locked): a sunk slot, the travel in primary, the fader cap on its side.
    (void)tx;
    const bool live = !bypassed && state != ControlState::Disabled;
    Depth::sliderSlot(renderer, NUIRect(g.x0, cy - 3.0f, g.x1 - g.x0, 6.0f), v, origin, live, &c.travel);
    Depth::sliderCap(renderer, {g.x0 + (g.x1 - g.x0) * v, cy}, state == ControlState::Drag);
    if (state == ControlState::Drag) {
        const float w = renderer.measureText(valueText, 12.0f).width + 16.0f;
        const NUIRect pill(rect.right() - w, cy - 10.0f, w, 20.0f);
        renderer.fillRect(pill, c.selected);
        renderer.strokeRect(pill, 1.0f, c.primary);
        renderer.drawTextCentered(valueText, pill, 12.0f, c.ink);
    } else {
        if (Skin::dark()) {
            const float w = std::min(58.0f, std::max(48.0f, renderer.measureText(valueText, 12.0f).width + 12.0f));
            valueWell(renderer, {rect.right() - w * 0.5f, cy}, valueText, 12.0f, w);
            renderer.drawTextCentered(valueText, {rect.right() - w, cy - 9.0f, w, 18.0f}, 12.0f, c.ink);
        } else drawTextRight(renderer, valueText, rect.right(), cy, 12.0f, c.ink);
    }
}

float logFrequencyX(float hz, float x, float width, float lo, float hi) {
    return x + width * std::log(hz / lo) / std::log(hi / lo);
}

void drawFrequencyGrid(NUIRenderer& renderer, const NUIRect& plot) {
    const auto c = emberColors();
    static const float kLines[] = {20,   30,   40,   50,   60,   70,   80,   90,    100,   200,   300,  400,  500,
                                   600,  700,  800,  900,  1000, 2000, 3000, 4000,  5000,  6000,  7000, 8000, 9000,
                                   10000, 20000};
    for (float f : kLines) {
        const bool major = f == 100.0f || f == 1000.0f || f == 10000.0f;
        const float x = std::round(logFrequencyX(f, plot.x, plot.width));
        renderer.fillRect(NUIRect(x, plot.y + 1.0f, 1.0f, plot.height - 2.0f), major ? c.gridMajor : c.gridMinor);
    }
    struct Label { float hz; const char* text; };
    static const Label kLabels[] = {{20, "20"}, {100, "100"}, {1000, "1k"}, {10000, "10k"}, {20000, "20k"}};
    for (size_t i = 0; i < 5; ++i) {
        const float x = std::clamp(logFrequencyX(kLabels[i].hz, plot.x, plot.width), plot.x + 4.0f, plot.right() - 4.0f);
        const float y = plot.bottom() - 8.0f;
        if (i == 0) drawTextLeft(renderer, kLabels[i].text, x, y, 9.0f, c.inkMuted);
        else if (i == 4) drawTextRight(renderer, kLabels[i].text, x, y, 9.0f, c.inkMuted);
        else {
            const float w = renderer.measureText(kLabels[i].text, 9.0f).width;
            drawTextLeft(renderer, kLabels[i].text, x - w * 0.5f, y, 9.0f, c.inkMuted);
        }
    }
}

void drawVerticalMeter(NUIRenderer& renderer, const NUIRect& rect, float db, MeterKind kind, bool bypassed) {
    const auto c = emberColors();
    drawWell(renderer, rect);
    const float inner = rect.height - 2.0f;
    if (kind == MeterKind::Level) {
        constexpr float kLo = -48.0f;
        const float f = std::clamp((db - kLo) / -kLo, 0.0f, 1.0f);
        const float bottom = rect.bottom() - 1.0f;
        const float top = bottom - inner * f;
        const float warnY = bottom - inner * ((-6.0f - kLo) / -kLo);
        const float bodyTop = std::max(top, warnY);
        renderer.fillRect(NUIRect(rect.x + 1.0f, bodyTop, rect.width - 2.0f, bottom - bodyTop),
                          bypassed ? c.inkOff : c.meter);
        if (top < warnY)
            renderer.fillRect(NUIRect(rect.x + 1.0f, top, rect.width - 2.0f, warnY - top), bypassed ? c.inkOff : c.warn);
        renderer.fillRect(NUIRect(rect.x + 1.0f, top - 2.0f, rect.width - 2.0f, 2.0f), c.ink);
    } else {
        const float f = std::clamp(-db / 24.0f, 0.0f, 1.0f);
        renderer.fillRect(NUIRect(rect.x + 1.0f, rect.y + 1.0f, rect.width - 2.0f, inner * f),
                          bypassed ? c.inkOff : c.warn);
    }
}

} // namespace EditorKit
} // namespace AestraUI
