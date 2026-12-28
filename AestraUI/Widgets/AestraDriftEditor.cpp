// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraDriftEditor.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "Plugin/AestraDrift.h"
#include "PluginEditorKit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace AestraUI {

namespace {
using Drift = Aestra::Audio::Plugins::AestraDrift;

constexpr float kDragRangePx = 160.0f;
constexpr std::array<int, 7> kIntervals{-12, -7, -5, 0, 5, 7, 12};

std::string signedInt(int v) { return (v > 0 ? "+" : "") + std::to_string(v); }

constexpr double kMomentSeconds = 1.0 / 30.0;
constexpr size_t kMoments = 112; // 3.7 s
constexpr float kNotesShown = 38.0f;
constexpr float kMotionDrawn = 8.0f; // Motion is at most 25 cents: too small to see at its own size
} // namespace

AestraDriftEditor::AestraDriftEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance)
    : m_instance(std::move(instance)), m_watch(m_instance), m_moments(kMoments) {
    setId("AestraDriftEditor");
    setPanelTitle("Drift");
    setTwoRowHeader(true);
    setSize(kWinW, kWinH);
    setEnforceParentBounds(true);
    for (int q : kIntervals) m_intervals.labels.push_back(signedInt(q));
    m_mix.param = Drift::kMix;
    m_mix.label = "Mix";
    m_mix.labelWidth = 40.0f;
    layoutControls();
}

void AestraDriftEditor::setPlatformBridge(NUIPlatformBridge* bridge) {
    AestraPanelWindow::setPlatformBridge(bridge);
}

void AestraDriftEditor::layoutControls() {
    const auto b = getBounds();
    const float ox = b.x, oy = b.y + headerHeight();
    m_well = NUIRect(ox + 12.0f, oy + 12.0f, kWinW - 24.0f, 220.0f);
    m_intervals.rect = NUIRect(ox + 12.0f, oy + 240.0f, kWinW - 24.0f, 24.0f);
    m_mix.rect = NUIRect(ox + 12.0f, oy + 386.0f, kWinW - 24.0f, 24.0f);

    using K = EditorKit::EmberKnobBoard;
    constexpr auto kMedium = EditorKit::KnobSize::Medium;
    m_board.clear();
    m_board.layoutRow({ox + 12.0f, oy + 276.0f}, kWinW - 24.0f,
                      {K::Group{"Pitch", {{Drift::kPitch, "Pitch", kMedium, true}, {Drift::kFine, "Fine", kMedium, true}}},
                       K::Group{"Grain", {{Drift::kGrain, "Grain"}, {Drift::kTexture, "Texture"}, {Drift::kSpread, "Spread"}}},
                       K::Group{"Motion", {{Drift::kMotion, "Motion"}, {Drift::kMotionRate, "Motion Rate"}}},
                       K::Group{"Output", {{Drift::kOutput, "Output", kMedium, true}}}});
}

void AestraDriftEditor::onUpdate(double deltaTime) {
    AestraPanelWindow::onUpdate(deltaTime);
    m_clock += deltaTime;
    if (m_clock < kMomentSeconds || !m_instance) return;
    const auto* feed = m_watch.feed();
    Moment moment;
    if (m_running.update(feed, m_clock) &&
        EditorKit::readMono(*feed, false, EditorKit::PictureSpectrum::kFft, m_samples)) {
        EditorKit::PictureSpectrum::Levels levels;
        m_spectrum.measure(m_samples.data(), feed->sampleRate(), levels);
        moment.notes = EditorKit::notesIn(m_spectrum.magnitudes(), feed->sampleRate());
    }
    moment.shift = -12.0f + m_instance->getParameter(Drift::kPitch) * 24.0f + m_instance->getParameter(Drift::kFine) * 2.0f - 1.0f;
    const float depth = m_instance->getParameter(Drift::kMotion);
    if (auto drift = std::dynamic_pointer_cast<Drift>(m_instance))
        moment.motion = std::sin(6.2831853f * drift->getMotionPhase()) * depth * depth * 0.25f;
    moment.spread = m_instance->getParameter(Drift::kSpread);
    const int due = std::min(static_cast<int>(m_clock / kMomentSeconds), static_cast<int>(kMoments));
    m_clock = std::fmod(m_clock, kMomentSeconds);
    for (int n = 0; n < due; ++n) {
        std::rotate(m_moments.begin(), m_moments.begin() + 1, m_moments.end());
        m_moments.back() = moment;
    }

    // Slide to where the notes are when they no longer fit, a whole octave at a time so it settles.
    float sum = 0.0f, count = 0.0f;
    for (const auto& m : m_moments)
        for (const auto& note : m.notes) {
            sum += note.note + m.shift * 0.5f;
            count += 1.0f;
        }
    if (count > 0.0f) {
        const float middle = sum / count, shown = m_lowest + kNotesShown * 0.5f;
        if (std::fabs(middle - shown) > 9.0f)
            m_lowest = std::clamp(12.0f * std::round((middle - kNotesShown * 0.5f) / 12.0f), 12.0f, 84.0f);
    }
    repaint();
}

