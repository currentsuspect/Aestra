// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraDeEsserEditor.h"

#include "NUIRenderer.h"
#include "Plugin/AestraDeEsser.h"
#include "PluginEditorKit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace AestraUI {

namespace {
using DeEsser = Aestra::Audio::Plugins::AestraDeEsser;

constexpr float kDragRangePx = 160.0f;
constexpr size_t kColumns = 130; // two pixels each
constexpr double kShownSeconds = 2.6;
} // namespace

AestraDeEsserEditor::AestraDeEsserEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance)
    : m_instance(std::move(instance)), m_history(m_instance, kColumns, kShownSeconds / kColumns), m_sides(m_instance), m_takenAway(kColumns) {
    setId("AestraDeEsserEditor");
    setPanelTitle("De-Esser");
    setTwoRowHeader(true);
    setSize(kWinW, kWinH);
    setEnforceParentBounds(true);
    m_listen.param = DeEsser::kListen;
    m_listen.labels = {"Voice", "Taken away"};
    layoutControls();
}

void AestraDeEsserEditor::layoutControls() {
    const auto b = getBounds();
    const float ox = b.x, oy = b.y + headerHeight();
    m_voiceWell = NUIRect(ox + 12.0f, oy + 32.0f, 276.0f, 200.0f);
    m_spectrumWell = NUIRect(ox + 300.0f, oy + 32.0f, 328.0f, 200.0f);
    m_plot = NUIRect(m_spectrumWell.x + 8.0f, m_spectrumWell.y + 8.0f, m_spectrumWell.width - 16.0f,
                     m_spectrumWell.height - 28.0f);

    using K = EditorKit::EmberKnobBoard;
    constexpr auto kLarge = EditorKit::KnobSize::Large;
    m_board.clear();
    m_board.layoutRow({ox + 12.0f, oy + 244.0f}, 400.0f,
                      {K::Group{"The s", {{DeEsser::kAmount, "Amount", kLarge},
                                          {DeEsser::kFrequency, "Frequency", kLarge},
                                          {DeEsser::kSensitivity, "Sensitivity", kLarge, true}}}});
    m_board.addHeader(NUIRect(ox + 428.0f, oy + 244.0f, 200.0f, 12.0f), "You hear");
    m_listen.rect = NUIRect(ox + 428.0f, oy + 264.0f, 200.0f, 24.0f);
}

void AestraDeEsserEditor::onUpdate(double deltaTime) {
    AestraPanelWindow::onUpdate(deltaTime);
    m_meterTimer += deltaTime;
    if (m_meterTimer < 1.0 / 30.0) return;
    m_history.update(m_meterTimer);
    const bool listening = m_instance && m_instance->getParameter(DeEsser::kListen) > 0.5f;
    for (; m_marked < m_history.count(); ++m_marked) m_takenAway[m_marked % kColumns] = listening;
    m_sides.update(m_meterTimer);
    m_meterTimer = 0.0;
    if (auto deEsser = std::dynamic_pointer_cast<DeEsser>(m_instance)) {
        const float now = m_history.running() ? -deEsser->getReductionDb() : 0.0f; // a stopped plugin turns nothing down
        m_turnedDownDb += (now - m_turnedDownDb) * (now > m_turnedDownDb ? 0.7f : 0.12f);
    }
    float loudest = 0.05f;
    for (size_t i = 0; i < kColumns; ++i) loudest = std::max(loudest, m_history.at(i).inPeak());
    m_loudest += (loudest - m_loudest) * (loudest > m_loudest ? 0.5f : 0.05f);
    repaint();
}

void AestraDeEsserEditor::drawVoice(NUIRenderer& renderer, bool bypassed) {
    const auto c = EditorKit::emberColors();
    const NUIRect& w = m_voiceWell;
    EditorKit::drawWell(renderer, w);
    const float mid = w.y + w.height * 0.5f, amp = (w.height * 0.5f - 10.0f) / std::max(0.05f, m_loudest);
    const float x0 = w.x + 8.0f;
    renderer.fillRect(NUIRect(x0, std::round(mid), 2.0f * kColumns, 1.0f), c.gridMajor);
    for (size_t i = 0; i < kColumns; ++i) {
        const size_t age = kColumns - 1 - i;
        const auto& column = m_history.at(age);
        const bool listening = age < m_marked && m_takenAway[(m_marked - 1 - age) % kColumns];
        const float in = std::min(column.inPeak(), m_loudest) * amp;
        // While listening to what is taken away, the output was what was taken.
        const float out = std::min(listening ? std::max(0.0f, in - column.outPeak() * amp) : column.outPeak() * amp, in);
        const float x = x0 + static_cast<float>(i) * 2.0f;
        const float kept = bypassed ? in : out;
        if (in - kept > 0.5f) {
            renderer.fillRect(NUIRect(x, mid - in, 2.0f, in - kept), c.warn);
            renderer.fillRect(NUIRect(x, mid + kept, 2.0f, in - kept), c.warn);
        }
        if (kept > 0.0f)
            renderer.fillRect(NUIRect(x, mid - kept, 2.0f, 2.0f * kept), (bypassed ? c.inkOff : c.meter).withAlpha(0.7f));
    }

    char text[24];
    std::snprintf(text, sizeof(text), "%.1f dB", bypassed ? 0.0 : -static_cast<double>(m_turnedDownDb));
    const float rowY = w.y - 14.0f;
    EditorKit::drawTextRight(renderer, text, w.right(), rowY, 16.0f, !bypassed && m_turnedDownDb > 0.05f ? c.warn : c.ink);
    EditorKit::drawTextRight(renderer, "Turned down", w.right() - renderer.measureText(text, 16.0f).width - 10.0f, rowY, 11.0f,
                             c.inkMuted);
}

