// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Models/PatternManager.h"
#include "../AestraUI/Widgets/DrawnMarks.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "NUIDoubleClick.h"
#include "UnitRowLook.h"
#include "ArsenalResponsive.h"
#include "NUIDepth.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {

/**
 * @brief The Arsenal's pattern scenes (V81-AR1, FD-27 point 1): every MIDI pattern is a chip, one click plays
 * it, and "+" makes the next one.
 *
 * Placement is pure (`place`): chips keep their widths, the active one is kept in view when they overflow, and
 * the wheel scrolls the rest. The panel only owns an instance, feeds it the pattern list and forwards the
 * pointer, so the panel file stays out of this rule.
 */
class ArsenalSceneStrip {
    static constexpr float tileRadius = AestraUI::buttonRadius(32.0f); // the button corner at kHeight
public:
    static constexpr float kHeight = 32.0f;  ///< every control in the bar: cards, "+", swing, button, Fit | Scroll (owner, 22 Dec 2026)
    static constexpr float kCardW = 132.0f;
    static constexpr float kGap = 8.0f;
    static constexpr float kAddW = 32.0f;
    static constexpr float kSwingW = 132.0f; ///< bounded 0–100% swing slider, one scene card wide
    static constexpr float kPlaceW = 156.0f; ///< the "Place in timeline" button at the right end
    static constexpr float kRightW = kSwingW + kGap + kPlaceW; ///< the right end at full width; it gives way as the strip narrows (ArsenalResponsive.h)
    /// The right end's width for a strip this wide.
    static float rightWidth(float stripWidth) { return ArsenalResponsive::rightFor(stripWidth, kAddW + kGap).width; }
    static constexpr size_t kThumbBars = 16;

    struct Scene {
        uint64_t id{0};
        std::string name;
        std::vector<float> thumb; ///< kThumbBars bars, 0..1: how busy each sixteenth of the pattern is
    };
    struct Placed {
        size_t index{0};
        float x{0.0f}; ///< relative to the strip's left edge
        float w{0.0f};
    };
    struct Hit {
        enum class Kind { None, Scene, Add, Swing, Place } kind{Kind::None};
        uint64_t id{0};
    };
    Hit m_hover{};
    bool m_hoverDirty{false};
    void updateHover(const Hit& h) {
        if (h.kind != m_hover.kind || h.id != m_hover.id) { m_hover = h; m_hoverDirty = true; }
    }
    /// What a pointer event asks the panel to do (the strip changes swing itself).
    struct Action {
        enum class Kind { None, Select, PatternAdded, SwingEdited, PlaceInTimeline, Menu } kind{Kind::None};
        uint64_t id{0};
        AestraUI::NUIPoint at{};
        AestraUI::NUIModifiers modifiers{AestraUI::NUIModifiers::None};
        float newSwing{0.0f};
        float oldSwing{0.0f};
        std::vector<std::pair<uint64_t, std::optional<float>>> oldUnitSwing;
        bool swingCommit{false}; ///< Menu: where the right-click landed
    };

    /// Every scene card is the same width, so a row of scenes reads as a row of cards, whatever they are called.
    static float chipWidth(const std::string&) { return kCardW; }

    /// How busy each sixteenth of a pattern is: note starts per bucket, scaled so the busiest bucket is full height.
    static std::vector<float> thumbnail(const std::vector<Audio::MidiNote>& notes, double lengthBeats) {
        std::vector<float> bars(kThumbBars, 0.0f);
        if (lengthBeats <= 0.0) return bars;
        for (const auto& n : notes) {
            const size_t b = std::min(kThumbBars - 1, static_cast<size_t>(std::max(0.0, n.startBeat) / lengthBeats * kThumbBars));
            bars[b] += 1.0f;
        }
        const float most = *std::max_element(bars.begin(), bars.end());
        if (most > 0.0f) for (auto& v : bars) if (v > 0.0f) v = std::max(0.2f, v / most);
        return bars;
    }

