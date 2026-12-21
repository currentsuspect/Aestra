// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraEQEditor.h"
#include "AestraEQEditorInternal.h"

#include "EmberControls.h"
#include "NUIIcon.h"
#include "PluginEditorKit.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "Plugin/AestraEQ.h"

#include <algorithm>
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <string>
#include <vector>

namespace AestraUI {

namespace {
constexpr float kPi = 3.14159265358979323846f;

NUIColor accent() { return EditorKit::emberColors().secondary; }

std::shared_ptr<NUIIcon> makeSvgIcon(const char* svg) {
    return std::make_shared<NUIIcon>(svg);
}

void drawSvgIcon(NUIRenderer& renderer, const std::shared_ptr<NUIIcon>& icon, const NUIRect& button,
                 const NUIColor& color, float size = 13.0f) {
    if (!icon)
        return;
    const NUIRect iconRect{std::round(button.center().x - size * 0.5f), std::round(button.center().y - size * 0.5f),
                           size, size};
    icon->setBounds(iconRect);
    icon->setColor(color);
    icon->onRender(renderer);
}

std::shared_ptr<NUIIcon> duplicateIcon() {
    static auto icon = makeSvgIcon(R"svg(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"
             stroke-linecap="round" stroke-linejoin="round">
            <rect x="9" y="7" width="10" height="10" rx="2"/>
            <path d="M5 15V7a2 2 0 0 1 2-2h8"/>
        </svg>
    )svg");
    return icon;
}

std::shared_ptr<NUIIcon> removeIcon() {
    static auto icon = makeSvgIcon(R"svg(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.3"
             stroke-linecap="round" stroke-linejoin="round">
            <path d="M7 7l10 10"/>
            <path d="M17 7L7 17"/>
        </svg>
    )svg");
    return icon;
}

std::shared_ptr<NUIIcon> resetIcon() {
    static auto icon = makeSvgIcon(R"svg(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"
             stroke-linecap="round" stroke-linejoin="round">
            <path d="M5 11a7 7 0 1 1 2 5"/>
            <path d="M5 5v6h6"/>
        </svg>
    )svg");
    return icon;
}

std::shared_ptr<NUIIcon> invertIcon() {
    static auto icon = makeSvgIcon(R"svg(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"
             stroke-linecap="round" stroke-linejoin="round">
            <path d="M4 8c2.2-4 5.8-4 8 0s5.8 4 8 0"/>
            <path d="M4 16c2.2 4 5.8 4 8 0s5.8-4 8 0"/>
            <path d="M12 4v16"/>
        </svg>
    )svg");
    return icon;
}

std::shared_ptr<NUIIcon> dynamicIcon() {
    static auto icon = makeSvgIcon(R"svg(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"
             stroke-linecap="round" stroke-linejoin="round">
            <path d="M4 16c2-8 5-8 8 0s6 6 8 0"/>
            <path d="M12 5v14"/>
            <path d="M9 8l3-3 3 3"/>
        </svg>
    )svg");
    return icon;
}

std::shared_ptr<NUIIcon> splitLRIcon() {
    static auto icon = makeSvgIcon(R"svg(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"
             stroke-linecap="round" stroke-linejoin="round">
            <path d="M5 5v14"/>
            <path d="M19 5v14"/>
            <path d="M9 8l-4 4 4 4"/>
            <path d="M15 8l4 4-4 4"/>
        </svg>
    )svg");
    return icon;
}

std::shared_ptr<NUIIcon> splitMSIcon() {
    static auto icon = makeSvgIcon(R"svg(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"
             stroke-linecap="round" stroke-linejoin="round">
            <path d="M12 4v16"/>
            <path d="M5 8c4 2 10 2 14 0"/>
            <path d="M5 16c4-2 10-2 14 0"/>
        </svg>
    )svg");
    return icon;
}

std::shared_ptr<NUIIcon> copyIcon() {
    static auto icon = makeSvgIcon(R"svg(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"
             stroke-linecap="round" stroke-linejoin="round">
            <rect x="9" y="7" width="10" height="10" rx="2"/>
            <path d="M5 15V7a2 2 0 0 1 2-2h8"/>
        </svg>
    )svg");
    return icon;
}

std::shared_ptr<NUIIcon> pasteIcon() {
    static auto icon = makeSvgIcon(R"svg(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"
             stroke-linecap="round" stroke-linejoin="round">
            <path d="M8 5h8"/>
            <rect x="6" y="7" width="12" height="13" rx="2"/>
            <path d="M10 3h4l1 2H9z"/>
        </svg>
    )svg");
    return icon;
}

std::shared_ptr<NUIIcon> clearAllIcon() {
    static auto icon = makeSvgIcon(R"svg(
        <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"
             stroke-linecap="round" stroke-linejoin="round">
            <path d="M5 7h14"/>
            <path d="M9 7V5h6v2"/>
            <path d="M8 10l1 9h6l1-9"/>
            <path d="M10 12l4 4"/>
            <path d="M14 12l-4 4"/>
        </svg>
    )svg");
    return icon;
}

NUIColor bandColor(size_t) {
    return EditorKit::emberColors().secondary; // FD-73: one violet for every band; the old six band hues are gone
}

const char* bandIdLabel(size_t i) {
    static constexpr const char* labels[] = {"HP", "LS", "B1", "B2", "HS", "LP"};
    return labels[i % 6];
}

float bandFreqHz(size_t idx, float norm) {
    norm = std::clamp(norm, 0.0f, 1.0f);
    switch (idx) {
    case 0:
        return 20.0f * std::pow(25.0f, norm); // HP   20-500
    case 1:
        return 40.0f * std::pow(25.0f, norm); // LS   40-1k
    case 2:
        return 80.0f * std::pow(100.0f, norm); // B1   80-8k
    case 3:
        return 200.0f * std::pow(80.0f, norm); // B2   200-16k
    case 4:
        return 2000.0f * std::pow(10.0f, norm); // HS   2k-20k
    case 5:
        return 1000.0f * std::pow(20.0f, norm); // LP   1k-20k
    default:
        return 1000.0f;
    }
}

float bandNormFromHz(size_t idx, float hz) {
    switch (idx) {
    case 0:
        return std::clamp(std::log10(hz / 20.0f) / std::log10(25.0f), 0.0f, 1.0f);
    case 1:
        return std::clamp(std::log10(hz / 40.0f) / std::log10(25.0f), 0.0f, 1.0f);
    case 2:
        return std::clamp(std::log10(hz / 80.0f) / std::log10(100.0f), 0.0f, 1.0f);
    case 3:
        return std::clamp(std::log10(hz / 200.0f) / std::log10(80.0f), 0.0f, 1.0f);
    case 4:
        return std::clamp(std::log10(hz / 2000.0f) / std::log10(10.0f), 0.0f, 1.0f);
    case 5:
        return std::clamp(std::log10(hz / 1000.0f) / std::log10(20.0f), 0.0f, 1.0f);
    default:
        return 0.5f;
    }
}

float graphFreqHz(float norm) {
    return 20.0f * std::pow(1000.0f, std::clamp(norm, 0.0f, 1.0f));
}

float graphNormFromHz(float hz) {
    return std::clamp(std::log10(std::max(hz, 20.0f) / 20.0f) / 3.0f, 0.0f, 1.0f);
}

uint32_t slopeDbFromNorm(float norm) {
    static constexpr uint32_t db[] = {6, 12, 24, 36, 48, 72, 96};
    const int idx = std::clamp(static_cast<int>(std::round(std::clamp(norm, 0.0f, 1.0f) * 6.0f)), 0, 6);
    return db[idx];
}

float slopeNormFromDb(float db) {
    static constexpr float slopes[] = {6.0f, 12.0f, 24.0f, 36.0f, 48.0f, 72.0f, 96.0f};
    int best = 0;
    float bestD = std::abs(db - slopes[0]);
    for (int i = 1; i < 7; ++i) {
        const float d = std::abs(db - slopes[i]);
        if (d < bestD) {
            bestD = d;
            best = i;
        }
    }
    return static_cast<float>(best) / 6.0f;
}

bool parseFloatPrefix(const std::string& text, float& out) {
    const char* start = text.c_str();
    char* end = nullptr;
    out = std::strtof(start, &end);
    return end != start;
}

float legacyTypeNorm(Aestra::Audio::Plugins::FilterType type) {
    using FilterType = Aestra::Audio::Plugins::FilterType;
    switch (type) {
    case FilterType::Bell:
        return 0.0f;
    case FilterType::Notch:
        return 1.0f / 3.0f;
    case FilterType::BandPass:
        return 2.0f / 3.0f;
    case FilterType::Tilt:
        return 1.0f;
    default:
        return 0.0f;
    }
}

const char* middleBandTypeName(float norm) {
    const int idx = std::clamp(static_cast<int>(std::round(quantizeTypeNorm(norm) * 3.0f)), 0, 3);
    static const char* names[] = {"Bell", "Notch", "Band Pass", "Tilt"};
    return names[idx];
}

const char* dynamicBandTypeName(size_t idx) {
    static constexpr const char* names[] = {
        "Low Cut", "Low Shelf", "Bell", "Notch", "Band Pass", "Tilt", "High Shelf", "High Cut",
    };
    return names[std::min(idx, static_cast<size_t>(7))];
}

const char* filterTypeLabel(Aestra::Audio::Plugins::FilterType type, const char* fallback) {
    using FilterType = Aestra::Audio::Plugins::FilterType;
    switch (type) {
    case FilterType::Bell:
        return "Bell";
    case FilterType::LowCut:
    case FilterType::HighCut:
        return "Cut";
    case FilterType::LowShelf:
    case FilterType::HighShelf:
        return "Shelf";
    case FilterType::Notch:
        return "Notch";
    case FilterType::BandPass:
        return "Band Pass";
    case FilterType::Tilt:
        return "Tilt";
    }
    return fallback;
}

const char* graphCreateChipLabel(Aestra::Audio::Plugins::FilterType type) {
    using FilterType = Aestra::Audio::Plugins::FilterType;
    switch (type) {
    case FilterType::LowCut:
        return "+ HP";
    case FilterType::LowShelf:
        return "+ LS";
    case FilterType::Bell:
        return "+ BELL";
    case FilterType::Notch:
        return "+ NOTCH";
    case FilterType::BandPass:
        return "+ BP";
    case FilterType::Tilt:
        return "+ TILT";
    case FilterType::HighShelf:
        return "+ HS";
    case FilterType::HighCut:
        return "+ LP";
    }
    return "+ BAND";
}

std::string bandTypeSuffix(const std::string& typeName) {
    const auto dot = typeName.find("\xC2\xB7");
    if (dot != std::string::npos) {
        auto suffix = typeName.substr(dot + 2);
        while (!suffix.empty() && suffix.front() == ' ') {
            suffix.erase(suffix.begin());
        }
        return suffix;
    }
    const auto space = typeName.find(' ');
    return space != std::string::npos ? typeName.substr(space + 1) : typeName;
}

bool middleBandTypeUsesGain(float norm) {
    const int idx = std::clamp(static_cast<int>(std::round(quantizeTypeNorm(norm) * 3.0f)), 0, 3);
    return idx == 0 || idx == 3;
}

float filterTypeNorm(Aestra::Audio::Plugins::FilterType type) {
    using FilterType = Aestra::Audio::Plugins::FilterType;
    switch (type) {
    case FilterType::LowCut:
        return 0.0f;
    case FilterType::LowShelf:
        return 1.0f / 7.0f;
    case FilterType::Bell:
        return 2.0f / 7.0f;
    case FilterType::Notch:
        return 3.0f / 7.0f;
    case FilterType::BandPass:
        return 4.0f / 7.0f;
    case FilterType::Tilt:
        return 5.0f / 7.0f;
    case FilterType::HighShelf:
        return 6.0f / 7.0f;
    case FilterType::HighCut:
        return 1.0f;
    default:
        return 2.0f / 7.0f;
    }
}

Aestra::Audio::Plugins::FilterType filterTypeFromNorm(float norm) {
    using FilterType = Aestra::Audio::Plugins::FilterType;
    const int idx = std::clamp(static_cast<int>(std::round(std::clamp(norm, 0.0f, 1.0f) * 7.0f)), 0, 7);
    static constexpr FilterType types[] = {
        FilterType::LowCut,   FilterType::LowShelf, FilterType::Bell,      FilterType::Notch,
        FilterType::BandPass, FilterType::Tilt,     FilterType::HighShelf, FilterType::HighCut,
    };
    return types[idx];
}

bool filterTypeUsesSlope(Aestra::Audio::Plugins::FilterType type) {
    using FilterType = Aestra::Audio::Plugins::FilterType;
    return type == FilterType::LowCut || type == FilterType::HighCut;
}

bool filterTypeUsesGain(Aestra::Audio::Plugins::FilterType type) {
    using FilterType = Aestra::Audio::Plugins::FilterType;
    return type == FilterType::Bell || type == FilterType::LowShelf || type == FilterType::HighShelf ||
           type == FilterType::Tilt;
}

float quantizeStereoNorm(float norm) {
    static constexpr float steps[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
    float best = steps[0];
    float bestD = std::abs(norm - steps[0]);
    for (int i = 1; i < 5; ++i) {
        const float d = std::abs(norm - steps[i]);
        if (d < bestD) {
            bestD = d;
            best = steps[i];
        }
    }
    return best;
}

Aestra::Audio::Plugins::AestraEQ::StereoMode stereoModeFromNorm(float norm) {
    using StereoMode = Aestra::Audio::Plugins::AestraEQ::StereoMode;
    const int idx = std::clamp(static_cast<int>(std::round(quantizeStereoNorm(norm) * 4.0f)), 0, 4);
    static constexpr StereoMode modes[] = {StereoMode::Stereo, StereoMode::Left, StereoMode::Right, StereoMode::Mid,
                                           StereoMode::Side};
    return modes[idx];
}

float stereoNormFromMode(Aestra::Audio::Plugins::AestraEQ::StereoMode mode) {
    using StereoMode = Aestra::Audio::Plugins::AestraEQ::StereoMode;
    switch (mode) {
    case StereoMode::Stereo:
        return 0.0f;
    case StereoMode::Left:
        return 0.25f;
    case StereoMode::Right:
        return 0.5f;
    case StereoMode::Mid:
        return 0.75f;
    case StereoMode::Side:
        return 1.0f;
    }
    return 0.0f;
}

// Map a dB value to a y coordinate WITHOUT flattening out-of-range values onto the
// plot edge. Clamping here is outbound (domain -> pixel) and is lossy: it makes a
// -72 dB cut and a -19 dB cut render identically. Instead the geometry stays true and
// is cut at the boundary by clipCurveToBand() below, so a steep filter visibly leaves
// the display rather than crawling along it.
//
// The bound is generous rather than absent: Catmull-Rom smoothing overshoots, and
// unbounded coordinates would produce degenerate capsule geometry in drawPolyline.
// One plot-height beyond each edge preserves the slope at the crossing, which is the
// only part still visible after clipping.
inline float curveDbToY(float db, float dbRange, const NUIRect& inner) {
    const float norm = (db + dbRange) / (dbRange * 2.0f);
    return inner.bottom() - std::clamp(norm, -1.0f, 2.0f) * inner.height;
}

// Clip a polyline to the vertical band of `inner`, splitting it into the runs that are
// actually visible and inserting the exact boundary crossing points.
//
// Geometry-space clipping, deliberately not renderer.setClipRect(): clearClipRect()
// disables the scissor outright rather than restoring the previous rect, and
// AestraPanelWindow already sets one around its content. Using scissor here would drop
// the panel's clip for the rest of the frame.
//
// The curve is a function of x (one y per x, x strictly increasing), so only y needs
// clipping and each crossing is a simple linear interpolation.
// Each visible run is drawn the moment it closes, so no vector-of-vectors is ever
// built and `scratch` is the only buffer involved. `scratch` is owned by the caller
// and reused across frames.
//
// That ownership is the point, not a style preference. This runs once for the
// composite curve and again for every enabled band — up to 24 — on every repaint of
// an open editor, so returning fresh containers meant roughly 120 KB of allocate and
// free per frame on a build whose whole promise is low-resource hardware (FD-06).
// TrackUIComponent already solves the identical problem with m_waveformTopPts /
// m_waveformBottomPts; this is that pattern, not a new one.
void drawClippedCurve(NUIRenderer& renderer, const std::vector<NUIPoint>& pts, const NUIRect& inner, float thickness,
                      const NUIColor& color, std::vector<NUIPoint>& scratch) {
    if (pts.size() < 2)
        return;

    const float top = inner.y;
    const float bottom = inner.bottom();
    const auto inside = [&](const NUIPoint& p) { return p.y >= top && p.y <= bottom; };
    const auto crossing = [&](const NUIPoint& a, const NUIPoint& b, float edgeY) {
        const float dy = b.y - a.y;
        // Guard the degenerate case; a horizontal segment cannot cross a horizontal edge.
        if (std::abs(dy) < 1e-6f)
            return NUIPoint{b.x, edgeY};
        const float t = std::clamp((edgeY - a.y) / dy, 0.0f, 1.0f);
        return NUIPoint{a.x + (b.x - a.x) * t, edgeY};
    };
    // Emit the run accumulated so far and reset for the next one. Capacity is kept,
    // which is what makes the reuse worth anything.
    const auto emit = [&]() {
        if (scratch.size() > 1)
            renderer.drawPolyline(scratch.data(), static_cast<int>(scratch.size()), thickness, color);
        scratch.clear();
    };

    scratch.clear();
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        const NUIPoint& a = pts[i];
        const NUIPoint& b = pts[i + 1];
        const bool aIn = inside(a);
        const bool bIn = inside(b);

        if (aIn && scratch.empty())
            scratch.push_back(a);

        if (aIn && bIn) {
            scratch.push_back(b);
        } else if (aIn && !bIn) {
            scratch.push_back(crossing(a, b, b.y < top ? top : bottom));
            emit();
        } else if (!aIn && bIn) {
            scratch.clear();
            scratch.push_back(crossing(a, b, a.y < top ? top : bottom));
            scratch.push_back(b);
        } else if ((a.y < top && b.y > bottom) || (a.y > bottom && b.y < top)) {
            // Both outside, on opposite sides: the segment traverses the whole band and
            // has two crossings. Reachable on the composite curve, where a high-Q boost
            // adjacent to a high-Q cut can swing more than a plot height in one sample
            // step; without this the curve silently breaks where it should read as a
            // near-vertical edge. Emitted as its own run — scratch is always empty here,
            // because reaching this branch means the previous segment ended outside.
            scratch.push_back(crossing(a, b, a.y < top ? top : bottom));
            scratch.push_back(crossing(a, b, b.y < top ? top : bottom));
            emit();
        }
        // Both outside on the same side: no intersection with the band, nothing to draw.
    }
    emit();
}

std::vector<NUIPoint> smoothCurve(const std::vector<NUIPoint>& pts, int subdivisions) {
    if (pts.size() < 4 || subdivisions <= 1)
        return pts;
    std::vector<NUIPoint> result;
    result.reserve(pts.size() * static_cast<size_t>(subdivisions));
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        const NUIPoint& p0 = pts[i == 0 ? i : i - 1];
        const NUIPoint& p1 = pts[i];
        const NUIPoint& p2 = pts[i + 1];
        const NUIPoint& p3 = pts[i + 2 < pts.size() ? i + 2 : i + 1];
        for (int s = 0; s < subdivisions; ++s) {
            const float t = static_cast<float>(s) / static_cast<float>(subdivisions);
            const float t2 = t * t;
            const float t3 = t2 * t;
            const float x =
                0.5f * ((2.0f * p1.x) + (-p0.x + p2.x) * t + (2.0f * p0.x - 5.0f * p1.x + 4.0f * p2.x - p3.x) * t2 +
                        (-p0.x + 3.0f * p1.x - 3.0f * p2.x + p3.x) * t3);
            const float y =
                0.5f * ((2.0f * p1.y) + (-p0.y + p2.y) * t + (2.0f * p0.y - 5.0f * p1.y + 4.0f * p2.y - p3.y) * t2 +
                        (-p0.y + 3.0f * p1.y - 3.0f * p2.y + p3.y) * t3);
            result.push_back({x, y});
        }
    }
    result.push_back(pts.back());
    return result;
}

} // namespace

AestraEQEditor::AestraEQEditor(std::shared_ptr<Aestra::Audio::IPluginInstance> instance)
    : m_instance(std::move(instance)) {
    setId("AestraEQEditor");
    setPanelTitle("EQ");
    setTwoRowHeader(true);
    setSize(kWinW, kWinH);
    setEnforceParentBounds(true);
    m_outputSlider.param = Aestra::Audio::Plugins::AestraEQ::kParamOutputGain;
    m_outputSlider.label = "Output";
    m_outputSlider.labelWidth = 44.0f;
    m_outputSlider.bipolar = true;
    buildBands();
    m_spectrumWorker = std::thread([this]() { analyzerWorkerMain(); });
}

