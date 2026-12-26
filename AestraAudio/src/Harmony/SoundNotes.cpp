// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "Harmony/SoundNotes.h"

#include "Harmony/HarmonyAnalysis.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <map>

namespace Aestra {
namespace Audio {
namespace Harmony {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kSkipSeconds = 0.03;   ///< the hit itself is mostly noise
constexpr double kListenSeconds = 0.75; ///< long enough to tell C3 from C#3
constexpr double kLowHz = 30.0, kHighHz = 1300.0;
constexpr double kFloorDb = -20.0;      ///< quieter than this against the loudest is not a note of the chord
constexpr double kOvertoneCents = 40.0;
constexpr double kDetunedCents = 32.0;  ///< a peak this far off the sound's own tuning is not one of its notes
constexpr size_t kMostNotes = 8;
constexpr size_t kCrowd = 5;            ///< this many peaks that make no chord are noise, not music
constexpr double kPitchedShare = 0.35;  ///< of the energy that the notes and their overtones must explain

void fft(std::vector<std::complex<double>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const std::complex<double> step = std::polar(1.0, -2.0 * kPi / static_cast<double>(len));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w = 1.0;
            for (size_t k = 0; k < len / 2; ++k, w *= step) {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
        }
    }
}

double centsBetween(double a, double b) { return 1200.0 * std::log2(a / b); }

/// How sure a note is part of the chord: 1 near the loudest, fading out to the floor.
double weightOf(double db) { return std::clamp((db - kFloorDb) / 14.0, 0.05, 1.0); }

/// The chord whose tones are nearest to @p tones (pitch class to weight), with the lowest note preferred as its root.
void nameChord(const std::map<int, double>& tones, int bass, SoundNotes& out) {
    double best = 0.0;
    for (const auto& [root, own] : tones) {
        (void)own;
        for (int q = 0; q < static_cast<int>(ChordQuality::Count); ++q) {
            const auto quality = static_cast<ChordQuality>(q);
            const auto wanted = chordTones(root, quality);
            double shared = 0.0, extra = 0.0;
            int missing = 0;
            const bool open = quality == ChordQuality::Power || quality == ChordQuality::Sus2 || quality == ChordQuality::Sus4 ||
                              quality == ChordQuality::Dominant7Sus4;
            bool third = open; // the third says major or minor: unless one was heard, no name may claim one
            for (int w : wanted) {
                const int t = ((w % 12) + 12) % 12, step = (t - root + 12) % 12;
                const auto heard = tones.find(t);
                if (heard == tones.end()) { ++missing; continue; }
                shared += heard->second;
                if (step == 3 || step == 4) third = true;
            }
            for (const auto& [t, w] : tones)
                if (std::none_of(wanted.begin(), wanted.end(), [t = t](int c) { return ((c % 12) + 12) % 12 == t; })) extra += w;
            const double score = shared - 1.1 * missing - extra + (root == bass ? 0.75 : 0.0);
            if (!third || missing > 1 || extra > 1.0 || score <= best) continue;
            best = score;
            out.root = root;
            out.chord = chordName(root, quality, root == bass ? -1 : bass, false);
        }
    }
}

} // namespace

SoundNotes hearNotes(const std::vector<float>& interleaved, uint32_t channels, uint32_t sampleRate) {
    SoundNotes out;
    if (channels == 0 || sampleRate == 0) return out;
    const size_t frames = interleaved.size() / channels;
    const size_t skip = std::min(frames / 8, static_cast<size_t>(kSkipSeconds * sampleRate));
    const size_t length = std::min(frames - skip, static_cast<size_t>(kListenSeconds * sampleRate));
    if (length < sampleRate / 20) return out; // under 50 ms there is no telling
    size_t size = 1;
    while (size < length * 2) size <<= 1; // twice as long as the sound, so a peak can be placed between bins
    std::vector<std::complex<double>> x(size);
    for (size_t i = 0; i < length; ++i) {
        double s = 0.0;
        for (uint32_t c = 0; c < channels; ++c) s += interleaved[(skip + i) * channels + c];
        x[i] = s * (0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(length)));
    }
    fft(x);
    const double hz = static_cast<double>(sampleRate) / static_cast<double>(size);
    const size_t top = std::min(size / 2, static_cast<size_t>(6000.0 / hz));
    std::vector<double> power(top);
    double total = 0.0;
    for (size_t i = static_cast<size_t>(kLowHz * 0.75 / hz) + 1; i < top; ++i) total += power[i] = std::norm(x[i]);
    if (total <= 1e-12) return out;

