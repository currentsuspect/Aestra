// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraVerbEditor.h"

#include "NUIRenderer.h"
#include "Plugin/AestraVerb.h"
#include "PluginEditorKit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace AestraUI {

namespace {
using Verb = Aestra::Audio::Plugins::AestraVerb;

constexpr float kDragRangePx = 160.0f;
constexpr float kFreezeW = 96.0f;

/// Pre Sync's step as the DSP reads it (round(v * 6)): a stray automation value such as 0.02 is Off everywhere.
bool preSynced(const Aestra::Audio::IPluginInstance& p) {
    return std::lround(p.getParameter(Verb::kPredelaySync) * (Verb::kPredelaySyncCount - 1)) > 0;
}

const std::vector<std::string>& modeLabels() {
    static const std::vector<std::string> labels = {"Room",    "Hall",        "Plate",    "Cathedral",   "Chamber",
                                                    "Bright Hall", "Ambience", "Scoring", "Smooth Plate"};
    return labels;
}
} // namespace

AestraVerbEditor::AestraVerbEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance)
    : m_instance(std::move(instance)) {
    setId("AestraVerbEditor");
    setPanelTitle("Verb");
    setTwoRowHeader(true);
    setSize(kWinW, kWinH);
    setEnforceParentBounds(true);

    m_mode.param = Verb::kMode;
    m_mode.labels = modeLabels();
    m_preSync.param = Verb::kPredelaySync;
    m_preSync.labels = {"Off", "1/16", "1/8", "1/4", "1/2", "1 bar", "2 bars"};
    m_preSync.showDisplay = true; // "1/4 (500ms)": the real time at the tempo, flagged when capped
    m_modChar.param = Verb::kModCharacter;
    m_modChar.labels = {"Random", "Chorus", "Chaotic"};
    m_mix.param = Verb::kMix;
    m_mix.label = "Mix";
    m_mix.labelWidth = 40.0f;
    layoutControls();
}

void AestraVerbEditor::layoutControls() {
    const auto b = getBounds();
    const float ox = b.x, oy = b.y + headerHeight();
    m_mode.rect = NUIRect(ox + 12.0f, oy + 12.0f, 180.0f, 24.0f);
    m_freeze = NUIRect(ox + kWinW - 12.0f - kFreezeW, oy + 12.0f, kFreezeW, 24.0f);
    m_well = NUIRect(ox + 12.0f, oy + 44.0f, 736.0f, 140.0f);

    using K = EditorKit::EmberKnobBoard;
    constexpr auto kMedium = EditorKit::KnobSize::Medium;
    constexpr auto kLarge = EditorKit::KnobSize::Large;
    m_space.clear();
    m_space.layoutRow({ox + 12.0f, oy + 196.0f}, 736.0f,
                      {K::Group{"Space", {{Verb::kDecay, "Decay", kLarge}, {Verb::kSize, "Size"},
                                          {Verb::kPredelayMs, "Predelay"}, {Verb::kWidth, "Width"}}},
                       K::Group{"Tone", {{Verb::kDamping, "Damping"}, {Verb::kDiffusion, "Diffusion"},
                                         {Verb::kLowCut, "Low Cut"}, {Verb::kHighCut, "High Cut"}}}});
    m_motion.clear();
    m_motion.layoutRow({ox + 12.0f, oy + 322.0f}, 300.0f,
                       {K::Group{"Motion", {{Verb::kModRate, "Mod Rate", kMedium}, {Verb::kModDepth, "Mod Depth"}}},
                        K::Group{"Early", {{Verb::kAttack, "Attack"}, {Verb::kShape, "Shape"}}}});
    m_timingHeader = NUIRect(ox + 332.0f, oy + 322.0f, 416.0f, 12.0f);
    m_preSync.rect = NUIRect(ox + 400.0f, oy + 342.0f, 200.0f, 24.0f);
    m_modChar.rect = NUIRect(ox + 400.0f, oy + 378.0f, 228.0f, 24.0f);
    m_mix.rect = NUIRect(ox + 12.0f, oy + 432.0f, 736.0f, 24.0f);
}

AestraVerbEditor::DecayView AestraVerbEditor::decayView() const {
    DecayView v;
    if (!m_instance) return v;
    // The Decay knob's own string is the truth (mid-band T60 with the mode's scalar, AestraVerb.h).
    v.t60Seconds = std::strtof(m_instance->getParameterDisplay(Verb::kDecay).c_str(), nullptr);
    const int sync = std::clamp(
        static_cast<int>(std::lround(m_instance->getParameter(Verb::kPredelaySync) * (Verb::kPredelaySyncCount - 1))),
        0, Verb::kPredelaySyncCount - 1);
    if (sync > 0) {
        float bpm = 120.0f;
        if (auto verb = std::dynamic_pointer_cast<Verb>(m_instance)) bpm = std::clamp(verb->getBPM(), 20.0f, 999.0f);
        const float beats = static_cast<float>(1 << (sync - 1)) / 4.0f;
        v.predelayMs = std::min(Verb::kMaxPredelayMs, 60.0f / bpm * beats * 1000.0f);
    } else {
        v.predelayMs = std::floor(m_instance->getParameter(Verb::kPredelayMs) * Verb::kMaxPredelayMs);
    }
    v.frozen = m_instance->getParameter(Verb::kFreeze) > 0.5f;
    return v;
}