AestraEQEditor::~AestraEQEditor() {
    {
        std::lock_guard<std::mutex> lock(m_spectrumMutex);
        m_spectrumStop = true;
    }
    m_spectrumCv.notify_all();
    if (m_spectrumWorker.joinable())
        m_spectrumWorker.join();
}

void AestraEQEditor::buildBands() {
    m_bands.clear();
    if (!m_instance)
        return;
    using EQ = Aestra::Audio::Plugins::AestraEQ;
    auto eq = std::dynamic_pointer_cast<EQ>(m_instance);

    for (size_t i = 0; i < kNumBands; ++i) {
        const uint32_t slot = static_cast<uint32_t>(i);
        // The six fixed bands always have a tab, on or off (FD-73 mock); added slots appear once they exist.
        appendLegacyBand(slot);
    }
    if (eq) {
        for (uint32_t slot = EQ::kLegacyBandCount; slot < eq->getDynamicBandSlotCount(); ++slot) {
            if (eq->isDynamicBandSlotEnabled(slot)) {
                appendDynamicBand(slot);
            }
        }
    }
    layoutControls();
}

void AestraEQEditor::appendLegacyBand(uint32_t slotIndex) {
    if (!m_instance || slotIndex >= Aestra::Audio::Plugins::AestraEQ::kLegacyBandCount)
        return;

    using EQ = Aestra::Audio::Plugins::AestraEQ;
    auto eq = std::dynamic_pointer_cast<EQ>(m_instance);
    const auto slot = EQ::legacyBandSlot(slotIndex);

    Band b;
    b.slotIndex = slotIndex;
    b.legacySlot = true;
    b.enableId = slot.enableId;
    b.freqId = slot.freqId;
    b.gainId = slot.gainId;
    b.qId = slot.qId;
    b.typeId = slot.typeId;
    b.stereoId = slot.stereoModeId;
    b.name = slot.id;
    b.typeName = std::string(slot.id) + " \u00B7 " + slot.typeLabel;

    if (eq) {
        const auto snapshot = eq->getDynamicBandSlotSnapshot(slotIndex);
        b.slotIndex = snapshot.slotIndex;
        b.legacySlot = snapshot.legacySlot;
        b.typeName = b.name + " \u00B7 " + filterTypeLabel(snapshot.type, slot.typeLabel);
        b.typeNorm = filterTypeNorm(snapshot.type);
        b.stereoNorm = stereoNormFromMode(snapshot.stereoMode);
        b.usesGain = (slot.gainId != 0) && !snapshot.usesSlope && filterTypeUsesGain(snapshot.type);
        b.usesSlope = snapshot.usesSlope;
        b.enabled = snapshot.enabled;
        b.freq = snapshot.frequencyNorm;
        b.gain = b.usesGain ? snapshot.gainNorm : 0.5f;
        b.q = snapshot.qOrSlopeNorm;
        b.dynamicEnabled = snapshot.dynamicEnabled;
        b.targetGain = snapshot.targetGainNorm;
        b.dynamicAmount = eq->getDynamicBandEnvelopeAmount(snapshot.slotIndex);
        b.dynamicThreshold = snapshot.thresholdNorm;
        b.dynamicKnee = snapshot.kneeNorm;
        b.dynamicAttack = snapshot.attackNorm;
        b.dynamicRelease = snapshot.releaseNorm;
        b.sidechainLinked = snapshot.sidechainLinked;
        b.sidechainType = snapshot.sidechainType;
        b.sidechainFreq = snapshot.sidechainFrequencyNorm;
        b.sidechainQ = snapshot.sidechainQNorm;
    } else {
        const float typeValue = b.typeId != 0 ? m_instance->getParameter(b.typeId) : 0.0f;
        b.typeNorm = quantizeTypeNorm(typeValue);
        b.stereoNorm = b.stereoId != 0 ? quantizeStereoNorm(m_instance->getParameter(b.stereoId)) : 0.0f;
        b.typeName = b.typeId != 0 ? (std::string(slot.id) + " \u00B7 " + middleBandTypeName(typeValue)) : b.typeName;
        b.usesGain = (slot.gainId != 0) && (b.typeId == 0 || middleBandTypeUsesGain(typeValue));
        b.usesSlope = slot.usesSlope;
        b.enabled = m_instance->getParameter(b.enableId) > 0.5f;
        b.freq = m_instance->getParameter(b.freqId);
        b.gain = b.usesGain ? m_instance->getParameter(b.gainId) : 0.5f;
        b.q = m_instance->getParameter(b.qId);
    }

    m_bands.push_back(std::move(b));
}

void AestraEQEditor::appendDynamicBand(uint32_t slotIndex) {
    auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
    if (!eq || slotIndex < Aestra::Audio::Plugins::AestraEQ::kLegacyBandCount ||
        slotIndex >= eq->getDynamicBandSlotCount()) {
        return;
    }

    const auto snapshot = eq->getDynamicBandSlotSnapshot(slotIndex);
    if (snapshot.legacySlot || !snapshot.enabled) {
        return;
    }

    Band b;
    b.slotIndex = snapshot.slotIndex;
    b.legacySlot = false;
    b.name = "B" + std::to_string(snapshot.slotIndex + 1u);
    b.typeName = b.name + " \u00B7 " + filterTypeLabel(snapshot.type, "Bell");
    b.typeNorm = filterTypeNorm(snapshot.type);
    b.stereoNorm = stereoNormFromMode(snapshot.stereoMode);
    b.usesGain = filterTypeUsesGain(snapshot.type);
    b.usesSlope = snapshot.usesSlope;
    b.enabled = snapshot.enabled;
    b.freq = snapshot.frequencyNorm;
    b.gain = b.usesGain ? snapshot.gainNorm : 0.5f;
    b.q = snapshot.qOrSlopeNorm;
    b.dynamicEnabled = snapshot.dynamicEnabled;
    b.targetGain = snapshot.targetGainNorm;
    b.dynamicAmount = eq->getDynamicBandEnvelopeAmount(snapshot.slotIndex);
    b.dynamicThreshold = snapshot.thresholdNorm;
    b.dynamicKnee = snapshot.kneeNorm;
    b.dynamicAttack = snapshot.attackNorm;
    b.dynamicRelease = snapshot.releaseNorm;
    b.sidechainLinked = snapshot.sidechainLinked;
    b.sidechainType = snapshot.sidechainType;
    b.sidechainFreq = snapshot.sidechainFrequencyNorm;
    b.sidechainQ = snapshot.sidechainQNorm;
    m_bands.push_back(std::move(b));
}

void AestraEQEditor::syncBandsFromPlugin() {
    if (!m_instance)
        return;
    auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
    if (eq) {
        for (uint32_t slot = 0; slot < Aestra::Audio::Plugins::AestraEQ::kLegacyBandCount; ++slot) {
            const auto found = std::find_if(m_bands.begin(), m_bands.end(),
                                            [slot](const Band& band) { return band.slotIndex == slot; });
            if (found == m_bands.end()) {
                appendLegacyBand(slot);
            }
        }
        for (uint32_t slot = Aestra::Audio::Plugins::AestraEQ::kLegacyBandCount; slot < eq->getDynamicBandSlotCount();
             ++slot) {
            if (!eq->isDynamicBandSlotEnabled(slot))
                continue;
            const auto found = std::find_if(m_bands.begin(), m_bands.end(),
                                            [slot](const Band& band) { return band.slotIndex == slot; });
            if (found == m_bands.end()) {
                appendDynamicBand(slot);
            }
        }
    }
    for (auto& b : m_bands) {
        if (eq) {
            const auto snapshot = eq->getDynamicBandSlotSnapshot(b.slotIndex);
            b.legacySlot = snapshot.legacySlot;
            b.enabled = snapshot.enabled;
            b.freq = snapshot.frequencyNorm;
            const std::string fallback = bandTypeSuffix(b.typeName);
            b.typeName = b.name + " \u00B7 " + filterTypeLabel(snapshot.type, fallback.c_str());
            b.typeNorm = filterTypeNorm(snapshot.type);
            b.stereoNorm = stereoNormFromMode(snapshot.stereoMode);
            b.usesGain = (b.gainId != 0 || !b.legacySlot) && !snapshot.usesSlope && filterTypeUsesGain(snapshot.type);
            b.usesSlope = snapshot.usesSlope;
            b.gain = b.usesGain ? snapshot.gainNorm : 0.5f;
            b.q = snapshot.qOrSlopeNorm;
            b.dynamicEnabled = snapshot.dynamicEnabled;
            b.targetGain = snapshot.targetGainNorm;
            b.dynamicAmount = eq->getDynamicBandEnvelopeAmount(snapshot.slotIndex);
            b.dynamicThreshold = snapshot.thresholdNorm;
            b.dynamicKnee = snapshot.kneeNorm;
            b.dynamicAttack = snapshot.attackNorm;
            b.dynamicRelease = snapshot.releaseNorm;
            b.sidechainLinked = snapshot.sidechainLinked;
            b.sidechainType = snapshot.sidechainType;
            b.sidechainFreq = snapshot.sidechainFrequencyNorm;
            b.sidechainQ = snapshot.sidechainQNorm;
        } else {
            b.enabled = m_instance->getParameter(b.enableId) > 0.5f;
            b.freq = m_instance->getParameter(b.freqId);
            const float typeValue = b.typeId != 0 ? m_instance->getParameter(b.typeId) : 0.0f;
            b.typeNorm = quantizeTypeNorm(typeValue);
            b.stereoNorm = b.stereoId != 0 ? quantizeStereoNorm(m_instance->getParameter(b.stereoId)) : 0.0f;
            if (b.typeId != 0) {
                b.typeName = b.name + " \u00B7 " + middleBandTypeName(typeValue);
                b.usesGain = middleBandTypeUsesGain(typeValue);
            }
            if (b.usesGain)
                b.gain = m_instance->getParameter(b.gainId);
            b.q = m_instance->getParameter(b.qId);
        }
    }
    if (eq) {
        const auto gone = [eq](const Band& band) {
            return !band.legacySlot && !eq->isDynamicBandSlotEnabled(band.slotIndex);
        };
        const auto disabledBand = std::find_if(m_bands.begin(), m_bands.end(), gone);
        if (disabledBand == m_bands.end())
            return;

        static constexpr uint32_t kInvalidBandSlot = static_cast<uint32_t>(-1); // static: MSVC will not capture it
        const auto slotForBandIndex = [this](int bandIndex) {
            return bandIndex >= 0 && bandIndex < static_cast<int>(m_bands.size())
                       ? m_bands[static_cast<size_t>(bandIndex)].slotIndex
                       : kInvalidBandSlot;
        };
        const uint32_t selectedSlot = slotForBandIndex(m_selectedBand);
        const uint32_t hoveredSlot = slotForBandIndex(m_hoveredBand);
        const uint32_t typeMenuSlot = slotForBandIndex(m_typeMenuBand);
        const uint32_t stereoMenuSlot = slotForBandIndex(m_stereoMenuBand);
        const uint32_t contextMenuSlot = slotForBandIndex(m_bandContextMenuBand);
        const uint32_t numericEditSlot = slotForBandIndex(m_numericEditBand);
        const uint32_t graphDragSlot = slotForBandIndex(m_draggingGraphBand);
        const uint32_t detectorDragSlot = slotForBandIndex(m_draggingDetectorBand);
        const uint32_t cardDragSlot = slotForBandIndex(m_draggingCardBand);

        m_bands.erase(std::remove_if(m_bands.begin(), m_bands.end(), gone), m_bands.end());

        const auto bandIndexForSlot = [this](uint32_t slotIndex) {
            if (slotIndex == kInvalidBandSlot)
                return -1;
            const auto found = std::find_if(m_bands.begin(), m_bands.end(),
                                            [slotIndex](const Band& band) { return band.slotIndex == slotIndex; });
            return found == m_bands.end() ? -1 : static_cast<int>(std::distance(m_bands.begin(), found));
        };

        m_selectedBand = bandIndexForSlot(selectedSlot);
        m_hoveredBand = bandIndexForSlot(hoveredSlot);
        if (m_hoveredBand < 0)
            m_hoveredBandFromGraph = false;

        m_typeMenuBand = bandIndexForSlot(typeMenuSlot);
        if (m_typeMenuBand < 0) {
            m_typeMenuFromNodeQuickAction = false;
            m_hoveredTypeOption = -1;
        }
        m_stereoMenuBand = bandIndexForSlot(stereoMenuSlot);
        if (m_stereoMenuBand < 0) {
            m_stereoMenuFromNodeQuickAction = false;
            m_hoveredStereoOption = -1;
        }
        m_bandContextMenuBand = bandIndexForSlot(contextMenuSlot);
        if (contextMenuSlot != kInvalidBandSlot && m_bandContextMenuBand < 0)
            closeBandContextMenu();

        if (m_numericEditActive) {
            m_numericEditBand = bandIndexForSlot(numericEditSlot);
            if (m_numericEditBand < 0)
                cancelNumericEdit();
        }

        m_draggingGraphBand = bandIndexForSlot(graphDragSlot);
        m_draggingDetectorBand = bandIndexForSlot(detectorDragSlot);
        m_draggingCardBand = bandIndexForSlot(cardDragSlot);
        if (m_draggingCardBand < 0)
            m_draggingKnob = Knob::None;
    }
}

bool AestraEQEditor::isBypassed() const {
    using EQ = Aestra::Audio::Plugins::AestraEQ;
    return m_instance && m_instance->getParameter(EQ::kParamBypass) > 0.5f;
}

void AestraEQEditor::setBypassed(bool bypassed) {
    using EQ = Aestra::Audio::Plugins::AestraEQ;
    if (m_instance)
        m_instance->setParameter(EQ::kParamBypass, bypassed ? 1.0f : 0.0f);
    setDirty(true);
}

float AestraEQEditor::outputGain() const {
    using EQ = Aestra::Audio::Plugins::AestraEQ;
    return m_instance ? m_instance->getParameter(EQ::kParamOutputGain) : 0.5f;
}

void AestraEQEditor::setOutputGain(float normalizedGain) {
    using EQ = Aestra::Audio::Plugins::AestraEQ;
    if (m_instance) {
        m_instance->setParameter(EQ::kParamOutputGain, std::clamp(normalizedGain, 0.0f, 1.0f));
    }
    setDirty(true);
}

bool AestraEQEditor::polarityInverted() const {
    using EQ = Aestra::Audio::Plugins::AestraEQ;
    return m_instance && m_instance->getParameter(EQ::kParamPolarityInvert) > 0.5f;
}

void AestraEQEditor::setPolarityInverted(bool inverted) {
    using EQ = Aestra::Audio::Plugins::AestraEQ;
    if (m_instance)
        m_instance->setParameter(EQ::kParamPolarityInvert, inverted ? 1.0f : 0.0f);
    setDirty(true);
}

float AestraEQEditor::curveDbRange() const {
    static constexpr float kRanges[] = {12.0f, 18.0f, 24.0f, 36.0f};
    return kRanges[std::min<size_t>(m_curveDbRangeIndex, 3u)];
}

void AestraEQEditor::cycleCurveDbRange() {
    m_curveDbRangeIndex = (m_curveDbRangeIndex + 1u) % 4u;
    setDirty(true);
}

void AestraEQEditor::cycleAnalyzerSource() {
    m_analyzerSourceIndex = (m_analyzerSourceIndex + 1u) % 2u;
    m_lastAnalyzerSerial = 0;
    m_pendingAnalyzerSerial = 0;
    setDirty(true);
}

Aestra::Audio::Plugins::AestraEQ::StereoMode AestraEQEditor::analyzerStereoMode() const {
    using StereoMode = Aestra::Audio::Plugins::AestraEQ::StereoMode;
    static constexpr StereoMode kModes[] = {
        StereoMode::Stereo, StereoMode::Left, StereoMode::Right, StereoMode::Mid, StereoMode::Side,
    };
    return kModes[std::min<size_t>(m_analyzerStereoIndex, 4u)];
}

void AestraEQEditor::cycleAnalyzerStereoMode() {
    m_analyzerStereoIndex = (m_analyzerStereoIndex + 1u) % 5u;
    m_lastAnalyzerSerial = 0;
    m_pendingAnalyzerSerial = 0;
    setDirty(true);
}

float AestraEQEditor::analyzerTiltDbPerOct() const {
    static constexpr float kTilts[] = {0.0f, 3.0f, 4.5f};
    const uint32_t idx = std::min<uint32_t>(m_analyzerTiltIndex.load(std::memory_order_relaxed), 2u);
    return kTilts[idx];
}

void AestraEQEditor::cycleAnalyzerTilt() {
    const uint32_t next = (m_analyzerTiltIndex.load(std::memory_order_relaxed) + 1u) % 3u;
    m_analyzerTiltIndex.store(next, std::memory_order_relaxed);
    m_lastAnalyzerSerial = 0;
    m_pendingAnalyzerSerial = 0;
    setDirty(true);
}

void AestraEQEditor::cycleAnalyzerDecay() {
    m_analyzerDecayIndex = (m_analyzerDecayIndex + 1u) % 3u;
    setDirty(true);
}

void AestraEQEditor::cycleAnalyzerCollisionStrength() {
    const uint32_t next = (m_analyzerCollisionStrengthIndex.load(std::memory_order_relaxed) + 1u) % 3u;
    m_analyzerCollisionStrengthIndex.store(next, std::memory_order_relaxed);
    m_lastAnalyzerSerial = 0;
    m_pendingAnalyzerSerial = 0;
    setDirty(true);
}

float AestraEQEditor::analyzerCollisionStrength() const {
    static constexpr float kStrengths[] = {0.72f, 1.0f, 1.38f};
    const uint32_t idx = std::min<uint32_t>(m_analyzerCollisionStrengthIndex.load(std::memory_order_relaxed), 2u);
    return kStrengths[idx];
}

void AestraEQEditor::setAnalyzerFrozen(bool frozen) {
    if (m_analyzerFrozen == frozen)
        return;
    m_analyzerFrozen = frozen;
    if (!frozen) {
        m_lastAnalyzerSerial = 0;
        m_pendingAnalyzerSerial = 0;
    }
    setDirty(true);
}

void AestraEQEditor::setAnalyzerCollisionEnabled(bool enabled) {
    if (m_analyzerCollisionEnabled == enabled)
        return;
    m_analyzerCollisionEnabled = enabled;
    if (!enabled) {
        m_collisionMagnitudes.fill(0.0f);
    } else {
        m_lastAnalyzerSerial = 0;
        m_pendingAnalyzerSerial = 0;
    }
    setDirty(true);
}

float AestraEQEditor::dynamicTypeNormFromClipboardType(float typeNorm, bool legacyDomain) {
    return filterTypeNorm(clipboardFilterType(typeNorm, legacyDomain));
}

Aestra::Audio::Plugins::FilterType AestraEQEditor::clipboardFilterType(float typeNorm, bool legacyDomain) {
    using FilterType = Aestra::Audio::Plugins::FilterType;
    if (!legacyDomain)
        return filterTypeFromNorm(typeNorm);

    const int idx = std::clamp(static_cast<int>(std::round(quantizeTypeNorm(typeNorm) * 3.0f)), 0, 3);
    static constexpr FilterType legacyTypes[] = {
        FilterType::Bell,
        FilterType::Notch,
        FilterType::BandPass,
        FilterType::Tilt,
    };
    return legacyTypes[idx];
}

NUIRect AestraEQEditor::graphInnerBounds(const NUIRect& outer) const {
    // FD-73 mock: 28 px on the left hold the dB labels, 20 px under the plot hold the frequency labels.
    return {outer.x + 28.0f, outer.y + 8.0f, outer.width - 36.0f, outer.height - 28.0f};
}

NUIPoint AestraEQEditor::graphNodePosition(size_t bandIdx, const NUIRect& graphBounds) const {
    const auto inner = graphInnerBounds(graphBounds);
    const auto& bd = m_bands[bandIdx];
    const float hz = bd.legacySlot ? bandFreqHz(bd.slotIndex, bd.freq) : graphFreqHz(bd.freq);
    const float logMin = std::log10(20.0f), logMax = std::log10(20000.0f);
    const float xnorm = (std::log10(std::max(hz, 20.0f)) - logMin) / (logMax - logMin);
    const float x = inner.x + std::clamp(xnorm, 0.0f, 1.0f) * inner.width;
    float yn = 0.5f;
    if (bd.usesGain) {
        const float gainDb = -18.0f + bd.gain * 36.0f;
        const float range = curveDbRange();
        yn = std::clamp((gainDb + range) / (range * 2.0f), 0.0f, 1.0f);
    }
    const float y = inner.bottom() - yn * inner.height;
    return {x, y};
}