    /// Chip positions along the strip, scrolled by `offset` (clamped into `outOffset`), the active chip in view.
    static std::vector<Placed> place(const std::vector<float>& widths, int activeIndex, float availW, float offset,
                                     bool followActive, float& outOffset) {
        std::vector<Placed> out;
        float x = 0.0f;
        for (size_t i = 0; i < widths.size(); ++i) {
            out.push_back({i, x, widths[i]});
            x += widths[i] + kGap;
        }
        const float total = std::max(0.0f, x - kGap);
        const float viewW = std::max(0.0f, availW - kAddW - kGap);
        const float maxOff = std::max(0.0f, total - viewW);
        if (followActive && activeIndex >= 0 && activeIndex < static_cast<int>(out.size())) {
            const auto& a = out[static_cast<size_t>(activeIndex)];
            if (a.x < offset) offset = a.x;
            if (a.x + a.w > offset + viewW) offset = a.x + a.w - viewW;
        }
        outOffset = std::clamp(offset, 0.0f, maxOff);
        for (auto& p : out) p.x -= outOffset;
        return out;
    }

    /// "Pattern N" that no existing scene already uses.
    static std::string nextName(const std::vector<Scene>& scenes) {
        for (size_t n = scenes.size() + 1;; ++n) {
            const std::string name = "Pattern " + std::to_string(n);
            if (std::none_of(scenes.begin(), scenes.end(), [&](const Scene& s) { return s.name == name; })) return name;
        }
    }

    /// Every unit is born with its own pattern ("Kick Pattern"). Until it holds notes or sits in the timeline it
    /// is plumbing, not an idea, so the strip leaves it out (FD-27: patterns are the person's scenes). A kit of eight
    /// sounds would otherwise bring eight empty cards. Templated on the track manager to keep this header light.
    template <class TrackManagerT>
    static std::vector<uint64_t> quietDefaults(const TrackManagerT& tm) {
        std::vector<uint64_t> placed, quiet;
        tm.getPlaylistModel().withLanes([&](const auto& lanes) {
            for (const auto& lane : lanes)
                for (const auto& c : lane.clips) placed.push_back(c.patternId.value);
            return 0;
        });
        const auto& units = tm.getUnitManager();
        for (const auto id : units.getAllUnitIDs()) {
            const auto* u = units.getUnit(id);
            if (!u || !u->defaultPatternId.isValid()) continue;
            const auto* p = tm.getPatternManager().getPattern(u->defaultPatternId);
            if (!p || !p->isMidi() || !std::get<Audio::MidiPayload>(p->payload).notes.empty()) continue;
            if (std::find(placed.begin(), placed.end(), p->id.value) == placed.end()) quiet.push_back(p->id.value);
        }
        return quiet;
    }

    /// Re-read the patterns (cheap; called per frame so renames, adds and deletes in the browser just show up).
    /// @p hidden: patterns to leave out (see quietDefaults); the active pattern always shows.
    void refresh(const Audio::PatternManager& pm, uint64_t activeId, const AestraUI::NUIRect& rect, const std::vector<uint64_t>& hidden = {}) {
        m_rect = rect;
        m_scenes.clear();
        for (const auto& p : pm.getAllPatterns()) {
            if (p && p->isMidi() && p->id.value != activeId && std::find(hidden.begin(), hidden.end(), p->id.value) != hidden.end()) continue;
            if (p && p->isMidi()) m_scenes.push_back({p->id.value, p->name.empty() ? "Pattern" : p->name, thumbnail(std::get<Audio::MidiPayload>(p->payload).notes, p->lengthBeats)});
        }
        std::sort(m_scenes.begin(), m_scenes.end(), [](const Scene& a, const Scene& b) { return a.id < b.id; });
        std::vector<float> widths;
        int active = -1;
        for (size_t i = 0; i < m_scenes.size(); ++i) {
            widths.push_back(chipWidth(m_scenes[i].name));
            if (m_scenes[i].id == activeId) active = static_cast<int>(i);
        }
        m_followActive = m_followActive || activeId != m_lastActive;
        m_lastActive = activeId;
        m_placed = place(widths, active, rect.width - rightWidth(rect.width) - kGap, m_offset, m_followActive, m_offset);
        const auto* ap = pm.getPattern(Audio::PatternID{activeId});
        m_swingMixed = false;
        m_swing = ap ? ap->swing : 0.0f;
        if (ap && !m_swingTargets.empty()) {
            bool first = true;
            float firstValue = 0.0f;
            for (const uint64_t unitId : m_swingTargets) {
                const float value = ap->swingForUnit(unitId);
                if (first) { firstValue = value; first = false; }
                else if (std::abs(value - firstValue) > 0.001f) m_swingMixed = true;
            }
            if (!first) m_swing = firstValue;
        }
        m_followActive = false;
        m_activeId = activeId;
    }

