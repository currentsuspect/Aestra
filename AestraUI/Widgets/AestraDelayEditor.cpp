// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraDelayEditor.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "Plugin/AestraDelay.h"
#include "PluginEditorKit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace AestraUI {

namespace {
using Delay = Aestra::Audio::Plugins::AestraDelay;

constexpr float kDragRangePx = 160.0f;
constexpr double kShownSeconds = 3.4;
constexpr size_t kColumns = 304; // two pixels each
constexpr int kMostHops = 14;

} // namespace

AestraDelayEditor::AestraDelayEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance)
    : m_instance(std::move(instance)), m_history(m_instance, kColumns, kShownSeconds / kColumns) {
    setId("AestraDelayEditor");
    setPanelTitle("Delay");
    setTwoRowHeader(true);
    setSize(kWinW, kWinH);
    setEnforceParentBounds(true);
    m_sync.param = Delay::kSyncMode;
    m_sync.labels = {"Free", "Sync"};
    m_stereoMode.param = Delay::kStereoMode;
    m_stereoMode.labels = {"Stereo", "Ping-Pong"};
    m_division.param = Delay::kNoteDivision;
    m_division.labels = EditorKit::noteDivisionLabels();
    m_division.order = EditorKit::noteDivisionMenuOrder();
    m_mix.param = Delay::kMix;
    m_mix.label = "Mix";
    m_mix.labelWidth = 40.0f;
    layoutControls();
}

void AestraDelayEditor::setPlatformBridge(NUIPlatformBridge* bridge) {
    AestraPanelWindow::setPlatformBridge(bridge);
}

void AestraDelayEditor::layoutControls() {
    const auto b = getBounds();
    const float ox = b.x, oy = b.y + headerHeight();
    m_well = NUIRect(ox + 12.0f, oy + 12.0f, 656.0f, 220.0f);
    m_sync.rect = NUIRect(ox + 12.0f, oy + 244.0f, 128.0f, 24.0f);
    m_division.rect = NUIRect(ox + 148.0f, oy + 244.0f, 96.0f, 24.0f);
    m_stereoMode.rect = NUIRect(ox + 256.0f, oy + 244.0f, 176.0f, 24.0f);
    m_mix.rect = NUIRect(ox + 12.0f, oy + 390.0f, 656.0f, 24.0f);

    using K = EditorKit::EmberKnobBoard;
    constexpr auto kMedium = EditorKit::KnobSize::Medium;
    m_board.clear();
    m_board.layoutRow({ox + 12.0f, oy + 280.0f}, 656.0f,
                      {K::Group{"Time", {{Delay::kTime, "Time"}}},
                       K::Group{"Repeats", {{Delay::kFeedback, "Feedback"}, {Delay::kDamping, "Damping"},
                                            {Delay::kFeedbackHighpass, "Low Cut"}}},
                       K::Group{"Stereo", {{Delay::kStereoShift, "Stereo", kMedium, true}}},
                       K::Group{"Motion", {{Delay::kModDepth, "Mod Depth"}, {Delay::kModRate, "Mod Rate"}}},
                       K::Group{"Output", {{Delay::kOutputTrim, "Output", kMedium, true}}}});
}

float AestraDelayEditor::effectiveMs() const {
    if (auto d = std::dynamic_pointer_cast<Delay>(m_instance)) return d->getEffectiveDelayMs();
    return 10.0f + m_instance->getParameter(Delay::kTime) * 1990.0f;
}

