// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraOTTEditor.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "Plugin/AestraOTT.h"
#include "PluginEditorKit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace AestraUI {

namespace {
using Aestra::Audio::Plugins::AestraOTT;

constexpr float kDragRangePx = 160.0f;    // full param range per drag distance
constexpr float kHandleHit = 6.0f;

float lowHz(float norm) { return AestraOTT::xoverLowHzFromNorm(norm); }
float highHz(float norm) { return AestraOTT::xoverHighHzFromNorm(norm); }

} // namespace

AestraOTTEditor::AestraOTTEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance)
    : m_instance(std::move(instance)), m_sides(m_instance) {
    setId("AestraOTTEditor");
    setPanelTitle("OTT");
    setTwoRowHeader(true);
    setSize(kWinW, kWinH);
    setEnforceParentBounds(true);
    layoutControls();
}

void AestraOTTEditor::setPlatformBridge(NUIPlatformBridge* bridge) {
    AestraPanelWindow::setPlatformBridge(bridge);
}

void AestraOTTEditor::layoutControls() {
    const auto b = getBounds();
    const float ox = b.x, oy = b.y + headerHeight();
    m_well = NUIRect(ox + 12.0f, oy + 32.0f, kWinW - 24.0f, 212.0f);
    m_plot = NUIRect(m_well.x + 14.0f, m_well.y + 32.0f, m_well.width - 28.0f, m_well.height - 52.0f);

    using K = EditorKit::EmberKnobBoard;
    m_board.clear();
    m_board.layoutRow({ox + 12.0f, oy + 256.0f}, kWinW - 24.0f,
                      {K::Group{"Global",
                                {{AestraOTT::kDepth, "Depth"},
                                 {AestraOTT::kTime, "Time", EditorKit::KnobSize::Medium, true},
                                 {AestraOTT::kInGain, "Input", EditorKit::KnobSize::Medium, true},
                                 {AestraOTT::kOutGain, "Output", EditorKit::KnobSize::Medium, true}}},
                       K::Group{"Band trim",
                                {{AestraOTT::kLowGain, "Low", EditorKit::KnobSize::Medium, true},
                                 {AestraOTT::kMidGain, "Mid", EditorKit::KnobSize::Medium, true},
                                 {AestraOTT::kHighGain, "High", EditorKit::KnobSize::Medium, true}}},
                       K::Group{"Crossover",
                                {{AestraOTT::kXoverLow, "Low X"}, {AestraOTT::kXoverHigh, "High X"}}}});
}

float AestraOTTEditor::crossoverX(int which) const {
    const float norm = m_instance ? m_instance->getParameter(which == 0 ? AestraOTT::kXoverLow : AestraOTT::kXoverHigh)
                                  : 0.0f;
    return EditorKit::logFrequencyX(which == 0 ? lowHz(norm) : highHz(norm), m_plot.x, m_plot.width);
}

void AestraOTTEditor::onUpdate(double deltaTime) {
    AestraPanelWindow::onUpdate(deltaTime);
    m_meterTimer += deltaTime;
    if (m_meterTimer < 1.0 / 30.0) return;
    m_sides.update(m_meterTimer);
    m_meterTimer = 0.0;
    if (auto ott = std::dynamic_pointer_cast<AestraOTT>(m_instance))
        for (uint32_t i = 0; i < 3; ++i) m_bandGainDb[i] += (ott->getBandGainDb(i) - m_bandGainDb[i]) * 0.4f;
    repaint();
}

void AestraOTTEditor::drawBands(NUIRenderer& renderer, bool bypassed) {
    const auto c = EditorKit::emberColors();
    const NUIRect& p = m_plot;
    EditorKit::drawWell(renderer, m_well);
    EditorKit::drawFrequencyGrid(renderer, NUIRect(p.x, p.y, p.width, p.height + 20.0f));

    // The sound, measured on both sides: teal is what was lifted, amber what was pressed down.
    const auto in = EditorKit::heightsOf(m_sides.in(), -78.0f, 0.0f);
    const auto out = EditorKit::heightsOf(m_sides.out(), -78.0f, 0.0f);
    EditorKit::fillBetween(renderer, p, EditorKit::lowerOf(in, out), {}, c.inkSoft.withAlpha(0.14f));
    if (!bypassed) {
        EditorKit::fillBetween(renderer, p, EditorKit::higherOf(in, out), in, c.meter.withAlpha(0.42f));
        EditorKit::fillBetween(renderer, p, in, EditorKit::lowerOf(in, out), c.warn.withAlpha(0.42f));
        EditorKit::strokeCurve(renderer, p, in, 1.0f, c.inkSoft.withAlpha(0.6f));
    }
    EditorKit::strokeCurve(renderer, p, out, 2.0f, bypassed ? c.inkOff : c.ink);

    const float xs[4] = {p.x, crossoverX(0), crossoverX(1), p.right()};
    const char* names[3] = {"Low", "Mid", "High"};
    for (int i = 0; i < 3; ++i) {
        const float g = bypassed ? 0.0f : m_bandGainDb[i];
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%s %+.1f dB", names[i], static_cast<double>(g));
        const float half = renderer.measureText(buf, 11.0f).width * 0.5f;
        const float cx = std::clamp((xs[i] + xs[i + 1]) * 0.5f, p.x + half, p.right() - half);
        EditorKit::drawTextLeft(renderer, buf, cx - half, m_well.y + 14.0f, 11.0f,
                                std::fabs(g) < 0.05f ? c.inkMuted : g > 0.0f ? c.meter : c.warn);
    }

    // Crossover handles: a line and a round head, the same parameters the two Crossover knobs set.
    const NUIPoint* mouse = hoverPoint();
    for (int i = 0; i < 2; ++i) {
        const float xx = std::round(xs[i + 1]);
        const bool hot = m_dragCrossover == i ||
                         (mouse && std::abs(mouse->x - xx) <= kHandleHit && mouse->y >= p.y - kHandleHit &&
                          mouse->y <= p.bottom());
        const NUIColor col = hot ? c.primaryHover : bypassed ? c.inkOff : c.primary;
        renderer.fillRect(NUIRect(xx - 0.5f, p.y, 1.0f, p.height), col);
        renderer.fillCircle({xx, p.y}, hot ? 6.0f : 5.0f, col);
    }
}

