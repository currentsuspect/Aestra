// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraTransientEditor.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "Plugin/AestraTransient.h"
#include "PluginEditorKit.h"

#include <algorithm>
#include <cmath>

namespace AestraUI {

namespace {
constexpr float kDragRangePx = 160.0f;

float levelDb(float linear) { return linear > 1.0e-8f ? 20.0f * std::log10(linear) : -120.0f; }
float smooth(float current, float target) { return current + (target - current) * (target > current ? 0.55f : 0.16f); }
} // namespace

AestraTransientEditor::AestraTransientEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance)
    : m_instance(std::move(instance)), m_history(m_instance, 512, 0.001) {
    setId("AestraTransientEditor");
    setPanelTitle("Transient");
    setTwoRowHeader(true);
    setSize(kWinW, kWinH);
    setEnforceParentBounds(true);
    layoutControls();
}

void AestraTransientEditor::setPlatformBridge(NUIPlatformBridge* bridge) {
    AestraPanelWindow::setPlatformBridge(bridge);
}

void AestraTransientEditor::layoutControls() {
    const auto b = getBounds();
    const float ox = b.x, oy = b.y + headerHeight();
    m_well = NUIRect(ox + 12.0f, oy + 32.0f, 532.0f, 200.0f);
    m_meterRects[0] = NUIRect(ox + 562.0f, oy + 32.0f, 10.0f, 200.0f);
    m_meterRects[1] = NUIRect(ox + 580.0f, oy + 32.0f, 10.0f, 200.0f);

    using K = EditorKit::EmberKnobBoard;
    constexpr auto kLarge = EditorKit::KnobSize::Large;
    constexpr auto kMedium = EditorKit::KnobSize::Medium;
    m_board.clear();
    m_board.layoutRow({ox + 12.0f, oy + 244.0f}, 576.0f,
                      {K::Group{"Shape", {{kAttack, "Attack", kLarge, true}, {kSustain, "Sustain", kLarge, true}}},
                       K::Group{"Output", {{kOutput, "Output", kMedium, true}, {kMix, "Mix", kMedium, false}}}});
}

void AestraTransientEditor::onUpdate(double deltaTime) {
    AestraPanelWindow::onUpdate(deltaTime);
    m_meterTimer += deltaTime;
    if (m_meterTimer < 1.0 / 30.0) return;
    m_history.update(m_meterTimer);
    followHit();
    m_meterTimer = 0.0;
    if (auto t = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraTransient>(m_instance)) {
        m_inputDisplay = smooth(m_inputDisplay, std::clamp(t->getInputLevel(), 0.0f, 16.0f));
        m_outputDisplay = smooth(m_outputDisplay, std::clamp(t->getOutputLevel(), 0.0f, 16.0f));
    }
    repaint();
}

void AestraTransientEditor::followHit() {
    constexpr size_t kLead = 6;         // milliseconds kept from before the hit
    constexpr size_t kAttackEnds = 40;  // where the hit is over and the tail begins
    const float fall = std::exp(-1.0f / 9.0f); // hold a peak across a bass cycle, so the outline is not its wave
    const uint64_t fresh = std::min<uint64_t>(m_history.count() - m_seen, m_history.size());
    m_seen = m_history.count();
    if (m_gaps != m_history.gaps()) m_heldAt = kHeld; // part of this hit was missed: wait for the next
    m_gaps = m_history.gaps();
    for (uint64_t age = fresh; age-- > 0;) {
        const auto& column = m_history.at(static_cast<size_t>(age));
        m_followIn = std::max(column.inPeak(), m_followIn * fall);
        m_followOut = std::max(column.outPeak(), m_followOut * fall);
        if (m_finder.isHit(column.inPeak(), m_history.columnSeconds(), 0.2)) {
            m_heldAt = kLead; // the sweep starts again; the last hit stays up ahead of it
            m_scale = 0.02f;
        }
        if (m_heldAt >= kHeld) continue;
        m_heldIn[m_heldAt] = m_followIn;
        m_heldOut[m_heldAt] = m_followOut;
        m_scale = std::max({m_scale, m_followIn, m_followOut * 0.6f});
        if (++m_heldAt < kHeld) continue;
        const auto peakDb = [&](const std::array<float, kHeld>& h) {
            return levelDb(*std::max_element(h.begin(), h.begin() + kAttackEnds));
        };
        const size_t end = EditorKit::tailEnd(m_heldIn.data(), 80, 300);
        const auto tailDb = [&](const std::array<float, kHeld>& h) {
            float power = 0.0f;
            for (size_t i = 80; i < end; ++i) power += h[i] * h[i];
            return 10.0f * std::log10(std::max(1.0e-12f, power / static_cast<float>(end - 80)));
        };
        m_hitDb = peakDb(m_heldOut) - peakDb(m_heldIn);
        m_tailDb = tailDb(m_heldOut) - tailDb(m_heldIn);
    }
}