bool AestraEQEditor::createBandAtGraphPoint(const NUIPoint& position) {
    auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
    if (!eq)
        return false;
    if (eq->findNextAvailableDynamicBandSlot() < 0)
        return false;

    const auto inner = graphInnerBounds(m_graphBounds);
    if (!inner.contains(position))
        return false;

    const float freqNorm = std::clamp((position.x - inner.x) / std::max(1.0f, inner.width), 0.0f, 1.0f);
    const float gainNorm = std::clamp(1.0f - (position.y - inner.y) / std::max(1.0f, inner.height), 0.0f, 1.0f);
    const float db = gainNorm * curveDbRange() * 2.0f - curveDbRange();
    const int32_t slot = eq->createDynamicBandAtGraphPoint(freqNorm, std::clamp((db + 18.0f) / 36.0f, 0.0f, 1.0f));
    if (slot < 0)
        return false;

    appendDynamicBand(static_cast<uint32_t>(slot));
    m_selectedBand = static_cast<int>(m_bands.size()) - 1;
    m_hoveredBand = m_selectedBand;
    m_hoveredBandFromGraph = true;
    setDirty(true);
    return true;
}

void AestraEQEditor::drawSpectrumBackdrop(NUIRenderer& renderer, const NUIRect& bounds) {
    if (m_analyzerOff || m_lastAnalyzerSerial == 0)
        return;
    // FD-73 mock: the analyzer is measured signal, so it is teal: an opaque dark-teal area with a 1 px teal edge,
    // drawn under the grid and the curve so the curve (violet, what you set) stays the subject.
    const auto inner = graphInnerBounds(bounds);
    const auto c = EditorKit::emberColors();
    const size_t n = m_spectrumMagnitudes.size();
    const float div = n > 1 ? static_cast<float>(n - 1) : 1.0f;
    m_curveFillTop.clear();
    m_curveFillBottom.clear();
    std::vector<NUIPoint> contour;
    contour.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        const float x = inner.x + static_cast<float>(i) / div * inner.width;
        const float y = inner.bottom() - std::clamp(m_spectrumMagnitudes[i], 0.0f, 1.0f) * inner.height;
        contour.push_back({x, y});
    }
    const auto smooth = smoothCurve(contour, 3);
    for (const auto& p : smooth) {
        m_curveFillTop.push_back(p);
        m_curveFillBottom.push_back({p.x, inner.bottom()});
    }
    const NUIColor fill = NUIColor::lerp(c.well, c.meter, 0.16f);
    if (m_curveFillTop.size() > 1)
        renderer.fillWaveform(m_curveFillTop.data(), m_curveFillBottom.data(), static_cast<int>(m_curveFillTop.size()),
                              fill);
    if (smooth.size() > 1)
        renderer.drawPolyline(smooth.data(), static_cast<int>(smooth.size()), 1.0f, c.meter.withAlpha(0.75f));
}

void AestraEQEditor::drawAnalyzerCollisionOverlay(NUIRenderer& renderer, const NUIRect& bounds) {
    if (!m_analyzerCollisionEnabled || m_lastAnalyzerSerial == 0)
        return;

    const auto inner = graphInnerBounds(bounds);
    const size_t n = m_collisionMagnitudes.size();
    if (n < 2)
        return;

    const float div = static_cast<float>(n - 1);
    std::vector<NUIPoint> ridge;
    ridge.reserve(n);
    float peakMask = 0.0f;
    size_t peakBin = 0;
    for (size_t i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / div;
        const float x = inner.x + t * inner.width;
        const float nextT = static_cast<float>(i + 1) / div;
        const float nextX = i + 1 < n ? inner.x + nextT * inner.width : inner.right();
        const float bw = std::max(1.0f, nextX - x);
        const float mask = std::clamp(m_collisionMagnitudes[i], 0.0f, 1.0f);
        if (mask > peakMask) {
            peakMask = mask;
            peakBin = i;
        }
        if (mask <= 0.015f) {
            ridge.push_back({x + bw * 0.5f, inner.bottom()});
            continue;
        }

        const float h = std::max(1.0f, mask * inner.height * 0.62f);
        const float y = inner.bottom() - h;
        const NUIColor heat(1.0f, 0.35f + mask * 0.16f, 0.12f, 1.0f);
        renderer.fillRect({x, y, bw, h}, heat.withAlpha(0.035f + mask * 0.18f));
        if (mask > 0.18f) {
            renderer.drawLine({x, y}, {x + bw, y}, 1.0f, heat.withAlpha(0.20f + mask * 0.26f));
        }
        ridge.push_back({x + bw * 0.5f, y});
    }

    const auto smooth = smoothCurve(ridge, 3);
    if (smooth.size() > 1) {
        renderer.drawPolyline(smooth.data(), static_cast<int>(smooth.size()), 1.25f,
                              NUIColor(1.0f, 0.38f, 0.18f, 0.42f));
    }

    if (peakMask > 0.08f) {
        auto& theme = NUIThemeManager::getInstance();
        const float peakNorm = n > 1 ? static_cast<float>(peakBin) / static_cast<float>(n - 1) : 0.0f;
        const float peakHz = std::pow(10.0f, std::log10(20.0f) + peakNorm * (std::log10(20000.0f) - std::log10(20.0f)));
        char freqBuf[24];
        if (peakHz >= 1000.0f) {
            std::snprintf(freqBuf, sizeof(freqBuf), "%.2fk", peakHz / 1000.0f);
        } else {
            std::snprintf(freqBuf, sizeof(freqBuf), "%.0f", peakHz);
        }
        char maskBuf[32];
        std::snprintf(maskBuf, sizeof(maskBuf), "MASK %.0f%%", peakMask * 100.0f);
        const float chipW = 112.0f;
        const float chipX =
            std::clamp(inner.x + peakNorm * inner.width - chipW * 0.5f, inner.x + 8.0f, inner.right() - chipW - 8.0f);
        const NUIRect chip{chipX, inner.y + 28.0f, chipW, 22.0f};
        const NUIColor heat(1.0f, 0.40f, 0.18f, 1.0f);
        renderer.fillRoundedRect(chip, 6.0f, editorNeutral(0.035f, 0.88f));
        renderer.strokeRoundedRect(chip, 6.0f, 1.0f, heat.withAlpha(0.34f + peakMask * 0.22f));
        renderer.drawText(maskBuf, {chip.x + 8.0f, chip.y + 6.0f}, 8.3f, heat.withAlpha(0.92f));
        renderer.drawText(freqBuf, {chip.right() - 38.0f, chip.y + 6.0f}, 8.3f,
                          theme.getColor("textSecondary").withAlpha(0.76f));
    }
}

void AestraEQEditor::drawGraphCursorReadout(NUIRenderer& renderer, const NUIRect& bounds) {
    if (!m_graphCursorVisible || m_draggingGraphBand >= 0)
        return;
    const auto inner = graphInnerBounds(bounds);
    if (!inner.contains(m_graphCursorPoint))
        return;

    auto& theme = NUIThemeManager::getInstance();
    const auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
    const bool canAddBand = eq && eq->findNextAvailableDynamicBandSlot() >= 0;
    const float xNorm = std::clamp((m_graphCursorPoint.x - inner.x) / std::max(1.0f, inner.width), 0.0f, 1.0f);
    const float yNorm = std::clamp(1.0f - (m_graphCursorPoint.y - inner.y) / std::max(1.0f, inner.height), 0.0f, 1.0f);
    const float hz = std::pow(10.0f, std::log10(20.0f) + xNorm * (std::log10(20000.0f) - std::log10(20.0f)));
    const float db = yNorm * curveDbRange() * 2.0f - curveDbRange();
    const auto creationDefaults = Aestra::Audio::Plugins::AestraEQ::dynamicBandGraphCreationDefaults(
        xNorm, std::clamp((db + 18.0f) / 36.0f, 0.0f, 1.0f));
    const NUIColor preview = canAddBand ? accent() : theme.getColor("textSecondary");

    // A hairline crosshair and the kit's tooltip: what a click here would add, and where.
    const auto c = EditorKit::emberColors();
    renderer.fillRect({std::round(m_graphCursorPoint.x), inner.y, 1.0f, inner.height}, c.gridMajor);
    renderer.fillRect({inner.x, std::round(m_graphCursorPoint.y), inner.width, 1.0f}, c.gridMajor);
    (void)preview;
    char freqBuf[24];
    if (hz >= 1000.0f)
        std::snprintf(freqBuf, sizeof(freqBuf), "%.2f kHz", hz / 1000.0f);
    else
        std::snprintf(freqBuf, sizeof(freqBuf), "%.0f Hz", hz);
    const std::string label = canAddBand ? std::string("+ ") + filterTypeLabel(creationDefaults.type, "Bell") : "Full";
    const std::string text = label + "  " + freqBuf;
    const float w = renderer.measureText(text, 11.0f).width + 16.0f;
    const bool rightSide = m_graphCursorPoint.x > inner.x + inner.width * 0.6f;
    const float x = std::clamp(rightSide ? m_graphCursorPoint.x - w - 10.0f : m_graphCursorPoint.x + 10.0f,
                               inner.x + 4.0f, inner.right() - w - 4.0f);
    const float y = std::clamp(m_graphCursorPoint.y - 32.0f, inner.y + 4.0f, inner.bottom() - 26.0f);
    const NUIRect r{x, y, w, 22.0f};
    renderer.fillRect(r, c.panel);
    renderer.strokeRect(r, 1.0f, c.edge);
    EditorKit::drawTextLeft(renderer, text, r.x + 8.0f, r.y + 11.0f, 11.0f, canAddBand ? c.ink : c.inkMuted);
}

void AestraEQEditor::drawAnalyzerReadout(NUIRenderer& renderer, const NUIRect& bounds) {
    const auto inner = graphInnerBounds(bounds);
    const auto now = std::chrono::steady_clock::now();
    if (m_cachedAnalyzerReadoutFreq.empty() || now - m_lastAnalyzerReadoutUpdate >= std::chrono::milliseconds(100)) {
        const auto maxIt = std::max_element(m_spectrumMagnitudes.begin(), m_spectrumMagnitudes.end());
        const size_t idx = static_cast<size_t>(std::distance(m_spectrumMagnitudes.begin(), maxIt));
        const float xNorm = m_spectrumMagnitudes.size() > 1
                                ? static_cast<float>(idx) / static_cast<float>(m_spectrumMagnitudes.size() - 1)
                                : 0.0f;
        const float hz = std::pow(10.0f, std::log10(20.0f) + xNorm * (std::log10(20000.0f) - std::log10(20.0f)));
        const float db = -72.0f + std::clamp(*maxIt, 0.0f, 1.0f) * 72.0f;

        char freqBuf[24];
        if (hz >= 1000.0f) {
            std::snprintf(freqBuf, sizeof(freqBuf), "%.2fk Hz", hz / 1000.0f);
        } else {
            std::snprintf(freqBuf, sizeof(freqBuf), "%.0f Hz", hz);
        }
        char dbBuf[24];
        std::snprintf(dbBuf, sizeof(dbBuf), "%+.0f dB", db);
        m_cachedAnalyzerReadoutFreq = freqBuf;
        m_cachedAnalyzerReadoutDb = dbBuf;
        m_lastAnalyzerReadoutUpdate = now;
    }

    auto& theme = NUIThemeManager::getInstance();
    constexpr float kW = 104.0f;
    const float x = inner.right() - kW - 12.0f; // top right: the source label holds the top left
    const float y = inner.y + 8.0f;
    renderer.drawTextCentered(m_cachedAnalyzerReadoutFreq, {x, y - 2.0f, 48.0f, 16.0f}, 8.8f,
                              theme.getColor("textSecondary").withAlpha(0.62f));
    renderer.drawTextCentered(m_cachedAnalyzerReadoutDb, {x + 58.0f, y - 2.0f, 50.0f, 16.0f}, 8.8f,
                              theme.getColor("textSecondary").withAlpha(0.62f));
}

void AestraEQEditor::drawNodeHoverTooltip(NUIRenderer& renderer, const NUIRect& bounds) {
    if (!m_hoveredBandFromGraph || m_hoveredBand < 0 || m_hoveredBand >= static_cast<int>(m_bands.size()))
        return;
    if (m_draggingGraphBand >= 0 || m_draggingCardBand >= 0 || m_numericEditActive || m_typeMenuBand >= 0 ||
        m_stereoMenuBand >= 0 || m_bandContextMenuBand >= 0) {
        return;
    }

    // The kit's tooltip: panel fill, 1 px control edge, 11 px text (FD-73 mock).
    const auto& bd = m_bands[static_cast<size_t>(m_hoveredBand)];
    const auto inner = graphInnerBounds(bounds);
    const auto node = graphNodePosition(static_cast<size_t>(m_hoveredBand), bounds);
    const auto c = EditorKit::emberColors();
    const std::string bandId = bd.legacySlot ? bd.name : "Slot " + std::to_string(bd.slotIndex + 1u);
    const std::string shape =
        bd.usesSlope ? formatSlope(bd.q) : (bd.usesGain ? formatGain(bd.gain) : ("Q " + formatQ(bd.q)));
    const std::string text = bandId + " " + bandTypeSuffix(bd.typeName) + " - " +
                             formatFreq(static_cast<size_t>(m_hoveredBand), bd.freq) + " - " + shape +
                             (bd.enabled ? "" : " (off)");
    const float w = renderer.measureText(text, 11.0f).width + 16.0f;
    const float x = std::clamp(node.x - w * 0.5f, inner.x + 4.0f, inner.right() - w - 4.0f);
    const float y = node.y - 22.0f - 14.0f < inner.y ? node.y + 14.0f : node.y - 22.0f - 14.0f;
    const NUIRect r{x, y, w, 22.0f};
    renderer.fillRect(r, c.panel);
    renderer.strokeRect(r, 1.0f, c.edge);
    EditorKit::drawTextLeft(renderer, text, r.x + 8.0f, r.y + 11.0f, 11.0f, c.ink);
}

void AestraEQEditor::drawDynamicDetectorHandle(NUIRenderer& renderer, const NUIRect& bounds) {
    const int idx = (m_selectedBand >= 0 && m_selectedBand < static_cast<int>(m_bands.size())) ? m_selectedBand : -1;
    if (idx < 0)
        return;
    const auto& bd = m_bands[static_cast<size_t>(idx)];
    if (bd.legacySlot || !bd.dynamicEnabled || bd.sidechainLinked)
        return;

    const auto inner = graphInnerBounds(bounds);
    const NUIColor c = bandColor(bd.slotIndex);
    const auto node = graphNodePosition(static_cast<size_t>(idx), bounds);
    const float x = inner.x + std::clamp(bd.sidechainFreq, 0.0f, 1.0f) * inner.width;
    const float q = std::clamp(bd.sidechainQ, 0.0f, 1.0f);
    const float halfW = std::clamp(64.0f - q * 50.0f, 12.0f, 64.0f);
    const float y = inner.bottom() - 18.0f;
    const float x1 = std::clamp(x - halfW, inner.x + 5.0f, inner.right() - 5.0f);
    const float x2 = std::clamp(x + halfW, inner.x + 5.0f, inner.right() - 5.0f);
    const bool dragging = m_draggingDetectorBand == idx;

    renderer.drawLine({node.x, node.y}, {x, y}, 1.0f, c.withAlpha(dragging ? 0.24f : 0.14f));
    renderer.drawLine({x1, y}, {x2, y}, dragging ? 2.0f : 1.4f, c.withAlpha(dragging ? 0.78f : 0.48f));
    renderer.drawLine({x, y - 13.0f}, {x, y + 13.0f}, 1.0f, c.withAlpha(dragging ? 0.42f : 0.22f));

    const NUIRect handle{x - 6.0f, y - 6.0f, 12.0f, 12.0f};
    renderer.fillRoundedRect({handle.x - 4.0f, handle.y - 4.0f, handle.width + 8.0f, handle.height + 8.0f}, 5.0f,
                             c.withAlpha(dragging ? 0.12f : 0.06f));
    renderer.fillRoundedRect(handle, 3.0f, editorNeutral(0.031f, 0.94f));
    renderer.strokeRoundedRect(handle, 3.0f, dragging ? 1.6f : 1.1f, c.withAlpha(dragging ? 0.95f : 0.72f));

    char freqBuf[24];
    const float hz = graphFreqHz(bd.sidechainFreq);
    if (hz >= 1000.0f)
        std::snprintf(freqBuf, sizeof(freqBuf), "%.2fk", hz / 1000.0f);
    else
        std::snprintf(freqBuf, sizeof(freqBuf), "%.0f", hz);
    const NUIRect chip{std::clamp(x - 42.0f, inner.x + 6.0f, inner.right() - 84.0f), y + 11.0f, 84.0f, 19.0f};
    renderer.fillRoundedRect(chip, 5.0f, editorNeutral(0.026f, 0.86f));
    renderer.strokeRoundedRect(chip, 5.0f, 1.0f, c.withAlpha(0.24f));
    renderer.drawText("DET", {chip.x + 7.0f, std::round(renderer.calculateTextY(chip, 7.4f))}, 7.4f,
                      c.withAlpha(0.76f));
    renderer.drawText(freqBuf, {chip.x + 31.0f, std::round(renderer.calculateTextY(chip, 7.4f))}, 7.4f,
                      NUIThemeManager::getInstance().getColor("textSecondary").withAlpha(0.76f));
}

void AestraEQEditor::drawBandContextMenu(NUIRenderer& renderer) {
    if (m_bandContextMenuBand < 0 || m_bandContextMenuBand >= static_cast<int>(m_bands.size()))
        return;

    auto& theme = NUIThemeManager::getInstance();
    const auto& bd = m_bands[static_cast<size_t>(m_bandContextMenuBand)];
    const NUIColor band = bandColor(bd.slotIndex);
    const std::string bandId = bd.name.empty() ? bandIdLabel(static_cast<size_t>(m_bandContextMenuBand)) : bd.name;
    const std::string typeLabel = bandTypeSuffix(bd.typeName);
    renderer.fillRoundedRect(m_bandContextMenuRect, 8.0f, editorNeutral(0.031f, 0.96f));
    renderer.strokeRoundedRect(m_bandContextMenuRect, 8.0f, 1.0f, band.withAlpha(0.34f));
    renderer.drawText(bandId, {m_bandContextMenuRect.x + 10.0f, m_bandContextMenuRect.y + 10.0f}, 9.5f,
                      band.withAlpha(0.96f));
    renderer.drawText(typeLabel, {m_bandContextMenuRect.x + 44.0f, m_bandContextMenuRect.y + 10.0f}, 9.0f,
                      theme.getColor("textSecondary").withAlpha(0.70f));
    renderer.drawLine({m_bandContextMenuRect.x + 8.0f, m_bandContextMenuRect.y + 29.0f},
                      {m_bandContextMenuRect.right() - 8.0f, m_bandContextMenuRect.y + 29.0f}, 1.0f,
                      editorInk(0.060f));

    static constexpr BandMenuAction kActions[] = {
        BandMenuAction::Reset,   BandMenuAction::InvertGain, BandMenuAction::ToggleDynamic, BandMenuAction::SplitLR,
        BandMenuAction::SplitMS, BandMenuAction::Copy,       BandMenuAction::Paste,         BandMenuAction::Duplicate,
        BandMenuAction::Delete,  BandMenuAction::ClearAll};
    static constexpr const char* kLabels[] = {"Reset band", "Invert gain",    "Dynamic EQ", "Split L/R",
                                              "Split M/S",  "Copy",           "Paste",      "Duplicate",
                                              "Delete",     "Clear all bands"};
    static constexpr const char* kShortcuts[] = {"Home", "Ctrl+I", "", "", "", "Ctrl+C", "Ctrl+V", "Ctrl+D", "Delete", ""};
    static_assert(std::size(kActions) == std::tuple_size_v<decltype(m_bandContextOptionRects)>,
                  "Band context draw actions must match option rows");
    static_assert(std::size(kLabels) == std::size(kActions), "Band context labels must match actions");
    static_assert(std::size(kShortcuts) == std::size(kActions), "Band context shortcuts must match actions");
    const auto contextIcon = [](BandMenuAction action) -> std::shared_ptr<NUIIcon> {
        switch (action) {
        case BandMenuAction::Reset:
            return resetIcon();
        case BandMenuAction::InvertGain:
            return invertIcon();
        case BandMenuAction::ToggleDynamic:
            return dynamicIcon();
        case BandMenuAction::SplitLR:
            return splitLRIcon();
        case BandMenuAction::SplitMS:
            return splitMSIcon();
        case BandMenuAction::Copy:
            return copyIcon();
        case BandMenuAction::Paste:
            return pasteIcon();
        case BandMenuAction::Duplicate:
            return duplicateIcon();
        case BandMenuAction::Delete:
            return removeIcon();
        case BandMenuAction::ClearAll:
            return clearAllIcon();
        }
        return nullptr;
    };
    for (size_t i = 0; i < m_bandContextOptionRects.size(); ++i) {
        const auto r = m_bandContextOptionRects[i];
        const bool hovered = static_cast<int>(i) == m_hoveredBandContextOption;
        const bool enabled = canApplyBandContextAction(kActions[i]);
        const bool dynamic = kActions[i] == BandMenuAction::ToggleDynamic;
        const bool dynamicOn = dynamic && bd.dynamicEnabled;
        const bool destructive = kActions[i] == BandMenuAction::Delete || kActions[i] == BandMenuAction::ClearAll;
        const bool clipboard = kActions[i] == BandMenuAction::Copy || kActions[i] == BandMenuAction::Paste ||
                               kActions[i] == BandMenuAction::Duplicate;
        if (i == 3 || i == 5 || i == 8 || i == 9) {
            renderer.drawLine({m_bandContextMenuRect.x + 10.0f, r.y - 5.0f},
                              {m_bandContextMenuRect.right() - 10.0f, r.y - 5.0f}, 1.0f,
                              editorInk(destructive ? 0.070f : 0.052f));
        }
        if ((hovered && enabled) || dynamicOn) {
            renderer.fillRoundedRect(r, 5.0f,
                                     destructive ? NUIColor(0.973f, 0.443f, 0.443f, 0.095f)
                                                 : band.withAlpha(dynamicOn ? 0.18f : (clipboard ? 0.16f : 0.14f)));
            renderer.strokeRoundedRect(r, 5.0f, 1.0f,
                                       destructive ? NUIColor(0.973f, 0.443f, 0.443f, 0.34f)
                                                   : band.withAlpha(dynamicOn ? 0.36f : 0.24f));
        }
        const NUIColor textColor = destructive
                                       ? NUIColor(0.973f, 0.443f, 0.443f, enabled ? (hovered ? 0.95f : 0.62f) : 0.22f)
                                       : (dynamicOn ? band.withAlpha(0.96f)
                                                    : (enabled ? theme.getColor("textSecondary").withAlpha(0.88f)
                                                               : theme.getColor("textSecondary").withAlpha(0.32f)));
        drawSvgIcon(renderer, contextIcon(kActions[i]), {r.x + 8.0f, r.y + 4.0f, 14.0f, 14.0f}, textColor, 12.5f);
        renderer.drawText(kLabels[i], {r.x + 28.0f, std::round(renderer.calculateTextY(r, 9.0f))}, 9.0f, textColor);
        if (kShortcuts[i][0] != '\0') {
            renderer.drawText(kShortcuts[i], {r.right() - 44.0f, std::round(renderer.calculateTextY(r, 8.2f))}, 8.2f,
                              destructive ? NUIColor(0.973f, 0.443f, 0.443f, enabled ? 0.40f : 0.14f)
                                          : (enabled ? theme.getColor("textSecondary").withAlpha(0.44f)
                                                     : theme.getColor("textSecondary").withAlpha(0.18f)));
        }
    }
}

