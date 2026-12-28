// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraSatEditor.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "Plugin/AestraSat.h"
#include "PluginEditorKit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace AestraUI {

namespace {
using Aestra::Audio::Plugins::AestraSat;

constexpr float kDragRangePx = 160.0f;    // full param range per drag distance

float levelDb(float linear) { return linear > 1.0e-8f ? 20.0f * std::log10(linear) : -120.0f; }
float smooth(float current, float target) { return current + (target - current) * (target > current ? 0.55f : 0.16f); }
} // namespace

AestraSatEditor::AestraSatEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance)
    : m_instance(std::move(instance)), m_sides(m_instance) {
    m_sides.setLevelMatched(true);
    setId("AestraSatEditor");
    setPanelTitle("Sat");
    setTwoRowHeader(true);
    setSize(kWinW, kWinH);
    setEnforceParentBounds(true);
    m_mode.param = AestraSat::kMode;
    m_mode.labels = {"Tape", "Tube", "Hard"};
    m_mix.param = AestraSat::kMix;
    m_mix.label = "Mix";
    m_mix.labelWidth = 28.0f;
    layoutControls();
}

void AestraSatEditor::setPlatformBridge(NUIPlatformBridge* bridge) {
    AestraPanelWindow::setPlatformBridge(bridge);
}

void AestraSatEditor::layoutControls() {
    const auto b = getBounds();
    m_origin = {b.x, b.y + headerHeight()};
    const float ox = m_origin.x, oy = m_origin.y;
    m_mode.rect = NUIRect(ox + 12.0f, oy + 12.0f, 240.0f, 24.0f);
    m_well = NUIRect(ox + 12.0f, oy + 44.0f, 656.0f, 220.0f);

    const float row = oy + 276.0f;
    m_board.clear();
    m_board.addHeader(NUIRect(ox + 12.0f, row, 248.0f, 12.0f), "Shape");
    m_board.place({AestraSat::kDrive, "Drive", EditorKit::KnobSize::Large}, {ox + 12.0f, row + 20.0f});
    m_board.place({AestraSat::kTone, "Tone"}, {ox + 108.0f, row + 20.0f});
    m_board.place({AestraSat::kOutput, "Output", EditorKit::KnobSize::Medium, true}, {ox + 188.0f, row + 20.0f});
    m_meterRects[0] = NUIRect(ox + 312.0f, row + 20.0f, 10.0f, 88.0f);
    m_meterRects[1] = NUIRect(ox + 332.0f, row + 20.0f, 10.0f, 88.0f);
    m_board.addHeader(NUIRect(ox + 372.0f, row, 296.0f, 12.0f), "Blend");
    m_mix.rect = NUIRect(ox + 372.0f, row + 32.0f, 296.0f, 24.0f);
}

void AestraSatEditor::onUpdate(double deltaTime) {
    AestraPanelWindow::onUpdate(deltaTime);
    m_meterTimer += deltaTime;
    if (m_meterTimer < 1.0 / 30.0) return;
    m_sides.update(m_meterTimer);
    m_addedDisplay += (m_sides.addedShare() - m_addedDisplay) * 0.15f;
    m_meterTimer = 0.0;
    if (auto sat = std::dynamic_pointer_cast<AestraSat>(m_instance)) {
        m_inputDisplay = smooth(m_inputDisplay, std::clamp(sat->getInputLevel(), 0.0f, 16.0f));
        m_outputDisplay = smooth(m_outputDisplay, std::clamp(sat->getOutputLevel(), 0.0f, 16.0f));
    }
    repaint();
}