void AestraVerbEditor::onUpdate(double deltaTime) {
    AestraPanelWindow::onUpdate(deltaTime);
    m_repaintTimer += deltaTime;
    if (m_repaintTimer < 1.0 / 20.0) return; // Pre Sync follows the tempo, which can move under the editor
    m_repaintTimer = 0.0;
    repaint();
}

void AestraVerbEditor::drawDecay(NUIRenderer& renderer, bool bypassed) {
    const auto c = EditorKit::emberColors();
    const NUIRect& w = m_well;
    EditorKit::drawWell(renderer, w);

    const DecayView dv = decayView();
    const float t60 = std::max(0.05f, dv.t60Seconds);
    const float pd = dv.predelayMs / 1000.0f;
    const float win = std::max(1.0f, (pd + t60) * 1.15f);
    const float gx0 = w.x + 28.0f, gw = w.width - 40.0f, gy0 = w.y + 10.0f, gh = w.height - 30.0f;
    auto tx = [&](float t) { return gx0 + t / win * gw; };
    auto ty = [&](float db) { return gy0 + (-db / 60.0f) * gh; };

    // Time grid, then the level grid (0, -20, -40, -60 dB).
    const float step = win > 8.0f ? 2.0f : win > 3.0f ? 1.0f : 0.5f;
    for (float t = step; t < win; t += step) {
        const float xx = std::round(tx(t));
        renderer.fillRect(NUIRect(xx, gy0, 1.0f, gh), c.gridMinor);
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%g s", static_cast<double>(t));
        const float tw = renderer.measureText(buf, 9.0f).width;
        EditorKit::drawTextLeft(renderer, buf, xx - tw * 0.5f, w.bottom() - 9.0f, 9.0f, c.inkMuted);
    }
    for (int db : {0, -20, -40, -60}) {
        const float yy = std::round(ty(static_cast<float>(db)));
        renderer.fillRect(NUIRect(gx0, yy, gw, 1.0f), db == -60 ? c.border : c.gridMinor);
        EditorKit::drawTextRight(renderer, std::to_string(db), w.x + 22.0f, yy, 9.0f, c.inkMuted);
    }

    // Predelay: a flat gap along the floor.
    const float p0 = tx(pd);
    if (dv.predelayMs > 0.0f) {
        renderer.fillRect(NUIRect(gx0, gy0 + gh - 4.0f, p0 - gx0, 4.0f), c.guide);
        char buf[32];
        std::snprintf(buf, sizeof(buf), "predelay %d ms", static_cast<int>(std::lround(dv.predelayMs)));
        // Inside the gap when it fits, otherwise just past the early ticks, so the two never overlap.
        const float tw = renderer.measureText(buf, 10.0f).width;
        const float lx = tw + 8.0f < p0 - gx0 ? gx0 + 4.0f : p0 + 4.0f + 9.0f * 7.2f + 8.0f;
        EditorKit::drawTextLeft(renderer, buf, lx, gy0 + gh - 12.0f, 10.0f, c.inkMuted);
    }

    const NUIColor ink = bypassed ? c.inkOff : c.secondary;
    // Early reflections: a sketch. Height follows Attack (the early blend), spacing tightens with Shape.
    const float er = m_instance->getParameter(Verb::kAttack);
    const float shape = m_instance->getParameter(Verb::kShape);
    for (int k = 0; k < 9; ++k) {
        const float ex = p0 + 4.0f + static_cast<float>(k) * 6.0f * (1.2f - shape * 0.6f);
        const float eh = (0.25f + 0.75f * er) * (1.0f - static_cast<float>(k) / 12.0f) * gh * 0.55f;
        renderer.fillRect(NUIRect(std::round(ex), gy0 + gh - eh, 2.0f, eh), ink);
    }

    // The tail: a straight fall to -60 dB at the reported T60 (dB is linear in time for an exponential decay).
    if (dv.frozen) {
        renderer.drawLine({p0, ty(-4.0f)}, {gx0 + gw, ty(-4.0f)}, 2.0f, ink);
    } else {
        const float tEnd = std::min(pd + t60, win);
        const float dbEnd = std::max(-60.0f, -60.0f * (tEnd - pd) / t60);
        renderer.drawLine({p0, ty(0.0f)}, {std::min(tx(tEnd), gx0 + gw), ty(dbEnd)}, 2.0f, ink);
    }

    char head[32];
    std::snprintf(head, sizeof(head), "Decay %.1f s", static_cast<double>(dv.t60Seconds));
    EditorKit::drawTextRight(renderer, head, w.right() - 12.0f, w.y + (dv.frozen ? 30.0f : 14.0f), 14.0f, c.ink);
    const std::string sub = dv.frozen ? "Frozen: the tail holds"
                                      : m_instance->getParameterDisplay(Verb::kMode) + " - mid-band T60";
    EditorKit::drawTextRight(renderer, sub, w.right() - 12.0f, w.y + (dv.frozen ? 46.0f : 30.0f), 11.0f, c.inkMuted);
}

