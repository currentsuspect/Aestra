// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraLFOEditor.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "Plugin/AestraLFO.h"
#include "PluginEditorKit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace AestraUI {

namespace {
using LFO = Aestra::Audio::Plugins::AestraLFO;

constexpr float kDragRangePx = 160.0f;
constexpr float kPi = 3.14159265358979323846f;

// One cycle of each wave at phase p in 0..1, -1..+1 (S&H is four held steps).
float waveAt(int wave, float p) {
    p = p - std::floor(p);
    switch (wave) {
    case 0: return std::cos(2.0f * kPi * p);
    case 1: return 1.0f - 4.0f * std::min(p, 1.0f - p);
    case 2: return 1.0f - 2.0f * p;
    case 3: return -1.0f + 2.0f * p;
    case 4: return p < 0.5f ? 1.0f : -1.0f;
    default: {
        static const float kSteps[4] = {0.6f, -0.4f, 0.9f, -0.8f};
        return kSteps[std::min(3, static_cast<int>(p * 4.0f))];
    }
    }
}

constexpr double kPastSeconds = 1.9, kComingSeconds = 0.9;
constexpr size_t kColumns = 112;

// Divisions in beats, in the plugins' index order (AestraDelay / AestraLFO share the table).
float divisionBeats(int index) {
    static const float kBeats[13] = {4.0f, 2.0f, 1.0f, 0.25f, 0.5f, 0.125f, 3.0f, 1.5f, 0.75f, 0.375f,
                                     2.0f / 3.0f, 1.0f / 3.0f, 1.0f / 6.0f};
    return kBeats[std::clamp(index, 0, 12)];
}

} // namespace

AestraLFOEditor::AestraLFOEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance)
    : m_instance(std::move(instance)), m_history(m_instance, kColumns, kPastSeconds / kColumns), m_levels(kColumns, 1.0f) {
    setId("AestraLFOEditor");
    setPanelTitle("LFO");
    setTwoRowHeader(true);
    setSize(kWinW, kWinH);
    setEnforceParentBounds(true);
    m_target.param = LFO::kTarget;
    m_target.labels = {"Volume", "Pan", "Cutoff"};
    m_sync.param = LFO::kSyncMode;
    m_sync.labels = {"Free", "Sync"};
    m_wave.param = LFO::kWave;
    m_wave.labels = {"Sine", "Triangle", "Saw Down", "Saw Up", "Square", "S&H"};
    m_wave.glyph = [](NUIRenderer& r, int wave, float x, float cy, NUIColor col) {
        NUIPoint pts[17];
        // The sine mark is one full sine cycle, so it reads differently from the Triangle's V.
        for (int k = 0; k <= 16; ++k) {
            const float p = static_cast<float>(k) / 16.0f;
            const float v = wave == 0 ? std::sin(2.0f * kPi * p) : waveAt(wave, p);
            pts[k] = {x + static_cast<float>(k), cy - v * 4.0f};
        }
        r.drawPolyline(pts, 17, 1.5f, col);
    };
    m_division.param = LFO::kNoteDivision;
    m_division.labels = EditorKit::noteDivisionLabels();
    m_division.order = EditorKit::noteDivisionMenuOrder();
    layoutControls();
}

void AestraLFOEditor::setPlatformBridge(NUIPlatformBridge* bridge) {
    AestraPanelWindow::setPlatformBridge(bridge);
}

void AestraLFOEditor::layoutControls() {
    const auto b = getBounds();
    const float ox = b.x, oy = b.y + headerHeight();
    m_target.rect = NUIRect(ox + 12.0f, oy + 12.0f, 240.0f, 24.0f);
    m_sync.rect = NUIRect(ox + 420.0f, oy + 12.0f, 128.0f, 24.0f);
    m_wave.rect = NUIRect(ox + 12.0f, oy + 44.0f, 536.0f, 24.0f);
    m_well = NUIRect(ox + 12.0f, oy + 76.0f, 536.0f, 180.0f);

    using K = EditorKit::EmberKnobBoard;
    m_board.clear();
    m_board.layoutRow({ox + 12.0f, oy + 268.0f}, 536.0f,
                      {K::Group{"Rate", {{LFO::kRateHz, "Rate"}, K::slot(96.0f)}},
                       K::Group{"Shape", {{LFO::kDepth, "Depth"}, {LFO::kPhase, "Phase"}, {LFO::kSmooth, "Smooth"}}}});
    // The Division menu sits in the slot after the Rate knob: a caption, then the control.
    const NUIRect slot = m_board.rectOf(EditorKit::kNoParam);
    m_division.rect = NUIRect(slot.x, slot.y + 16.0f, slot.width, 24.0f);
}