void AestraOTTEditor::drawContent(NUIRenderer& renderer, const NUIRect& contentRect) {
    (void)contentRect;
    if (!m_instance) return;
    layoutControls();
    const bool bypassed = EditorKit::isBypassed(*m_instance, AestraOTT::kBypass);
    drawBands(renderer, bypassed);
    const auto c = EditorKit::emberColors();
    EditorKit::drawLegend(renderer, m_well.right(), m_well.y - 14.0f,
                          {{c.inkSoft, "Your sound"}, {c.meter, "Lifted"}, {c.warn, "Pressed down"}});
    m_board.draw(renderer, *m_instance, hoverPoint(), knobDragParam(), bypassed);
}

void AestraOTTEditor::collectHints(std::vector<Hint>& hints) const {
    const auto what = [](uint32_t id) -> const char* {
        switch (id) {
        case AestraOTT::kDepth: return "Depth\nHow much of the effect you hear";
        case AestraOTT::kTime: return "Time\nFaster is tighter and more aggressive";
        case AestraOTT::kInGain: return "Input\nLouder in means more squash";
        case AestraOTT::kOutGain: return "Output\nThe level after the effect";
        case AestraOTT::kLowGain: return "Low\nThe level of the lows afterwards";
        case AestraOTT::kMidGain: return "Mid\nThe level of the middle afterwards";
        case AestraOTT::kHighGain: return "High\nThe level of the highs afterwards";
        case AestraOTT::kXoverLow: return "Low split\nWhere the lows end and the middle starts";
        case AestraOTT::kXoverHigh: return "High split\nWhere the middle ends and the highs start";
        default: return nullptr;
        }
    };
    const auto add = [&](const NUIRect& area, uint32_t id) {
        if (const char* text = what(id)) hints.push_back({area, text});
    };
    for (const auto& cell : m_board.cells()) add(cell.rect, cell.spec.param);
}

bool AestraOTTEditor::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible())
        return false;
    if (AestraPanelWindow::onMouseEvent(event))
        return true;
    if (!m_instance)
        return false;
    layoutControls();

    // Crossover handles
    if (m_dragCrossover >= 0 && !event.pressed) {
        if (event.released) {
            m_dragCrossover = -1;
        } else {
            const float t = std::clamp((event.position.x - m_plot.x) / m_plot.width, 0.0f, 1.0f);
            const float hz = 20.0f * std::pow(1000.0f, t);
            const bool low = m_dragCrossover == 0;
            const float lo = low ? 60.0f : 1000.0f, hi = low ? 500.0f : 8000.0f;
            const float norm = std::clamp(std::log(hz / lo) / std::log(hi / lo), 0.0f, 1.0f);
            m_instance->setParameter(low ? AestraOTT::kXoverLow : AestraOTT::kXoverHigh, norm);
            setDirty();
        }
        return true;
    }
    if (event.pressed && event.button == NUIMouseButton::Left && event.position.y >= m_plot.y - kHandleHit &&
        event.position.y <= m_plot.bottom()) {
        for (int i = 0; i < 2; ++i)
            if (std::abs(event.position.x - crossoverX(i)) <= kHandleHit) {
                if (event.doubleClick) {
                    EditorKit::resetParameter(*m_instance, i == 0 ? AestraOTT::kXoverLow : AestraOTT::kXoverHigh);
                    setDirty();
                    return true;
                }
                m_dragCrossover = i;
                return true;
            }
    }

    // Knob vertical drag (rotary -> cursor capture): AestraPanelWindow::handleKnobDrag.
    std::vector<KnobTarget> knobs;
    for (const auto& cell : m_board.cells()) knobs.push_back({cell.rect, cell.spec.param});
    const auto get = [this](uint32_t id) { return m_instance->getParameter(id); };
    const auto set = [this](uint32_t id, float v) { m_instance->setParameter(id, v); };
    if (handleKnobDrag(event, knobs.data(), knobs.size(), kDragRangePx, get, set))
        return true;

    return consumeInsideBounds(event);
}

void AestraOTTEditor::onResize(int width, int height) {
    AestraPanelWindow::onResize(width, height);
    layoutControls();
}

} // namespace AestraUI
