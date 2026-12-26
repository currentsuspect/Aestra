// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// AestraEQSweepTest — moving the EQ while audio plays must not spike or click.
//
// Owner report (26 Oct): "when I'm trying to sweep through it, it can suddenly spike and clip". Two things are
// pinned here:
//   1. Sweeping a band (frequency, the way a mouse drag does) never pushes a steady tone above the band's largest
//      steady-state gain: the moving filter itself doesn't spike.
//   2. Switching a band's structure mid-signal (on/off, filter type, cut slope) doesn't click. These used to reset
//      the band's filters while audio flowed; on music that measured an 18 dB burst of top end (type), 11.6 dB
//      (slope), 8.8 dB (on/off). They now crossfade over AestraEQ::kBandFadeSeconds.

#include "Plugin/AestraEQ.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using namespace Aestra::Audio::Plugins;
using E = AestraEQ;

namespace {

constexpr double kSampleRate = 48000.0;
constexpr uint32_t kHostBlock = 256;
constexpr double kTau = 6.28318530717958647692;
int g_failed = 0;

void report(bool ok, const char* name, const char* fmt, double value) {
    std::printf("  %s: %s (", ok ? "PASS" : "FAIL", name);
    std::printf(fmt, value);
    std::printf(")\n");
    if (!ok) ++g_failed;
}

// Runs a steady tone through `eq` for `seconds`, calling `change(eq, t)` on every 16 ms UI tick (t in 0..1), and
// hands every output sample to `sink`.
void runTone(E& eq, double toneHz, double seconds, const std::function<void(E&, double)>& change,
             const std::function<void(float)>& sink, uint64_t& n) {
    std::vector<float> in(kHostBlock), out(kHostBlock);
    const uint64_t total = static_cast<uint64_t>(seconds * kSampleRate);
    const uint64_t tick = static_cast<uint64_t>(0.016 * kSampleRate);
    for (uint64_t done = 0; done < total; done += kHostBlock) {
        if (change && (done / tick) != ((done + kHostBlock) / tick)) change(eq, static_cast<double>(done) / total);
        for (uint32_t i = 0; i < kHostBlock; ++i, ++n)
            in[i] = static_cast<float>(0.25 * std::sin(kTau * toneHz * static_cast<double>(n) / kSampleRate));
        const float* ip = in.data();
        float* op = out.data();
        eq.process(&ip, &op, 1, 1, kHostBlock);
        for (float v : out) sink(v);
    }
}

// 1. A band swept over a steady tone: output peak against amplitude x the band's largest steady gain.
void sweepCase(const char* name, uint32_t enable, uint32_t swept, std::vector<std::pair<uint32_t, float>> fixed,
               float from, float to, double toneHz, double boundGain) {
    E eq;
    eq.initialize(kSampleRate, kHostBlock);
    eq.activate();
    eq.setParameter(enable, 1.0f);
    for (auto [p, v] : fixed) eq.setParameter(p, v);
    eq.setParameter(swept, from);
    uint64_t n = 0;
    double peak = 0.0;
    runTone(eq, toneHz, 1.0, nullptr, [](float) {}, n);
    const auto track = [&](float v) { peak = std::max(peak, static_cast<double>(std::fabs(v))); };
    runTone(eq, toneHz, 0.6, [&](E& e, double t) { e.setParameter(swept, static_cast<float>(from + (to - from) * t)); }, track, n);
    runTone(eq, toneHz, 0.6, [&](E& e, double t) { e.setParameter(swept, static_cast<float>(to + (from - to) * t)); }, track, n);
    const double overDb = 20.0 * std::log10(peak / (0.25 * boundGain));
    report(overDb <= 0.5, name, "peak %+.2f dB over the steady-state bound", overDb);
}

// 2. A structural change on a steady tone. A tone's second difference is tiny (A·(2πf/fs)²); a reset or a jump in
// the waveform shows up as a second difference far above what the settled output ever has.
void clickCase(const char* name, const std::function<void(E&)>& setup, const std::function<void(E&, int)>& step,
               int steps, double toneHz, double limit = 2.0) {
    E eq;
    eq.initialize(kSampleRate, kHostBlock);
    eq.activate();
    setup(eq);
    uint64_t n = 0;
    double settledD2 = 0.0, changeD2 = 0.0, y1 = 0.0, y2 = 0.0;
    int seen = 0; // a second difference needs two samples behind it: with one, the start itself read as a click
    double* target = &settledD2;
    const auto d2 = [&](float v) {
        if (seen >= 2) *target = std::max(*target, std::fabs(v - 2.0 * y1 + y2));
        y2 = y1;
        y1 = v;
        ++seen;
    };
    runTone(eq, toneHz, 1.0, nullptr, [](float) {}, n);      // settle
    runTone(eq, toneHz, 0.25, nullptr, d2, n);                // the settled waveform's curvature
    for (int i = 0; i < steps; ++i) {
        step(eq, i);
        runTone(eq, toneHz, 0.25, nullptr, [&](float v) { target = &changeD2; d2(v); }, n);
        target = &settledD2;
        runTone(eq, toneHz, 0.3, nullptr, d2, n);             // and after it has settled again
    }
    const double ratio = changeD2 / std::max(1e-12, settledD2);
    report(ratio <= limit, name, "%.2fx the settled curvature at the switch", ratio);
}

} // namespace