void AestraEQEditor::drawNumericEditBox(NUIRenderer& renderer) {
    if (!m_numericEditActive)
        return;
    auto& theme = NUIThemeManager::getInstance();
    const auto r = numericEditBounds();
    const NUIColor band = m_numericEditBand >= 0 && m_numericEditBand < static_cast<int>(m_bands.size())
                              ? bandColor(m_bands[static_cast<size_t>(m_numericEditBand)].slotIndex)
                              : accent();
    renderer.fillRoundedRect(r, 7.0f, editorNeutral(0.031f, 0.96f));
    renderer.strokeRoundedRect(r, 7.0f, 1.2f, band.withAlpha(0.62f));
    const char* label = "VALUE";
    switch (m_numericEditTarget) {
    case Knob::Freq:
        label = "FREQ";
        break;
    case Knob::Gain:
        if (m_numericEditBand >= 0 && m_numericEditBand < static_cast<int>(m_bands.size())) {
            const auto& bd = m_bands[static_cast<size_t>(m_numericEditBand)];
            label = bd.usesGain ? "GAIN" : (bd.usesSlope ? "SLOPE" : "Q");
        }
        break;
    case Knob::Q:
        label = "Q";
        break;
    default:
        break;
    }
    renderer.drawText(label, {r.x + 10.0f, r.y + 7.0f}, 8.0f, theme.getColor("textSecondary").withAlpha(0.78f));
    renderer.drawText(m_numericEditText + "_", {r.x + 52.0f, r.y + 6.0f}, 10.0f,
                      theme.getColor("textPrimary").withAlpha(0.94f));
}

// ---- Spectrum worker ----
void AestraEQEditor::updateSpectrumSnapshot() {
    if (m_analyzerFrozen)
        return;

    std::array<float, 160> next{};
    bool ready = false;
    {
        std::lock_guard<std::mutex> lock(m_spectrumMutex);
        if (m_spectrumResultReady) {
            next = m_workerResultMagnitudes;
            m_lastAnalyzerSerial = m_workerResultSerial;
            m_pendingAnalyzerSerial = 0;
            m_spectrumResultReady = false;
            ready = true;
        }
    }
    if (ready) {
        static constexpr float kRiseRates[] = {0.82f, 0.55f, 0.35f};
        static constexpr float kFallHold[] = {0.78f, 0.92f, 0.975f};
        const size_t decayIdx = std::min<size_t>(m_analyzerDecayIndex, 2u);
        const float rise = kRiseRates[decayIdx];
        const float hold = kFallHold[decayIdx];
        const float peakHold = decayIdx == 0 ? 0.88f : (decayIdx == 1 ? 0.945f : 0.982f);
        for (size_t i = 0; i < m_spectrumMagnitudes.size(); ++i) {
            const float cur = m_spectrumMagnitudes[i];
            const float tgt = next[i];
            if (tgt >= cur)
                m_spectrumMagnitudes[i] = cur + (tgt - cur) * rise;
            else
                m_spectrumMagnitudes[i] = cur * hold + tgt * (1.0f - hold);
            m_spectrumPeakMagnitudes[i] = std::max(m_spectrumMagnitudes[i], m_spectrumPeakMagnitudes[i] * peakHold);
        }
    }
    std::array<float, 160> nextCollision{};
    bool collisionReady = false;
    {
        std::lock_guard<std::mutex> lock(m_spectrumMutex);
        if (m_spectrumCollisionResultReady) {
            nextCollision = m_workerResultCollisionMagnitudes;
            m_spectrumCollisionResultReady = false;
            collisionReady = true;
        }
    }
    if (collisionReady) {
        const float rise = 0.58f;
        const float hold = 0.88f;
        for (size_t i = 0; i < m_collisionMagnitudes.size(); ++i) {
            const float cur = m_collisionMagnitudes[i];
            const float tgt = nextCollision[i];
            m_collisionMagnitudes[i] = tgt >= cur ? cur + (tgt - cur) * rise : cur * hold + tgt * (1.0f - hold);
        }
    } else if (m_analyzerCollisionEnabled) {
        for (auto& v : m_collisionMagnitudes)
            v *= 0.96f;
    } else {
        for (auto& v : m_collisionMagnitudes)
            v *= 0.82f;
    }

    auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
    if (!eq)
        return;
    uint64_t serial = 0;
    uint64_t collisionSerial = 0;
    const auto source = m_analyzerSourceIndex == 0 ? Aestra::Audio::Plugins::AestraEQ::AnalyzerSource::Pre
                                                   : Aestra::Audio::Plugins::AestraEQ::AnalyzerSource::Post;
    const auto stereoMode = analyzerStereoMode();
    if (!eq->getAnalyzerWindow(m_analyzerWindow, &serial, source, stereoMode) || m_pendingAnalyzerSerial != 0)
        return;

    std::array<float, Aestra::Audio::Plugins::AestraEQ::kAnalyzerWindowSize> collisionWindow{};
    bool hasCollisionWindow = false;
    if (m_analyzerCollisionEnabled) {
        const auto collisionSource = m_analyzerSourceIndex == 0 ? Aestra::Audio::Plugins::AestraEQ::AnalyzerSource::Post
                                                                : Aestra::Audio::Plugins::AestraEQ::AnalyzerSource::Pre;
        hasCollisionWindow = eq->getAnalyzerWindow(collisionWindow, &collisionSerial, collisionSource, stereoMode);
    }
    const uint64_t requestSerial = serial ^ (hasCollisionWindow ? (collisionSerial << 1u) : 0u);
    if (requestSerial == m_lastAnalyzerSerial)
        return;

    {
        std::lock_guard<std::mutex> lock(m_spectrumMutex);
        m_workerAnalyzerWindow = m_analyzerWindow;
        m_workerAnalyzerCollisionWindow = collisionWindow;
        m_spectrumCollisionWorkPending = hasCollisionWindow;
        m_workerRequestedSerial = requestSerial;
        m_spectrumWorkPending = true;
        m_pendingAnalyzerSerial = requestSerial;
    }
    m_spectrumCv.notify_one();
}

void AestraEQEditor::analyzerWorkerMain() {
    while (true) {
        std::array<float, Aestra::Audio::Plugins::AestraEQ::kAnalyzerWindowSize> win{};
        std::array<float, Aestra::Audio::Plugins::AestraEQ::kAnalyzerWindowSize> collisionWin{};
        uint64_t serial = 0;
        bool computeCollision = false;
        {
            std::unique_lock<std::mutex> lock(m_spectrumMutex);
            m_spectrumCv.wait(lock, [this]() { return m_spectrumStop || m_spectrumWorkPending; });
            if (m_spectrumStop)
                return;
            win = m_workerAnalyzerWindow;
            collisionWin = m_workerAnalyzerCollisionWindow;
            computeCollision = m_spectrumCollisionWorkPending;
            serial = m_workerRequestedSerial;
            m_spectrumWorkPending = false;
            m_spectrumCollisionWorkPending = false;
        }
        auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
        const double sr = eq ? std::max(1.0, eq->getAnalyzerSampleRate()) : 48000.0;
        const float analyzerTilt = analyzerTiltDbPerOct();
        static constexpr size_t kBins = 160; // static: MSVC will not capture it as a template argument
        const auto computeMagnitudes =
            [&](const std::array<float, Aestra::Audio::Plugins::AestraEQ::kAnalyzerWindowSize>& input) {
                std::array<float, kBins> mags{};
                std::array<float, Aestra::Audio::Plugins::AestraEQ::kAnalyzerWindowSize> w{};
                const size_t N = input.size();
                const float div = N > 1 ? static_cast<float>(N - 1) : 1.0f;
                for (size_t n = 0; n < N; ++n) {
                    const float h = 0.5f - 0.5f * std::cos(2.0f * kPi * static_cast<float>(n) / div);
                    w[n] = input[n] * h;
                }
                const float logMin = std::log10(20.0f), logMax = std::log10(20000.0f);
                for (size_t bin = 0; bin < kBins; ++bin) {
                    const float t = static_cast<float>(bin) / static_cast<float>(kBins - 1);
                    const float hz = std::pow(10.0f, logMin + t * (logMax - logMin));
                    const float omega = 2.0f * kPi * hz / static_cast<float>(sr);
                    const float cs = std::cos(omega), sn = std::sin(omega);
                    const float coeff = 2.0f * cs;
                    float q1 = 0, q2 = 0;
                    for (size_t n = 0; n < N; ++n) {
                        const float q0 = coeff * q1 - q2 + w[n];
                        q2 = q1;
                        q1 = q0;
                    }
                    const float re = q1 - q2 * cs;
                    const float im = q2 * sn;
                    const float mag = std::sqrt(re * re + im * im) / static_cast<float>(N);
                    const float db = 20.0f * std::log10(std::max(mag * 8.0f, 1.0e-5f));
                    const float tiltedDb = db + analyzerTilt * std::log2(std::max(hz, 20.0f) / 1000.0f);
                    mags[bin] = std::clamp((tiltedDb + 72.0f) / 72.0f, 0.0f, 1.0f);
                }
                return mags;
            };

        const auto mags = computeMagnitudes(win);
        std::array<float, kBins> collision{};
        bool hasCollision = false;
        if (computeCollision) {
            const auto other = computeMagnitudes(collisionWin);
            const float strength = analyzerCollisionStrength();
            const float threshold = 0.24f - strength * 0.045f;
            const float scale = 1.12f + strength * 0.34f;
            const float proximityScale = 1.65f + strength * 0.55f;
            for (size_t i = 0; i < kBins; ++i) {
                const float overlap = std::min(mags[i], other[i]);
                const float proximity = 1.0f - std::min(std::abs(mags[i] - other[i]) * proximityScale, 1.0f);
                collision[i] = std::clamp((overlap - threshold) * scale, 0.0f, 1.0f) * proximity;
            }
            hasCollision = true;
        }
        {
            std::lock_guard<std::mutex> lock(m_spectrumMutex);
            m_workerResultMagnitudes = mags;
            m_workerResultCollisionMagnitudes = collision;
            m_workerResultSerial = serial;
            m_spectrumResultReady = true;
            m_spectrumCollisionResultReady = hasCollision;
        }
    }
}

// ---- Formatters ----
std::string AestraEQEditor::formatFreq(size_t idx, float norm) const {
    const bool dynamic = idx < m_bands.size() && !m_bands[idx].legacySlot;
    const float hz = dynamic ? graphFreqHz(norm) : bandFreqHz(m_bands[idx].slotIndex, norm);
    char buf[32];
    if (hz >= 1000.0f)
        std::snprintf(buf, sizeof(buf), "%.2f kHz", hz / 1000.0f);
    else
        std::snprintf(buf, sizeof(buf), "%d Hz", static_cast<int>(hz + 0.5f));
    return buf;
}
std::string AestraEQEditor::formatGain(float norm) const {
    float db = -18.0f + norm * 36.0f;
    if (std::abs(db) < 0.05f) {
        db = 0.0f;
    }
    char buf[16];
    if (db == 0.0f) {
        std::snprintf(buf, sizeof(buf), "0.0dB");
    } else if (db > 0.0f) {
        std::snprintf(buf, sizeof(buf), "+%.1fdB", db);
    } else {
        std::snprintf(buf, sizeof(buf), "%.1fdB", db);
    }
    return buf;
}
std::string AestraEQEditor::formatQ(float norm) const {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%.2f", 0.1f + norm * 9.9f);
    return buf;
}
std::string AestraEQEditor::formatSlope(float norm) const {
    return std::to_string(slopeDbFromNorm(norm)) + "dB/oct";
}

// ---- Interaction ----
int AestraEQEditor::hitTestGraphNode(float x, float y) const {
    if (!m_graphBounds.contains({x, y}))
        return -1;
    // An enabled node wins over a disabled one under the same pointer (the six fixed bands always have a node, on or
    // off, so an off band can sit exactly on an on one); an isolated off node stays clickable.
    int best = -1;
    float bestD = 16.0f;
    bool bestOn = false;
    for (size_t i = 0; i < m_bands.size(); ++i) {
        const NUIPoint n = graphNodePosition(i, m_graphBounds);
        const float d = std::hypot(n.x - x, n.y - y);
        const bool on = m_bands[i].enabled;
        if (d > 16.0f || (bestOn && !on)) continue;
        if ((on && !bestOn) || d <= bestD) {
            bestD = d;
            best = static_cast<int>(i);
            bestOn = on;
        }
    }
    return best;
}

int AestraEQEditor::hitTestDynamicDetectorHandle(float x, float y) const {
    const int idx = (m_selectedBand >= 0 && m_selectedBand < static_cast<int>(m_bands.size())) ? m_selectedBand : -1;
    if (idx < 0 || !m_graphBounds.contains({x, y}))
        return -1;
    const auto& bd = m_bands[static_cast<size_t>(idx)];
    if (bd.legacySlot || !bd.dynamicEnabled || bd.sidechainLinked)
        return -1;

    const auto inner = graphInnerBounds(m_graphBounds);
    const float handleX = inner.x + std::clamp(bd.sidechainFreq, 0.0f, 1.0f) * inner.width;
    const float handleY = inner.bottom() - 18.0f;
    const NUIRect hit{handleX - 12.0f, handleY - 14.0f, 24.0f, 28.0f};
    return hit.contains({x, y}) ? idx : -1;
}

void AestraEQEditor::updateBandFromGraphPosition(int idx, const NUIPoint& p, NUIModifiers modifiers) {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size()) || !m_instance)
        return;
    const auto inner = graphInnerBounds(m_graphBounds);
    auto& bd = m_bands[idx];
    const bool fine = modifiers & NUIModifiers::Shift;
    const bool lockFrequency = (modifiers & NUIModifiers::Ctrl) || (modifiers & NUIModifiers::Super);

    float nextFreq = bd.freq;
    float nextGain = bd.gain;
    if (fine) {
        const float dx = (p.x - m_graphDragStartPosition.x) / std::max(1.0f, inner.width);
        const float dy = (m_graphDragStartPosition.y - p.y) / std::max(1.0f, inner.height);
        nextFreq = std::clamp(m_graphDragStartFreq + dx * 0.25f, 0.0f, 1.0f);
        nextGain = std::clamp(m_graphDragStartGain + dy * 0.25f, 0.0f, 1.0f);
    } else {
        const float xn = std::clamp((p.x - inner.x) / std::max(1.0f, inner.width), 0.0f, 1.0f);
        const float yn = std::clamp(1.0f - (p.y - inner.y) / std::max(1.0f, inner.height), 0.0f, 1.0f);
        const float logMin = std::log10(20.0f), logMax = std::log10(20000.0f);
        const float hz = std::pow(10.0f, logMin + xn * (logMax - logMin));
        nextFreq = bd.legacySlot ? bandNormFromHz(bd.slotIndex, hz) : graphNormFromHz(hz);
        const float db = yn * curveDbRange() * 2.0f - curveDbRange();
        nextGain = std::clamp((db + 18.0f) / 36.0f, 0.0f, 1.0f);
    }

    if (lockFrequency)
        nextFreq = m_graphDragStartFreq;
    bd.freq = nextFreq;
    if (bd.legacySlot) {
        m_instance->setParameter(bd.freqId, bd.freq);
    }
    if (bd.usesGain) {
        bd.gain = nextGain;
        if (bd.legacySlot) {
            m_instance->setParameter(bd.gainId, bd.gain);
        }
    }
    if (!bd.legacySlot) {
        writeDynamicBandSnapshot(idx);
    }
    setDirty(true);
}

void AestraEQEditor::updateDynamicDetectorFromGraphPosition(int idx, const NUIPoint& p, NUIModifiers modifiers) {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size()) || !m_instance)
        return;
    auto& bd = m_bands[static_cast<size_t>(idx)];
    if (bd.legacySlot || !bd.dynamicEnabled || bd.sidechainLinked)
        return;

    const auto inner = graphInnerBounds(m_graphBounds);
    const bool fine = modifiers & NUIModifiers::Shift;
    if (fine) {
        const float dx = (p.x - m_graphDragStartPosition.x) / std::max(1.0f, inner.width);
        bd.sidechainFreq = std::clamp(m_detectorDragStartFreq + dx * 0.25f, 0.0f, 1.0f);
    } else {
        bd.sidechainFreq = std::clamp((p.x - inner.x) / std::max(1.0f, inner.width), 0.0f, 1.0f);
    }

    bd.sidechainQ = std::clamp(m_detectorDragStartQ + (m_graphDragStartPosition.y - p.y) / 180.0f, 0.0f, 1.0f);
    writeDynamicBandSnapshot(idx);
    setDirty(true);
}

bool AestraEQEditor::writeDynamicBandSnapshot(int bandIdx) {
    if (bandIdx < 0 || bandIdx >= static_cast<int>(m_bands.size()))
        return false;
    auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
    if (!eq)
        return false;
    const auto& bd = m_bands[static_cast<size_t>(bandIdx)];
    if (bd.legacySlot)
        return false;

    Aestra::Audio::Plugins::AestraEQ::DynamicBandSlotDefaults next{
        bd.enabled, filterTypeFromNorm(bd.typeNorm), stereoModeFromNorm(bd.stereoNorm), bd.freq, bd.gain, bd.q, false,
    };
    next.dynamicEnabled = bd.dynamicEnabled;
    next.targetGainNorm = bd.targetGain;
    next.thresholdNorm = bd.dynamicThreshold;
    next.kneeNorm = bd.dynamicKnee;
    next.attackNorm = bd.dynamicAttack;
    next.releaseNorm = bd.dynamicRelease;
    next.sidechainLinked = bd.sidechainLinked;
    next.sidechainType = bd.sidechainType;
    next.sidechainFrequencyNorm = bd.sidechainFreq;
    next.sidechainQNorm = bd.sidechainQ;
    return eq->setDynamicBandSlot(bd.slotIndex, next);
}