void AestraSatEditor::drawPicture(NUIRenderer& renderer, bool bypassed) {
    const auto c = EditorKit::emberColors();
    const NUIRect& w = m_well;
    EditorKit::drawWell(renderer, w);

    // Both sides measured, with the output brought back to the level it came in at: teal is only what is new.
    const NUIRect p(w.x + 184.0f, w.y + 32.0f, w.width - 198.0f, w.height - 52.0f);
    EditorKit::drawFrequencyGrid(renderer, NUIRect(p.x, p.y, p.width, p.height + 20.0f));
    const auto in = EditorKit::heightsOf(m_sides.in(), -84.0f, -4.0f);
    const auto out = EditorKit::heightsOf(m_sides.out(), -84.0f, -4.0f);
    const auto both = EditorKit::lowerOf(in, out);
    EditorKit::fillBetween(renderer, p, both, {}, c.inkSoft.withAlpha(0.3f));
    if (!bypassed) {
        EditorKit::fillBetween(renderer, p, out, both, c.meter.withAlpha(0.5f));
        EditorKit::fillBetween(renderer, p, in, both, c.warn.withAlpha(0.4f));
        EditorKit::strokeCurve(renderer, p, out, 1.8f, c.meter);
    }
    EditorKit::strokeCurve(renderer, p, in, 1.3f, bypassed ? c.inkOff : c.inkSoft);

    // The same moment as a wave, 24 ms of it, started where the sound rises through zero so it stands still.
    const NUIRect v(w.x + 14.0f, p.y, 144.0f, p.height);
    const auto& before = m_sides.inWave();
    const auto& after = m_sides.outWave();
    const size_t span = std::min(before.size() / 2, static_cast<size_t>(0.024 * m_sides.sampleRate()));
    size_t start = before.size() - span - 1;
    for (size_t back = 0; back < before.size() - span - 1; ++back) {
        const size_t i = before.size() - span - 1 - back;
        if (before[i - 1] <= 0.0f && before[i] > 0.0f) {
            start = i;
            break;
        }
    }
    float loudest = 0.05f; // quiet sounds are drawn larger, never noise
    for (size_t i = 0; i < span; ++i) loudest = std::max({loudest, std::abs(before[start + i]), std::abs(after[start + i])});
    constexpr int kSteps = 180;
    std::array<NUIPoint, kSteps + 1> dry, wet;
    for (int i = 0; i <= kSteps; ++i) {
        const size_t at = start + static_cast<size_t>(i) * (span - 1) / kSteps;
        const float x = v.x + v.width * static_cast<float>(i) / kSteps, mid = v.y + v.height * 0.5f;
        dry[static_cast<size_t>(i)] = {x, mid - before[at] / loudest * v.height * 0.46f};
        wet[static_cast<size_t>(i)] = {x, mid - after[at] / loudest * v.height * 0.46f};
    }
    renderer.fillRect(NUIRect(v.x, std::round(v.y + v.height * 0.5f), v.width, 1.0f), c.gridMajor);
    if (!bypassed) renderer.fillWaveform(wet.data(), dry.data(), kSteps + 1, c.meter.withAlpha(0.26f));
    renderer.drawPolyline(dry.data(), kSteps + 1, 1.2f, bypassed ? c.inkOff : c.inkSoft.withAlpha(0.8f));
    if (!bypassed) renderer.drawPolyline(wet.data(), kSteps + 1, 2.0f, c.meter);
    EditorKit::drawTextLeft(renderer, "24 ms of the wave", v.x, w.bottom() - 8.0f, 9.0f, c.inkMuted);

    EditorKit::drawTextLeft(renderer, "Level matched, so teal is only what is new", p.x, w.y + 16.0f, 11.0f, c.inkMuted);
    char head[24];
    std::snprintf(head, sizeof(head), "%d%% added", bypassed ? 0 : static_cast<int>(std::lround(m_addedDisplay * 100.0f)));
    EditorKit::drawTextRight(renderer, head, p.right(), w.y + 16.0f, 16.0f, c.ink);
}