void AestraDelayEditor::onUpdate(double deltaTime) {
    AestraPanelWindow::onUpdate(deltaTime);
    m_repaintTimer += deltaTime;
    if (m_repaintTimer < 1.0 / 30.0) return;
    m_history.update(m_repaintTimer);
    m_repaintTimer = 0.0;
    const uint64_t count = m_history.count(), fresh = std::min<uint64_t>(count - m_seen, kColumns);
    m_seen = count;
    for (uint64_t age = fresh; age-- > 0;) {
        const float level = m_history.at(static_cast<size_t>(age)).inPeak();
        if (m_finder.isHit(level, m_history.columnSeconds(), 0.09)) m_hits.push_back({count - 1 - age, level});
        else if (!m_hits.empty() && count - 1 - age - m_hits.back().column < 3)
            m_hits.back().level = std::max(m_hits.back().level, level); // still rising
    }
    // A hit is done once its last repeat has left the picture (2 s apart at the most).
    const auto keep = static_cast<uint64_t>((kShownSeconds + 2.0 * kMostHops) / m_history.columnSeconds());
    m_hits.erase(std::remove_if(m_hits.begin(), m_hits.end(), [&](const Hit& h) { return count - h.column > keep; }),
                 m_hits.end());
    float loudest = 0.02f;
    for (size_t i = 0; i < kColumns; ++i)
        loudest = std::max({loudest, m_history.at(i).inPeak(), m_history.at(i).outPeak()});
    m_scale += (loudest - m_scale) * (loudest > m_scale ? 0.5f : 0.03f);
    repaint();
}

