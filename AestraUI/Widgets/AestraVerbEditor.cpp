// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraVerbEditor.h"

#include "NUIRenderer.h"
#include "Plugin/AestraVerb.h"
#include "PluginEditorKit.h"
#include "../Core/NUISkin.h"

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
    : m_instance(std::move(instance)), m_picture(m_instance) {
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
    m_well = NUIRect(ox + 12.0f, oy + 44.0f, 736.0f, kPictureH);
    const float below = m_well.bottom() + 12.0f;

    using K = EditorKit::EmberKnobBoard;
    constexpr auto kMedium = EditorKit::KnobSize::Medium;
    constexpr auto kLarge = EditorKit::KnobSize::Large;
    m_space.clear();
    m_space.layoutRow({ox + 12.0f, below}, 736.0f,
                      {K::Group{"Space", {{Verb::kDecay, "Decay", kLarge}, {Verb::kSize, "Size"},
                                          {Verb::kPredelayMs, "Predelay"}, {Verb::kWidth, "Width"}}},
                       K::Group{"Tone", {{Verb::kDamping, "Damping"}, {Verb::kDiffusion, "Diffusion"},
                                         {Verb::kLowCut, "Low Cut"}, {Verb::kHighCut, "High Cut"}}}});
    m_motion.clear();
    m_motion.layoutRow({ox + 12.0f, below + 126.0f}, 300.0f,
                       {K::Group{"Motion", {{Verb::kModRate, "Mod Rate", kMedium}, {Verb::kModDepth, "Mod Depth"}}},
                        K::Group{"Early", {{Verb::kAttack, "Attack"}, {Verb::kShape, "Shape"}}}});
    m_timingHeader = NUIRect(ox + 332.0f, below + 126.0f, 416.0f, 12.0f);
    m_preSync.rect = NUIRect(ox + 400.0f, below + 146.0f, 200.0f, 24.0f);
    m_modChar.rect = NUIRect(ox + 400.0f, below + 182.0f, 228.0f, 24.0f);
    m_mix.rect = NUIRect(ox + 12.0f, below + 236.0f, 736.0f, 24.0f);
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
    m_picture.update(deltaTime);
    if (m_repaintTimer < 1.0 / 30.0) return;
    m_repaintTimer = 0.0;
    repaint();
}

void AestraVerbEditor::drawRoom(NUIRenderer& renderer, bool bypassed) {
    EditorKit::drawWell(renderer, m_well);
    const DecayView view = decayView(); // Pre Sync follows the tempo, which can move under the editor
    VerbPicture::Room room;
    room.seconds = view.t60Seconds;
    room.predelaySeconds = view.predelayMs / 1000.0f;
    room.width = m_instance->getParameter(Verb::kWidth);
    const float low = m_instance->getParameter(Verb::kLowCut), high = m_instance->getParameter(Verb::kHighCut);
    if (low > 0.001f) room.lowCutHz = 20.0f * std::pow(100.0f, low); // the DSP's own ranges and off points
    if (high < 0.999f) room.highCutHz = 200.0f * std::pow(100.0f, high);
    room.frozen = view.frozen;
    room.bypassed = bypassed;
    if (auto verb = std::dynamic_pointer_cast<Verb>(m_instance))
        room.decaySecondsAt = [verb](float hz) { return verb->decaySecondsAt(hz); };
    m_picture.setRoom(room);
    m_picture.draw(renderer, m_well);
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
    drawRoom(renderer, bypassed);
    EditorKit::drawLegend(renderer, m_freeze.x - 16.0f, m_freeze.y + 12.0f,
                          {{Skin::dark() ? c.meter : c.inkSoft, "Your sound"}, {Skin::dark() ? c.inkSoft : c.meter, "The room answering"}});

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

void AestraVerbEditor::collectHints(std::vector<Hint>& hints) const {
    if (m_mode.open || m_preSync.open) return;
    const auto what = [](uint32_t id) -> const char* {
        switch (id) {
        case Verb::kDecay: return "Decay\nHow long the room rings";
        case Verb::kSize: return "Size\nHow big the room is";
        case Verb::kPredelayMs: return "Predelay\nA gap before the room answers";
        case Verb::kWidth: return "Width\nHow wide the room sounds";
        case Verb::kDamping: return "Damping\nThe room swallows the highs";
        case Verb::kDiffusion: return "Diffusion\nFrom separate echoes to a smooth wash";
        case Verb::kLowCut: return "Low cut\nTakes the lows out of the reverb";
        case Verb::kHighCut: return "High cut\nTakes the highs out of the reverb";
        case Verb::kModRate: return "Mod rate\nHow fast the tail moves";
        case Verb::kModDepth: return "Mod depth\nHow much the tail moves";
        case Verb::kAttack: return "Attack\nThe first reflections against the tail";
        case Verb::kShape: return "Shape\nHow the first reflections build up";
        case Verb::kMix: return "Mix\nHow much of the effect you hear against the dry sound";
        case Verb::kMode: return "Room\nThe kind of space";
        case Verb::kPredelaySync: return "Pre sync\nLocks Predelay to the song's tempo";
        case Verb::kModCharacter: return "Movement\nHow the tail moves";
        case Verb::kFreeze: return "Freeze\nHolds the sound in the room for as long as it is on";
        default: return nullptr;
        }
    };
    const auto add = [&](const NUIRect& area, uint32_t id) {
        if (const char* text = what(id)) hints.push_back({area, text});
    };
    for (const auto& cell : m_space.cells()) add(cell.rect, cell.spec.param);
    for (const auto& cell : m_motion.cells()) add(cell.rect, cell.spec.param);
    add(m_mode.rect, m_mode.param);
    add(m_preSync.rect, m_preSync.param);
    add(m_modChar.rect, m_modChar.param);
    add(m_freeze, Verb::kFreeze);
    add(m_mix.rect, m_mix.param);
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

    if (knobMenuAt(event, m_mix.rect, m_mix.param) || m_mix.onMouse(event, *m_instance)) {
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