void AestraSatEditor::drawMeters(NUIRenderer& renderer, bool bypassed) {
    const auto c = EditorKit::emberColors();
    EditorKit::drawVerticalMeter(renderer, m_meterRects[0], levelDb(m_inputDisplay), EditorKit::MeterKind::Level,
                                 bypassed);
    EditorKit::drawVerticalMeter(renderer, m_meterRects[1], levelDb(m_outputDisplay), EditorKit::MeterKind::Level,
                                 bypassed);
    const char* names[2] = {"In", "Out"};
    for (int i = 0; i < 2; ++i) {
        const NUIRect& m = m_meterRects[i];
        renderer.drawTextCentered(names[i], NUIRect(m.x - 10.0f, m.y - 19.0f, m.width + 20.0f, 20.0f), 9.0f, c.inkMuted);
    }
    for (int t : {0, -12, -24, -48}) {
        const float y = m_meterRects[0].bottom() - 1.0f - (m_meterRects[0].height - 2.0f) * (static_cast<float>(t) + 48.0f) / 48.0f;
        EditorKit::drawTextRight(renderer, std::to_string(t), m_meterRects[0].x - 6.0f, y, 9.0f, c.inkMuted);
    }
}

void AestraSatEditor::drawContent(NUIRenderer& renderer, const NUIRect& contentRect) {
    (void)contentRect;
    if (!m_instance)
        return;
    layoutControls();
    const bool bypassed = EditorKit::isBypassed(*m_instance, AestraSat::kBypass);
    m_mode.draw(renderer, *m_instance, hoverPoint(), bypassed);
    drawPicture(renderer, bypassed);
    const auto c = EditorKit::emberColors();
    EditorKit::drawLegend(renderer, m_well.right(), m_mode.rect.y + 12.0f,
                          {{c.inkSoft, "Your sound"}, {c.meter, "Added"}, {c.warn, "Taken away"}});
    drawMeters(renderer, bypassed);
    m_board.draw(renderer, *m_instance, hoverPoint(), knobDragParam(), bypassed);
    m_mix.draw(renderer, *m_instance, hoverPoint(), bypassed);
}

void AestraSatEditor::collectHints(std::vector<Hint>& hints) const {
    const auto what = [](uint32_t id) -> const char* {
        switch (id) {
        case AestraSat::kDrive: return "Drive\nMore push, more warmth and grit";
        case AestraSat::kTone: return "Tone\nTurn it down to soften the top end";
        case AestraSat::kOutput: return "Output\nThe level after the effect";
        case AestraSat::kMix: return "Mix\nHow much of the effect you hear against the dry sound";
        case AestraSat::kMode: return "Tape, Tube or Hard\nThe kind of distortion";
        default: return nullptr;
        }
    };
    const auto add = [&](const NUIRect& area, uint32_t id) {
        if (const char* text = what(id)) hints.push_back({area, text});
    };
    for (const auto& cell : m_board.cells()) add(cell.rect, cell.spec.param);
    add(m_mode.rect, m_mode.param);
    add(m_mix.rect, m_mix.param);
}

bool AestraSatEditor::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible())
        return false;
    if (AestraPanelWindow::onMouseEvent(event))
        return true;
    if (!m_instance)
        return false;
    layoutControls();

    if (event.pressed && event.button == NUIMouseButton::Left && m_mode.onPress(*m_instance, event.position)) {
        setDirty();
        return true;
    }

    // Knob vertical drag (rotary -> cursor capture): AestraPanelWindow::handleKnobDrag.
    std::vector<KnobTarget> knobs;
    for (const auto& cell : m_board.cells()) knobs.push_back({cell.rect, cell.spec.param});
    const auto get = [this](uint32_t id) { return m_instance->getParameter(id); };
    const auto set = [this](uint32_t id, float v) { m_instance->setParameter(id, v); };
    if (handleKnobDrag(event, knobs.data(), knobs.size(), kDragRangePx, get, set))
        return true;

    if (knobMenuAt(event, m_mix.rect, m_mix.param) || m_mix.onMouse(event, *m_instance)) {
        setDirty();
        return true;
    }

    return consumeInsideBounds(event);
}

void AestraSatEditor::onResize(int width, int height) {
    AestraPanelWindow::onResize(width, height);
    layoutControls();
}

} // namespace AestraUI
