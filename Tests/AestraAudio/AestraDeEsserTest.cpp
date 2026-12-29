// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// AestraDeEsserTest — a made-up voice: a vowel (harmonics of 140 Hz that fall off), an s (noise above 5 kHz) and a
// breath (the same noise, far quieter). The s has to come down by about Amount, and nothing else may change.

#include "Plugin/AestraDeEsser.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>
#include <string>
#include <vector>

using Aestra::Audio::Plugins::AestraDeEsser;
using Wave = std::vector<float>;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++g_failures;
}
std::string db(double v) {
    char text[24];
    std::snprintf(text, sizeof(text), "%.2f dB", v);
    return text;
}

constexpr double kPi = 3.14159265358979;

Wave highPassed(const Wave& in, double rate, double hz) { // 24 dB an octave
    Wave out = in;
    for (int pass = 0; pass < 2; ++pass) {
        const double w = 2.0 * kPi * hz / rate, alpha = std::sin(w) / 1.41421356, a0 = 1.0 + alpha;
        const double b0 = (1.0 + std::cos(w)) / 2.0 / a0, b1 = -(1.0 + std::cos(w)) / a0;
        const double a1 = -2.0 * std::cos(w) / a0, a2 = (1.0 - alpha) / a0;
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (float& s : out) {
            const double x = s, y = b0 * x + b1 * x1 + b0 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            s = static_cast<float>(y);
        }
    }
    return out;
}

struct Voice {
    double rate;
    Wave wave;
    size_t at(double seconds) const { return static_cast<size_t>(seconds * rate); }
};

// 0-1 s vowel, 1-1.15 s an s, 1.15-2 s vowel, 2-3 s nothing but a breath.
Voice voice(double rate, float level = 1.0f) {
    Voice v{rate, Wave(static_cast<size_t>(3.0 * rate))};
    std::mt19937 random(7);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    Wave hiss(v.wave.size());
    for (float& s : hiss) s = noise(random);
    hiss = highPassed(hiss, rate, 5000.0);
    for (size_t i = 0; i < v.wave.size(); ++i) {
        const double t = static_cast<double>(i) / rate;
        const bool s = t >= 1.0 && t < 1.15, breath = t >= 2.0;
        double x = 0.0;
        if (!s && !breath)
            for (int h = 1; h <= 40 && h * 140.0 < rate / 2; ++h) x += 0.3 / (h * std::sqrt(h)) * std::sin(2.0 * kPi * 140.0 * h * t);
        if (s) x = 0.35 * hiss[i];
        if (breath) x = 0.002 * hiss[i];
        v.wave[i] = static_cast<float>(x) * level;
    }
    return v;
}

struct Settings {
    float amountDb = 6.0f;
    float sensitivityDb = 0.0f;
    bool listen = false;
    uint32_t block = 256;
};

Wave run(const Voice& v, const Settings& s = {}, Wave* right = nullptr) {
    AestraDeEsser plugin;
    plugin.initialize(v.rate, 512);
    plugin.setParameter(AestraDeEsser::kAmount, s.amountDb / 12.0f);
    plugin.setParameter(AestraDeEsser::kSensitivity, (s.sensitivityDb + 12.0f) / 24.0f);
    plugin.setParameter(AestraDeEsser::kListen, s.listen ? 1.0f : 0.0f);
    plugin.activate();
    Wave l(v.wave.size()), r(v.wave.size());
    const Wave inR = right ? *right : v.wave;
    for (size_t at = 0; at < l.size(); at += s.block) {
        const uint32_t n = static_cast<uint32_t>(std::min<size_t>(s.block, l.size() - at));
        const float* in[] = {v.wave.data() + at, inR.data() + at};
        float* out[] = {l.data() + at, r.data() + at};
        plugin.process(in, out, 2, 2, n);
    }
    if (right) *right = r;
    return l;
}

double changeDb(const Voice& v, const Wave& out, double from, double to, double aboveHz = 0.0) {
    const Wave a = aboveHz > 0 ? highPassed(v.wave, v.rate, aboveHz) : v.wave;
    const Wave b = aboveHz > 0 ? highPassed(out, v.rate, aboveHz) : out;
    double pa = 1e-20, pb = 1e-20;
    for (size_t i = v.at(from); i < v.at(to); ++i) { pa += a[i] * a[i]; pb += b[i] * b[i]; }
    return 10.0 * std::log10(pb / pa);
}

void testOnlyTheSComesDown(double rate) {
    const std::string at = " at " + std::to_string(static_cast<int>(rate)) + " Hz";
    const Voice v = voice(rate);
    const Wave out = run(v);
    const double s = changeDb(v, out, 1.0, 1.15, 7000.0);
    check(s < -4.8 && s > -6.1, "an s comes down by about Amount" + at + " (" + db(s) + " of 6)");
    const double start = changeDb(v, out, 1.0, 1.010, 7000.0);
    check(start < -3.0, "from its first 10 ms" + at + " (" + db(start) + ")");
    check(std::abs(changeDb(v, out, 0.3, 0.99)) < 0.02, "a vowel keeps its level" + at);
    const double top = changeDb(v, out, 0.3, 0.99, 5000.0);
    check(std::abs(top) < 0.3, "and its brightness" + at + " (" + db(top) + ")");
    const double after = changeDb(v, out, 1.2, 1.9, 5000.0);
    check(std::abs(after) < 0.3, "also right after the s" + at + " (" + db(after) + ")");
    const double breath = changeDb(v, out, 2.3, 3.0, 5000.0);
    check(std::abs(breath) < 0.3, "a breath is left alone" + at + " (" + db(breath) + ")");
}