void AestraLFOEditor::onUpdate(double deltaTime) {
    AestraPanelWindow::onUpdate(deltaTime);
    m_meterTimer += deltaTime;
    if (m_meterTimer < 1.0 / 30.0) return;
    m_history.update(m_meterTimer);
    m_meterTimer = 0.0;
    if (auto lfo = std::dynamic_pointer_cast<LFO>(m_instance))
        m_level = std::clamp(lfo->getLfoLevel(), 0.0f, 1.0f);
    const size_t fresh = static_cast<size_t>(std::min<uint64_t>(m_history.count() - m_seen, kColumns));
    m_seen = m_history.count();
    std::rotate(m_levels.begin(), m_levels.begin() + static_cast<std::ptrdiff_t>(fresh), m_levels.end());
    std::fill(m_levels.end() - static_cast<std::ptrdiff_t>(fresh), m_levels.end(), m_level);
    float loudest = 0.02f;
    for (size_t i = 0; i < kColumns; ++i) loudest = std::max(loudest, m_history.at(i).inPeak());
    m_scale += (loudest - m_scale) * (loudest > m_scale ? 0.5f : 0.03f);
    repaint();
}

void AestraLFOEditor::drawPicture(NUIRenderer& renderer, bool bypassed) {
    const auto c = EditorKit::emberColors();
    const NUIRect& w = m_well;
    EditorKit::drawWell(renderer, w);

    const bool synced = m_instance->getParameter(LFO::kSyncMode) > 0.5f;
    const int target = std::clamp(static_cast<int>(std::lround(m_instance->getParameter(LFO::kTarget) * 2.0f)), 0, 2);
    const int wave = std::clamp(static_cast<int>(std::lround(m_instance->getParameter(LFO::kWave) * 5.0f)), 0, 5);
    const int div = LFO::noteDivisionIndexFromParam(m_instance->getParameter(LFO::kNoteDivision));
    // The tempo the plugin itself is running at (the host sets it). With no plugin to ask, no tempo is shown and the
    // synced shape is drawn at one cycle per beat.
    const auto lfo = std::dynamic_pointer_cast<LFO>(m_instance);
    const bool haveBpm = static_cast<bool>(lfo);
    const float bpm = lfo ? lfo->getBPM() : 120.0f;
    const float hz = synced ? 1.0f / (divisionBeats(div) * 60.0f / bpm)
                            : LFO::rateHzFromNorm(m_instance->getParameter(LFO::kRateHz));
    const float period = 1.0f / hz;
    const float depth = m_instance->getParameter(LFO::kDepth);
    const float phase = m_instance->getParameter(LFO::kPhase);
    const float tau = LFO::smoothMsFromNorm(m_instance->getParameter(LFO::kSmooth)) * 0.001f;

    const float gx0 = w.x + 44.0f, gw = w.width - 56.0f, gy0 = w.y + 14.0f, gh = w.height - 40.0f;
    const char* top[3] = {"100%", "L", "20 kHz"};
    const char* bottom[3] = {"0%", "R", "-6 oct"};
    EditorKit::drawTextRight(renderer, top[target], w.x + 38.0f, gy0 + 2.0f, 9.0f, c.inkMuted);
    EditorKit::drawTextRight(renderer, bottom[target], w.x + 38.0f, gy0 + gh - 2.0f, 9.0f, c.inkMuted);
    renderer.fillRect(NUIRect(gx0, std::round(target == 1 ? gy0 + gh * 0.5f : gy0 + gh), gw, 1.0f), c.gridMajor);
    const auto tx = [&](double seconds) { // 0 is now
        return gx0 + gw * static_cast<float>((seconds + kPastSeconds) / (kPastSeconds + kComingSeconds));
    };

    // The sound that has passed under the shape: as it came (bone) and as it left (teal). Pan shows left up, right down.
    const float barW = tx(m_history.columnSeconds()) - tx(0.0);
    const auto tall = [&](float level) { return std::min(1.0f, level / m_scale) * gh * 0.96f; };
    for (size_t age = 0; age < kColumns; ++age) {
        const auto& column = m_history.at(age);
        const float x = tx(-static_cast<double>(age + 1) * m_history.columnSeconds());
        const auto bar = [&](float left, float right, NUIColor color) {
            const float up = tall(left) * (target == 1 ? 0.5f : 1.0f), down = target == 1 ? tall(right) * 0.5f : 0.0f;
            const float floor = target == 1 ? gy0 + gh * 0.5f : gy0 + gh;
            if (up + down > 0.5f) renderer.fillRect(NUIRect(x, floor - up, barW - 1.0f, up + down), color);
        };
        if (target == 1) {
            bar(column.in[0], column.in[1], c.inkSoft.withAlpha(0.2f));
            bar(column.out[0], column.out[1], bypassed ? c.inkOff : c.meter.withAlpha(0.8f));
        } else {
            bar(column.inPeak(), 0.0f, c.inkSoft.withAlpha(0.2f));
            bar(column.outPeak(), 0.0f, bypassed ? c.inkOff : c.meter.withAlpha(0.8f));
        }
    }

    // The shape itself, from where the plugin says it is now: solid where it has been, thin where it is going.
    // Volume and Cutoff hang down from the top by (1 - level) x Depth; Pan swings about the middle.
    const auto yOf = [&](float level) {
        const float out = target == 1 ? 0.5f - 0.5f * (2.0f * level - 1.0f) * depth : depth * (1.0f - level);
        return gy0 + out * gh;
    };
    constexpr int kPast = 380, kComing = 180;
    const bool random = wave == 5;
    const float now = lfo ? lfo->getCyclePhase() : phase;
    std::array<NUIPoint, kPast + kComing + 1> pts;
    const double dt = (kPastSeconds + kComingSeconds) / (kPast + kComing);
    float y = waveAt(wave, now + static_cast<float>(-kPastSeconds / period));
    if (tau > 0.0f) // let the slew settle before the first point
        for (int i = -200; i < 0; ++i)
            y += (waveAt(wave, now + static_cast<float>((-kPastSeconds + i * dt) / period)) - y) *
                 (1.0f - std::exp(-static_cast<float>(dt) / tau));
    for (int i = 0; i <= kPast + kComing; ++i) {
        const double s = -kPastSeconds + i * dt;
        float level;
        if (random) { // sample and hold cannot be foretold: draw what was, column by column
            const auto age = static_cast<size_t>(std::max(0.0, -s) / m_history.columnSeconds());
            level = m_levels[kColumns - 1 - std::min(age, kColumns - 1)];
        } else {
            y += (waveAt(wave, now + static_cast<float>(s / period)) - y) *
                 (tau > 0.0f ? 1.0f - std::exp(-static_cast<float>(dt) / tau) : 1.0f);
            level = 0.5f + 0.5f * y;
        }
        pts[static_cast<size_t>(i)] = {tx(s), yOf(level)};
    }
    renderer.drawPolyline(pts.data(), kPast + 1, 2.0f, bypassed ? c.inkOff : c.ink);
    if (!random) renderer.drawPolyline(pts.data() + kPast, kComing + 1, 1.2f, c.inkMuted);
    renderer.fillRect(NUIRect(std::round(tx(0.0)), gy0 - 6.0f, 1.0f, gh + 6.0f), c.inkSoft);
    renderer.fillCircle({tx(0.0), pts[kPast].y}, 5.0f, bypassed ? c.inkOff : c.ink);
    EditorKit::drawTextLeft(renderer, "Now", tx(0.0) + 6.0f, w.bottom() - 11.0f, 10.0f, c.inkMuted);

    char buf[64];
    const std::string& divName = EditorKit::noteDivisionLabels()[static_cast<size_t>(div)];
    if (synced && haveBpm)
        std::snprintf(buf, sizeof(buf), "%s - %.2f s at %d BPM", divName.c_str(), static_cast<double>(period),
                      static_cast<int>(std::lround(bpm)));
    else if (synced) std::snprintf(buf, sizeof(buf), "%s", divName.c_str());
    else std::snprintf(buf, sizeof(buf), "%.2f Hz - %.2f s", static_cast<double>(hz), static_cast<double>(period));
    EditorKit::drawTextLeft(renderer, buf, gx0, w.bottom() - 11.0f, 11.0f, c.inkMuted);
}