void AestraDelayEditor::drawPicture(NUIRenderer& renderer, bool bypassed) {
    const auto c = EditorKit::emberColors();
    const NUIRect& w = m_well;
    EditorKit::drawWell(renderer, w);

    const bool synced = m_instance->getParameter(Delay::kSyncMode) > 0.5f;
    const float t = effectiveMs();
    const float shift = m_instance->getParameter(Delay::kStereoShift) * 2.0f - 1.0f;
    const float off = shift * std::min(t * 0.5f, 500.0f);
    const float tL = std::max(t - off, 10.0f), tR = std::max(t + off, 10.0f);
    const float fb = m_instance->getParameter(Delay::kFeedback) * 0.95f;
    const bool pingPong = m_instance->getParameter(Delay::kStereoMode) > 0.5f;

    const float x0 = w.x + 28.0f, across = static_cast<float>(kColumns) * 2.0f;
    const float mid = std::round(w.y + w.height * 0.5f + 8.0f), amp = w.height * 0.36f;
    const auto xOf = [&](double secondsAgo) { return x0 + across * (1.0f - static_cast<float>(secondsAgo / kShownSeconds)); };
    for (int half = 1; half < 7; ++half) {
        const float gx = std::round(xOf(half * 0.5));
        renderer.fillRect(NUIRect(gx, w.y + 36.0f, 1.0f, w.height - 56.0f), c.gridMinor);
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%g s ago", half * 0.5);
        if (half % 2 == 0)
            EditorKit::drawTextLeft(renderer, buf, gx - renderer.measureText(buf, 9.0f).width * 0.5f, w.bottom() - 10.0f,
                                    9.0f, c.inkMuted);
    }
    renderer.fillRect(NUIRect(x0, mid, across, 1.0f), c.gridMajor);
    EditorKit::drawCaps(renderer, "L", w.x + 12.0f, mid - 40.0f, 10.0f, c.inkMuted);
    EditorKit::drawCaps(renderer, "R", w.x + 12.0f, mid + 40.0f, 10.0f, c.inkMuted);

    // Measured: teal is what came out, with your own sound in front of it. Left goes up, right goes down.
    for (size_t i = 0; i < kColumns; ++i) {
        const auto& column = m_history.at(kColumns - 1 - i);
        const float x = x0 + static_cast<float>(i) * 2.0f;
        const auto bar = [&](const float (&level)[2], NUIColor color) {
            const float up = std::min(1.0f, level[0] / m_scale) * amp, down = std::min(1.0f, level[1] / m_scale) * amp;
            if (up + down > 0.5f) renderer.fillRect(NUIRect(x, mid - up, 2.0f, up + down), color);
        };
        if (!bypassed) bar(column.out, c.meter.withAlpha(0.75f));
        bar(column.in, bypassed ? c.inkOff : c.inkSoft);
    }

    // Each hit skips forward like a stone; every landing is a repeat. In ping-pong it crosses over and back, and the two
    // landings of a pair are equally loud.
    const auto skip = [&](const Hit& hit, float firstMs, float secondMs, float side, bool alternate) {
        const double age = static_cast<double>(m_history.count() - 1 - hit.column) * m_history.columnSeconds();
        const auto landing = [&](int n) { return ((n + 1) / 2 * firstMs + n / 2 * secondMs) * 0.001; };
        for (int n = 1; n <= kMostHops; ++n) {
            const double from = age - landing(n - 1), to = age - landing(n); // seconds ago
            const double period = from - to;
            const int fades = alternate ? (n - 1) / 2 * 2 : n - 1;
            const float level = std::min(1.0f, hit.level / m_scale) * std::pow(fb, static_cast<float>(fades));
            if (from <= 0.0 || level < 0.03f) break;
            if (from > kShownSeconds) continue;
            const float flown = to >= 0.0 ? 1.0f : static_cast<float>(from / period);
            const float up = (alternate && n % 2 == 0 ? -1.0f : 1.0f) * side;
            constexpr int kSteps = 20;
            std::array<NUIPoint, kSteps + 1> arc;
            const auto at = [&](float k) {
                return NUIPoint(xOf(from - k * period), mid - up * std::sin(3.14159265f * k) * (level * amp * 0.8f + 10.0f));
            };
            for (int i = 0; i <= kSteps; ++i) arc[static_cast<size_t>(i)] = at(flown * static_cast<float>(i) / kSteps);
            renderer.drawPolyline(arc.data(), kSteps + 1, 1.25f, c.ink.withAlpha(0.2f + 0.5f * level));
            if (flown < 1.0f) renderer.fillCircle(at(flown), 3.0f, c.ink);
        }
    };
    if (!bypassed) {
        for (const Hit& hit : m_hits) {
            if (pingPong) {
                skip(hit, tL, tR, 1.0f, true);
            } else {
                skip(hit, tL, tL, 1.0f, false);
                if (std::fabs(off) > 0.5f) skip(hit, tR, tR, -1.0f, false);
            }
        }
    }

    char head[96];
    if (synced) {
        const auto idx = static_cast<size_t>(Delay::noteDivisionIndexFromParam(m_instance->getParameter(Delay::kNoteDivision)));
        std::snprintf(head, sizeof(head), "%s - %d ms", EditorKit::noteDivisionLabels()[idx].c_str(),
                      static_cast<int>(std::lround(t)));
    } else {
        std::snprintf(head, sizeof(head), "%d ms - Free", static_cast<int>(std::lround(t)));
    }
    EditorKit::drawTextRight(renderer, head, w.right() - 12.0f, w.y + 16.0f, 14.0f, c.ink);
    char sub[64];
    if (pingPong) std::snprintf(sub, sizeof(sub), "Ping-pong, left then right");
    else if (std::fabs(off) > 0.5f)
        std::snprintf(sub, sizeof(sub), "L %d ms - R %d ms", static_cast<int>(std::lround(tL)), static_cast<int>(std::lround(tR)));
    else std::snprintf(sub, sizeof(sub), "L and R together");
    EditorKit::drawTextRight(renderer, sub, w.right() - 12.0f, w.y + 32.0f, 11.0f, c.inkMuted);
    EditorKit::drawLegend(renderer, w.x + 190.0f, w.y + 16.0f, {{c.inkSoft, "Your sound"}, {c.meter, "Repeats"}});
}