void AestraTransientEditor::drawPicture(NUIRenderer& renderer, bool bypassed) {
    const auto c = EditorKit::emberColors();
    const NUIRect& w = m_well;
    EditorKit::drawWell(renderer, w);
    const NUIRect p(w.x + 12.0f, w.y + 12.0f, w.width - 24.0f, w.height - 34.0f);
    const auto tx = [&](size_t i) { return p.x + p.width * static_cast<float>(i) / static_cast<float>(kHeld - 1); };
    renderer.fillRect(NUIRect(p.x, p.y, tx(40) - p.x, p.height), c.gridMinor);
    renderer.fillRect(NUIRect(p.x, p.bottom(), p.width, 1.0f), c.gridMajor);
    EditorKit::drawTextLeft(renderer, "Attack", p.x + 2.0f, w.bottom() - 11.0f, 10.0f, c.inkMuted);
    EditorKit::drawTextLeft(renderer, "Sustain", tx(150), w.bottom() - 11.0f, 10.0f, c.inkMuted);

    std::array<NUIPoint, kHeld> in, out, lower, upper, base;
    for (size_t i = 0; i < kHeld; ++i) {
        const auto y = [&](float level) { return p.bottom() - std::min(1.0f, level / m_scale * 0.6f) * p.height; };
        const float x = tx(i);
        in[i] = {x, y(m_heldIn[i])};
        out[i] = {x, y(m_heldOut[i])};
        lower[i] = {x, std::max(in[i].y, out[i].y)};
        upper[i] = {x, std::min(in[i].y, out[i].y)};
        base[i] = {x, p.bottom()};
    }
    constexpr int kN = static_cast<int>(kHeld);
    renderer.fillWaveform(lower.data(), base.data(), kN, c.inkSoft.withAlpha(0.3f));
    if (!bypassed) {
        renderer.fillWaveform(upper.data(), in.data(), kN, c.meter.withAlpha(0.6f));
        renderer.fillWaveform(in.data(), lower.data(), kN, c.warn.withAlpha(0.55f));
        renderer.drawPolyline(in.data(), kN, 1.0f, c.inkSoft.withAlpha(0.7f));
    }
    renderer.drawPolyline(out.data(), kN, 2.0f, bypassed ? c.inkOff : c.ink);
    if (m_heldAt < kHeld) renderer.fillRect(NUIRect(std::round(tx(m_heldAt)), p.y + 20.0f, 1.0f, p.height - 20.0f), c.inkSoft);

    char head[64];
    std::snprintf(head, sizeof(head), "Hit %+.1f dB   Tail %+.1f dB", bypassed ? 0.0 : static_cast<double>(m_hitDb),
                  bypassed ? 0.0 : static_cast<double>(m_tailDb));
    EditorKit::drawTextRight(renderer, head, p.right(), p.y + 8.0f, 13.0f, c.ink);
    EditorKit::drawLegend(renderer, w.right(), w.y - 14.0f,
                          {{c.inkSoft, "Your sound"}, {c.meter, "Added"}, {c.warn, "Taken away"}});
}

void AestraTransientEditor::drawMeters(NUIRenderer& renderer, bool bypassed) {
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
    for (int t : {0, -24, -48}) {
        const float y = m_meterRects[0].bottom() - 1.0f - (m_meterRects[0].height - 2.0f) * (static_cast<float>(t) + 48.0f) / 48.0f;
        EditorKit::drawTextRight(renderer, std::to_string(t), m_meterRects[0].x - 6.0f, y, 9.0f, c.inkMuted);
    }
}

void AestraTransientEditor::drawContent(NUIRenderer& renderer, const NUIRect& contentRect) {
    (void)contentRect;
    if (!m_instance) return;
    layoutControls();
    const bool bypassed = EditorKit::isBypassed(*m_instance, kBypass);
    drawPicture(renderer, bypassed);
    drawMeters(renderer, bypassed);
    m_board.draw(renderer, *m_instance, hoverPoint(), knobDragParam(), bypassed);
}

void AestraTransientEditor::collectHints(std::vector<Hint>& hints) const {
    const auto what = [](uint32_t id) -> const char* {
        switch (id) {
        case kAttack: return "Attack\nMore or less of the hit";
        case kSustain: return "Sustain\nMore or less of the tail after the hit";
        case kOutput: return "Output\nThe level after the effect";
        case kMix: return "Mix\nHow much of the effect you hear against the dry sound";
        default: return nullptr;
        }
    };
    const auto add = [&](const NUIRect& area, uint32_t id) {
        if (const char* text = what(id)) hints.push_back({area, text});
    };
    for (const auto& cell : m_board.cells()) add(cell.rect, cell.spec.param);
}

bool AestraTransientEditor::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible()) return false;
    if (AestraPanelWindow::onMouseEvent(event)) return true;
    if (!m_instance) return false;
    layoutControls();

    // Knob vertical drag (rotary -> cursor capture): AestraPanelWindow::handleKnobDrag.
    std::vector<KnobTarget> knobs;
    for (const auto& cell : m_board.cells()) knobs.push_back({cell.rect, cell.spec.param});
    const auto get = [this](uint32_t id) { return m_instance->getParameter(id); };
    const auto set = [this](uint32_t id, float v) { m_instance->setParameter(id, v); };
    if (handleKnobDrag(event, knobs.data(), knobs.size(), kDragRangePx, get, set)) return true;

    return consumeInsideBounds(event);
}

void AestraTransientEditor::onResize(int width, int height) {
    AestraPanelWindow::onResize(width, height);
    layoutControls();
}

} // namespace AestraUI