void AestraLFOEditor::drawContent(NUIRenderer& renderer, const NUIRect& contentRect) {
    (void)contentRect;
    if (!m_instance) return;
    layoutControls();
    const auto c = EditorKit::emberColors();
    const bool bypassed = EditorKit::isBypassed(*m_instance, LFO::kBypass);
    const bool synced = m_instance->getParameter(LFO::kSyncMode) > 0.5f;
    m_target.draw(renderer, *m_instance, hoverPoint(), bypassed);
    m_sync.draw(renderer, *m_instance, hoverPoint(), bypassed);
    m_wave.draw(renderer, *m_instance, hoverPoint(), bypassed);
    drawPicture(renderer, bypassed);

    m_board.setEnabled(LFO::kRateHz, !synced);
    m_board.setValueText(LFO::kRateHz, synced ? "Sync" : "");
    m_division.enabled = synced;
    m_board.draw(renderer, *m_instance, hoverPoint(), knobDragParam(), bypassed);
    EditorKit::drawTextLeft(renderer, "Division", m_division.rect.x, m_division.rect.y - 10.0f, 11.0f,
                            c.inkSoft);
    m_division.draw(renderer, *m_instance, hoverPoint(), bypassed);
}

void AestraLFOEditor::drawOverlay(NUIRenderer& renderer) {
    if (m_instance) m_division.drawMenu(renderer, *m_instance, hoverPoint(), getBounds());
}