void testLevelDoesNotMatter() {
    const Voice loud = voice(48000.0), quiet = voice(48000.0, 0.1f);
    const double a = changeDb(loud, run(loud), 1.0, 1.15, 7000.0), b = changeDb(quiet, run(quiet), 1.0, 1.15, 7000.0);
    check(std::abs(a - b) < 0.3, "20 dB quieter, the same s comes down the same (" + db(a) + ", " + db(b) + ")");
}

void testNothingToDoChangesNothing() {
    const Voice v = voice(48000.0);
    check(run(v, {0.0f}) == v.wave, "Amount 0 passes the sound through bit for bit");
}

void testListenIsExactlyWhatWasTaken() {
    const Voice v = voice(48000.0);
    const Wave out = run(v), taken = run(v, {6.0f, 0.0f, true});
    float worst = 0.0f;
    for (size_t i = 0; i < out.size(); ++i) worst = std::max(worst, std::abs(out[i] + taken[i] - v.wave[i]));
    check(worst < 1.0e-6f, "What was taken away, added back, is the sound that went in");
}

// Voice and Taken away are far apart in level: going from one to the other must be a fade, not a step.
void testSwitchingWhatYouHearDoesNotClick() {
    constexpr double kRate = 48000.0;
    AestraDeEsser plugin;
    plugin.initialize(kRate, 512);
    plugin.activate();
    Wave wave(48000);
    for (size_t i = 0; i < wave.size(); ++i) wave[i] = static_cast<float>(0.5 * std::sin(2.0 * kPi * 140.0 * static_cast<double>(i) / kRate));
    Wave l(wave.size()), r(wave.size());
    for (size_t at = 0; at + 256 <= wave.size(); at += 256) {
        plugin.setParameter(AestraDeEsser::kListen, at >= 16128 && at < 32256 ? 1.0f : 0.0f);
        const float* in[] = {wave.data() + at, wave.data() + at};
        float* out[] = {l.data() + at, r.data() + at};
        plugin.process(in, out, 2, 2, 256);
    }
    float step = 0.0f;
    for (size_t i = 1000; i + 256 < l.size(); ++i) step = std::max(step, std::abs(l[i] - l[i - 1]));
    check(step < 0.012f, "switching between Voice and Taken away does not click (largest step " + std::to_string(step) + ")");
    check(std::abs(l[20000]) < 1.0e-3f && std::abs(l[40000] - wave[40000]) < 1.0e-3f, "and both get there");
}

void testBlockSizeDoesNotMatter() {
    const Voice v = voice(48000.0);
    check(run(v, {6.0f, 0.0f, false, 512}) == run(v, {6.0f, 0.0f, false, 37}), "blocks of 512 and of 37 sound the same");
}

void testBothSidesMoveTogether() {
    const Voice v = voice(48000.0);
    Wave right = v.wave;
    for (float& s : right) s *= 0.25f;
    Voice r{v.rate, right};
    const Wave left = run(v, {}, &right);
    const double a = changeDb(v, left, 1.0, 1.15, 7000.0), b = changeDb(r, right, 1.0, 1.15, 7000.0);
    check(std::abs(a - b) < 0.05, "a voice off to one side stays there (" + db(a) + ", " + db(b) + ")");
}

void testSensitivity() {
    const Voice v = voice(48000.0);
    // Half s, half vowel: a soft s that the default only partly catches.
    Voice soft = v;
    for (size_t i = soft.at(1.0); i < soft.at(1.15); ++i)
        soft.wave[i] = 0.12f * v.wave[i] + v.wave[i - soft.at(0.5)];
    const double less = changeDb(soft, run(soft, {6.0f, -12.0f}), 1.02, 1.14, 7000.0);
    const double more = changeDb(soft, run(soft, {6.0f, 12.0f}), 1.02, 1.14, 7000.0);
    check(more < less - 1.0, "Sensitivity up catches a softer s (" + db(less) + " to " + db(more) + ")");
}

void testBadInputHeals() {
    Voice v = voice(48000.0);
    v.wave[1000] = std::numeric_limits<float>::quiet_NaN();
    v.wave[1001] = std::numeric_limits<float>::infinity();
    const Wave out = run(v, {12.0f});
    check(std::all_of(out.begin(), out.end(), [](float s) { return std::isfinite(s); }), "a broken sample does not stay");
}

} // namespace

int main() {
    for (double rate : {44100.0, 48000.0, 96000.0}) testOnlyTheSComesDown(rate);
    testLevelDoesNotMatter();
    testNothingToDoChangesNothing();
    testListenIsExactlyWhatWasTaken();
    testSwitchingWhatYouHearDoesNotClick();
    testBlockSizeDoesNotMatter();
    testBothSidesMoveTogether();
    testSensitivity();
    testBadInputHeals();
    return g_failures == 0 ? 0 : 1;
}