void AestraDriftEditor::drawPicture(NUIRenderer& renderer, bool bypassed) {
    const auto c = EditorKit::emberColors();
    const NUIRect& w = m_well;
    EditorKit::drawWell(renderer, w);
    const float motionV = m_instance->getParameter(Drift::kMotion);
    const float mot = motionV * motionV * 0.25f;

    // Rows of notes, the black keys shaded and every C named.
    const NUIRect p(w.x + 40.0f, w.y + 32.0f, w.width - 54.0f, w.height - 54.0f);
    const float rowH = p.height / kNotesShown;
    const auto yOf = [&](float note) { return p.bottom() - (note - m_lowest + 0.5f) * rowH; };
    for (int row = 0; row < static_cast<int>(kNotesShown); ++row) {
        const int note = static_cast<int>(m_lowest) + row, key = note % 12;
        if (key == 1 || key == 3 || key == 6 || key == 8 || key == 10)
            renderer.fillRect(NUIRect(p.x, yOf(static_cast<float>(note)) - rowH * 0.5f, p.width, rowH), c.gridMinor);
        if (key != 0) continue;
        renderer.fillRect(NUIRect(p.x, std::round(yOf(static_cast<float>(note)) + rowH * 0.5f), p.width, 1.0f), c.gridMajor);
        EditorKit::drawTextRight(renderer, "C" + std::to_string(note / 12 - 1), p.x - 8.0f, yOf(static_cast<float>(note)),
                                 10.0f, c.inkMuted);
    }

    // The notes as they were (bone) and where they are now (teal), three and a half seconds of them.
    const float step = p.width / static_cast<float>(kMoments);
    for (size_t i = 0; i < kMoments; ++i) {
        const Moment& moment = m_moments[i];
        const float x = p.x + static_cast<float>(i) * step;
        const auto mark = [&](float note, float thick, NUIColor color) {
            const float y = yOf(note);
            if (y > p.y && y < p.bottom()) renderer.fillRect(NUIRect(x, y - thick * 0.5f, step + 0.5f, thick), color);
        };
        for (const auto& note : moment.notes) {
            const float strong = std::clamp((note.db + 54.0f) / 42.0f, 0.25f, 1.0f);
            mark(note.note, 3.0f, bypassed ? c.inkOff : c.inkSoft.withAlpha(0.6f * strong));
            if (bypassed) continue;
            const float at = note.note + moment.shift + moment.motion * kMotionDrawn;
            if (moment.spread > 0.02f) { // the two sides, pulled apart
                mark(at - moment.spread * 0.6f, 2.5f, c.meter.withAlpha(0.8f * strong));
                mark(at + moment.spread * 0.6f, 2.5f, c.meter.withAlpha(0.8f * strong));
            } else {
                mark(at, 4.0f, c.meter.withAlpha(strong));
            }
        }
    }
    if (mot * 100.0f >= 0.5f) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "Motion \xC2\xB1%d ct, drawn 8x larger", static_cast<int>(std::lround(mot * 100.0f)));
        EditorKit::drawTextLeft(renderer, buf, p.x, w.bottom() - 11.0f, 10.0f, c.inkMuted);
    }
    EditorKit::drawLegend(renderer, p.right(), w.bottom() - 11.0f, {{c.inkSoft, "Your sound"}, {c.meter, "Where it is now"}});

    const std::string pitchText = m_instance->getParameterDisplay(Drift::kPitch);
    EditorKit::drawTextLeft(renderer, pitchText, w.x + 12.0f, w.y + 16.0f, 16.0f, c.ink);
    const std::string detail = m_instance->getParameterDisplay(Drift::kFine);
    EditorKit::drawTextLeft(renderer, detail, w.x + 12.0f + renderer.measureText(pitchText, 16.0f).width + 10.0f,
                            w.y + 17.0f, 11.0f, c.inkMuted);

    // Clean until Texture, Motion or Spread colours the sound.
    const bool clean = m_instance->getParameter(Drift::kTexture) < 0.001f && motionV < 0.001f &&
                       m_instance->getParameter(Drift::kSpread) < 0.001f;
    const std::string chip = clean ? "CLEAN" : "COLOUR";
    const float cw = renderer.measureText(chip, 10.0f).width + 28.0f;
    const NUIRect chipRect(w.right() - 12.0f - cw, w.y + 8.0f, cw, 18.0f);
    renderer.fillRect(chipRect, c.raised);
    EditorKit::drawCaps(renderer, chip, chipRect.x + 10.0f, chipRect.y + 9.0f, 10.0f, clean ? c.meter : c.warn);
}

