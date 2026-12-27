// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraFilterEditor.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "Plugin/AestraFilter.h"
#include "PluginEditorKit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace AestraUI {

namespace {
using Aestra::Audio::Plugins::AestraFilter;

constexpr float kDragRangePx = 160.0f;
constexpr float kTopDb = 24.0f;
constexpr float kBottomDb = -48.0f;
constexpr float kEnvOctaves = 4.0f; // AestraFilter::kEnvModOctaves

// Magnitude of a 2-pole state-variable response at @p f for cutoff @p fc and quality @p q, in dB.
float magnitudeDb(float f, float fc, float q, int type) {
    const float x = f / fc;
    const float den = std::sqrt((1.0f - x * x) * (1.0f - x * x) + (x / q) * (x / q));
    const float num = type == 0 ? 1.0f : type == 1 ? x / q : x * x;
    return 20.0f * std::log10(std::max(1.0e-9f, num / den));
}

} // namespace

AestraFilterEditor::AestraFilterEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance)
    : m_instance(std::move(instance)), m_sides(m_instance) {
    setId("AestraFilterEditor");
    setPanelTitle("Filter");
    setTwoRowHeader(true);
    setSize(kWinW, kWinH);
    setEnforceParentBounds(true);
    m_type.param = AestraFilter::kType;
    m_type.labels = {"Low Pass", "Band Pass", "High Pass"};
    layoutControls();
}

void AestraFilterEditor::setPlatformBridge(NUIPlatformBridge* bridge) {
    AestraPanelWindow::setPlatformBridge(bridge);
}

void AestraFilterEditor::layoutControls() {
    const auto b = getBounds();
    const float ox = b.x, oy = b.y + headerHeight();
    m_type.rect = NUIRect(ox + 12.0f, oy + 12.0f, 264.0f, 24.0f);
    m_well = NUIRect(ox + 12.0f, oy + 44.0f, 576.0f, 220.0f);
    m_plot = NUIRect(m_well.x + 28.0f, m_well.y + 8.0f, m_well.width - 36.0f, m_well.height - 28.0f);

    using K = EditorKit::EmberKnobBoard;
    constexpr auto kLarge = EditorKit::KnobSize::Large;
    constexpr auto kMedium = EditorKit::KnobSize::Medium;
    m_board.clear();
    m_board.layoutRow({ox + 12.0f, oy + 276.0f}, 576.0f,
                      {K::Group{"Filter",
                                {{AestraFilter::kCutoff, "Cutoff", kLarge},
                                 {AestraFilter::kReso, "Resonance"},
                                 {AestraFilter::kDrive, "Drive"}}},
                       K::Group{"Envelope",
                                {{AestraFilter::kEnvAmount, "Envelope", kMedium, true},
                                 {AestraFilter::kEnvAttack, "Attack"},
                                 {AestraFilter::kEnvRelease, "Release"}}},
                       K::Group{"Output", {{AestraFilter::kMix, "Mix"}}}});
}

void AestraFilterEditor::onUpdate(double deltaTime) {
    AestraPanelWindow::onUpdate(deltaTime);
    m_meterTimer += deltaTime;
    if (m_meterTimer < 1.0 / 30.0) return;
    m_sides.update(m_meterTimer);
    m_meterTimer = 0.0;
    if (auto f = std::dynamic_pointer_cast<AestraFilter>(m_instance))
        m_envLevel += (std::clamp(f->getEnvelopeLevel(), 0.0f, 1.0f) - m_envLevel) * 0.5f;
    repaint();
}

void AestraFilterEditor::drawPicture(NUIRenderer& renderer, bool bypassed) {
    const auto c = EditorKit::emberColors();
    const NUIRect& p = m_plot;
    EditorKit::drawWell(renderer, m_well);
    const auto gy = [&](float db) { return p.y + (kTopDb - db) / (kTopDb - kBottomDb) * p.height; };
    EditorKit::drawFrequencyGrid(renderer, NUIRect(p.x, p.y, p.width, p.height + 20.0f));
    for (int d = 24; d >= -48; d -= 24) {
        const float y = std::round(gy(static_cast<float>(d)));
        renderer.fillRect(NUIRect(p.x, y, p.width, 1.0f), d == 0 ? c.border : c.gridMinor);
        EditorKit::drawTextRight(renderer, std::to_string(d), m_well.x + 22.0f, y, 9.0f, c.inkMuted);
    }

    // The sound, measured on both sides: teal comes out, amber is what the filter took.
    const auto in = EditorKit::heightsOf(m_sides.in(), -78.0f, -2.0f);
    const auto out = EditorKit::heightsOf(m_sides.out(), -78.0f, -2.0f);
    if (!bypassed) EditorKit::fillBetween(renderer, p, in, EditorKit::lowerOf(in, out), c.warn.withAlpha(0.34f));
    EditorKit::fillBetween(renderer, p, out, {}, (bypassed ? c.inkOff : c.meter).withAlpha(0.3f));
    EditorKit::strokeCurve(renderer, p, out, 1.8f, bypassed ? c.inkOff : c.meter);
    if (!bypassed) EditorKit::strokeCurve(renderer, p, in, 1.0f, c.inkSoft.withAlpha(0.55f));

    const int type = std::clamp(static_cast<int>(std::lround(m_instance->getParameter(AestraFilter::kType) * 2.0f)), 0, 2);
    const float fc = AestraFilter::cutoffHzFromNorm(m_instance->getParameter(AestraFilter::kCutoff));
    const float q = AestraFilter::qFromNorm(m_instance->getParameter(AestraFilter::kReso));
    const float env = m_instance->getParameter(AestraFilter::kEnvAmount) * 2.0f - 1.0f;
    if (std::fabs(env) > 0.005f) { // where the envelope can push the cutoff: Cutoff x 2^(Envelope x 4 octaves)
        const float fe = std::clamp(fc * std::pow(2.0f, env * kEnvOctaves), 20.0f, 20000.0f);
        const float a = EditorKit::logFrequencyX(fc, p.x, p.width), b = EditorKit::logFrequencyX(fe, p.x, p.width);
        renderer.fillRect(NUIRect(std::min(a, b), p.bottom() - 4.0f, std::abs(b - a), 4.0f), c.guide);
    }

    // The filter where it stands right now, with the envelope on it.
    const float live = std::clamp(fc * std::pow(2.0f, env * kEnvOctaves * m_envLevel), 20.0f, 20000.0f);
    constexpr int kSteps = 300;
    std::array<NUIPoint, kSteps + 1> curve;
    for (int i = 0; i <= kSteps; ++i) {
        const float f = 20.0f * std::pow(1000.0f, static_cast<float>(i) / kSteps);
        const float db = bypassed ? 0.0f : std::clamp(magnitudeDb(f, live, q, type), kBottomDb, kTopDb);
        curve[static_cast<size_t>(i)] = {EditorKit::logFrequencyX(f, p.x, p.width), gy(db)};
    }
    renderer.drawPolyline(curve.data(), kSteps + 1, 2.0f, bypassed ? c.inkOff : c.ink);
    const float grip = bypassed ? 0.0f : std::clamp(magnitudeDb(fc, live, q, type), kBottomDb, kTopDb);
    m_handle.draw(renderer, {EditorKit::logFrequencyX(fc, p.x, p.width), gy(grip)}, hoverPoint(), bypassed);

    char head[24];
    if (live >= 1000.0f) std::snprintf(head, sizeof(head), "%.2f kHz", static_cast<double>(live / 1000.0f));
    else std::snprintf(head, sizeof(head), "%d Hz", static_cast<int>(std::lround(live)));
    EditorKit::drawTextRight(renderer, head, p.right() - 6.0f, p.y + 10.0f, 16.0f, c.ink);
}

