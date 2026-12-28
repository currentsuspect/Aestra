// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraLimitEditor.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "Plugin/AestraLimit.h"
#include "PluginEditorKit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace AestraUI {

namespace {
using Limit = Aestra::Audio::Plugins::AestraLimit;

constexpr float kDragRangePx = 160.0f;
constexpr double kShownSeconds = 3.0;
constexpr size_t kColumns = 220;   // two pixels each
constexpr float kTallest = 1.35f; // the loudest sound the picture has room for, linear

float levelDb(float linear) { return linear > 1.0e-8f ? 20.0f * std::log10(linear) : -120.0f; }
float smoothMeter(float current, float target, float attack, float release) {
    return current + (target - current) * (target > current ? attack : release);
}
// The ceiling's range is -24 to 0 dBTP.
float ceilingDb(float norm) { return -24.0f + std::clamp(norm, 0.0f, 1.0f) * 24.0f; }
} // namespace

AestraLimitEditor::AestraLimitEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance)
    : m_instance(std::move(instance)), m_history(m_instance, kColumns, kShownSeconds / kColumns) {
    setId("AestraLimitEditor");
    setPanelTitle("Limit");
    setTwoRowHeader(true);
    setSize(kWinW, kWinH);
    setEnforceParentBounds(true);
    m_releaseMode.param = Limit::kReleaseMode;
    m_releaseMode.labels = {"Auto", "Manual"};
    layoutControls();
}

void AestraLimitEditor::setPlatformBridge(NUIPlatformBridge* bridge) {
    AestraPanelWindow::setPlatformBridge(bridge);
}

void AestraLimitEditor::layoutControls() {
    const auto b = getBounds();
    m_origin = {b.x, b.y + headerHeight()};
    const float ox = m_origin.x, oy = m_origin.y;
    m_well = NUIRect(ox + 12.0f, oy + 36.0f, 468.0f, 208.0f); // a 24 px row above it holds the readout
    m_meterRects[0] = NUIRect(ox + 510.0f, oy + 28.0f, 10.0f, 216.0f);
    m_meterRects[1] = NUIRect(ox + 538.0f, oy + 28.0f, 10.0f, 216.0f);

    m_board.clear();
    m_board.addHeader(NUIRect(ox + 12.0f, oy + 272.0f, 96.0f, 12.0f), "Ceiling");
    m_board.place({Limit::kCeiling, "Ceiling", EditorKit::KnobSize::Large}, {ox + 20.0f, oy + 292.0f});
    m_board.addHeader(NUIRect(ox + 124.0f, oy + 272.0f, 384.0f, 12.0f), "Release");
    m_board.place({Limit::kRelease, "Release"}, {ox + 316.0f, oy + 292.0f});
    m_releaseMode.rect = NUIRect(ox + 124.0f, oy + 292.0f, 176.0f, 24.0f);
}

void AestraLimitEditor::onUpdate(double deltaTime) {
    AestraPanelWindow::onUpdate(deltaTime);
    m_meterTimer += deltaTime;
    if (m_meterTimer < 1.0 / 30.0) return;
    m_history.update(m_meterTimer);
    m_meterTimer = 0.0;
    if (auto limit = std::dynamic_pointer_cast<Limit>(m_instance)) {
        const float gr = std::clamp(limit->getGainReductionDb(), 0.0f, 48.0f);
        m_grDisplayDb = smoothMeter(m_grDisplayDb, gr, 0.60f, 0.15f);
        m_inputDisplay = smoothMeter(m_inputDisplay, std::clamp(limit->getInputLevel(), 0.0f, 16.0f), 0.55f, 0.16f);
        m_outputDisplay = smoothMeter(m_outputDisplay, std::clamp(limit->getOutputLevel(), 0.0f, 16.0f), 0.55f, 0.16f);
    }
    repaint();
}