    const std::vector<Scene>& scenes() const { return m_scenes; }
    void setSelectedPatterns(const std::vector<uint64_t>& ids) { m_selectedPatterns = ids; }
    void setSwingTargets(const std::vector<uint64_t>& ids) { m_swingTargets = ids; }
    const std::vector<Placed>& placed() const { return m_placed; }
    /// The "+" slot follows the last card (the mock), and stops at the swing zone when the cards run out of room.
    AestraUI::NUIRect addRect() const {
        const float limit = m_rect.right() - rightWidth(m_rect.width) - kGap - kAddW;
        const float after = m_placed.empty() ? m_rect.x : m_rect.x + m_placed.back().x + m_placed.back().w + kGap;
        return {std::min(limit, after), m_rect.y, kAddW, m_rect.height};
    }
    /// The right end of the strip (owner pick B, 21 Nov): a labelled swing slider, a divider, and ONE primary button, all
    /// one height and level on the strip's centre line. Pure geometry, so ArsenalSceneStripTest checks it headless.
    struct HeaderLayout {
        AestraUI::NUIRect label;   ///< the word "Swing"
        AestraUI::NUIRect track;   ///< the slider: drag anywhere on it, as before
        AestraUI::NUIRect divider; ///< a 1 px rule between the swing group and the button
        AestraUI::NUIRect place;   ///< "Place in timeline"
    };
    static constexpr float kControlH = kHeight; ///< the slider and the button
    static constexpr float kLabelW = 40.0f;
    static constexpr float kLabelGap = 6.0f;
    static HeaderLayout headerLayout(const AestraUI::NUIRect& strip) {
        const auto r = ArsenalResponsive::rightFor(strip.width, kAddW + kGap);
        const float y = strip.y + (strip.height - kControlH) * 0.5f;
        HeaderLayout l;
        l.place = {strip.right() - r.placeWidth(), y, r.placeWidth(), kControlH};
        float x = l.place.x;
        if (r.swing) {
            if (r.divider) {
                l.divider = {x - kGap - 1.0f, y + 5.0f, 1.0f, kControlH - 10.0f};
                x = l.divider.x - kGap;
            } else {
                x -= kGap;
            }
            l.track = {x - ArsenalResponsive::kTrackW, y, ArsenalResponsive::kTrackW, kControlH};
            if (r.label) l.label = {l.track.x - kLabelGap - kLabelW, y, kLabelW, kControlH};
        }
        return l;
    }
    AestraUI::NUIRect swingRect() const {
        const auto l = headerLayout(m_rect);
        if (l.track.width <= 0.0f) return {};
        const float left = l.label.width > 0.0f ? l.label.x : l.track.x;
        return {left, l.track.y, l.track.right() - left, kControlH};
    }
    AestraUI::NUIRect swingTrackRect() const { return headerLayout(m_rect).track; }
    AestraUI::NUIRect placeRect() const { return headerLayout(m_rect).place; }
    float swing() const { return m_swing; }
    /// How much swing, 0 to 100% (100% = every odd sixteenth half a step late), as the mock shows it.
    static int swingPercent(float swing) { return static_cast<int>(std::lround(std::clamp(swing, 0.0f, 1.0f) * 100.0f)); }
    /// Where a scene's chip is right now (the inline rename sits exactly on it); empty when it is scrolled out.
    AestraUI::NUIRect chipRectOf(uint64_t id) const {
        for (const auto& p : m_placed) if (m_scenes[p.index].id == id) return chipRect(p);
        return {};
    }
    AestraUI::NUIRect chipRect(const Placed& p) const { return {m_rect.x + p.x, m_rect.y, p.w, m_rect.height}; }
    void scrollBy(float dx) { m_offset += dx; m_followActive = false; }

    /// True once after the hovered piece changed, so the panel repaints for it (a move over a chip changes no data).
    bool takeHoverDirty() { const bool d = m_hoverDirty; m_hoverDirty = false; return d; }

    Hit hitTest(const AestraUI::NUIPoint& pt) const {
        if (!m_rect.contains(pt)) return {};
        if (placeRect().contains(pt)) return {Hit::Kind::Place, 0};
        if (swingTrackRect().contains(pt)) return {Hit::Kind::Swing, 0}; // the label is not a control
        if (addRect().contains(pt)) return {Hit::Kind::Add, 0};
        if (pt.x >= addRect().x - kGap) return {};
        for (const auto& p : m_placed) {
            if (chipRect(p).contains(pt)) return {Hit::Kind::Scene, m_scenes[p.index].id};
        }
        return {};
    }