int main() {
    const double boost18 = std::pow(10.0, 18.0 / 20.0);
    std::printf("AestraEQ sweep: a band swept over a steady tone must not spike\n");
    for (double tone : {60.0, 250.0, 1000.0, 6000.0}) {
        char name[160];
        std::snprintf(name, sizeof name, "Bell 1 +18 dB, narrowest Q, swept over %.0f Hz", tone);
        sweepCase(name, E::kParamBell1Enable, E::kParamBell1Freq, {{E::kParamBell1Gain, 1.0f}, {E::kParamBell1Q, 1.0f}}, 0.0f, 1.0f, tone, boost18);
        std::snprintf(name, sizeof name, "Low shelf +18 dB swept over %.0f Hz", tone);
        sweepCase(name, E::kParamLShEnable, E::kParamLShFreq, {{E::kParamLShGain, 1.0f}}, 0.0f, 1.0f, tone, boost18);
        std::snprintf(name, sizeof name, "High shelf +18 dB swept over %.0f Hz", tone);
        sweepCase(name, E::kParamHShEnable, E::kParamHShFreq, {{E::kParamHShGain, 1.0f}}, 0.0f, 1.0f, tone, boost18);
        std::snprintf(name, sizeof name, "Low-pass 96 dB/oct swept over %.0f Hz", tone);
        sweepCase(name, E::kParamLPFEnable, E::kParamLPFFreq, {{E::kParamLPFSlope, 1.0f}}, 0.0f, 1.0f, tone, 1.0);
    }
    // Not pinned: a steep high-pass swept DOWN past a tone overshoots (+1 dB at 24 dB/oct, +4.8 at 96 dB/oct over
    // 60 Hz). That is the steep filter's stored energy, measured the same with a trapezoidal SVF, not a defect.

    std::printf("AestraEQ structural changes: switching a band mid-signal must not click\n");
    // Tones sit at the band's own frequency, where its filters hold the most energy, so a reset can't hide.
    // Bell 1 at norm 0.3 = 80 Hz x 100^0.3 = 318.5 Hz; the high-pass at norm 0.5 = 20 Hz x 25^0.5 = 100 Hz.
    const double bellHz = 80.0 * std::pow(100.0, 0.3);
    clickCase("Bell 1 (+12 dB) switched on and off at its frequency",
              [](E& e) { e.setParameter(E::kParamBell1Freq, 0.3f); e.setParameter(E::kParamBell1Gain, 30.0f / 36.0f); e.setParameter(E::kParamBell1Q, 0.6f); },
              [](E& e, int i) { e.setParameter(E::kParamBell1Enable, i % 2 == 0 ? 1.0f : 0.0f); }, 4, bellHz);
    clickCase("Bell 1 filter type stepped at its frequency",
              [](E& e) { e.setParameter(E::kParamBell1Enable, 1.0f); e.setParameter(E::kParamBell1Freq, 0.3f); e.setParameter(E::kParamBell1Gain, 1.0f); e.setParameter(E::kParamBell1Q, 0.6f); },
              [](E& e, int i) { e.setParameter(E::kParamBell1Type, static_cast<float>((i + 1) % 4) / 3.0f); }, 4, bellHz);
    // The 10 ms crossfade between two slopes this far apart bends the tone 13x by itself. Without one, 6 -> 12 dB read 257x.
    clickCase("High-pass slope stepped 6 -> 96 dB/oct just above its cutoff",
              [](E& e) { e.setParameter(E::kParamHPFEnable, 1.0f); e.setParameter(E::kParamHPFFreq, 0.5f); e.setParameter(E::kParamHPFSlope, 0.0f); },
              [](E& e, int i) { e.setParameter(E::kParamHPFSlope, static_cast<float>(i + 1) / 6.0f); }, 6, 130.0, 20.0);

    // A band the producer added has its slope beside its Q values, and needs the same slow walk between slopes.
    const auto addedCut = [](float slope) {
        E::DynamicBandSlotDefaults cut;
        cut.enabled = true;
        cut.type = FilterType::LowCut;
        cut.frequencyNorm = std::log(100.0f / 20.0f) / std::log(1000.0f);
        cut.qOrSlopeNorm = slope;
        return cut;
    };
    clickCase("Added low cut's slope jumped between 12 and 96 dB/oct",
              [&](E& e) { e.setDynamicBandSlot(E::kLegacyBandCount, addedCut(1.0f / 6.0f)); },
              [&](E& e, int i) { e.setDynamicBandSlot(E::kLegacyBandCount, addedCut(i % 2 == 0 ? 1.0f : 1.0f / 6.0f)); }, 4, 130.0, 20.0);

    // Automation can jump, and so can a click on a slider: gain, up and down 12 dB.
    clickCase("Bell 1 gain jumped 12 dB at its frequency",
              [](E& e) { e.setParameter(E::kParamBell1Enable, 1.0f); e.setParameter(E::kParamBell1Freq, 0.3f); },
              [](E& e, int i) { e.setParameter(E::kParamBell1Gain, i % 2 == 0 ? 30.0f / 36.0f : 0.5f); }, 4, bellHz);
    // 12 dB in 5 ms is itself a bend (3.7x); in one step per 16 samples it read 45x.
    clickCase("Output jumped 12 dB", [](E&) {},
              [](E& e, int i) { e.setParameter(E::kParamOutputGain, i % 2 == 0 ? 30.0f / 36.0f : 0.5f); }, 4, bellHz, 5.0);

    {
        // Prepared again (a new sample rate or device), it starts at the gain it is set to, not the one it last played.
        E eq;
        eq.initialize(kSampleRate, kHostBlock);
        eq.activate();
        eq.setParameter(E::kParamOutputGain, 1.0f);
        std::vector<float> in(kHostBlock, 0.25f), out(kHostBlock);
        const float* ip = in.data();
        float* op = out.data();
        for (int b = 0; b < 100; ++b) eq.process(&ip, &op, 1, 1, kHostBlock);
        eq.setParameter(E::kParamOutputGain, 0.0f);
        eq.initialize(kSampleRate, kHostBlock);
        eq.process(&ip, &op, 1, 1, kHostBlock);
        const double wanted = 0.25 * std::pow(10.0, -18.0 / 20.0);
        const double loudest = *std::max_element(out.begin(), out.end());
        report(loudest <= wanted * 1.05, "Prepared again at -18 dB after playing at +18", "%.1fx the level it is set to", loudest / wanted);
    }

    {
        // The engine cuts its blocks at loop ends and automation points. However small the pieces, a gain change
        // has to take the same time.
        const auto levelAfter = [](uint32_t piece) {
            E eq;
            eq.initialize(kSampleRate, kHostBlock);
            eq.activate();
            std::vector<float> in(kHostBlock, 0.1f), out(kHostBlock);
            const float* ip = in.data();
            float* op = out.data();
            for (int b = 0; b < 20; ++b) eq.process(&ip, &op, 1, 1, kHostBlock);
            eq.setParameter(E::kParamOutputGain, 30.0f / 36.0f); // 0 to +12 dB
            for (uint32_t done = 0; done < 240; done += piece) eq.process(&ip, &op, 1, 1, piece);
            return 20.0 * std::log10(out[piece - 1] / 0.1);
        };
        const double whole = levelAfter(16);
        for (const uint32_t piece : {1u, 5u, 8u}) {
            const double cut = levelAfter(piece);
            report(std::abs(cut - whole) < 0.1, "Output gain 5 ms into a 12 dB change, in small pieces", "%.2f dB from whole blocks", cut - whole);
        }
    }

    std::printf("%s\n", g_failed ? "FAILED" : "ALL PASSED");
    return g_failed ? 1 : 0;
}