void AestraFilterEditor::drawContent(NUIRenderer& renderer, const NUIRect& contentRect) {
    (void)contentRect;
    if (!m_instance) return;
    layoutControls();
    const bool bypassed = EditorKit::isBypassed(*m_instance, AestraFilter::kBypass);
    m_type.draw(renderer, *m_instance, hoverPoint(), bypassed);
    drawPicture(renderer, bypassed);
    const auto c = EditorKit::emberColors();
    EditorKit::drawLegend(renderer, m_well.right(), m_type.rect.y + 12.0f,
                          {{c.inkSoft, "Your sound"}, {c.meter, "What comes out"}, {c.warn, "Taken away"}});
    m_board.draw(renderer, *m_instance, hoverPoint(), knobDragParam(), bypassed);
}

void AestraFilterEditor::collectHints(std::vector<Hint>& hints) const {
    const auto what = [](uint32_t id) -> const char* {
        switch (id) {
        case AestraFilter::kCutoff: return "Cutoff\nWhere the filter starts to work";
        case AestraFilter::kReso: return "Resonance\nBoosts the sound right at the cutoff";
        case AestraFilter::kDrive: return "Drive\nAdds grit before the filter";
        case AestraFilter::kEnvAmount: return "Envelope amount\nHow far the loudness of the sound moves the cutoff";
        case AestraFilter::kEnvAttack: return "Envelope attack\nHow fast it opens";
        case AestraFilter::kEnvRelease: return "Envelope release\nHow fast it falls back";
        case AestraFilter::kMix: return "Mix\nHow much of the effect you hear against the dry sound";
        case AestraFilter::kType: return "Filter type\nLow Pass keeps the lows, High Pass keeps the highs, Band Pass keeps the middle";
        default: return nullptr;
        }
    };
    const auto add = [&](const NUIRect& area, uint32_t id) {
        if (const char* text = what(id)) hints.push_back({area, text});
    };
    for (const auto& cell : m_board.cells()) add(cell.rect, cell.spec.param);
    add(m_type.rect, m_type.param);
}

bool AestraFilterEditor::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible()) return false;
    if (AestraPanelWindow::onMouseEvent(event)) return true;
    if (!m_instance) return false;
    layoutControls();

    if (event.pressed && event.button == NUIMouseButton::Left && m_type.onPress(*m_instance, event.position)) {
        setDirty();
        return true;
    }

    const auto nudge = [this](uint32_t id, float by) {
        m_instance->setParameter(id, std::clamp(m_instance->getParameter(id) + by, 0.0f, 1.0f));
    };
    if (m_handle.onMouse(
            event,
            [&](float dx, float dy) {
                nudge(AestraFilter::kCutoff, dx / m_plot.width); // the axis and the knob share one log scale
                nudge(AestraFilter::kReso, -dy / m_plot.height);
            },
            [&] {
                EditorKit::resetParameter(*m_instance, AestraFilter::kCutoff);
                EditorKit::resetParameter(*m_instance, AestraFilter::kReso);
            })) {
        setDirty();
        return true;
    }

    std::vector<KnobTarget> knobs;
    for (const auto& cell : m_board.cells())
        if (cell.spec.param != EditorKit::kNoParam) knobs.push_back({cell.rect, cell.spec.param});
    const auto get = [this](uint32_t id) { return m_instance->getParameter(id); };
    const auto set = [this](uint32_t id, float v) { m_instance->setParameter(id, v); };
    if (handleKnobDrag(event, knobs.data(), knobs.size(), kDragRangePx, get, set)) return true;

    return consumeInsideBounds(event);
}

void AestraFilterEditor::onResize(int width, int height) {
    AestraPanelWindow::onResize(width, height);
    layoutControls();
}

} // namespace AestraUI