void AestraEQEditor::setBandValue(int idx, Knob target, float v) {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size()) || !m_instance)
        return;
    auto& bd = m_bands[idx];
    v = std::clamp(v, 0.0f, 1.0f);
    switch (target) {
    case Knob::Enable:
        bd.enabled = v > 0.5f;
        if (bd.legacySlot) {
            m_instance->setParameter(bd.enableId, bd.enabled ? 1.0f : 0.0f);
        } else {
            writeDynamicBandSnapshot(idx);
        }
        if (!bd.enabled) {
            auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
            if (eq && eq->isBandSoloed(bd.slotIndex)) {
                eq->setSoloBandSlot(-1);
            }
        }
        break;
    case Knob::Freq:
        bd.freq = v;
        if (bd.legacySlot) {
            m_instance->setParameter(bd.freqId, v);
        } else {
            writeDynamicBandSnapshot(idx);
        }
        break;
    case Knob::Gain:
        if (bd.usesGain) {
            bd.gain = v;
            if (bd.legacySlot) {
                m_instance->setParameter(bd.gainId, v);
            } else {
                writeDynamicBandSnapshot(idx);
            }
        } else if (bd.usesSlope) {
            bd.q = quantizeSlopeNorm(v);
            if (bd.legacySlot) {
                m_instance->setParameter(bd.qId, bd.q);
            } else {
                writeDynamicBandSnapshot(idx);
            }
        } else {
            bd.q = v;
            if (bd.legacySlot) {
                m_instance->setParameter(bd.qId, bd.q);
            } else {
                writeDynamicBandSnapshot(idx);
            }
        }
        break;
    case Knob::Q:
        if (!bd.usesSlope) {
            bd.q = v;
            if (bd.legacySlot) {
                m_instance->setParameter(bd.qId, v);
            } else {
                writeDynamicBandSnapshot(idx);
            }
        }
        break;
    case Knob::Type:
        if (bd.legacySlot && bd.typeId != 0) {
            const float cur = std::round(quantizeTypeNorm(m_instance->getParameter(bd.typeId)) * 3.0f);
            const float next = std::fmod(cur + 1.0f, 4.0f) / 3.0f;
            m_instance->setParameter(bd.typeId, quantizeTypeNorm(next));
        } else if (!bd.legacySlot) {
            const float cur = std::round(std::clamp(bd.typeNorm, 0.0f, 1.0f) * 7.0f);
            bd.typeNorm = std::fmod(cur + 1.0f, 8.0f) / 7.0f;
            const auto type = filterTypeFromNorm(bd.typeNorm);
            bd.typeName = bd.name + " \u00B7 " + filterTypeLabel(type, "Bell");
            bd.usesGain = filterTypeUsesGain(type);
            bd.gain = bd.usesGain ? bd.gain : 0.5f;
            bd.usesSlope = filterTypeUsesSlope(type);
            writeDynamicBandSnapshot(idx);
        }
        break;
    case Knob::Stereo:
        if (bd.legacySlot && bd.stereoId != 0) {
            const float cur = std::round(quantizeStereoNorm(m_instance->getParameter(bd.stereoId)) * 4.0f);
            const float next = std::fmod(cur + 1.0f, 5.0f) / 4.0f;
            m_instance->setParameter(bd.stereoId, quantizeStereoNorm(next));
        } else if (!bd.legacySlot) {
            const float cur = std::round(quantizeStereoNorm(bd.stereoNorm) * 4.0f);
            const float next = std::fmod(cur + 1.0f, 5.0f) / 4.0f;
            bd.stereoNorm = quantizeStereoNorm(next);
            writeDynamicBandSnapshot(idx);
        }
        break;
    case Knob::DynamicEnable:
        bd.dynamicEnabled = v > 0.5f;
        if (!bd.legacySlot) {
            if (bd.sidechainLinked) {
                bd.sidechainFreq = bd.freq;
                bd.sidechainQ = bd.q;
            }
            writeDynamicBandSnapshot(idx);
        }
        break;
    case Knob::Threshold:
        bd.dynamicThreshold = v;
        if (!bd.legacySlot) writeDynamicBandSnapshot(idx);
        break;
    case Knob::Attack:
        bd.dynamicAttack = v;
        if (!bd.legacySlot) writeDynamicBandSnapshot(idx);
        break;
    case Knob::Release:
        bd.dynamicRelease = v;
        if (!bd.legacySlot) writeDynamicBandSnapshot(idx);
        break;
    case Knob::Knee:
        bd.dynamicKnee = v;
        if (!bd.legacySlot) writeDynamicBandSnapshot(idx);
        break;
    case Knob::Range:
        bd.targetGain = v;
        if (!bd.legacySlot) writeDynamicBandSnapshot(idx);
        break;
    case Knob::Slope:
        if (bd.usesSlope) {
            bd.q = quantizeSlopeNorm(v);
            if (bd.legacySlot) m_instance->setParameter(bd.qId, bd.q);
            else writeDynamicBandSnapshot(idx);
        }
        break;
    case Knob::SidechainLink:
        bd.sidechainLinked = v > 0.5f;
        if (bd.sidechainLinked) {
            bd.sidechainFreq = bd.freq;
            bd.sidechainQ = bd.q;
        }
        if (!bd.legacySlot) writeDynamicBandSnapshot(idx);
        break;
    default:
        break;
    }
    setDirty(true);
}

void AestraEQEditor::setBandType(int idx, uint32_t typeIndex) {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size()) || !m_instance)
        return;
    auto& bd = m_bands[static_cast<size_t>(idx)];
    if (bd.typeId == 0 && bd.legacySlot)
        return;
    if (bd.legacySlot) {
        const uint32_t clamped = std::min<uint32_t>(typeIndex, 3u);
        bd.typeNorm = quantizeTypeNorm(static_cast<float>(clamped) / 3.0f);
        m_instance->setParameter(bd.typeId, bd.typeNorm);
    } else {
        const uint32_t clamped = std::min<uint32_t>(typeIndex, 7u);
        const bool wasSlope = bd.usesSlope;
        bd.typeNorm = static_cast<float>(clamped) / 7.0f;
        const auto type = filterTypeFromNorm(bd.typeNorm);
        bd.typeName = bd.name + " \u00B7 " + filterTypeLabel(type, "Bell");
        bd.usesGain = filterTypeUsesGain(type);
        bd.gain = bd.usesGain ? bd.gain : 0.5f;
        bd.usesSlope = filterTypeUsesSlope(type);
        if (bd.usesSlope && !wasSlope) {
            bd.q = type == Aestra::Audio::Plugins::FilterType::LowCut ? 2.0f / 6.0f : 2.0f / 6.0f;
        } else if (!bd.usesSlope && wasSlope) {
            bd.q =
                Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(Aestra::Audio::Plugins::AestraEQ::kParamBell1Q);
        }
        writeDynamicBandSnapshot(idx);
    }
    m_typeMenuBand = -1;
    m_typeMenuFromNodeQuickAction = false;
    m_hoveredTypeOption = -1;
    m_stereoMenuBand = -1;
    m_stereoMenuFromNodeQuickAction = false;
    m_hoveredStereoOption = -1;
    setDirty(true);
}

void AestraEQEditor::setBandStereoMode(int idx, uint32_t modeIndex) {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size()) || !m_instance)
        return;
    auto& bd = m_bands[static_cast<size_t>(idx)];
    const uint32_t clamped = std::min<uint32_t>(modeIndex, 4u);
    bd.stereoNorm = quantizeStereoNorm(static_cast<float>(clamped) / 4.0f);
    if (bd.legacySlot) {
        if (bd.stereoId != 0)
            m_instance->setParameter(bd.stereoId, bd.stereoNorm);
    } else {
        writeDynamicBandSnapshot(idx);
    }
    m_stereoMenuBand = -1;
    m_stereoMenuFromNodeQuickAction = false;
    m_hoveredStereoOption = -1;
    setDirty(true);
}

void AestraEQEditor::resetParameterToDefault(uint32_t parameterId) {
    if (!m_instance)
        return;
    m_instance->setParameter(parameterId, Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(parameterId));
    syncBandsFromPlugin();
    setDirty(true);
}

void AestraEQEditor::resetBandToDefault(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size()) || !m_instance)
        return;
    const auto& bd = m_bands[static_cast<size_t>(idx)];
    if (!bd.legacySlot) {
        auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
        if (eq) {
            const uint32_t slot = bd.slotIndex;
            auto defaults = Aestra::Audio::Plugins::AestraEQ::dynamicBandSlotDefaults(slot);
            defaults.enabled = true;
            if (eq->setDynamicBandSlot(slot, defaults)) {
                syncBandsFromPlugin();
                const auto found = std::find_if(m_bands.begin(), m_bands.end(),
                                                [slot](const Band& band) { return band.slotIndex == slot; });
                m_selectedBand = found == m_bands.end() ? -1 : static_cast<int>(std::distance(m_bands.begin(), found));
            }
            setDirty(true);
        }
        return;
    }
    m_instance->setParameter(bd.enableId, Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(bd.enableId));
    m_instance->setParameter(bd.freqId, Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(bd.freqId));
    if (bd.gainId != 0) {
        m_instance->setParameter(bd.gainId, Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(bd.gainId));
    }
    m_instance->setParameter(bd.qId, Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(bd.qId));
    if (bd.typeId != 0) {
        m_instance->setParameter(bd.typeId, Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(bd.typeId));
    }
    if (bd.stereoId != 0) {
        m_instance->setParameter(bd.stereoId, Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(bd.stereoId));
    }
    syncBandsFromPlugin();
    m_selectedBand = idx;
    setDirty(true);
}

bool AestraEQEditor::deleteBand(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size()) || !m_instance)
        return false;
    const auto bd = m_bands[static_cast<size_t>(idx)];
    auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
    if (bd.legacySlot) {
        m_instance->setParameter(bd.enableId, Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(bd.enableId));
        m_instance->setParameter(bd.freqId, Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(bd.freqId));
        if (bd.gainId != 0) {
            m_instance->setParameter(bd.gainId, Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(bd.gainId));
        }
        m_instance->setParameter(bd.qId, Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(bd.qId));
        if (bd.typeId != 0) {
            m_instance->setParameter(bd.typeId, Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(bd.typeId));
        }
        if (bd.stereoId != 0) {
            m_instance->setParameter(bd.stereoId, Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(bd.stereoId));
        }
        if (eq && eq->isBandSoloed(bd.slotIndex)) {
            eq->setSoloBandSlot(-1);
        }
    } else if (!eq || !eq->clearDynamicBandSlot(bd.slotIndex)) {
        return false;
    }
    if (bd.legacySlot) { // a fixed band keeps its tab: deleting it turns it off at its defaults
        m_bands[static_cast<size_t>(idx)].enabled = false;
        setDirty(true);
        return true;
    }
    m_bands.erase(m_bands.begin() + idx);
    m_selectedBand = m_bands.empty() ? -1 : std::min(idx, static_cast<int>(m_bands.size()) - 1);
    setDirty(true);
    return true;
}

bool AestraEQEditor::resetBandControlToDefault(int idx, Knob target) {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size()))
        return false;
    const auto& bd = m_bands[static_cast<size_t>(idx)];
    if (!bd.legacySlot) {
        auto& editable = m_bands[static_cast<size_t>(idx)];
        const auto defaults = Aestra::Audio::Plugins::AestraEQ::dynamicBandSlotDefaults(editable.slotIndex);
        switch (target) {
        case Knob::Freq:
            editable.freq = defaults.frequencyNorm;
            break;
        case Knob::Gain:
            editable.gain = defaults.gainNorm;
            break;
        case Knob::Q:
            editable.q = defaults.qOrSlopeNorm;
            break;
        case Knob::Type:
            editable.typeNorm = filterTypeNorm(defaults.type);
            editable.typeName = editable.name + " \u00B7 " + filterTypeLabel(defaults.type, "Bell");
            editable.usesGain = filterTypeUsesGain(defaults.type);
            editable.gain = editable.usesGain ? editable.gain : 0.5f;
            editable.usesSlope = defaults.usesSlope;
            break;
        case Knob::Stereo:
            editable.stereoNorm = stereoNormFromMode(defaults.stereoMode);
            break;
        case Knob::Threshold:
            editable.dynamicThreshold = defaults.thresholdNorm;
            break;
        case Knob::Knee:
            editable.dynamicKnee = defaults.kneeNorm;
            break;
        case Knob::Attack:
            editable.dynamicAttack = defaults.attackNorm;
            break;
        case Knob::Release:
            editable.dynamicRelease = defaults.releaseNorm;
            break;
        case Knob::Range:
            editable.targetGain = defaults.targetGainNorm;
            break;
        case Knob::Enable:
        case Knob::None:
            editable.enabled = defaults.enabled;
            break;
        default:
            return false;
        }
        m_selectedBand = idx;
        writeDynamicBandSnapshot(idx);
        setDirty(true);
        return true;
    }

    uint32_t parameterId = 0;
    bool hasParameter = true;
    switch (target) {
    case Knob::None:
        parameterId = bd.enableId;
        break;
    case Knob::Freq:
        parameterId = bd.freqId;
        break;
    case Knob::Gain:
        parameterId = bd.usesGain ? bd.gainId : bd.qId;
        break;
    case Knob::Q:
        if (bd.usesSlope)
            return false;
        parameterId = bd.qId;
        break;
    case Knob::Type:
        parameterId = bd.typeId;
        m_typeMenuBand = -1;
        m_hoveredTypeOption = -1;
        break;
    case Knob::Stereo:
        parameterId = bd.stereoId;
        break;
    default:
        hasParameter = false;
        break;
    }

    if (!hasParameter)
        return false;
    m_selectedBand = idx;
    resetParameterToDefault(parameterId);
    return true;
}

bool AestraEQEditor::resetGraphBandToDefault(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size()))
        return false;
    const auto& bd = m_bands[static_cast<size_t>(idx)];
    if (!bd.legacySlot) {
        auto& editable = m_bands[static_cast<size_t>(idx)];
        editable.gain = 0.5f;
        editable.q =
            Aestra::Audio::Plugins::AestraEQ::defaultParameterValue(Aestra::Audio::Plugins::AestraEQ::kParamBell1Q);
        m_selectedBand = idx;
        writeDynamicBandSnapshot(idx);
        setDirty(true);
        return true;
    }
    m_selectedBand = idx;
    resetParameterToDefault(bd.usesGain ? bd.gainId : bd.qId);
    return true;
}

void AestraEQEditor::selectAdjacentBand(int direction) {
    const int next = adjacentGraphBand(direction);
    if (next < 0)
        return;
    m_selectedBand = next;
    m_hoveredBand = next;
    m_typeMenuBand = -1;
    m_hoveredTypeOption = -1;
    m_stereoMenuBand = -1;
    m_hoveredStereoOption = -1;
    closeBandContextMenu();
    setDirty(true);
}

int AestraEQEditor::adjacentGraphBand(int direction) const {
    if (m_bands.empty())
        return -1;
    const int fallback = direction >= 0 ? 0 : static_cast<int>(m_bands.size()) - 1;
    const int current =
        (m_selectedBand >= 0 && m_selectedBand < static_cast<int>(m_bands.size())) ? m_selectedBand : fallback;
    const auto bandHz = [this](int idx) {
        const auto& band = m_bands[static_cast<size_t>(idx)];
        return band.legacySlot ? bandFreqHz(band.slotIndex, band.freq) : graphFreqHz(band.freq);
    };
    std::vector<int> order;
    order.reserve(m_bands.size());
    for (size_t i = 0; i < m_bands.size(); ++i) {
        order.push_back(static_cast<int>(i));
    }
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        const float ahz = bandHz(a);
        const float bhz = bandHz(b);
        if (std::abs(ahz - bhz) > 0.01f)
            return ahz < bhz;
        return m_bands[static_cast<size_t>(a)].slotIndex < m_bands[static_cast<size_t>(b)].slotIndex;
    });
    const auto it = std::find(order.begin(), order.end(), current);
    if (it == order.end())
        return -1;
    if (direction >= 0) {
        const auto next = std::next(it);
        return next != order.end() ? *next : -1;
    }
    return it != order.begin() ? *std::prev(it) : -1;
}

void AestraEQEditor::openBandContextMenu(int bandIdx, const NUIPoint& position) {
    if (bandIdx < 0 || bandIdx >= static_cast<int>(m_bands.size()))
        return;
    m_bandContextMenuBand = bandIdx;
    m_hoveredBandContextOption = -1;
    m_typeMenuBand = -1;
    m_hoveredTypeOption = -1;
    m_stereoMenuBand = -1;
    m_hoveredStereoOption = -1;
    m_selectedBand = bandIdx;

    constexpr float kMenuW = 162.0f;
    constexpr float kMenuH = 300.0f;
    const auto root = getBounds();
    const float x = std::clamp(position.x, root.x + kPad, root.right() - kPad - kMenuW);
    const float y =
        std::clamp(position.y, root.y + AestraPanelWindow::TITLE_BAR_H + 6.0f, root.bottom() - kPad - kMenuH);
    m_bandContextMenuRect = {x, y, kMenuW, kMenuH};
    float optionY = y + 34.0f;
    for (size_t i = 0; i < m_bandContextOptionRects.size(); ++i) {
        if (i == 3 || i == 5) {
            optionY += 6.0f;
        } else if (i == 8 || i == 9) {
            optionY += 8.0f;
        }
        m_bandContextOptionRects[i] = {x + 8.0f, optionY, kMenuW - 16.0f, 20.0f};
        optionY += 23.0f;
    }
    setDirty(true);
}

void AestraEQEditor::closeBandContextMenu() {
    m_bandContextMenuBand = -1;
    m_hoveredBandContextOption = -1;
    m_bandContextMenuRect = NUIRect();
    for (auto& r : m_bandContextOptionRects) {
        r = NUIRect();
    }
    setDirty(true);
}

bool AestraEQEditor::canApplyBandContextAction(BandMenuAction action) const {
    if (action == BandMenuAction::ClearAll)
        return m_instance != nullptr;
    if (m_bandContextMenuBand < 0 || m_bandContextMenuBand >= static_cast<int>(m_bands.size()))
        return false;
    const auto& bd = m_bands[static_cast<size_t>(m_bandContextMenuBand)];
    switch (action) {
    case BandMenuAction::Reset:
    case BandMenuAction::Duplicate:
    case BandMenuAction::Copy:
        return true;
    case BandMenuAction::Delete:
        return true;
    case BandMenuAction::InvertGain:
        return bd.usesGain && (bd.gainId != 0 || !bd.legacySlot);
    case BandMenuAction::ToggleDynamic:
        return !bd.legacySlot && bd.usesGain;
    case BandMenuAction::SplitLR:
    case BandMenuAction::SplitMS: {
        if (bd.stereoId == 0 && bd.legacySlot)
            return false;
        auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
        if (eq) {
            return eq->findNextAvailableDynamicBandSlot(bd.slotIndex) >= 0;
        }
        return findDuplicateTargetBand(m_bandContextMenuBand) >= 0;
    }
    case BandMenuAction::Paste:
        return m_bandClipboard.valid;
    }
    return false;
}

void AestraEQEditor::copyBandToClipboard(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size()) || !m_instance)
        return;
    const auto& bd = m_bands[static_cast<size_t>(idx)];
    m_bandClipboard.valid = true;
    m_bandClipboard.enabled = bd.enabled;
    m_bandClipboard.hasGain = bd.usesGain && (bd.gainId != 0 || !bd.legacySlot);
    m_bandClipboard.usesSlope = bd.usesSlope;
    m_bandClipboard.hasType = bd.typeId != 0 || !bd.legacySlot;
    m_bandClipboard.typeUsesLegacyDomain = bd.legacySlot;
    m_bandClipboard.hasStereo = bd.stereoId != 0 || !bd.legacySlot;
    m_bandClipboard.freq = bd.freq;
    m_bandClipboard.freqHz = bd.legacySlot ? bandFreqHz(bd.slotIndex, bd.freq) : graphFreqHz(bd.freq);
    m_bandClipboard.gain = bd.gain;
    m_bandClipboard.q = bd.q;
    m_bandClipboard.type = bd.legacySlot && bd.typeId != 0 ? m_instance->getParameter(bd.typeId) : bd.typeNorm;
    m_bandClipboard.stereo =
        bd.legacySlot && bd.stereoId != 0 ? m_instance->getParameter(bd.stereoId) : quantizeStereoNorm(bd.stereoNorm);
    m_bandClipboard.dynamicEnabled = bd.dynamicEnabled;
    m_bandClipboard.targetGain = bd.targetGain;
    m_bandClipboard.dynamicAmount = bd.dynamicAmount;
    m_bandClipboard.dynamicThreshold = bd.dynamicThreshold;
    m_bandClipboard.dynamicKnee = bd.dynamicKnee;
    m_bandClipboard.dynamicAttack = bd.dynamicAttack;
    m_bandClipboard.dynamicRelease = bd.dynamicRelease;
    m_bandClipboard.sidechainLinked = bd.sidechainLinked;
    m_bandClipboard.sidechainType = bd.sidechainType;
    m_bandClipboard.sidechainFreq = bd.sidechainFreq;
    m_bandClipboard.sidechainQ = bd.sidechainQ;
}