    /// A name that fits its card, cut with an ellipsis instead of mid-letter.
    static std::string fitName(AestraUI::NUIRenderer& renderer, std::string name, float font, float room) {
        if (renderer.measureText(name, font).width <= room) return name;
        while (name.size() > 1 && renderer.measureText(name + "\xE2\x80\xA6", font).width > room) name.pop_back();
        return name + "\xE2\x80\xA6";
    }

    void draw(AestraUI::NUIRenderer& renderer) const {
        if (m_rect.width <= 0.0f) return;
        auto& theme = AestraUI::NUIThemeManager::getInstance();
        const auto& tp = theme.getCurrentTheme();
        const AestraUI::NUIRect view{m_rect.x, m_rect.y, std::max(0.0f, addRect().x - kGap - m_rect.x), m_rect.height};
        renderer.setClipRect(view);
        for (const auto& p : m_placed) {
            const auto r = chipRect(p);
            const auto& scene = m_scenes[p.index];
            const bool selected = std::find(m_selectedPatterns.begin(), m_selectedPatterns.end(), scene.id) != m_selectedPatterns.end();
            const bool hovered = !selected && m_hover.kind == Hit::Kind::Scene && m_hover.id == scene.id; // the unit rows' hover: raised fill, faint accent line
            const bool open = AestraUI::Skin::dark() && scene.id == m_activeId; // raised is open: also when the Patterns list opened it
            const auto look = AestraUI::UnitRowLook::sceneTile(theme.getCurrentTheme(), selected || open, hovered); // selected = the lit primary, ink label
            if (AestraUI::Skin::dark()) {
                if (selected || open) AestraUI::Depth::key(renderer, r, 7.0f);
                else AestraUI::Depth::bed(renderer, r, 7.0f);
            } else {
            renderer.fillRoundedRect(r, tileRadius, look.fill);
            renderer.strokeRoundedRect(r, tileRadius, 1.0f, look.edge);
            }
            renderer.setClipRect(AestraUI::intersectRects(view, r));
            renderer.drawText(fitName(renderer, scene.name, tp.fontSizeXS + 1.0f, r.width - 24.0f), {r.x + 12.0f, r.y + 4.0f}, tp.fontSizeXS + 1.0f, look.label);
            const float tw = r.width - 24.0f, bw = tw / static_cast<float>(kThumbBars), maxH = 6.0f;
            for (size_t i = 0; i < scene.thumb.size(); ++i) {
                const float h = scene.thumb[i] > 0.0f ? std::max(1.0f, maxH * scene.thumb[i]) : 1.0f;
                renderer.fillRect({r.x + 12.0f + static_cast<float>(i) * bw, r.bottom() - 6.0f - h, std::max(1.0f, bw - 1.0f), h},
                                  scene.thumb[i] > 0.0f ? look.thumbOn : look.thumbOff.withAlpha(0.6f));
            }
            renderer.setClipRect(view);
        }
        renderer.clearClipRect();
        const auto add = addRect();
        const bool addHot = m_hover.kind == Hit::Kind::Add;
        if (AestraUI::Skin::dark()) AestraUI::Depth::key(renderer, add, 6.0f, addHot);
        else renderer.fillRoundedRect(add, tileRadius, theme.getColor(addHot ? "surfaceRaised" : "surfaceTertiary"));
        // A drawn plus, so both arms are the same length and weight and sit dead centre (a font "+" sat off-centre and thin).
        const AestraUI::NUIColor plus = theme.getColor(addHot ? "textPrimary" : "textSecondary").withAlpha(0.9f);
        const float cx = add.x + add.width * 0.5f, cy = add.y + add.height * 0.5f, arm = 5.0f;
        if (AestraUI::Skin::dark()) {
            AestraUI::Marks::plus(renderer, cx, cy, plus);
        } else {
            renderer.drawLine({cx - arm, cy}, {cx + arm, cy}, 1.5f, plus);
            renderer.drawLine({cx, cy - arm}, {cx, cy + arm}, 1.5f, plus);
        }
        const auto lay = headerLayout(m_rect);
        const auto& track = lay.track;
        const float font = tp.fontSizeXS + 1.0f;
        const auto lineTop = [&](const AestraUI::NUIRect& r) { return r.y + (r.height - renderer.getFontMetrics(font).lineHeight) * 0.5f; };
        // The label, level with the slider and the button.
        if (lay.label.width > 0.0f) renderer.drawText("Swing", {lay.label.x, lineTop(lay.label)}, font, theme.getColor("textSecondary"));
        if (track.width > 0.0f) { // the slider is the first control to go when there is no room (ArsenalResponsive.h)
        // The slider: the same sunk bed as Fit | Scroll, its fill a thumb in the selection colour, the value centred over both.
        AestraUI::Depth::bed(renderer, track, AestraUI::buttonRadius(track.height), AestraUI::Depth::Cut::Shallow);
        constexpr float inset = 3.0f; // the pill inset (TransportPillLook / the switcher's pad)
        const float full = std::max(0.0f, track.width - inset * 2.0f);
        const float fillW = full * std::clamp(m_swing, 0.0f, 1.0f);
        if (fillW > 0.0f) {
            const AestraUI::NUIRect fill(track.x + inset, track.y + inset, std::max(track.height - inset * 2.0f, fillW), track.height - inset * 2.0f);
            renderer.setClipRect(AestraUI::intersectRects(track, {fill.x, fill.y, std::min(fillW, full), fill.height}));
            renderer.fillRoundedRect(fill, AestraUI::buttonRadius(fill.height), theme.getColor(m_hover.kind == Hit::Kind::Swing || m_swingDrag ? "hoverSelected" : "selected"));
            renderer.clearClipRect();
        } else if (m_hover.kind == Hit::Kind::Swing) {
            renderer.fillRoundedRect({track.x + inset, track.y + inset, track.width - inset * 2.0f, track.height - inset * 2.0f}, AestraUI::buttonRadius(track.height - inset * 2.0f), theme.getColor("surfaceTertiary"));
        }
        const bool onFill = fillW > track.width * 0.5f - inset;
        renderer.drawTextCentered(m_swingMixed ? "MIX" : (std::to_string(swingPercent(m_swing)) + "%"), track, font,
                                  theme.getColor(onFill ? "selectedText" : "textPrimary"));
        }
        if (lay.divider.width > 0.0f) renderer.fillRect(lay.divider, theme.getColor("borderSubtle"));
        // The one primary button: the accent itself. `selected` is only a pale wash in most themes, and it looked disabled there.
        const auto& pl = lay.place;
        const bool placeHot = m_hover.kind == Hit::Kind::Place;
        if (AestraUI::Skin::dark()) {
            AestraUI::Depth::ObjectLook look;
            look.base = theme.getColor(placeHot ? "primaryHover" : "primary");
            AestraUI::Depth::object(renderer, pl, 7.0f, look);
        } else
        renderer.fillRoundedRect(pl, AestraUI::buttonRadius(pl.height), theme.getColor(placeHot ? "primaryHover" : "primary"));
        const auto buttonText = theme.getColor("textOnPrimary");
        const auto mode = ArsenalResponsive::rightFor(m_rect.width, kAddW + kGap).place;
        const char* word = mode == ArsenalResponsive::PlaceLabel::Full ? "Place in timeline" : mode == ArsenalResponsive::PlaceLabel::Short ? "Place" : "";
        const float arrowW = 11.0f, arrowGap = *word ? 8.0f : 0.0f;
        const float labelW = *word ? renderer.measureText(word, font).width : 0.0f;
        const float startX = pl.x + (pl.width - (labelW + arrowGap + arrowW)) * 0.5f, midY = pl.y + pl.height * 0.5f;
        if (*word) renderer.drawText(word, {startX, lineTop(pl)}, font, buttonText);
        // The board's trailing arrow: it sends the pattern on to the timeline.
        const float ax = startX + labelW + arrowGap;
        renderer.drawLine({ax, midY}, {ax + arrowW, midY}, 1.5f, buttonText);
        renderer.drawLine({ax + arrowW - 4.0f, midY - 4.0f}, {ax + arrowW, midY}, 1.5f, buttonText);
        renderer.drawLine({ax + arrowW - 4.0f, midY + 4.0f}, {ax + arrowW, midY}, 1.5f, buttonText);
    }