void AestraLFOEditor::collectHints(std::vector<Hint>& hints) const {
    if (m_division.open) return;
    const auto what = [](uint32_t id) -> const char* {
        switch (id) {
        case LFO::kTarget: return "Target\nWhat the movement changes";
        case LFO::kWave: return "Wave\nThe shape of the movement";
        case LFO::kSyncMode: return "Free or Sync\nSync follows the song's tempo";
        case LFO::kRateHz: return "Rate\nHow fast it moves";
        case LFO::kNoteDivision: return "Note length\nOne round of the movement, in the song's tempo";
        case LFO::kDepth: return "Depth\nHow far it moves";
        case LFO::kPhase: return "Phase\nWhere in the wave it starts";
        case LFO::kSmooth: return "Smooth\nRounds off sharp corners, so jumps do not click";
        default: return nullptr;
        }
    };
    const auto add = [&](const NUIRect& area, uint32_t id) {
        if (const char* text = what(id)) hints.push_back({area, text});
    };
    for (const auto& cell : m_board.cells()) add(cell.rect, cell.spec.param);
    add(m_target.rect, m_target.param);
    add(m_wave.rect, m_wave.param);
    add(m_sync.rect, m_sync.param);
    if (m_division.enabled) add(m_division.rect, m_division.param);
}

bool AestraLFOEditor::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible()) return false;
    if (AestraPanelWindow::onMouseEvent(event)) return true;
    if (!m_instance) return false;
    layoutControls();

    if (m_division.onMouse(event, *m_instance, getBounds())) {
        setDirty();
        return true;
    }
    if (event.pressed && event.button == NUIMouseButton::Left &&
        (m_target.onPress(*m_instance, event.position) || m_sync.onPress(*m_instance, event.position) ||
         m_wave.onPress(*m_instance, event.position))) {
        setDirty();
        return true;
    }

    const bool synced = m_instance->getParameter(LFO::kSyncMode) > 0.5f;
    std::vector<KnobTarget> knobs;
    for (const auto& cell : m_board.cells())
        if (cell.spec.param != EditorKit::kNoParam && (cell.spec.param != LFO::kRateHz || !synced))
            knobs.push_back({cell.rect, cell.spec.param});
    const auto get = [this](uint32_t id) { return m_instance->getParameter(id); };
    const auto set = [this](uint32_t id, float v) { m_instance->setParameter(id, v); };
    if (handleKnobDrag(event, knobs.data(), knobs.size(), kDragRangePx, get, set)) return true;

    return consumeInsideBounds(event);
}

void AestraLFOEditor::onResize(int width, int height) {
    AestraPanelWindow::onResize(width, height);
    layoutControls();
}

} // namespace AestraUI