void AestraDelayEditor::drawContent(NUIRenderer& renderer, const NUIRect& contentRect) {
    (void)contentRect;
    if (!m_instance) return;
    layoutControls();
    const bool bypassed = EditorKit::isBypassed(*m_instance, Delay::kBypass);
    const bool synced = m_instance->getParameter(Delay::kSyncMode) > 0.5f;
    drawPicture(renderer, bypassed);

    m_sync.draw(renderer, *m_instance, hoverPoint(), bypassed);
    m_division.enabled = synced;
    m_division.draw(renderer, *m_instance, hoverPoint(), bypassed);
    m_stereoMode.draw(renderer, *m_instance, hoverPoint(), bypassed);

    // Time and Division are both on screen; the one that does not apply is greyed, and a greyed Time shows the
    // synced length.
    m_board.setEnabled(Delay::kTime, !synced);
    m_board.setValueText(Delay::kTime, synced ? std::to_string(static_cast<int>(std::lround(effectiveMs()))) + "ms" : "");
    m_board.draw(renderer, *m_instance, hoverPoint(), knobDragParam(), bypassed);
    m_mix.draw(renderer, *m_instance, hoverPoint(), bypassed);
}

void AestraDelayEditor::drawOverlay(NUIRenderer& renderer) {
    if (m_instance) m_division.drawMenu(renderer, *m_instance, hoverPoint(), getBounds());
}

void AestraDelayEditor::collectHints(std::vector<Hint>& hints) const {
    if (m_division.open) return;
    const auto what = [](uint32_t id) -> const char* {
        switch (id) {
        case Delay::kTime: return "Time\nHow long until the first repeat";
        case Delay::kFeedback: return "Feedback\nHow many repeats follow";
        case Delay::kDamping: return "Damping\nEach repeat gets darker";
        case Delay::kFeedbackHighpass: return "Low cut\nTakes the lows out of the repeats";
        case Delay::kStereoShift: return "Stereo\nMoves the two sides apart in time";
        case Delay::kModDepth: return "Mod depth\nHow far the pitch of the repeats wanders";
        case Delay::kModRate: return "Mod rate\nHow fast it wanders";
        case Delay::kOutputTrim: return "Output\nThe level after the effect";
        case Delay::kMix: return "Mix\nHow much of the effect you hear against the dry sound";
        case Delay::kSyncMode: return "Free or Sync\nSync follows the song's tempo";
        case Delay::kStereoMode: return "Stereo or Ping-Pong\nPing-Pong throws the repeats from side to side";
        case Delay::kNoteDivision: return "Note length\nThe time between repeats, in the song's tempo";
        default: return nullptr;
        }
    };
    const auto add = [&](const NUIRect& area, uint32_t id) {
        if (const char* text = what(id)) hints.push_back({area, text});
    };
    for (const auto& cell : m_board.cells()) add(cell.rect, cell.spec.param);
    if (m_division.enabled) add(m_division.rect, m_division.param);
    add(m_sync.rect, m_sync.param);
    add(m_stereoMode.rect, m_stereoMode.param);
    add(m_mix.rect, m_mix.param);
}

bool AestraDelayEditor::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible()) return false;
    if (AestraPanelWindow::onMouseEvent(event)) return true;
    if (!m_instance) return false;
    layoutControls();

    if (m_division.onMouse(event, *m_instance, getBounds())) {
        setDirty();
        return true;
    }
    if (event.pressed && event.button == NUIMouseButton::Left &&
        (m_sync.onPress(*m_instance, event.position) || m_stereoMode.onPress(*m_instance, event.position))) {
        setDirty();
        return true;
    }

    const bool synced = m_instance->getParameter(Delay::kSyncMode) > 0.5f;
    std::vector<KnobTarget> knobs;
    for (const auto& cell : m_board.cells())
        if (cell.spec.param != Delay::kTime || !synced) knobs.push_back({cell.rect, cell.spec.param});
    const auto get = [this](uint32_t id) { return m_instance->getParameter(id); };
    const auto set = [this](uint32_t id, float v) { m_instance->setParameter(id, v); };
    if (handleKnobDrag(event, knobs.data(), knobs.size(), kDragRangePx, get, set)) return true;

    if (knobMenuAt(event, m_mix.rect, m_mix.param) || m_mix.onMouse(event, *m_instance)) {
        setDirty();
        return true;
    }
    return consumeInsideBounds(event);
}

void AestraDelayEditor::onResize(int width, int height) {
    AestraPanelWindow::onResize(width, height);
    layoutControls();
}

} // namespace AestraUI