void AestraLimitEditor::drawPicture(NUIRenderer& renderer, bool bypassed) {
    const auto c = EditorKit::emberColors();
    const NUIRect& w = m_well;
    EditorKit::drawWell(renderer, w);
    const float mid = w.y + w.height * 0.5f, amp = (w.height * 0.5f - 6.0f) / kTallest;
    const float x0 = w.x + 14.0f;
    renderer.fillRect(NUIRect(x0, std::round(mid), w.width - 28.0f, 1.0f), c.gridMajor);

    // The wave that came out, with what the ceiling shaved off it left standing in amber.
    for (size_t i = 0; i < kColumns; ++i) {
        const auto& column = m_history.at(kColumns - 1 - i);
        const float out = std::min(column.outPeak(), kTallest), in = std::min(column.inPeak(), kTallest);
        const float x = x0 + static_cast<float>(i) * 2.0f;
        const bool shaved = !bypassed && in > out * 1.012f; // a tenth of a dB
        if (shaved) {
            renderer.fillRect(NUIRect(x, mid - in * amp, 2.0f, (in - out) * amp), c.warn);
            renderer.fillRect(NUIRect(x, mid + out * amp, 2.0f, (in - out) * amp), c.warn);
        }
        if (out > 0.0f)
            renderer.fillRect(NUIRect(x, mid - out * amp, 2.0f, 2.0f * out * amp),
                              bypassed ? c.inkOff : shaved ? c.meter : c.meter.withAlpha(0.62f));
    }
    const float ceil = ceilingDb(m_instance->getParameter(Limit::kCeiling));
    const float reach = std::pow(10.0f, ceil / 20.0f) * amp;
    for (float side : {-1.0f, 1.0f})
        renderer.fillRect(NUIRect(x0, std::round(mid + side * reach), w.width - 28.0f, 1.0f), bypassed ? c.inkOff : c.ink);
    m_handle.draw(renderer, {w.right() - 14.0f, mid - reach}, hoverPoint(), bypassed);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "Ceiling %.1f dB", static_cast<double>(ceil));
    EditorKit::drawTextLeft(renderer, buf, w.x, w.y - 14.0f, 13.0f, c.inkSoft);

    // The current reduction sits in the row above the well, never on the wave.
    std::snprintf(buf, sizeof(buf), "%.1f dB", bypassed ? 0.0 : -static_cast<double>(m_grDisplayDb));
    const float rowY = w.y - 14.0f;
    EditorKit::drawTextRight(renderer, buf, w.right(), rowY, 16.0f, !bypassed && m_grDisplayDb > 0.05f ? c.warn : c.ink);
    EditorKit::drawTextRight(renderer, "Shaved off", w.right() - renderer.measureText(buf, 16.0f).width - 10.0f, rowY, 11.0f,
                             c.inkMuted);
}

void AestraLimitEditor::drawMeters(NUIRenderer& renderer, bool bypassed) {
    const auto c = EditorKit::emberColors();
    const float inDb = levelDb(m_inputDisplay), outDb = levelDb(m_outputDisplay);
    EditorKit::drawVerticalMeter(renderer, m_meterRects[0], inDb, EditorKit::MeterKind::Level, bypassed);
    EditorKit::drawVerticalMeter(renderer, m_meterRects[1], outDb, EditorKit::MeterKind::Level, bypassed);
    const char* names[2] = {"In", "Out"};
    const float values[2] = {std::max(inDb, -99.9f), std::max(outDb, -99.9f)};
    for (int i = 0; i < 2; ++i) {
        const NUIRect& m = m_meterRects[i];
        const float cx = m.x + m.width * 0.5f;
        renderer.drawTextCentered(names[i], NUIRect(cx - 14.0f, m.y - 19.0f, 28.0f, 20.0f), 9.0f, c.inkMuted);
        char buf[16];
        // Whole numbers from -10 down: with a decimal the two would touch.
        std::snprintf(buf, sizeof(buf), values[i] > -9.95f ? "%.1f" : "%.0f", static_cast<double>(values[i]));
        renderer.drawTextCentered(buf, NUIRect(cx - 14.0f, m.bottom() + 4.0f, 28.0f, 20.0f), 10.0f, c.ink);
    }
    for (int t : {0, -12, -24, -48}) {
        const float y = m_meterRects[0].bottom() - 1.0f - (m_meterRects[0].height - 2.0f) * (static_cast<float>(t) + 48.0f) / 48.0f;
        EditorKit::drawTextRight(renderer, std::to_string(t), m_meterRects[0].x - 6.0f, y, 9.0f, c.inkMuted);
    }
    // The ceiling as a line across the Out meter.
    const float ceil = ceilingDb(m_instance->getParameter(Limit::kCeiling));
    const NUIRect& o = m_meterRects[1];
    const float cy = o.bottom() - 1.0f - (o.height - 2.0f) * ((ceil + 48.0f) / 48.0f);
    renderer.fillRect(NUIRect(o.x - 4.0f, std::round(cy) - 1.0f, 18.0f, 2.0f), bypassed ? c.inkOff : c.secondary);
    EditorKit::drawTextLeft(renderer, "ceiling", o.right() + 8.0f, cy, 9.0f, c.inkMuted);
}