bool AestraEQEditor::pasteClipboardToBand(int idx) {
    if (!m_bandClipboard.valid || idx < 0 || idx >= static_cast<int>(m_bands.size()) || !m_instance)
        return false;
    auto& bd = m_bands[static_cast<size_t>(idx)];
    if (!bd.legacySlot) {
        bd.enabled = m_bandClipboard.enabled;
        bd.freq = graphNormFromHz(m_bandClipboard.freqHz);
        bd.gain = std::clamp(m_bandClipboard.gain, 0.0f, 1.0f);
        bd.q = std::clamp(m_bandClipboard.q, 0.0f, 1.0f);
        if (m_bandClipboard.hasType) {
            bd.typeNorm = dynamicTypeNormFromClipboardType(m_bandClipboard.type, m_bandClipboard.typeUsesLegacyDomain);
        }
        if (m_bandClipboard.hasStereo) {
            bd.stereoNorm = quantizeStereoNorm(m_bandClipboard.stereo);
        }
        bd.dynamicEnabled = m_bandClipboard.dynamicEnabled;
        bd.targetGain = m_bandClipboard.targetGain;
        bd.dynamicAmount = m_bandClipboard.dynamicAmount;
        bd.dynamicThreshold = m_bandClipboard.dynamicThreshold;
        bd.dynamicKnee = m_bandClipboard.dynamicKnee;
        bd.dynamicAttack = m_bandClipboard.dynamicAttack;
        bd.dynamicRelease = m_bandClipboard.dynamicRelease;
        bd.sidechainLinked = m_bandClipboard.sidechainLinked;
        bd.sidechainType = m_bandClipboard.sidechainType;
        bd.sidechainFreq = m_bandClipboard.sidechainFreq;
        bd.sidechainQ = m_bandClipboard.sidechainQ;
        const auto type = filterTypeFromNorm(bd.typeNorm);
        bd.typeName = bd.name + " \u00B7 " + filterTypeLabel(type, "Bell");
        bd.usesGain = filterTypeUsesGain(type);
        bd.usesSlope = filterTypeUsesSlope(type);
        bd.gain = bd.usesGain ? bd.gain : 0.5f;
        if (!writeDynamicBandSnapshot(idx))
            return false;
        syncBandsFromPlugin();
        m_selectedBand = idx;
        setDirty(true);
        return true;
    }
    m_instance->setParameter(bd.enableId, m_bandClipboard.enabled ? 1.0f : 0.0f);
    m_instance->setParameter(bd.freqId, bandNormFromHz(bd.slotIndex, m_bandClipboard.freqHz));
    if (bd.typeId != 0 && m_bandClipboard.hasType) {
        const auto type = clipboardFilterType(m_bandClipboard.type, m_bandClipboard.typeUsesLegacyDomain);
        m_instance->setParameter(bd.typeId, legacyTypeNorm(type));
    }
    if (bd.stereoId != 0 && m_bandClipboard.hasStereo) {
        m_instance->setParameter(bd.stereoId, quantizeStereoNorm(m_bandClipboard.stereo));
    }
    if (bd.usesGain && bd.gainId != 0 && m_bandClipboard.hasGain) {
        m_instance->setParameter(bd.gainId, std::clamp(m_bandClipboard.gain, 0.0f, 1.0f));
    }
    if (bd.usesSlope) {
        m_instance->setParameter(bd.qId, quantizeSlopeNorm(m_bandClipboard.q));
    } else {
        m_instance->setParameter(bd.qId, std::clamp(m_bandClipboard.q, 0.0f, 1.0f));
    }
    syncBandsFromPlugin();
    m_selectedBand = idx;
    setDirty(true);
    return true;
}

int AestraEQEditor::findDuplicateTargetBand(int idx) const {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size()))
        return -1;
    const auto& source = m_bands[static_cast<size_t>(idx)];
    int fallback = -1;
    for (size_t step = 1; step < m_bands.size(); ++step) {
        const int candidate = (idx + static_cast<int>(step)) % static_cast<int>(m_bands.size());
        const auto& target = m_bands[static_cast<size_t>(candidate)];
        if (fallback < 0) {
            fallback = candidate;
        }
        if (target.usesGain == source.usesGain && target.usesSlope == source.usesSlope) {
            return candidate;
        }
    }
    return fallback;
}

bool AestraEQEditor::duplicateBand(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size()))
        return false;
    auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
    if (eq) {
        const auto& source = m_bands[static_cast<size_t>(idx)];
        const float sourceHz = source.legacySlot ? bandFreqHz(source.slotIndex, source.freq) : graphFreqHz(source.freq);
        Aestra::Audio::Plugins::AestraEQ::DynamicBandSlotDefaults copy{
            true,
            source.legacySlot && source.typeId == 0
                ? Aestra::Audio::Plugins::AestraEQ::legacyBandSlot(source.slotIndex).defaultType
                : filterTypeFromNorm(source.typeNorm),
            source.legacySlot && source.stereoId == 0 ? Aestra::Audio::Plugins::AestraEQ::StereoMode::Stereo
                                                      : stereoModeFromNorm(source.stereoNorm),
            graphNormFromHz(sourceHz),
            source.usesGain ? source.gain : 0.5f,
            source.q,
            false,
        };
        copy.dynamicEnabled = source.dynamicEnabled;
        copy.targetGainNorm = source.targetGain;
        copy.thresholdNorm = source.dynamicThreshold;
        copy.kneeNorm = source.dynamicKnee;
        copy.attackNorm = source.dynamicAttack;
        copy.releaseNorm = source.dynamicRelease;
        copy.sidechainLinked = source.sidechainLinked;
        copy.sidechainType = source.sidechainType;
        copy.sidechainFrequencyNorm = source.sidechainFreq;
        copy.sidechainQNorm = source.sidechainQ;
        const int32_t slot = eq->createDynamicBandSlot(copy, source.slotIndex);
        if (slot >= 0) {
            appendDynamicBand(static_cast<uint32_t>(slot));
            m_selectedBand = static_cast<int>(m_bands.size()) - 1;
            setDirty(true);
            return true;
        }
    }
    const int target = findDuplicateTargetBand(idx);
    if (target < 0)
        return false;
    copyBandToClipboard(idx);
    return pasteClipboardToBand(target);
}

bool AestraEQEditor::clearAllBands() {
    auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
    if (!eq)
        return false;
    eq->resetToEmptyState();
    syncBandsFromPlugin();
    m_selectedBand = m_bands.empty() ? -1 : 0;
    m_hoveredBand = -1;
    m_hoveredBandFromGraph = false;
    m_typeMenuBand = -1;
    m_hoveredTypeOption = -1;
    m_stereoMenuBand = -1;
    m_hoveredStereoOption = -1;
    setDirty(true);
    return true;
}

bool AestraEQEditor::splitBandStereoPair(int idx, float sourceStereoNorm, float targetStereoNorm) {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size()) || !m_instance)
        return false;
    const auto source = m_bands[static_cast<size_t>(idx)];
    if (source.stereoId == 0 && source.legacySlot)
        return false;

    auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
    if (eq) {
        const float sourceHz = source.legacySlot ? bandFreqHz(source.slotIndex, source.freq) : graphFreqHz(source.freq);
        Aestra::Audio::Plugins::AestraEQ::DynamicBandSlotDefaults copy{
            true,
            source.legacySlot && source.typeId == 0
                ? Aestra::Audio::Plugins::AestraEQ::legacyBandSlot(source.slotIndex).defaultType
                : filterTypeFromNorm(source.typeNorm),
            stereoModeFromNorm(targetStereoNorm),
            graphNormFromHz(sourceHz),
            source.usesGain ? source.gain : 0.5f,
            source.q,
            source.usesSlope,
        };
        copy.dynamicEnabled = source.dynamicEnabled;
        copy.targetGainNorm = source.targetGain;
        copy.thresholdNorm = source.dynamicThreshold;
        copy.kneeNorm = source.dynamicKnee;
        copy.attackNorm = source.dynamicAttack;
        copy.releaseNorm = source.dynamicRelease;
        copy.sidechainLinked = source.sidechainLinked;
        copy.sidechainType = source.sidechainType;
        copy.sidechainFrequencyNorm = source.sidechainFreq;
        copy.sidechainQNorm = source.sidechainQ;
        const int32_t slot = eq->createDynamicBandSlot(copy, source.slotIndex);
        if (slot < 0)
            return false;

        appendDynamicBand(static_cast<uint32_t>(slot));
        const auto found = std::find_if(m_bands.begin(), m_bands.end(), [slot](const Band& band) {
            return band.slotIndex == static_cast<uint32_t>(slot);
        });
        if (found == m_bands.end())
            return false;
        const int target = static_cast<int>(std::distance(m_bands.begin(), found));
        if (m_bands[static_cast<size_t>(idx)].legacySlot) {
            m_instance->setParameter(m_bands[static_cast<size_t>(idx)].stereoId, quantizeStereoNorm(sourceStereoNorm));
        } else {
            m_bands[static_cast<size_t>(idx)].stereoNorm = quantizeStereoNorm(sourceStereoNorm);
            writeDynamicBandSnapshot(idx);
        }
        m_bands[static_cast<size_t>(target)].stereoNorm = quantizeStereoNorm(targetStereoNorm);
        writeDynamicBandSnapshot(target);
        syncBandsFromPlugin();
        m_selectedBand = target;
        setDirty(true);
        return true;
    }

    const int target = findDuplicateTargetBand(idx);
    if (target < 0)
        return false;

    copyBandToClipboard(idx);
    if (!pasteClipboardToBand(target))
        return false;
    auto& refreshedSource = m_bands[static_cast<size_t>(idx)];
    auto& duplicate = m_bands[static_cast<size_t>(target)];
    if (refreshedSource.legacySlot) {
        m_instance->setParameter(refreshedSource.stereoId, quantizeStereoNorm(sourceStereoNorm));
    } else {
        refreshedSource.stereoNorm = quantizeStereoNorm(sourceStereoNorm);
        writeDynamicBandSnapshot(idx);
    }
    if (duplicate.legacySlot) {
        if (duplicate.stereoId == 0)
            return false;
        m_instance->setParameter(duplicate.stereoId, quantizeStereoNorm(targetStereoNorm));
    } else {
        duplicate.stereoNorm = quantizeStereoNorm(targetStereoNorm);
        writeDynamicBandSnapshot(target);
    }
    syncBandsFromPlugin();
    m_selectedBand = target;
    setDirty(true);
    return true;
}

void AestraEQEditor::applyBandContextAction(BandMenuAction action) {
    if (!canApplyBandContextAction(action))
        return;
    const int idx = m_bandContextMenuBand;
    auto& bd = m_bands[static_cast<size_t>(idx)];
    switch (action) {
    case BandMenuAction::Reset:
        resetBandToDefault(idx);
        break;
    case BandMenuAction::InvertGain:
        if (bd.usesGain && m_instance) {
            bd.gain = 1.0f - bd.gain;
            if (bd.legacySlot) {
                m_instance->setParameter(bd.gainId, bd.gain);
            } else {
                writeDynamicBandSnapshot(idx);
            }
            syncBandsFromPlugin();
            setDirty(true);
        }
        break;
    case BandMenuAction::ToggleDynamic:
        if (!bd.legacySlot && bd.usesGain) {
            bd.dynamicEnabled = !bd.dynamicEnabled;
            if (bd.sidechainLinked) {
                bd.sidechainFreq = bd.freq;
                bd.sidechainQ = bd.q;
            }
            writeDynamicBandSnapshot(idx);
            syncBandsFromPlugin();
            setDirty(true);
        }
        break;
    case BandMenuAction::SplitLR:
        splitBandStereoPair(idx, 0.25f, 0.50f);
        break;
    case BandMenuAction::SplitMS:
        splitBandStereoPair(idx, 0.75f, 1.0f);
        break;
    case BandMenuAction::Duplicate:
        duplicateBand(idx);
        break;
    case BandMenuAction::Delete:
        deleteBand(idx);
        break;
    case BandMenuAction::Copy:
        copyBandToClipboard(idx);
        setDirty(true);
        break;
    case BandMenuAction::Paste:
        pasteClipboardToBand(idx);
        break;
    case BandMenuAction::ClearAll:
        clearAllBands();
        break;
    }
    closeBandContextMenu();
}

bool AestraEQEditor::nudgeSelectedBand(const NUIKeyEvent& event) {
    if (!event.pressed || m_selectedBand < 0 || m_selectedBand >= static_cast<int>(m_bands.size()))
        return false;

    const auto& bd = m_bands[static_cast<size_t>(m_selectedBand)];
    const bool fine = event.modifiers & NUIModifiers::Shift;
    const bool shapeMode = (event.modifiers & NUIModifiers::Ctrl) || (event.modifiers & NUIModifiers::Super) ||
                           (event.modifiers & NUIModifiers::Alt);

    switch (event.keyCode) {
    case NUIKeyCode::Left:
    case NUIKeyCode::Right: {
        const float step = fine ? 0.0025f : 0.0125f;
        const float direction = event.keyCode == NUIKeyCode::Right ? 1.0f : -1.0f;
        setBandValue(m_selectedBand, Knob::Freq, bd.freq + direction * step);
        return true;
    }
    case NUIKeyCode::Up:
    case NUIKeyCode::Down: {
        const float direction = event.keyCode == NUIKeyCode::Up ? 1.0f : -1.0f;
        if (shapeMode || !bd.usesGain) {
            const float step = bd.usesSlope ? (1.0f / 6.0f) : (fine ? 0.01f : 0.04f);
            setBandValue(m_selectedBand, bd.usesSlope ? Knob::Gain : Knob::Q, bd.q + direction * step);
        } else {
            const float step = fine ? (0.1f / 36.0f) : (1.0f / 36.0f);
            setBandValue(m_selectedBand, Knob::Gain, bd.gain + direction * step);
        }
        return true;
    }
    case NUIKeyCode::Home:
        return resetGraphBandToDefault(m_selectedBand);
    default:
        break;
    }

    return false;
}

std::string AestraEQEditor::numericEditValueString(int bandIdx, Knob target) const {
    if (bandIdx < 0 || bandIdx >= static_cast<int>(m_bands.size()))
        return {};
    const auto& bd = m_bands[static_cast<size_t>(bandIdx)];
    char buf[32];
    switch (target) {
    case Knob::Freq: {
        const float hz = bd.legacySlot ? bandFreqHz(bd.slotIndex, bd.freq) : graphFreqHz(bd.freq);
        if (hz >= 1000.0f)
            std::snprintf(buf, sizeof(buf), "%.2fk", hz / 1000.0f);
        else
            std::snprintf(buf, sizeof(buf), "%.0f", hz);
        return buf;
    }
    case Knob::Gain:
        if (bd.usesGain) {
            std::snprintf(buf, sizeof(buf), "%.1f", -18.0f + bd.gain * 36.0f);
        } else if (bd.usesSlope) {
            std::snprintf(buf, sizeof(buf), "%u", slopeDbFromNorm(bd.q));
        } else {
            std::snprintf(buf, sizeof(buf), "%.2f", 0.1f + bd.q * 9.9f);
        }
        return buf;
    case Knob::Q:
        std::snprintf(buf, sizeof(buf), "%.2f", 0.1f + bd.q * 9.9f);
        return buf;
    default:
        return {};
    }
}

NUIRect AestraEQEditor::numericEditBounds() const {
    if (m_numericEditBand < 0 || m_numericEditBand >= static_cast<int>(m_bands.size())) {
        return {m_graphBounds.x + 18.0f, m_graphBounds.y + 42.0f, 150.0f, 28.0f};
    }
    NUIRect anchor = graphInnerBounds(m_graphBounds);
    anchor = {anchor.x, anchor.y + 40.0f, 150.0f, 0.0f};
    for (const auto& item : m_inspectorItems)
        if (item.kind == InspectorItem::Kind::Knob && item.knob == m_numericEditTarget) anchor = item.rect;
    if (m_numericEditTarget == Knob::Gain || m_numericEditTarget == Knob::Q || m_numericEditTarget == Knob::Freq) {
        const auto node = graphNodePosition(static_cast<size_t>(m_numericEditBand), m_graphBounds);
        if (anchor.height <= 0.0f) anchor = {node.x - 6.0f, node.y - 6.0f, 12.0f, 12.0f};
    }

    constexpr float w = 150.0f;
    constexpr float h = 28.0f;
    const auto root = getBounds();
    const float x = std::clamp(anchor.center().x - w * 0.5f, root.x + kPad, root.right() - kPad - w);
    const float y = std::max(root.y + headerHeight() + 8.0f, anchor.y - h - 8.0f);
    return {x, y, w, h};
}

void AestraEQEditor::beginNumericEdit(int bandIdx, Knob target) {
    if (bandIdx < 0 || bandIdx >= static_cast<int>(m_bands.size()))
        return;
    if (target != Knob::Freq && target != Knob::Gain && target != Knob::Q)
        return;
    m_numericEditActive = true;
    m_numericEditBand = bandIdx;
    m_numericEditTarget = target;
    m_numericEditText = numericEditValueString(bandIdx, target);
    m_selectedBand = bandIdx;
    setFocused(true);
    setDirty(true);
}

bool AestraEQEditor::commitNumericEdit() {
    if (!m_numericEditActive)
        return false;
    if (m_numericEditBand < 0 || m_numericEditBand >= static_cast<int>(m_bands.size())) {
        cancelNumericEdit();
        return true;
    }

    float value = 0.0f;
    if (!parseFloatPrefix(m_numericEditText, value)) {
        cancelNumericEdit();
        return true;
    }

    const auto& bd = m_bands[static_cast<size_t>(m_numericEditBand)];
    switch (m_numericEditTarget) {
    case Knob::Freq: {
        const bool kSuffix =
            m_numericEditText.find('k') != std::string::npos || m_numericEditText.find('K') != std::string::npos;
        if (kSuffix)
            value *= 1000.0f;
        setBandValue(m_numericEditBand, Knob::Freq,
                     bd.legacySlot ? bandNormFromHz(bd.slotIndex, value) : graphNormFromHz(value));
        break;
    }
    case Knob::Gain:
        if (bd.usesGain) {
            setBandValue(m_numericEditBand, Knob::Gain, (std::clamp(value, -18.0f, 18.0f) + 18.0f) / 36.0f);
        } else if (bd.usesSlope) {
            setBandValue(m_numericEditBand, Knob::Gain, slopeNormFromDb(std::clamp(value, 6.0f, 96.0f)));
        } else {
            setBandValue(m_numericEditBand, Knob::Gain, (std::clamp(value, 0.1f, 10.0f) - 0.1f) / 9.9f);
        }
        break;
    case Knob::Q:
        setBandValue(m_numericEditBand, Knob::Q, (std::clamp(value, 0.1f, 10.0f) - 0.1f) / 9.9f);
        break;
    default:
        break;
    }

    m_numericEditActive = false;
    m_numericEditBand = -1;
    m_numericEditTarget = Knob::None;
    m_numericEditText.clear();
    setDirty(true);
    return true;
}

void AestraEQEditor::cancelNumericEdit() {
    m_numericEditActive = false;
    m_numericEditBand = -1;
    m_numericEditTarget = Knob::None;
    m_numericEditText.clear();
    setDirty(true);
}

bool AestraEQEditor::handleNumericEditKey(const NUIKeyEvent& event) {
    if (!m_numericEditActive || !event.pressed)
        return false;
    if (event.keyCode == NUIKeyCode::Escape) {
        cancelNumericEdit();
        return true;
    }
    if (event.keyCode == NUIKeyCode::Enter) {
        return commitNumericEdit();
    }
    if (event.keyCode == NUIKeyCode::Backspace) {
        if (!m_numericEditText.empty())
            m_numericEditText.pop_back();
        setDirty(true);
        return true;
    }
    const unsigned char ch = static_cast<unsigned char>(event.character);
    if (std::isdigit(ch) || ch == '.' || ch == '-' || ch == '+' || ch == 'k' || ch == 'K') {
        if (m_numericEditText.size() < 16) {
            m_numericEditText.push_back(static_cast<char>(ch));
            setDirty(true);
        }
        return true;
    }
    return true;
}