    /// Pointer routing for the strip: chips select, "+" makes the next pattern, the swing zone drags, the wheel scrolls.
    /// Returns true when the strip took the event.
    bool onMouse(const AestraUI::NUIMouseEvent& e, Audio::PatternManager& pm, uint64_t activeId, Action& out) {
        const bool left = e.button == AestraUI::NUIMouseButton::Left;
        updateHover(m_rect.contains(e.position) ? hitTest(e.position) : Hit{});
        if (m_swingDrag) {
            setSwing(pm, activeId, e.position.x);
            out = {Action::Kind::SwingEdited, activeId};
            out.newSwing = m_swing;
            out.oldSwing = m_dragOldSwing;
            out.oldUnitSwing = m_dragOldUnitSwing;
            if (!e.pressed && left) {
                m_swingDrag = false;
                out.swingCommit = true;
            }
            return true;
        }
        if (!m_rect.contains(e.position)) return false;
        if (std::abs(e.wheelDelta) > 0.001f) { scrollBy(-e.wheelDelta * 40.0f); return true; }
        if (e.pressed && e.button == AestraUI::NUIMouseButton::Right) { // a chip's menu (V82-AR1, FD-52)
            if (const Hit h = hitTest(e.position); h.kind == Hit::Kind::Scene) {
                out = {Action::Kind::Menu, h.id, e.position};
                out.modifiers = e.modifiers;
            }
            return true;
        }
        if (!e.pressed || !left) return true;
        const Hit hit = hitTest(e.position);
        if (hit.kind == Hit::Kind::Scene) {
            out = {Action::Kind::Select, hit.id};
            out.modifiers = e.modifiers;
        }
        if (hit.kind == Hit::Kind::Add) out = {Action::Kind::PatternAdded, pm.createMidiPattern(nextName(m_scenes), 8.0, {}).value};
        if (hit.kind == Hit::Kind::Place) out = {Action::Kind::PlaceInTimeline, activeId};
        if (hit.kind == Hit::Kind::Swing) {
            captureSwingState(pm, activeId);
            if (m_swingClickTracker.registerPress() || e.doubleClick) {
                setSwingValue(pm, activeId, 0.0f);
                out = {Action::Kind::SwingEdited, activeId};
                out.newSwing = 0.0f;
                out.oldSwing = m_dragOldSwing;
                out.oldUnitSwing = m_dragOldUnitSwing;
                out.swingCommit = true;
            } else {
                m_swingDrag = true;
                setSwing(pm, activeId, e.position.x);
                out = {Action::Kind::SwingEdited, activeId};
                out.newSwing = m_swing;
                out.oldSwing = m_dragOldSwing;
                out.oldUnitSwing = m_dragOldUnitSwing;
            }
        }
        return true;
    }

private:
    AestraUI::NUIRect m_rect{};
    std::vector<Scene> m_scenes;
    std::vector<Placed> m_placed;
    std::vector<uint64_t> m_selectedPatterns;
    std::vector<uint64_t> m_swingTargets;
    float m_dragOldSwing{0.0f};
    std::vector<std::pair<uint64_t, std::optional<float>>> m_dragOldUnitSwing;
    bool m_swingMixed{false};