    struct Peak { double hz, power; };
    std::vector<Peak> peaks;
    double loudest = 0.0;
    // A peak stands above everything within the window's own width of it.
    const size_t reach = std::max<size_t>(2, 2 * size / length);
    for (size_t i = std::max<size_t>(reach, static_cast<size_t>(kLowHz / hz)); i + reach < top && static_cast<double>(i) * hz < kHighHz; ++i) {
        if (power[i] <= 0.0 || *std::max_element(power.begin() + static_cast<std::ptrdiff_t>(i - reach), power.begin() + static_cast<std::ptrdiff_t>(i + reach + 1)) > power[i]) continue;
        const double l = std::log(power[i - 1] + 1e-30), m = std::log(power[i]), r = std::log(power[i + 1] + 1e-30);
        const double bend = l - 2.0 * m + r;
        peaks.push_back({(static_cast<double>(i) + (bend < 0.0 ? 0.5 * (l - r) / bend : 0.0)) * hz, power[i]});
        loudest = std::max(loudest, power[i]);
    }
    std::vector<Peak> notes; // lowest first, so an overtone always meets the note it belongs to
    for (const Peak& p : peaks) {
        if (10.0 * std::log10(p.power / loudest) < kFloorDb) continue;
        const bool overtone = std::any_of(notes.begin(), notes.end(), [&](const Peak& n) {
            const double k = std::round(p.hz / n.hz);
            return k >= 2.0 && std::fabs(centsBetween(p.hz, n.hz * k)) < kOvertoneCents && p.power < n.power * 8.0;
        });
        const bool same = !notes.empty() && centsBetween(p.hz, notes.back().hz) < 60.0;
        if (same && p.power > notes.back().power) notes.back() = p; // one note, two peaks: a chorus, or its own wobble
        else if (!overtone && !same) notes.push_back(p);
    }
    if (notes.size() > kMostNotes) { // keep the loudest, in pitch order
        std::sort(notes.begin(), notes.end(), [](const Peak& a, const Peak& b) { return a.power > b.power; });
        notes.resize(kMostNotes);
        std::sort(notes.begin(), notes.end(), [](const Peak& a, const Peak& b) { return a.hz < b.hz; });
    }

    // The sound's own tuning, from its loudest note; peaks between its notes are not notes.
    const auto centsOff = [](double f) { const double m = 69.0 + 12.0 * std::log2(f / 440.0); return 100.0 * (m - std::round(m)); };
    if (notes.size() > 1) {
        const double tuning = centsOff(std::max_element(notes.begin(), notes.end(), [](const Peak& a, const Peak& b) { return a.power < b.power; })->hz);
        notes.erase(std::remove_if(notes.begin(), notes.end(), [&](const Peak& n) { return std::fabs(std::remainder(centsOff(n.hz) - tuning, 100.0)) > kDetunedCents; }), notes.end());
    }

    double explained = 0.0;
    const double width = 1.5 * static_cast<double>(size) / static_cast<double>(length);
    for (size_t i = 0; i < top; ++i) {
        const double f = static_cast<double>(i) * hz;
        if (power[i] > 0.0 && std::any_of(notes.begin(), notes.end(), [&](const Peak& n) {
                const double k = std::max(1.0, std::round(f / n.hz));
                return k <= 8.0 && std::fabs(f - k * n.hz) <= std::max(width * hz, 0.006 * f);
            })) explained += power[i];
    }
    if (notes.empty() || explained / total < kPitchedShare) return out;
    out.pitched = true;
    std::map<int, double> tones;
    for (const Peak& n : notes) {
        const double midi = 69.0 + 12.0 * std::log2(n.hz / 440.0), db = 10.0 * std::log10(n.power / loudest);
        const int pitch = static_cast<int>(std::lround(midi));
        out.notes.push_back({pitch, 100.0 * (midi - pitch), db});
        double& weight = tones[((pitch % 12) + 12) % 12];
        weight = std::max(weight, weightOf(db));
    }
    const int bass = ((out.notes.front().pitch % 12) + 12) % 12;
    const auto clear = std::count_if(tones.begin(), tones.end(), [](const auto& t) { return t.second > 0.3; });
    if (tones.size() == 1) out.root = bass;
    else if (clear == 1) out.root = std::max_element(tones.begin(), tones.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
    else nameChord(tones, bass, out);
    if (out.root < 0 && out.notes.size() >= kCrowd) return {};
    return out;
}

} // namespace Harmony
} // namespace Audio
} // namespace Aestra
