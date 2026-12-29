// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "PluginPicture.h"

#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "PluginEditorKit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <utility>

namespace AestraUI {
namespace EditorKit {

using Feed = Aestra::Audio::PluginPictureFeed;

PictureWatch::PictureWatch(std::shared_ptr<Aestra::Audio::IPluginInstance> instance)
    : m_instance(std::move(instance)), m_feed(m_instance ? m_instance->pictureFeed() : nullptr) {
    if (m_feed) m_feed->open();
}

PictureWatch::~PictureWatch() {
    if (m_feed) m_feed->close();
}

float PictureSpectrum::frequencyAt(int point) {
    return 20.0f * std::pow(1000.0f, static_cast<float>(point) / static_cast<float>(kPoints - 1));
}

PictureSpectrum::PictureSpectrum()
    : m_window(kFft), m_cos(kFft / 2), m_sin(kFft / 2), m_re(kFft), m_im(kFft), m_magnitude(kFft / 2) {
    constexpr double kStep = 6.283185307179586 / kFft;
    for (uint32_t i = 0; i < kFft; ++i) m_window[i] = static_cast<float>(0.5 - 0.5 * std::cos(kStep * i));
    for (uint32_t i = 0; i < kFft / 2; ++i) {
        m_cos[i] = static_cast<float>(std::cos(kStep * i));
        m_sin[i] = static_cast<float>(-std::sin(kStep * i));
    }
}

void PictureSpectrum::measure(const float* samples, double sampleRate, Levels& out) {
    for (uint32_t i = 0; i < kFft; ++i) {
        m_re[i] = samples[i] * m_window[i];
        m_im[i] = 0.0f;
    }
    for (uint32_t i = 1, j = 0; i < kFft; ++i) { // bit-reversed order
        uint32_t bit = kFft >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(m_re[i], m_re[j]);
    }
    for (uint32_t length = 2; length <= kFft; length <<= 1) {
        const uint32_t half = length / 2, stride = kFft / length;
        for (uint32_t start = 0; start < kFft; start += length) {
            for (uint32_t k = 0; k < half; ++k) {
                const uint32_t a = start + k, b = a + half;
                const float re = m_re[b] * m_cos[k * stride] - m_im[b] * m_sin[k * stride];
                const float im = m_re[b] * m_sin[k * stride] + m_im[b] * m_cos[k * stride];
                m_re[b] = m_re[a] - re;
                m_im[b] = m_im[a] - im;
                m_re[a] += re;
                m_im[a] += im;
            }
        }
    }
    for (uint32_t i = 0; i < kFft / 2; ++i) m_magnitude[i] = std::hypot(m_re[i], m_im[i]) * 4.0f / kFft;

    const float binsPerHz = static_cast<float>(kFft / sampleRate);
    const float halfStep = std::pow(1000.0f, 0.5f / static_cast<float>(kPoints - 1));
    for (int p = 0; p < kPoints; ++p) {
        const float centre = frequencyAt(p) * binsPerHz;
        const uint32_t from = static_cast<uint32_t>(std::ceil(centre / halfStep));
        const uint32_t to = static_cast<uint32_t>(centre * halfStep);
        float peak = 0.0f;
        if (to > from) { // several bins share this point: show the loudest
            for (uint32_t i = from; i <= std::min(to, kFft / 2 - 1); ++i) peak = std::max(peak, m_magnitude[i]);
        } else if (centre + 1.0f < static_cast<float>(kFft / 2)) { // the lows: points between two bins
            const uint32_t i = static_cast<uint32_t>(centre);
            const float mix = centre - static_cast<float>(i);
            peak = m_magnitude[i] + (m_magnitude[i + 1] - m_magnitude[i]) * mix;
        }
        out[static_cast<size_t>(p)] = peak > 1.0e-6f ? 20.0f * std::log10(peak) : kFloorDb;
    }
}

bool readMono(const Feed& feed, bool output, uint32_t count, std::vector<float>& out, uint32_t delay) {
    out.assign(count, 0.0f);
    std::vector<float> right(count);
    const uint64_t position = feed.position();
    const uint64_t end = position > delay ? position - delay : 0;
    if (!feed.read(output ? Feed::OutLeft : Feed::InLeft, end, count, out.data()) ||
        !feed.read(output ? Feed::OutRight : Feed::InRight, end, count, right.data())) {
        std::fill(out.begin(), out.end(), 0.0f);
        return false;
    }
    for (uint32_t i = 0; i < count; ++i) out[i] = 0.5f * (out[i] + right[i]);
    return true;
}

float musicHeight(float db, float hz, float floorDb, float topDb) {
    return std::clamp((db + 3.0f * std::log2(hz / 1000.0f) - floorDb) / (topDb - floorDb), 0.0f, 1.0f);
}

bool PictureClock::update(const Feed* feed, double deltaTime) {
    constexpr double kStaleSeconds = 0.15; // longer than any audio buffer
    if (!feed) return false;
    const uint64_t position = feed->position();
    m_quiet = position != m_position ? 0.0 : m_quiet + deltaTime;
    m_position = position;
    return m_quiet < kStaleSeconds;
}

PictureSides::PictureSides(std::shared_ptr<Aestra::Audio::IPluginInstance> instance)
    : m_instance(instance), m_watch(std::move(instance)), m_inWave(PictureSpectrum::kFft), m_outWave(PictureSpectrum::kFft) {
    m_in.fill(PictureSpectrum::kFloorDb);
    m_out.fill(PictureSpectrum::kFloorDb);
}

double PictureSides::sampleRate() const { return m_watch.feed() ? m_watch.feed()->sampleRate() : 48000.0; }

void PictureSides::update(double deltaTime) {
    constexpr uint32_t kCount = PictureSpectrum::kFft;
    const Feed* feed = m_watch.feed();
    const uint32_t late = m_instance ? std::min(m_instance->getLatencySamples(), Feed::kMaxRead - kCount) : 0;
    PictureSpectrum::Levels in, out;
    in.fill(PictureSpectrum::kFloorDb);
    out.fill(PictureSpectrum::kFloorDb);
    m_added = 0.0f;
    // Both reads must come from the same moment; a block landing between them shifts one side by a buffer.
    bool held = m_clock.update(feed, deltaTime);
    for (int attempt = 0; held && attempt < 3; ++attempt) {
        const uint64_t before = feed->position();
        held = readMono(*feed, false, kCount, m_inWave, late) && readMono(*feed, true, kCount, m_outWave);
        if (feed->position() == before) break;
    }
    if (held) {
        m_spectrum.measure(m_inWave.data(), feed->sampleRate(), in);
        if (m_matched) {
            m_inBins = m_spectrum.magnitudes();
            matchLevel(feed->sampleRate());
        }
        m_spectrum.measure(m_outWave.data(), feed->sampleRate(), out);
        if (m_matched) {
            double fresh = 0.0, before = 0.0;
            for (size_t i = 0; i < m_inBins.size(); ++i) {
                const double a = m_inBins[i], b = m_spectrum.magnitudes()[i];
                before += a * a;
                fresh += std::max(0.0, b * b - a * a);
            }
            if (before > 1.0e-9) m_added = static_cast<float>(std::sqrt(fresh / before));
        }
    } else {
        std::fill(m_inWave.begin(), m_inWave.end(), 0.0f);
        std::fill(m_outWave.begin(), m_outWave.end(), 0.0f);
    }
    const float fall = 90.0f * static_cast<float>(deltaTime);
    for (size_t p = 0; p < in.size(); ++p) {
        m_in[p] = std::max(in[p], m_in[p] - fall);
        m_out[p] = std::max(out[p], m_out[p] - fall);
    }
}

void PictureSides::matchLevel(double sampleRate) {
    double mean = 0.0;
    for (float v : m_outWave) mean += v;
    mean /= static_cast<double>(m_outWave.size());
    for (float& v : m_outWave) v -= static_cast<float>(mean);
    // How much of the input is still in the output, by loudness at each frequency. Comparing the waves themselves would
    // count a plugin's own small phase shift as sound that is new.
    PictureSpectrum::Levels unused;
    m_spectrum.measure(m_outWave.data(), sampleRate, unused);
    double cross = 0.0, power = 0.0;
    for (size_t i = 0; i < m_inBins.size(); ++i) {
        cross += static_cast<double>(m_inBins[i]) * m_spectrum.magnitudes()[i];
        power += static_cast<double>(m_inBins[i]) * m_inBins[i];
    }
    const double gain = power > 1.0e-9 ? cross / power : 1.0;
    const float scale = gain > 1.0e-3 ? static_cast<float>(1.0 / gain) : 1.0f;
    for (float& v : m_outWave) v *= scale;
}

PictureHistory::PictureHistory(std::shared_ptr<Aestra::Audio::IPluginInstance> instance, size_t columns,
                               double columnSeconds)
    : m_instance(instance), m_watch(std::move(instance)), m_columns(columns), m_columnSeconds(columnSeconds) {
    if (m_watch.feed()) m_read = m_watch.feed()->position();
}

void PictureHistory::push(const Column& column) {
    m_columns[m_next] = column;
    m_next = (m_next + 1) % m_columns.size();
    ++m_count;
}

void PictureHistory::update(double deltaTime) {
    const Feed* feed = m_watch.feed();
    m_running = m_clock.update(feed, deltaTime);
    if (!m_running) { // stopped: time goes on in silence
        m_silence += deltaTime;
        for (; m_silence >= m_columnSeconds; m_silence -= m_columnSeconds) push({});
        return;
    }
    m_silence = 0.0;
    const uint32_t late = std::min(m_instance->getLatencySamples(), Feed::kMaxRead / 2);
    const uint64_t newest = feed->position();
    if (newest - m_read > Feed::kMaxRead - late) { // the window stalled
        m_read = newest - (Feed::kMaxRead - late);
        ++m_gaps;
    }
    for (;;) {
        const double exact = m_columnSeconds * feed->sampleRate() + m_carry;
        const uint32_t frames = std::max(1u, static_cast<uint32_t>(exact));
        if (m_read + frames > newest) return;
        m_carry = exact - frames;
        m_read += frames;
        m_lane.resize(frames);
        Column column;
        const auto peak = [&](Feed::Lane lane, uint64_t end) {
            float loudest = 0.0f;
            if (feed->read(lane, end, frames, m_lane.data()))
                for (float v : m_lane) loudest = std::max(loudest, std::abs(v));
            return loudest;
        };
        const uint64_t inEnd = m_read > late ? m_read - late : 0;
        column.in[0] = peak(Feed::InLeft, inEnd);
        column.in[1] = peak(Feed::InRight, inEnd);
        column.out[0] = peak(Feed::OutLeft, m_read);
        column.out[1] = peak(Feed::OutRight, m_read);
        push(column);
    }
}

PictureCurve heightsOf(const PictureSpectrum::Levels& levels, float floorDb, float topDb) {
    PictureCurve curve{};
    for (int p = 0; p < PictureSpectrum::kPoints; ++p)
        curve[static_cast<size_t>(p)] =
            musicHeight(levels[static_cast<size_t>(p)], PictureSpectrum::frequencyAt(p), floorDb, topDb);
    return curve;
}

PictureCurve lowerOf(const PictureCurve& a, const PictureCurve& b) {
    PictureCurve curve{};
    for (size_t p = 0; p < curve.size(); ++p) curve[p] = std::min(a[p], b[p]);
    return curve;
}

PictureCurve higherOf(const PictureCurve& a, const PictureCurve& b) {
    PictureCurve curve{};
    for (size_t p = 0; p < curve.size(); ++p) curve[p] = std::max(a[p], b[p]);
    return curve;
}

namespace {
std::array<NUIPoint, PictureSpectrum::kPoints> pointsOf(const NUIRect& plot, const PictureCurve& curve) {
    std::array<NUIPoint, PictureSpectrum::kPoints> points{};
    for (size_t p = 0; p < points.size(); ++p)
        points[p] = {plot.x + plot.width * static_cast<float>(p) / static_cast<float>(points.size() - 1),
                     plot.bottom() - plot.height * curve[p]};
    return points;
}
} // namespace

void fillBetween(NUIRenderer& renderer, const NUIRect& plot, const PictureCurve& top, const PictureCurve& bottom,
                 NUIColor color) {
    const auto upper = pointsOf(plot, top), lower = pointsOf(plot, bottom);
    renderer.fillWaveform(upper.data(), lower.data(), PictureSpectrum::kPoints, color);
}

void strokeCurve(NUIRenderer& renderer, const NUIRect& plot, const PictureCurve& curve, float thickness, NUIColor color) {
    const auto points = pointsOf(plot, curve);
    renderer.drawPolyline(points.data(), PictureSpectrum::kPoints, thickness, color);
}

void drawLegend(NUIRenderer& renderer, float rightX, float centreY,
                std::initializer_list<std::pair<NUIColor, const char*>> entries) {
    const auto c = emberColors();
    float x = rightX;
    for (auto entry = std::rbegin(entries); entry != std::rend(entries); ++entry) {
        x -= renderer.measureText(entry->second, 11.0f).width;
        drawTextLeft(renderer, entry->second, x, centreY, 11.0f, c.inkSoft);
        x -= 14.0f;
        renderer.fillCircle({x + 4.0f, centreY}, 4.0f, entry->first);
        x -= 14.0f;
    }
}

void PictureHandle::draw(NUIRenderer& renderer, NUIPoint at, const NUIPoint* mouse, bool bypassed) {
    constexpr float kReach = 11.0f;
    m_at = at;
    const auto c = emberColors();
    const bool hot = m_dragging || (mouse && std::hypot(mouse->x - at.x, mouse->y - at.y) <= kReach);
    renderer.fillCircle(at, hot ? 7.0f : 6.0f, bypassed ? c.inkOff : hot ? c.primaryHover : c.primary);
    renderer.fillCircle(at, 2.2f, NUIThemeManager::getInstance().getColor("textOnPrimary"));
}

bool PictureHandle::onMouse(const NUIMouseEvent& event, const std::function<void(float, float)>& moved,
                            const std::function<void()>& reset) {
    constexpr float kReach = 11.0f;
    if (m_dragging) {
        if (event.released && (event.button == NUIMouseButton::Left || event.synthetic)) {
            m_dragging = false;
        } else if (!event.pressed) {
            moved(event.position.x - m_last.x, event.position.y - m_last.y);
            m_last = event.position;
        }
        return true;
    }
    if (!event.pressed || event.button != NUIMouseButton::Left ||
        std::hypot(event.position.x - m_at.x, event.position.y - m_at.y) > kReach)
        return false;
    if (event.doubleClick) {
        reset();
        return true;
    }
    m_dragging = true;
    m_last = event.position;
    return true;
}

void resetParameter(Aestra::Audio::IPluginInstance& instance, uint32_t id) {
    for (const auto& parameter : instance.getParameters())
        if (parameter.id == id) instance.setParameter(id, std::clamp(parameter.defaultValue, 0.0f, 1.0f));
}

std::vector<PictureNote> notesIn(const std::vector<float>& magnitudes, double sampleRate) {
    constexpr size_t kMost = 3;
    constexpr float kQuietest = 0.002f, kUnderLoudest = 0.16f, kAboveAround = 5.0f;
    constexpr size_t kAround = 20;
    const double hzPerBin = sampleRate / PictureSpectrum::kFft;
    const auto first = static_cast<size_t>(std::max(4.0, 55.0 / hzPerBin));
    const auto last = std::min(magnitudes.size() - kAround - 1, static_cast<size_t>(2000.0 / hzPerBin));
    struct Peak {
        double hz;
        float level;
    };
    std::vector<Peak> peaks;
    for (size_t i = first; i < last; ++i) {
        const float here = magnitudes[i];
        if (here < kQuietest || here < magnitudes[i - 1] || here <= magnitudes[i + 1]) continue;
        // A note stands clear of the usual level around it; noise does not. The middle value, so the other notes of a
        // chord do not count as surroundings.
        std::array<float, 2 * kAround + 1> around{};
        const size_t from = i > kAround ? i - kAround : 0;
        std::copy_n(magnitudes.begin() + static_cast<std::ptrdiff_t>(from), around.size(), around.begin());
        std::nth_element(around.begin(), around.begin() + kAround, around.end());
        if (here < kAboveAround * around[kAround]) continue;
        const float a = std::log(magnitudes[i - 1] + 1e-9f), b = std::log(here), c = std::log(magnitudes[i + 1] + 1e-9f);
        const float bend = a - 2.0f * b + c;
        const float offset = bend < 0.0f ? 0.5f * (a - c) / bend : 0.0f; // the top of the parabola through three bins
        peaks.push_back({(static_cast<double>(i) + offset) * hzPerBin, here});
    }
    std::sort(peaks.begin(), peaks.end(), [](const Peak& a, const Peak& b) { return a.level > b.level; });
    std::vector<Peak> kept;
    for (const Peak& peak : peaks) {
        if (kept.size() == kMost || peak.level < peaks.front().level * kUnderLoudest) break;
        const bool overtone = std::any_of(kept.begin(), kept.end(), [&](const Peak& root) {
            const double ratio = peak.hz / root.hz, whole = std::round(ratio);
            return whole >= 2.0 && std::abs(ratio - whole) < 0.03 * whole;
        });
        if (!overtone) kept.push_back(peak);
    }
    std::vector<PictureNote> notes;
    for (const Peak& peak : kept)
        notes.push_back({static_cast<float>(69.0 + 12.0 * std::log2(peak.hz / 440.0)), 20.0f * std::log10(peak.level)});
    return notes;
}

size_t tailEnd(const float* levels, size_t from, size_t to) {
    float lowest = from < to ? levels[from] : 0.0f;
    for (size_t i = from; i < to; ++i) {
        if (levels[i] > 2.0f * lowest + 1.0e-4f) return i;
        lowest = std::min(lowest, levels[i]);
    }
    return to;
}

bool HitFinder::isHit(float level, double columnSeconds, double gapSeconds) {
    m_since += columnSeconds;
    m_fast = std::max(level, m_fast * static_cast<float>(std::exp(-columnSeconds / 0.02)));
    // Loud enough to matter, twice what came just before, and not a small echo of the last hit.
    const bool hit = m_since >= gapSeconds && m_fast > 0.01f && m_fast > 2.0f * m_slow && m_fast > 0.25f * m_last;
    m_slow += (m_fast - m_slow) * static_cast<float>(1.0 - std::exp(-columnSeconds / 0.05));
    m_last = std::max(m_fast, m_last * static_cast<float>(std::exp(-columnSeconds / 1.5)));
    if (hit) m_since = 0.0;
    return hit;
}

} // namespace EditorKit
} // namespace AestraUI