    void captureSwingState(Audio::PatternManager& pm, uint64_t id) {
        m_dragOldSwing = 0.0f;
        m_dragOldUnitSwing.clear();
        if (const auto* pattern = pm.getPattern(Audio::PatternID{id})) {
            m_dragOldSwing = pattern->swing;
            m_dragOldUnitSwing.reserve(m_swingTargets.size());
            for (const uint64_t unitId : m_swingTargets)
                m_dragOldUnitSwing.emplace_back(unitId, pattern->unitSwingOverride(unitId));
        }
    }

    void setSwingValue(Audio::PatternManager& pm, uint64_t id, float value) {
        m_swing = std::round(std::clamp(value, 0.0f, 1.0f) * 100.0f) / 100.0f;
        pm.applyPatch(Audio::PatternID{id}, [this](Audio::PatternSource& p) {
            if (m_swingTargets.empty()) p.swing = m_swing;
            else for (const uint64_t unitId : m_swingTargets) p.setUnitSwing(unitId, m_swing);
        });
        m_swingMixed = false;
    }

    void setSwing(Audio::PatternManager& pm, uint64_t id, float x) {
        const auto r = swingTrackRect();
        if (r.width <= 0.0f) return; // the slider is hidden (the strip narrowed mid-drag): keep the last value
        setSwingValue(pm, id, (x - r.x) / r.width);
    }

    bool m_swingDrag{false};
    AestraUI::NUIDoubleClickTracker m_swingClickTracker;
    float m_swing{0.0f};
    uint64_t m_activeId{0};
    uint64_t m_lastActive{0};
    float m_offset{0.0f};
    bool m_followActive{true};
};

} // namespace Aestra