void AestraDeEsserEditor::drawSpectrum(NUIRenderer& renderer, bool bypassed, bool listening) {
    const auto c = EditorKit::emberColors();
    const NUIRect& p = m_plot;
    EditorKit::drawWell(renderer, m_spectrumWell);
    EditorKit::drawFrequencyGrid(renderer, NUIRect(p.x, p.y, p.width, p.height + 20.0f));
    const auto in = EditorKit::heightsOf(m_sides.in(), -78.0f, -20.0f);
    const auto out = EditorKit::heightsOf(m_sides.out(), -78.0f, -20.0f);
    if (listening && !bypassed) {
        EditorKit::fillBetween(renderer, p, out, {}, c.warn.withAlpha(0.5f));
    } else {
        if (!bypassed) EditorKit::fillBetween(renderer, p, in, EditorKit::lowerOf(in, out), c.warn.withAlpha(0.6f));
        EditorKit::fillBetween(renderer, p, out, {}, (bypassed ? c.inkOff : c.meter).withAlpha(0.3f));
        EditorKit::strokeCurve(renderer, p, out, 1.8f, bypassed ? c.inkOff : c.meter);
    }
    if (!bypassed) EditorKit::strokeCurve(renderer, p, in, 1.0f, c.inkSoft.withAlpha(0.55f));

    const float x = EditorKit::logFrequencyX(DeEsser::frequencyHz(m_instance->getParameter(DeEsser::kFrequency)), p.x, p.width);
    renderer.fillRect(NUIRect(std::round(x), p.y, 1.0f, p.height), bypassed ? c.inkOff : c.ink);
    m_handle.draw(renderer, {x, p.y + 18.0f}, hoverPoint(), bypassed);
}

void AestraDeEsserEditor::drawContent(NUIRenderer& renderer, const NUIRect& contentRect) {
    (void)contentRect;
    if (!m_instance) return;
    layoutControls();
    const auto c = EditorKit::emberColors();
    const bool bypassed = EditorKit::isBypassed(*m_instance, DeEsser::kBypass);
    const bool listening = m_instance->getParameter(DeEsser::kListen) > 0.5f;
    drawVoice(renderer, bypassed);
    drawSpectrum(renderer, bypassed, listening);
    EditorKit::drawLegend(renderer, m_spectrumWell.right(), m_spectrumWell.y - 14.0f,
                          {{c.meter, "Your voice"}, {c.warn, "Taken away"}});
    m_board.draw(renderer, *m_instance, hoverPoint(), knobDragParam(), bypassed);
    m_listen.draw(renderer, *m_instance, hoverPoint(), bypassed);
}

void AestraDeEsserEditor::collectHints(std::vector<Hint>& hints) const {
    const auto what = [](uint32_t id) -> const char* {
        switch (id) {
        case DeEsser::kAmount: return "Amount\nThe most a sharp s is turned down";
        case DeEsser::kFrequency: return "Frequency\nOnly the sound above this is turned down";
        case DeEsser::kSensitivity: return "Sensitivity\nUp catches softer s sounds too";
        case DeEsser::kListen: return "You hear\nTaken away plays only the s sounds that are removed";
        default: return nullptr;
        }
    };
    const auto add = [&](const NUIRect& area, uint32_t id) {
        if (const char* text = what(id)) hints.push_back({area, text});
    };
    for (const auto& cell : m_board.cells()) add(cell.rect, cell.spec.param);
    add(m_listen.rect, m_listen.param);
}

bool AestraDeEsserEditor::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible()) return false;
    if (AestraPanelWindow::onMouseEvent(event)) return true;
    if (!m_instance) return false;
    layoutControls();

    if (event.pressed && event.button == NUIMouseButton::Left && m_listen.onPress(*m_instance, event.position)) {
        setDirty();
        return true;
    }
    if (m_handle.onMouse(
            event,
            [&](float dx, float) { // the picture spans three decades, the knob 3 to 10 kHz
                const float moved = dx / m_plot.width * 3.0f / std::log10(10.0f / 3.0f);
                m_instance->setParameter(DeEsser::kFrequency,
                                         std::clamp(m_instance->getParameter(DeEsser::kFrequency) + moved, 0.0f, 1.0f));
            },
            [&] { EditorKit::resetParameter(*m_instance, DeEsser::kFrequency); })) {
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

void AestraDeEsserEditor::onResize(int width, int height) {
    AestraPanelWindow::onResize(width, height);
    layoutControls();
}

} // namespace AestraUI