void AestraVerbEditor::drawContent(NUIRenderer& renderer, const NUIRect& contentRect) {
    (void)contentRect;
    if (!m_instance) return;
    layoutControls();
    const auto c = EditorKit::emberColors();
    const bool bypassed = EditorKit::isBypassed(*m_instance, Verb::kBypass);
    const bool synced = preSynced(*m_instance);
    const NUIPoint* mouse = hoverPoint();

    m_mode.draw(renderer, *m_instance, mouse, bypassed);
    EditorKit::drawToggleButton(renderer, m_freeze, "Freeze", m_instance->getParameter(Verb::kFreeze) > 0.5f,
                                mouse && m_freeze.contains(*mouse), bypassed);
    drawDecay(renderer, bypassed);

    // A synced predelay greys the free one, which still shows the time in effect.
    m_space.setEnabled(Verb::kPredelayMs, !synced);
    if (synced) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%dms", static_cast<int>(std::lround(decayView().predelayMs)));
        m_space.setValueText(Verb::kPredelayMs, buf);
    } else {
        m_space.setValueText(Verb::kPredelayMs, "");
    }
    m_space.draw(renderer, *m_instance, mouse, knobDragParam(), bypassed);
    m_motion.draw(renderer, *m_instance, mouse, knobDragParam(), bypassed);

    EditorKit::drawSectionHeader(renderer, m_timingHeader.x, m_timingHeader.y, m_timingHeader.width,
                                 "Timing and character");
    EditorKit::drawTextLeft(renderer, "Pre Sync", m_timingHeader.x, m_preSync.rect.y + 12.0f, 11.0f, c.inkSoft);
    m_preSync.draw(renderer, *m_instance, mouse, bypassed);
    EditorKit::drawTextLeft(renderer, "Mod Char", m_timingHeader.x, m_modChar.rect.y + 12.0f, 11.0f, c.inkSoft);
    m_modChar.draw(renderer, *m_instance, mouse, bypassed);

    m_mix.draw(renderer, *m_instance, mouse, bypassed);
}

void AestraVerbEditor::drawOverlay(NUIRenderer& renderer) {
    if (!m_instance) return;
    m_mode.drawMenu(renderer, *m_instance, hoverPoint(), getBounds());
    m_preSync.drawMenu(renderer, *m_instance, hoverPoint(), getBounds());
}

bool AestraVerbEditor::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible()) return false;
    // A Mix drag in progress takes its own release first, even over the header (which would otherwise swallow it
    // and leave the slider following the pointer with no button held).
    if (m_instance && m_mix.dragging && !event.pressed && m_mix.onMouse(event, *m_instance)) {
        setDirty();
        return true;
    }
    if (AestraPanelWindow::onMouseEvent(event)) {
        if (event.pressed) m_mode.open = m_preSync.open = false; // the header's browser owns the screen now
        return true;
    }
    if (!m_instance) return false;
    layoutControls();

    // An open list takes the event first, so a pick never falls through to a control under it.
    if (m_mode.open && m_mode.onMouse(event, *m_instance, getBounds())) {
        setDirty();
        return true;
    }
    if (m_preSync.open && m_preSync.onMouse(event, *m_instance, getBounds())) {
        setDirty();
        return true;
    }
    if (m_mode.onMouse(event, *m_instance, getBounds()) || m_preSync.onMouse(event, *m_instance, getBounds())) {
        setDirty();
        return true;
    }
    if (event.pressed && event.button == NUIMouseButton::Left) {
        if (m_freeze.contains(event.position)) {
            m_instance->setParameter(Verb::kFreeze, m_instance->getParameter(Verb::kFreeze) > 0.5f ? 0.0f : 1.0f);
            setDirty();
            return true;
        }
        if (m_modChar.onPress(*m_instance, event.position)) {
            setDirty();
            return true;
        }
    }

    const bool synced = preSynced(*m_instance);
    std::vector<KnobTarget> knobs;
    for (const auto* board : {&m_space, &m_motion})
        for (const auto& cell : board->cells())
            if (cell.spec.param != Verb::kPredelayMs || !synced) knobs.push_back({cell.rect, cell.spec.param});
    const auto get = [this](uint32_t id) { return m_instance->getParameter(id); };
    const auto set = [this](uint32_t id, float v) { m_instance->setParameter(id, v); };
    if (handleKnobDrag(event, knobs.data(), knobs.size(), kDragRangePx, get, set)) return true;

    if (m_mix.onMouse(event, *m_instance)) {
        setDirty();
        return true;
    }
    return consumeInsideBounds(event);
}

void AestraVerbEditor::onResize(int width, int height) {
    AestraPanelWindow::onResize(width, height);
    layoutControls();
}

} // namespace AestraUI