void AestraDriftEditor::drawContent(NUIRenderer& renderer, const NUIRect& contentRect) {
    (void)contentRect;
    if (!m_instance) return;
    layoutControls();
    const bool bypassed = EditorKit::isBypassed(*m_instance, Drift::kBypass);
    drawPicture(renderer, bypassed);

    // The interval row shows the interval Pitch is on, if it is on one.
    const float pitchSt = -12.0f + m_instance->getParameter(Drift::kPitch) * 24.0f;
    int cur = -1;
    for (size_t i = 0; i < kIntervals.size(); ++i)
        if (std::fabs(pitchSt - static_cast<float>(kIntervals[i])) < 0.25f) cur = static_cast<int>(i);
    EditorKit::drawSegmented(renderer, m_intervals.rect, m_intervals.labels.data(), static_cast<int>(m_intervals.labels.size()),
                             cur, hoverPoint() ? m_intervals.hit(*hoverPoint()) : -1, bypassed);
    m_board.draw(renderer, *m_instance, hoverPoint(), knobDragParam(), bypassed);
    m_mix.draw(renderer, *m_instance, hoverPoint(), bypassed);
}

void AestraDriftEditor::collectHints(std::vector<Hint>& hints) const {
    const auto what = [](uint32_t id) -> const char* {
        switch (id) {
        case Drift::kPitch: return "Pitch\nUp or down in semitones, without changing the speed";
        case Drift::kFine: return "Fine\nSmall pitch changes, in cents";
        case Drift::kGrain: return "Grain\nThe length of the slices the sound is rebuilt from";
        case Drift::kTexture: return "Texture\nFrom smooth to grainy";
        case Drift::kSpread: return "Spread\nWidens the sound across left and right";
        case Drift::kMotion: return "Motion\nLets the pitch drift by itself";
        case Drift::kMotionRate: return "Motion rate\nHow fast it drifts";
        case Drift::kOutput: return "Output\nThe level after the effect";
        case Drift::kMix: return "Mix\nHow much of the effect you hear against the dry sound";
        default: return nullptr;
        }
    };
    const auto add = [&](const NUIRect& area, uint32_t id) {
        if (const char* text = what(id)) hints.push_back({area, text});
    };
    for (const auto& cell : m_board.cells()) add(cell.rect, cell.spec.param);
    hints.push_back({m_intervals.rect, "Intervals\nSets Pitch to a musical step"});
    add(m_mix.rect, m_mix.param);
}

bool AestraDriftEditor::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible()) return false;
    if (AestraPanelWindow::onMouseEvent(event)) return true;
    if (!m_instance) return false;
    layoutControls();

    // An interval shortcut writes Pitch, as it always has.
    if (event.pressed && event.button == NUIMouseButton::Left) {
        const int i = m_intervals.hit(event.position);
        if (i >= 0) {
            m_instance->setParameter(Drift::kPitch, (static_cast<float>(kIntervals[static_cast<size_t>(i)]) + 12.0f) / 24.0f);
            setDirty();
            return true;
        }
    }

    std::vector<KnobTarget> knobs;
    for (const auto& cell : m_board.cells())
        if (cell.enabled) knobs.push_back({cell.rect, cell.spec.param});
    const auto get = [this](uint32_t id) { return m_instance->getParameter(id); };
    const auto set = [this](uint32_t id, float v) { m_instance->setParameter(id, v); };
    if (handleKnobDrag(event, knobs.data(), knobs.size(), kDragRangePx, get, set)) return true;

    if (knobMenuAt(event, m_mix.rect, m_mix.param) || m_mix.onMouse(event, *m_instance)) {
        setDirty();
        return true;
    }
    return consumeInsideBounds(event);
}

void AestraDriftEditor::onResize(int width, int height) {
    AestraPanelWindow::onResize(width, height);
    layoutControls();
}

} // namespace AestraUI