void AestraLimitEditor::drawContent(NUIRenderer& renderer, const NUIRect& contentRect) {
    (void)contentRect;
    if (!m_instance) return;
    layoutControls();
    const auto c = EditorKit::emberColors();
    const bool bypassed = EditorKit::isBypassed(*m_instance, Limit::kBypass);
    const bool manual = m_instance->getParameter(Limit::kReleaseMode) > 0.5f;
    m_board.setEnabled(Limit::kRelease, manual);
    drawPicture(renderer, bypassed);
    drawMeters(renderer, bypassed);
    m_releaseMode.draw(renderer, *m_instance, hoverPoint(), bypassed);
    EditorKit::drawTextLeft(renderer, manual ? "Release applies" : "Release applies in Manual", m_origin.x + 124.0f,
                            m_origin.y + 330.0f, 11.0f, c.inkMuted);
    m_board.draw(renderer, *m_instance, hoverPoint(), knobDragParam(), bypassed);
}

void AestraLimitEditor::collectHints(std::vector<Hint>& hints) const {
    const auto what = [](uint32_t id) -> const char* {
        switch (id) {
        case Limit::kCeiling: return "Ceiling\nThe loudest it is allowed to get";
        case Limit::kRelease: return "Release\nHow fast the level comes back up";
        case Limit::kReleaseMode: return "Auto or Manual release\nAuto follows the sound";
        default: return nullptr;
        }
    };
    const auto add = [&](const NUIRect& area, uint32_t id) {
        if (const char* text = what(id)) hints.push_back({area, text});
    };
    for (const auto& cell : m_board.cells()) add(cell.rect, cell.spec.param);
    add(m_releaseMode.rect, m_releaseMode.param);
}

bool AestraLimitEditor::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible()) return false;
    if (AestraPanelWindow::onMouseEvent(event)) return true;
    if (!m_instance) return false;
    layoutControls();

    if (event.pressed && event.button == NUIMouseButton::Left && m_releaseMode.onPress(*m_instance, event.position)) {
        setDirty();
        return true;
    }

    if (m_handle.onMouse(
            event,
            [&](float, float) { // the line follows the pointer: its height is the ceiling as a level
                const float mid = m_well.y + m_well.height * 0.5f, amp = (m_well.height * 0.5f - 6.0f) / kTallest;
                const float db = levelDb(std::max(1.0e-3f, (mid - event.position.y) / amp));
                m_instance->setParameter(Limit::kCeiling, std::clamp((db + 24.0f) / 24.0f, 0.0f, 1.0f));
            },
            [&] { EditorKit::resetParameter(*m_instance, Limit::kCeiling); })) {
        setDirty();
        return true;
    }

    // Knob vertical drag (rotary -> cursor capture); Release is only live in Manual.
    const bool manual = m_instance->getParameter(Limit::kReleaseMode) > 0.5f;
    std::vector<KnobTarget> knobs;
    for (const auto& cell : m_board.cells())
        if (cell.spec.param != Limit::kRelease || manual) knobs.push_back({cell.rect, cell.spec.param});
    const auto get = [this](uint32_t id) { return m_instance->getParameter(id); };
    const auto set = [this](uint32_t id, float v) { m_instance->setParameter(id, v); };
    if (handleKnobDrag(event, knobs.data(), knobs.size(), kDragRangePx, get, set)) return true;

    return consumeInsideBounds(event);
}

void AestraLimitEditor::onResize(int width, int height) {
    AestraPanelWindow::onResize(width, height);
    layoutControls();
}

} // namespace AestraUI