bool AestraEQEditor::onKeyEvent(const NUIKeyEvent& event) {
    if (!isVisible()) return false;
    if (routeKeyToAccessory(event)) return true; // the preset bar's browser or Save form takes typing first
    if (handleNumericEditKey(event))
        return true;
    if (m_lookMenu != LookMenu::None && event.pressed && event.keyCode == NUIKeyCode::Escape) {
        m_lookMenu = LookMenu::None;
        m_slopeMenuSlot = -1;
        setDirty(true);
        return true;
    }
    if (m_typeMenuBand >= 0 && event.pressed && event.keyCode == NUIKeyCode::Escape) {
        m_typeMenuBand = -1;
        m_typeMenuFromNodeQuickAction = false;
        m_hoveredTypeOption = -1;
        setDirty(true);
        return true;
    }
    if (m_stereoMenuBand >= 0 && event.pressed && event.keyCode == NUIKeyCode::Escape) {
        m_stereoMenuBand = -1;
        m_stereoMenuFromNodeQuickAction = false;
        m_hoveredStereoOption = -1;
        setDirty(true);
        return true;
    }
    if (m_bandContextMenuBand >= 0 && event.pressed && event.keyCode == NUIKeyCode::Escape) {
        closeBandContextMenu();
        return true;
    }
    const bool command = (event.modifiers & NUIModifiers::Ctrl) || (event.modifiers & NUIModifiers::Super);
    const int selectedIdx =
        (m_selectedBand >= 0 && m_selectedBand < static_cast<int>(m_bands.size())) ? m_selectedBand : -1;
    auto closeTransientBandMenus = [this]() {
        m_typeMenuBand = -1;
        m_typeMenuFromNodeQuickAction = false;
        m_hoveredTypeOption = -1;
        m_stereoMenuBand = -1;
        m_stereoMenuFromNodeQuickAction = false;
        m_hoveredStereoOption = -1;
        closeBandContextMenu();
    };
    if (event.pressed && !command && m_bandContextMenuBand >= 0) {
        bool matched = true;
        BandMenuAction action = BandMenuAction::Reset;
        switch (event.keyCode) {
        case NUIKeyCode::Home:
        case NUIKeyCode::R:
            action = BandMenuAction::Reset;
            break;
        case NUIKeyCode::I:
            action = BandMenuAction::InvertGain;
            break;
        case NUIKeyCode::E:
            action = BandMenuAction::ToggleDynamic;
            break;
        case NUIKeyCode::L:
            action = BandMenuAction::SplitLR;
            break;
        case NUIKeyCode::M:
            action = BandMenuAction::SplitMS;
            break;
        case NUIKeyCode::C:
            action = BandMenuAction::Copy;
            break;
        case NUIKeyCode::V:
            action = BandMenuAction::Paste;
            break;
        case NUIKeyCode::D:
            action = BandMenuAction::Duplicate;
            break;
        case NUIKeyCode::Delete:
        case NUIKeyCode::Backspace:
            action = BandMenuAction::Delete;
            break;
        case NUIKeyCode::X:
            action = BandMenuAction::ClearAll;
            break;
        default:
            matched = false;
            break;
        }
        if (matched) {
            if (canApplyBandContextAction(action)) {
                applyBandContextAction(action);
            }
            return true;
        }
    }
    if (event.pressed && !command) {
        if (event.keyCode == NUIKeyCode::B) {
            setBypassed(!isBypassed());
            closeTransientBandMenus();
            return true;
        }
        if (event.keyCode == NUIKeyCode::P) {
            setPolarityInverted(!polarityInverted());
            closeTransientBandMenus();
            return true;
        }
        if (selectedIdx >= 0) {
            if (event.keyCode == NUIKeyCode::E) {
                setBandValue(selectedIdx, Knob::Enable,
                             m_bands[static_cast<size_t>(selectedIdx)].enabled ? 0.0f : 1.0f);
                closeTransientBandMenus();
                return true;
            }
            if (event.keyCode == NUIKeyCode::R) {
                const bool reset = resetGraphBandToDefault(selectedIdx);
                closeTransientBandMenus();
                return reset;
            }
            if (event.keyCode == NUIKeyCode::S) {
                auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
                if (eq) {
                    const auto& bd = m_bands[static_cast<size_t>(selectedIdx)];
                    const int32_t solo = eq->getSoloBandSlot();
                    eq->setSoloBandSlot(
                        solo == static_cast<int32_t>(bd.slotIndex) ? -1 : static_cast<int32_t>(bd.slotIndex));
                    closeTransientBandMenus();
                    setDirty(true);
                    return true;
                }
            }
            if (event.keyCode == NUIKeyCode::T) {
                const auto& bd = m_bands[static_cast<size_t>(selectedIdx)];
                if (bd.typeId != 0 || !bd.legacySlot) {
                    m_typeMenuBand = (m_typeMenuBand == selectedIdx) ? -1 : selectedIdx;
                    m_typeMenuFromNodeQuickAction = false;
                    m_hoveredTypeOption = -1;
                    m_stereoMenuBand = -1;
                    m_stereoMenuFromNodeQuickAction = false;
                    m_hoveredStereoOption = -1;
                    closeBandContextMenu();
                    setDirty(true);
                    return true;
                }
            }
            if (event.keyCode == NUIKeyCode::M) {
                const auto& bd = m_bands[static_cast<size_t>(selectedIdx)];
                const float stereoNorm = (bd.legacySlot && bd.stereoId != 0 && m_instance)
                                             ? m_instance->getParameter(bd.stereoId)
                                             : bd.stereoNorm;
                const uint32_t next =
                    (static_cast<uint32_t>(std::round(quantizeStereoNorm(stereoNorm) * 4.0f)) + 1u) % 5u;
                setBandStereoMode(selectedIdx, next);
                closeTransientBandMenus();
                return true;
            }
            if (event.keyCode == NUIKeyCode::I) {
                auto& bd = m_bands[static_cast<size_t>(selectedIdx)];
                if (bd.usesGain && m_instance && (bd.gainId != 0 || !bd.legacySlot)) {
                    bd.gain = 1.0f - bd.gain;
                    if (bd.legacySlot) {
                        m_instance->setParameter(bd.gainId, bd.gain);
                    } else {
                        writeDynamicBandSnapshot(selectedIdx);
                    }
                    syncBandsFromPlugin();
                    closeTransientBandMenus();
                    setDirty(true);
                    return true;
                }
            }
        }
    }
    if (event.pressed && selectedIdx >= 0 &&
        (event.keyCode == NUIKeyCode::Delete || event.keyCode == NUIKeyCode::Backspace)) {
        deleteBand(selectedIdx);
        closeTransientBandMenus();
        return true;
    }
    if (event.pressed && selectedIdx >= 0 && event.keyCode == NUIKeyCode::Home) {
        const bool reset = resetGraphBandToDefault(selectedIdx);
        closeTransientBandMenus();
        return reset;
    }
    if (event.pressed && selectedIdx >= 0 && event.keyCode == NUIKeyCode::Tab) {
        const int direction = (event.modifiers & NUIModifiers::Shift) ? -1 : 1;
        if (adjacentGraphBand(direction) >= 0) {
            selectAdjacentBand(direction);
            return true;
        }
    }
    if (event.pressed && command && selectedIdx >= 0) {
        if (event.keyCode == NUIKeyCode::I) {
            auto& bd = m_bands[static_cast<size_t>(selectedIdx)];
            if (bd.usesGain && m_instance && (bd.gainId != 0 || !bd.legacySlot)) {
                bd.gain = 1.0f - bd.gain;
                if (bd.legacySlot) {
                    m_instance->setParameter(bd.gainId, bd.gain);
                } else {
                    writeDynamicBandSnapshot(selectedIdx);
                }
                syncBandsFromPlugin();
                closeTransientBandMenus();
                setDirty(true);
                return true;
            }
        }
        if (event.keyCode == NUIKeyCode::C) {
            copyBandToClipboard(selectedIdx);
            closeTransientBandMenus();
            setDirty(true);
            return true;
        }
        if (event.keyCode == NUIKeyCode::V) {
            pasteClipboardToBand(selectedIdx);
            closeTransientBandMenus();
            return true;
        }
        if (event.keyCode == NUIKeyCode::D) {
            duplicateBand(selectedIdx);
            closeTransientBandMenus();
            return true;
        }
    }
    if (nudgeSelectedBand(event))
        return true;
    return AestraPanelWindow::onKeyEvent(event);
}

// ---------------------------------------------------------------------------------------------------------------
// The FD-73 mock's EQ tab: a top row (Analyzer, Range, Polarity, Output), the response graph, band tabs with
// "+ Add", and an inspector for the selected band (Static, or Dynamic on an added slot). Bypass and A/B live in the
// shared two-row header; presets in its preset bar.
// ---------------------------------------------------------------------------------------------------------------
namespace {
constexpr float kTabW = 56.0f;
constexpr float kTabGap = 4.0f;
constexpr float kInspectorGroupGap = 16.0f;

std::string dbText(float db) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%.1f dB", static_cast<double>(db));
    return buf;
}

std::string msText(float ms) {
    char buf[24];
    if (ms < 10.0f) std::snprintf(buf, sizeof(buf), "%.2f ms", static_cast<double>(ms));
    else if (ms < 100.0f) std::snprintf(buf, sizeof(buf), "%.1f ms", static_cast<double>(ms));
    else std::snprintf(buf, sizeof(buf), "%.0f ms", static_cast<double>(ms));
    return buf;
}

/// A menu of @p rows under (or, without room, over) @p anchor, kept inside @p window.
NUIRect menuUnder(const NUIRect& anchor, size_t rows, float width, const NUIRect& window) {
    const float h = static_cast<float>(rows) * EditorKit::kMenuRowHeight + 2.0f;
    const float x = std::clamp(anchor.x, window.x + 4.0f, window.right() - width - 4.0f);
    const float below = anchor.bottom() + 2.0f;
    const float y = below + h <= window.bottom() - 4.0f ? below : std::max(window.y + 4.0f, anchor.y - h - 2.0f);
    return {x, y, width, h};
}
} // namespace

void AestraEQEditor::layoutControls() {
    const auto b = getBounds();
    const float ox = b.x, oy = b.y + headerHeight();
    // Top row.
    m_analyzerSegRect = {ox + 68.0f, oy + 12.0f, 168.0f, 24.0f};
    m_curveScaleRect = {ox + 292.0f, oy + 12.0f, 92.0f, 24.0f}; // Range dropdown
    m_polarityRect = {ox + 420.0f, oy + 12.0f, 104.0f, 24.0f};
    m_outputSlider.rect = {ox + 540.0f, oy + 12.0f, 268.0f, 24.0f};
    m_outputGainRect = m_outputSlider.track();
    // Graph.
    m_graphBounds = {ox + 12.0f, oy + 44.0f, 796.0f, 260.0f};
    // Tabs: one per band, then "+ Add"; they narrow when many slots exist so they never reach the view switch.
    m_viewSegRect = {ox + 552.0f, oy + 312.0f, 256.0f, 24.0f};
    const float tabsLeft = ox + 12.0f, tabsRight = m_viewSegRect.x - 12.0f;
    const float n = static_cast<float>(m_bands.size() + 1);
    const float tabW = std::min(kTabW, (tabsRight - tabsLeft - kTabGap * (n - 1.0f)) / n);
    m_tabRects.clear();
    for (size_t i = 0; i < m_bands.size(); ++i)
        m_tabRects.push_back({tabsLeft + static_cast<float>(i) * (tabW + kTabGap), oy + 312.0f, tabW, 24.0f});
    m_addBandRect = {tabsLeft + static_cast<float>(m_bands.size()) * (tabW + kTabGap), oy + 312.0f, tabW, 24.0f};
    // Inspector.
    layoutInspector(ox + 12.0f, oy + 344.0f, 796.0f);

    // The type and placement lists keep their own state (keyboard T and M open them too); anchor them on the
    // inspector's dropdowns.
    auto anchorOf = [this](Knob k) {
        for (const auto& item : m_inspectorItems)
            if (item.kind == InspectorItem::Kind::Dropdown && item.knob == k) return item.rect;
        return NUIRect(m_graphBounds.x + 12.0f, m_graphBounds.bottom(), 112.0f, 24.0f);
    };
    m_typeMenuRect = NUIRect();
    for (auto& r : m_typeOptionRects) r = NUIRect();
    if (m_typeMenuBand >= 0 && m_typeMenuBand < static_cast<int>(m_bands.size())) {
        const size_t count = m_bands[static_cast<size_t>(m_typeMenuBand)].legacySlot ? 4u : m_typeOptionRects.size();
        const NUIRect anchor = anchorOf(Knob::Type);
        m_typeMenuRect = menuUnder(anchor, count, std::max(anchor.width, 128.0f), b);
        for (size_t i = 0; i < count; ++i)
            m_typeOptionRects[i] = {m_typeMenuRect.x + 1.0f,
                                    m_typeMenuRect.y + 1.0f + static_cast<float>(i) * EditorKit::kMenuRowHeight,
                                    m_typeMenuRect.width - 2.0f, EditorKit::kMenuRowHeight};
    }
    m_stereoMenuRect = NUIRect();
    for (auto& r : m_stereoOptionRects) r = NUIRect();
    if (m_stereoMenuBand >= 0 && m_stereoMenuBand < static_cast<int>(m_bands.size())) {
        const NUIRect anchor = anchorOf(Knob::Stereo);
        m_stereoMenuRect = menuUnder(anchor, m_stereoOptionRects.size(), std::max(anchor.width, 112.0f), b);
        for (size_t i = 0; i < m_stereoOptionRects.size(); ++i)
            m_stereoOptionRects[i] = {m_stereoMenuRect.x + 1.0f,
                                      m_stereoMenuRect.y + 1.0f + static_cast<float>(i) * EditorKit::kMenuRowHeight,
                                      m_stereoMenuRect.width - 2.0f, EditorKit::kMenuRowHeight};
    }
    if (m_lookMenu == LookMenu::Range)
        m_lookMenuRect = menuUnder(m_curveScaleRect, 4, m_curveScaleRect.width, b);
    else if (m_lookMenu == LookMenu::Slope)
        m_lookMenuRect = menuUnder(anchorOf(Knob::Slope), 7, 128.0f, b);
    if (m_bandContextMenuBand < 0 || m_bandContextMenuBand >= static_cast<int>(m_bands.size())) {
        m_bandContextMenuRect = NUIRect();
        for (auto& option : m_bandContextOptionRects) option = NUIRect();
    }
}

void AestraEQEditor::layoutInspector(float x, float y, float width) {
    m_inspectorItems.clear();
    m_inspectorHeaders.clear();
    if (m_selectedBand < 0 || m_selectedBand >= static_cast<int>(m_bands.size())) return;
    const auto& bd = m_bands[static_cast<size_t>(m_selectedBand)];
    using Kind = InspectorItem::Kind;
    struct Group {
        std::string label;
        std::vector<InspectorItem> items;
        std::vector<float> widths;
    };
    const float knobW = EditorKit::emberKnobCellWidth(EditorKit::KnobSize::Medium);
    auto knob = [&](Group& g, Knob k, const char* label, bool bipolar = false) {
        g.items.push_back({Kind::Knob, k, {}, bipolar, label});
        g.widths.push_back(knobW);
    };
    auto control = [&](Group& g, Kind kind, Knob k, float w, const char* label) {
        g.items.push_back({kind, k, {}, false, label});
        g.widths.push_back(w);
    };
    std::vector<Group> groups;
    const std::string id = bd.legacySlot ? bd.name : "Slot " + std::to_string(bd.slotIndex + 1u);
    if (!bd.legacySlot && bd.usesGain && m_dynamicView) { // the detector acts only on gain-capable filters (AestraEQ)
        Group detector{id + " detector", {}, {}};
        control(detector, Kind::Toggle, Knob::DynamicEnable, 88.0f, "Dynamic");
        knob(detector, Knob::Threshold, "Thresh");
        knob(detector, Knob::Range, "Range", true);
        knob(detector, Knob::Knee, "Knee");
        Group timing{"Timing", {}, {}};
        knob(timing, Knob::Attack, "Attack");
        knob(timing, Knob::Release, "Release");
        Group sidechain{"Sidechain", {}, {}};
        control(sidechain, Kind::Toggle, Knob::SidechainLink, 96.0f, "Linked");
        groups = {detector, timing, sidechain};
    } else {
        Group band{"Band " + id + " " + bandTypeSuffix(bd.typeName), {}, {}};
        control(band, Kind::Toggle, Knob::Enable, 72.0f, "On");
        const bool hasType = !bd.legacySlot || bd.typeId != 0;
        if (hasType) control(band, Kind::Dropdown, Knob::Type, 112.0f, "Type");
        else if (bd.usesSlope) control(band, Kind::Dropdown, Knob::Slope, 112.0f, "Slope");
        else control(band, Kind::Dropdown, Knob::None, 112.0f, "Shape"); // a shelf: its shape, not a choice
        Group shape{"Shape", {}, {}};
        knob(shape, Knob::Freq, "Freq");
        if (bd.usesSlope && hasType) control(shape, Kind::Dropdown, Knob::Slope, 112.0f, "Slope");
        if (bd.usesGain) knob(shape, Knob::Gain, "Gain", true);
        if (!bd.usesSlope) knob(shape, Knob::Q, "Q");
        Group placement{"Placement", {}, {}};
        control(placement, Kind::Dropdown, Knob::Stereo, 104.0f, "Placement");
        groups = {band, shape, placement};
    }
    // Spread the items across the width, groups 16 px apart, as the mock's rowGroups() does.
    size_t count = 0;
    float sum = 0.0f;
    for (const auto& g : groups) {
        count += g.items.size();
        for (float w : g.widths) sum += w;
    }
    const float gap = std::max(4.0f, (width - sum - static_cast<float>(groups.size() - 1) * kInspectorGroupGap) /
                                         std::max(1.0f, static_cast<float>(count - 1)));
    float cx = x;
    for (size_t gi = 0; gi < groups.size(); ++gi) {
        auto& g = groups[gi];
        if (gi) cx += kInspectorGroupGap;
        const float left = cx;
        float right = cx;
        for (size_t i = 0; i < g.items.size(); ++i) {
            auto item = g.items[i];
            const float w = g.widths[i];
            item.rect = item.kind == Kind::Knob
                            ? NUIRect(cx, y + 20.0f, w, EditorKit::emberKnobCellHeight(EditorKit::KnobSize::Medium))
                            : NUIRect(cx, y + 24.0f, w, 24.0f);
            m_inspectorItems.push_back(item);
            right = cx + w;
            cx += w + gap;
        }
        m_inspectorHeaders.push_back({{left, y, right - left, 12.0f}, g.label});
    }
}

float AestraEQEditor::inspectorValue(int idx, Knob k) const {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size())) return 0.0f;
    const auto& bd = m_bands[static_cast<size_t>(idx)];
    switch (k) {
    case Knob::Freq: return bd.freq;
    case Knob::Gain: return bd.gain;
    case Knob::Q: return bd.q;
    case Knob::Slope: return quantizeSlopeNorm(bd.q);
    case Knob::Threshold: return bd.dynamicThreshold;
    case Knob::Range: return bd.targetGain;
    case Knob::Knee: return bd.dynamicKnee;
    case Knob::Attack: return bd.dynamicAttack;
    case Knob::Release: return bd.dynamicRelease;
    case Knob::Enable: return bd.enabled ? 1.0f : 0.0f;
    case Knob::DynamicEnable: return bd.dynamicEnabled ? 1.0f : 0.0f;
    case Knob::SidechainLink: return bd.sidechainLinked ? 1.0f : 0.0f;
    default: return 0.0f;
    }
}

std::string AestraEQEditor::inspectorText(int idx, Knob k) const {
    if (idx < 0 || idx >= static_cast<int>(m_bands.size())) return {};
    const auto& bd = m_bands[static_cast<size_t>(idx)];
    switch (k) {
    case Knob::Freq: return formatFreq(static_cast<size_t>(idx), bd.freq);
    case Knob::Gain: return formatGain(bd.gain);
    case Knob::Q: return formatQ(bd.q);
    case Knob::Slope: return formatSlope(bd.q);
    // Same mappings as AestraEQ::dynamicThresholdDb / dynamicKneeDb (private there).
    case Knob::Threshold: return dbText(-72.0f + std::clamp(bd.dynamicThreshold, 0.0f, 1.0f) * 72.0f);
    case Knob::Range: return formatGain(bd.targetGain);
    case Knob::Knee: return dbText(0.5f + std::clamp(bd.dynamicKnee, 0.0f, 1.0f) * 23.5f);
    case Knob::Attack: return msText(1.0f * std::pow(120.0f, std::clamp(bd.dynamicAttack, 0.0f, 1.0f)));
    case Knob::Release: return msText(10.0f * std::pow(120.0f, std::clamp(bd.dynamicRelease, 0.0f, 1.0f)));
    case Knob::Type: // a fixed middle band's type is its own 4-step parameter; a slot's is the 8-type norm
        return bd.legacySlot ? middleBandTypeName(bd.typeId != 0 && m_instance ? m_instance->getParameter(bd.typeId) : 0.0f)
                             : dynamicBandTypeName(static_cast<size_t>(std::lround(bd.typeNorm * 7.0f)));
    case Knob::Stereo: {
        static constexpr const char* kNames[] = {"Stereo", "Left", "Right", "Mid", "Side"};
        const float norm = (bd.legacySlot && bd.stereoId != 0 && m_instance) ? m_instance->getParameter(bd.stereoId)
                                                                              : bd.stereoNorm;
        return kNames[std::clamp(static_cast<int>(std::lround(quantizeStereoNorm(norm) * 4.0f)), 0, 4)];
    }
    case Knob::None: return bandTypeSuffix(bd.typeName);
    default: return {};
    }
}

void AestraEQEditor::drawTopRow(NUIRenderer& renderer, bool bypassed) {
    const auto c = EditorKit::emberColors();
    const NUIPoint* mouse = hoverPoint();
    const float cy = m_analyzerSegRect.y + 12.0f;
    EditorKit::drawTextLeft(renderer, "Analyzer", m_graphBounds.x, cy, 11.0f, c.inkSoft);
    static const std::string kSources[] = {"Off", "Pre", "Post"};
    const int source = m_analyzerOff ? 0 : 1 + static_cast<int>(m_analyzerSourceIndex);
    int hovered = -1;
    if (mouse && m_analyzerSegRect.contains(*mouse))
        hovered = std::clamp(static_cast<int>((mouse->x - m_analyzerSegRect.x) / (m_analyzerSegRect.width / 3.0f)), 0, 2);
    EditorKit::drawSegmented(renderer, m_analyzerSegRect, kSources, 3, source, hovered, false);

    EditorKit::drawTextLeft(renderer, "Range", m_curveScaleRect.x - 40.0f, cy, 11.0f, c.inkSoft);
    char range[16];
    std::snprintf(range, sizeof(range), "\xC2\xB1%d dB", static_cast<int>(curveDbRange()));
    EditorKit::drawDropdownField(renderer, m_curveScaleRect, range, true, m_lookMenu == LookMenu::Range,
                                 mouse && m_curveScaleRect.contains(*mouse));
    EditorKit::drawToggleButton(renderer, m_polarityRect, "Polarity", polarityInverted(),
                                mouse && m_polarityRect.contains(*mouse), bypassed);
    m_outputSlider.draw(renderer, *m_instance, mouse, bypassed);
}

void AestraEQEditor::drawResponseCurve(NUIRenderer& renderer, const NUIRect& bounds) {
    const auto c = EditorKit::emberColors();
    const bool bypassed = isBypassed();
    EditorKit::drawWell(renderer, bounds);
    const auto inner = graphInnerBounds(bounds);
    m_lastGraphInner = inner;

    // Analyzer first, under the grid (teal: measured signal).
    drawSpectrumBackdrop(renderer, bounds);
    if (!m_analyzerOff) drawAnalyzerCollisionOverlay(renderer, bounds);

    EditorKit::drawFrequencyGrid(renderer, {inner.x, inner.y, inner.width, inner.height + 20.0f});
    const float dbRange = curveDbRange();
    for (int i = -3; i <= 3; ++i) {
        const float db = dbRange * static_cast<float>(i) / 3.0f;
        const float y = std::round(curveDbToY(db, dbRange, inner));
        renderer.fillRect({inner.x, y, inner.width, 1.0f}, i == 0 ? c.border : c.gridMinor);
        char lbl[8];
        std::snprintf(lbl, sizeof(lbl), "%s%d", db > 0.0f ? "+" : "", static_cast<int>(std::lround(db)));
        EditorKit::drawTextRight(renderer, lbl, bounds.x + 22.0f, y, 9.0f, c.inkMuted);
    }

    auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
    const float logMin = std::log10(20.0f), logMax = std::log10(20000.0f);
    // The selected band's own curve: a 1.5 px guide line.
    if (eq && m_selectedBand >= 0 && m_selectedBand < static_cast<int>(m_bands.size()) &&
        m_bands[static_cast<size_t>(m_selectedBand)].enabled) {
        constexpr int kBandPoints = 300;
        std::vector<NUIPoint> pts;
        pts.reserve(kBandPoints);
        for (int p = 0; p < kBandPoints; ++p) {
            const float t = static_cast<float>(p) / static_cast<float>(kBandPoints - 1);
            const float hz = std::pow(10.0f, logMin + t * (logMax - logMin));
            const float db = static_cast<float>(
                eq->getBandMagnitudeResponseDb(m_bands[static_cast<size_t>(m_selectedBand)].slotIndex, hz));
            pts.push_back({inner.x + t * inner.width, curveDbToY(db, dbRange, inner)});
        }
        drawClippedCurve(renderer, pts, inner, 1.5f, c.guide, m_curveClipScratch);
    }

    // The summed response (the plugin's own getMagnitudeResponseDb): a 2 px violet line.
    constexpr int kNumPoints = 600;
    std::vector<NUIPoint> pts;
    pts.reserve(kNumPoints);
    for (int p = 0; p < kNumPoints; ++p) {
        const float t = static_cast<float>(p) / static_cast<float>(kNumPoints - 1);
        const float hz = std::pow(10.0f, logMin + t * (logMax - logMin));
        const float db = eq ? static_cast<float>(eq->getMagnitudeResponseDb(hz)) : 0.0f;
        pts.push_back({inner.x + t * inner.width, curveDbToY(db, dbRange, inner)});
    }
    drawClippedCurve(renderer, smoothCurve(pts, 4), inner, 2.0f, bypassed ? c.inkOff : c.secondary,
                     m_curveClipScratch);

    drawDynamicDetectorHandle(renderer, bounds);
    const bool anyOn = std::any_of(m_bands.begin(), m_bands.end(), [](const Band& band) { return band.enabled; });
    if (!anyOn) {
        EditorKit::drawTextLeft(renderer, "Click the graph, or + Add, to add a band", inner.x + 8.0f, inner.y + 10.0f,
                                11.0f, c.inkMuted);
    } else if (!m_analyzerOff) {
        EditorKit::drawTextLeft(renderer, m_analyzerSourceIndex == 0 ? "Analyzer: input" : "Analyzer: output",
                                inner.x + 8.0f, inner.y + 10.0f, 11.0f, c.inkMuted);
        if (m_lastAnalyzerSerial != 0) drawAnalyzerReadout(renderer, bounds); // the measured peak, top right
    }
    drawGraphNodes(renderer, bounds, bypassed);
    drawNodeHoverTooltip(renderer, bounds);
    drawGraphCursorReadout(renderer, bounds);
}

void AestraEQEditor::drawGraphNodes(NUIRenderer& renderer, const NUIRect& bounds, bool bypassed) {
    const auto c = EditorKit::emberColors();
    const auto inner = graphInnerBounds(bounds);
    auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
    const float dbRange = curveDbRange();
    // Nodes: 12 px squares. Selected: filled violet. On: control fill with a 2 px violet edge. Off: a 1 px muted
    // outline. A dynamic band shows where it is pulled to (a line and a small square at the live gain).
    for (size_t i = 0; i < m_bands.size(); ++i) {
        const auto& bd = m_bands[i];
        const NUIPoint node = graphNodePosition(i, bounds);
        const bool selected = static_cast<int>(i) == m_selectedBand;
        const bool hovered = static_cast<int>(i) == m_hoveredBand && m_hoveredBandFromGraph;
        const NUIRect sq{std::round(node.x) - 6.0f, std::round(node.y) - 6.0f, 12.0f, 12.0f};
        if (bd.enabled && bd.dynamicEnabled && bd.usesGain && bd.dynamicAmount > 0.004f) {
            const float live = std::clamp(bd.gain + (bd.targetGain - bd.gain) * std::clamp(bd.dynamicAmount, 0.0f, 1.0f),
                                          0.0f, 1.0f);
            const float liveY = curveDbToY(-18.0f + live * 36.0f, dbRange, inner);
            renderer.drawLine(node, {node.x, liveY}, 1.0f, c.guide);
            renderer.fillRect({std::round(node.x) - 3.0f, std::round(liveY) - 3.0f, 6.0f, 6.0f},
                              bypassed ? c.inkOff : c.secondary);
        }
        if (eq && eq->isBandSoloed(bd.slotIndex)) renderer.strokeRect({sq.x - 4.0f, sq.y - 4.0f, sq.width + 8.0f, sq.height + 8.0f}, 1.0f, c.warn);
        if (selected) {
            renderer.fillRect(sq, bypassed ? c.inkOff : c.primary);
        } else if (bd.enabled) {
            renderer.fillRect(sq, hovered ? c.raised : c.control);
            renderer.strokeRect(sq, 2.0f, bypassed ? c.inkOff : c.secondary);
        } else {
            renderer.strokeRect(sq, 1.0f, hovered ? c.inkSoft : c.inkMuted);
        }
        const std::string label = bd.legacySlot ? bd.name : std::to_string(bd.slotIndex + 1u);
        const float labelY = node.y - 14.0f < inner.y + 4.0f ? node.y + 15.0f : node.y - 14.0f;
        const float tw = renderer.measureText(label, 9.0f).width;
        EditorKit::drawCaps(renderer, label, std::round(node.x - tw * 0.5f), labelY, 9.0f,
                            selected ? c.ink : bd.enabled ? c.inkSoft : c.inkMuted);
    }
}

void AestraEQEditor::drawBandTabs(NUIRenderer& renderer, bool bypassed) {
    const auto c = EditorKit::emberColors();
    const NUIPoint* mouse = hoverPoint();
    for (size_t i = 0; i < m_bands.size() && i < m_tabRects.size(); ++i) {
        const auto& bd = m_bands[i];
        const NUIRect& r = m_tabRects[i];
        const bool selected = static_cast<int>(i) == m_selectedBand;
        const bool hot = mouse && r.contains(*mouse);
        renderer.fillRect(r, selected ? c.selected : hot ? c.raised : c.body);
        if (selected) renderer.fillRect({r.x, r.bottom() - 2.0f, r.width, 2.0f}, bypassed ? c.inkOff : c.primary);
        // Narrow tabs (many slots) drop the dot and centre a short label, so it stays inside its own tab; the on/off
        // state then reads from the label's ink.
        const bool compact = r.width < 40.0f;
        if (!compact) {
            const NUIRect dot{r.x + 8.0f, r.y + 9.0f, 6.0f, 6.0f};
            if (bd.enabled) renderer.fillRect(dot, bypassed ? c.inkOff : c.secondary);
            else renderer.strokeRect(dot, 1.0f, c.inkMuted);
        }
        std::string label = bd.legacySlot ? bd.name : (r.width >= 52.0f ? "Slot " : "") + std::to_string(bd.slotIndex + 1u);
        const float fs = compact ? 10.0f : 12.0f;
        const float tw = renderer.measureText(label, fs).width;
        const float lx = compact ? r.x + (r.width - tw) * 0.5f : r.x + 18.0f + std::max(0.0f, (r.width - 18.0f - tw) * 0.5f);
        const NUIColor ink = selected || hot ? c.ink : (compact && !bd.enabled ? c.inkMuted : c.inkSoft);
        EditorKit::drawTextLeft(renderer, label, lx, r.y + 12.0f, fs, ink);
    }
    auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
    const bool canAdd = eq && eq->findNextAvailableDynamicBandSlot() >= 0;
    if (canAdd) {
        EditorKit::drawPushButton(renderer, m_addBandRect, m_addBandRect.width >= 48.0f ? "+ Add" : "+",
                                  mouse && m_addBandRect.contains(*mouse));
    }

    // Static / Dynamic: Dynamic works on added slots only; on a fixed band the switch shows Static, dimmed.
    const bool slot = m_selectedBand >= 0 && m_selectedBand < static_cast<int>(m_bands.size()) &&
                      !m_bands[static_cast<size_t>(m_selectedBand)].legacySlot &&
                      m_bands[static_cast<size_t>(m_selectedBand)].usesGain; // Dynamic needs a gain-capable filter
    static const std::string kViews[] = {"Static", "Dynamic"};
    int hovered = -1;
    if (slot && mouse && m_viewSegRect.contains(*mouse))
        hovered = mouse->x < m_viewSegRect.x + m_viewSegRect.width * 0.5f ? 0 : 1;
    EditorKit::drawSegmented(renderer, m_viewSegRect, kViews, 2, slot && m_dynamicView ? 1 : 0, hovered,
                             bypassed || !slot);
}

void AestraEQEditor::drawInspector(NUIRenderer& renderer, bool bypassed) {
    if (m_selectedBand < 0 || m_selectedBand >= static_cast<int>(m_bands.size())) return;
    const NUIPoint* mouse = hoverPoint();
    for (const auto& h : m_inspectorHeaders)
        EditorKit::drawSectionHeader(renderer, h.span.x, h.span.y, h.span.width, h.label);
    constexpr uint32_t kBase = 0x4000u;
    for (const auto& item : m_inspectorItems) {
        const bool hot = mouse && item.rect.contains(*mouse);
        switch (item.kind) {
        case InspectorItem::Kind::Knob: {
            const bool drag = knobDragParam() == static_cast<int>(kBase + static_cast<uint32_t>(item.knob));
            const auto state = drag ? EditorKit::ControlState::Drag
                               : hot ? EditorKit::ControlState::Hover
                                     : EditorKit::ControlState::Idle;
            EditorKit::drawEmberKnob(renderer, {item.rect.x, item.rect.y}, EditorKit::KnobSize::Medium,
                                     inspectorValue(m_selectedBand, item.knob), item.label,
                                     inspectorText(m_selectedBand, item.knob), state, item.bipolar, bypassed);
            break;
        }
        case InspectorItem::Kind::Toggle:
            EditorKit::drawToggleButton(renderer, item.rect, item.label, inspectorValue(m_selectedBand, item.knob) > 0.5f,
                                        hot, bypassed);
            break;
        case InspectorItem::Kind::Dropdown: {
            const bool open = (item.knob == Knob::Type && m_typeMenuBand == m_selectedBand) ||
                              (item.knob == Knob::Stereo && m_stereoMenuBand == m_selectedBand) ||
                              (item.knob == Knob::Slope && m_lookMenu == LookMenu::Slope);
            EditorKit::drawDropdownField(renderer, item.rect, inspectorText(m_selectedBand, item.knob),
                                         item.knob != Knob::None, open, hot);
            break;
        }
        }
    }
}

std::vector<std::string> AestraEQEditor::lookMenuLabels() const {
    switch (m_lookMenu) {
    case LookMenu::Range: return {"\xC2\xB1" "12 dB", "\xC2\xB1" "18 dB", "\xC2\xB1" "24 dB", "\xC2\xB1" "36 dB"};
    case LookMenu::Slope: return {"6 dB/oct", "12 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct", "72 dB/oct", "96 dB/oct"};
    case LookMenu::Analyzer: {
        static constexpr const char* kTilt[] = {"Tilt: off", "Tilt: 3 dB/oct", "Tilt: 4.5 dB/oct"};
        static constexpr const char* kChannels[] = {"Channels: stereo", "Channels: left", "Channels: right",
                                                    "Channels: mid", "Channels: side"};
        static constexpr const char* kDecay[] = {"Decay: fast", "Decay: medium", "Decay: slow"};
        static constexpr const char* kStrength[] = {"Masking strength: low", "Masking strength: medium",
                                                    "Masking strength: high"};
        return {kTilt[std::min<uint32_t>(m_analyzerTiltIndex.load(std::memory_order_relaxed), 2u)],
                kChannels[std::min<uint32_t>(m_analyzerStereoIndex, 4u)],
                kDecay[std::min<uint32_t>(m_analyzerDecayIndex, 2u)],
                m_analyzerFrozen ? "Unfreeze analyzer" : "Freeze analyzer",
                m_analyzerCollisionEnabled ? "Hide masking" : "Show masking",
                kStrength[std::min<uint32_t>(m_analyzerCollisionStrengthIndex.load(std::memory_order_relaxed), 2u)]};
    }
    case LookMenu::None: break;
    }
    return {};
}

int AestraEQEditor::lookMenuCurrent() const {
    if (m_lookMenu == LookMenu::Range) return static_cast<int>(m_curveDbRangeIndex);
    if (m_lookMenu == LookMenu::Slope && bandIndexOfSlot(m_slopeMenuSlot) >= 0)
        return static_cast<int>(std::lround(
            quantizeSlopeNorm(m_bands[static_cast<size_t>(bandIndexOfSlot(m_slopeMenuSlot))].q) * 6.0f));
    return -1;
}

void AestraEQEditor::pickLookMenu(int row) {
    switch (m_lookMenu) {
    case LookMenu::Range: m_curveDbRangeIndex = static_cast<uint32_t>(std::clamp(row, 0, 3)); break;
    case LookMenu::Slope:
        if (const int idx = bandIndexOfSlot(m_slopeMenuSlot); idx >= 0)
            setBandValue(idx, Knob::Slope, static_cast<float>(row) / 6.0f);
        break;
    case LookMenu::Analyzer:
        if (row == 0) cycleAnalyzerTilt();
        else if (row == 1) cycleAnalyzerStereoMode();
        else if (row == 2) cycleAnalyzerDecay();
        else if (row == 3) setAnalyzerFrozen(!m_analyzerFrozen);
        else if (row == 4) setAnalyzerCollisionEnabled(!m_analyzerCollisionEnabled);
        else if (row == 5) cycleAnalyzerCollisionStrength();
        break;
    case LookMenu::None: break;
    }
    m_lookMenu = LookMenu::None;
    m_slopeMenuSlot = -1;
    setDirty(true);
}

int AestraEQEditor::bandIndexOfSlot(int slot) const {
    for (size_t i = 0; i < m_bands.size(); ++i)
        if (static_cast<int>(m_bands[i].slotIndex) == slot) return static_cast<int>(i);
    return -1;
}

void AestraEQEditor::drawContent(NUIRenderer& renderer, const NUIRect& /*contentRect*/) {
    updateSpectrumSnapshot();
    syncBandsFromPlugin();
    if (m_selectedBand < 0 || m_selectedBand >= static_cast<int>(m_bands.size())) m_selectedBand = m_bands.empty() ? -1 : 0;
    if (m_lookMenu == LookMenu::Slope && bandIndexOfSlot(m_slopeMenuSlot) < 0) m_lookMenu = LookMenu::None; // slot gone
    // Recompute layout each frame so cached absolute rects follow window drag.
    layoutControls();
    const bool dynamicAnimating = std::any_of(m_bands.begin(), m_bands.end(), [](const Band& band) {
        return band.enabled && band.dynamicEnabled && band.usesGain && band.dynamicAmount > 0.001f;
    });
    if (dynamicAnimating) setDirty(true);
    const bool bypassed = isBypassed();
    drawTopRow(renderer, bypassed);
    drawResponseCurve(renderer, m_graphBounds);
    drawBandTabs(renderer, bypassed);
    drawInspector(renderer, bypassed);
}

void AestraEQEditor::drawOverlay(NUIRenderer& renderer) {
    const NUIPoint* mouse = hoverPoint();
    if (m_typeMenuBand >= 0 && m_typeMenuBand < static_cast<int>(m_bands.size())) {
        const auto& bd = m_bands[static_cast<size_t>(m_typeMenuBand)];
        std::vector<std::string> labels;
        const size_t count = bd.legacySlot ? 4u : 8u;
        for (size_t i = 0; i < count; ++i)
            labels.push_back(bd.legacySlot ? middleBandTypeName(static_cast<float>(i) / 3.0f) : dynamicBandTypeName(i));
        const float legacyType = bd.typeId != 0 && m_instance ? m_instance->getParameter(bd.typeId) : 0.0f;
        const int current = bd.legacySlot ? static_cast<int>(std::lround(quantizeTypeNorm(legacyType) * 3.0f))
                                          : static_cast<int>(std::lround(std::clamp(bd.typeNorm, 0.0f, 1.0f) * 7.0f));
        EditorKit::drawMenuCard(renderer, m_typeMenuRect, labels, current, mouse);
    }
    if (m_stereoMenuBand >= 0 && m_stereoMenuBand < static_cast<int>(m_bands.size())) {
        const auto& bd = m_bands[static_cast<size_t>(m_stereoMenuBand)];
        const float norm = (bd.legacySlot && bd.stereoId != 0 && m_instance) ? m_instance->getParameter(bd.stereoId)
                                                                              : bd.stereoNorm;
        EditorKit::drawMenuCard(renderer, m_stereoMenuRect, {"Stereo", "Left", "Right", "Mid", "Side"},
                                static_cast<int>(std::lround(quantizeStereoNorm(norm) * 4.0f)), mouse);
    }
    if (m_lookMenu != LookMenu::None) EditorKit::drawMenuCard(renderer, m_lookMenuRect, lookMenuLabels(), lookMenuCurrent(), mouse);
    drawBandContextMenu(renderer);
    drawNumericEditBox(renderer);
}

} // namespace AestraUI
