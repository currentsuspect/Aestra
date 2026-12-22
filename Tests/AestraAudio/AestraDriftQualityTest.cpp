// © 2026 Aestra Studios — All Rights Reserved.
// Focused quality, compatibility, and click-safety contract for AestraDrift.

#include "Plugin/AestraDrift.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <utility>
#include <vector>

namespace {
using Aestra::Audio::Plugins::AestraDrift;

constexpr double kPi = 3.14159265358979323846;

struct Render {
    std::vector<float> left;
    std::vector<float> right;
    uint32_t latency = 0;
};

Render render(float pitch, float grain, float fine, float spread, float motion, float motionRate, uint32_t blockSize,
              bool monoInput = false, bool impulse = false, float texture = 0.0f) {
    constexpr uint32_t sampleRate = 48000;
    constexpr uint32_t frames = sampleRate * 2;
    AestraDrift drift;
    drift.initialize(sampleRate, blockSize);
    drift.setParameter(AestraDrift::kPitch, pitch);
    drift.setParameter(AestraDrift::kGrain, grain);
    drift.setParameter(AestraDrift::kMix, 1.0f);
    drift.setParameter(AestraDrift::kFine, fine);
    drift.setParameter(AestraDrift::kSpread, spread);
    drift.setParameter(AestraDrift::kMotion, motion);
    drift.setParameter(AestraDrift::kMotionRate, motionRate);
    drift.setParameter(AestraDrift::kOutput, 0.5f);
    drift.setParameter(AestraDrift::kTexture, texture);
    drift.activate();

    std::vector<float> inputL(frames, 0.0f);
    std::vector<float> inputR(frames, 0.0f);
    if (impulse) {
        inputL[0] = 1.0f;
        inputR[0] = 1.0f;
    } else {
        for (uint32_t i = 0; i < frames; ++i) {
            inputL[i] = 0.25f * std::sin(static_cast<float>(2.0 * kPi * 440.0 * i / sampleRate));
            inputR[i] =
                monoInput ? inputL[i] : 0.22f * std::sin(static_cast<float>(2.0 * kPi * 330.0 * i / sampleRate));
        }
    }

    Render result;
    result.left.resize(frames);
    result.right.resize(frames);
    result.latency = drift.getLatencySamples();
    for (uint32_t offset = 0; offset < frames; offset += blockSize) {
        const uint32_t count = std::min(blockSize, frames - offset);
        const float* inputs[] = {inputL.data() + offset, inputR.data() + offset};
        float* outputs[] = {result.left.data() + offset, result.right.data() + offset};
        drift.process(inputs, outputs, monoInput ? 1u : 2u, 2u, count);
    }
    return result;
}

bool require(bool condition, const char* message) {
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

double rmsDifference(const std::vector<float>& a, const std::vector<float>& b, size_t start) {
    double sum = 0.0;
    for (size_t i = start; i < std::min(a.size(), b.size()); ++i) {
        const double d = static_cast<double>(a[i]) - static_cast<double>(b[i]);
        sum += d * d;
    }
    return std::sqrt(sum / static_cast<double>(std::max<size_t>(1, a.size() - start)));
}

double envelopeVariation(const std::vector<float>& signal, size_t start) {
    constexpr size_t windowSize = 480;
    std::vector<double> windows;
    for (size_t offset = start; offset + windowSize <= signal.size(); offset += windowSize) {
        double energy = 0.0;
        for (size_t i = offset; i < offset + windowSize; ++i)
            energy += static_cast<double>(signal[i]) * signal[i];
        windows.push_back(std::sqrt(energy / static_cast<double>(windowSize)));
    }
    if (windows.empty())
        return 0.0;
    double mean = 0.0;
    for (double value : windows)
        mean += value;
    mean /= static_cast<double>(windows.size());
    double variance = 0.0;
    for (double value : windows) {
        const double deviation = value - mean;
        variance += deviation * deviation;
    }
    variance /= static_cast<double>(windows.size());
    return std::sqrt(variance) / std::max(mean, std::numeric_limits<double>::min());
}

bool testUnityAndMonoParity() {
    const auto unity = render(0.5f, 0.5f, 0.5f, 0.0f, 0.0f, 0.35f, 257u, true, true);
    const auto peakIt = std::max_element(unity.left.begin(), unity.left.end(),
                                         [](float a, float b) { return std::fabs(a) < std::fabs(b); });
    const size_t peakIndex = static_cast<size_t>(std::distance(unity.left.begin(), peakIt));
    bool ok = true;
    ok &= require(peakIndex == unity.latency, "unity pitch does not land at the reported latency");
    ok &= require(std::fabs(*peakIt - 1.0f) < 1.0e-5f, "unity pitch is not amplitude transparent");
    ok &= require(rmsDifference(unity.left, unity.right, 0) < 1.0e-7, "mono input does not produce dual-mono output");
    return ok;
}

bool testBlockInvarianceAndGrainTruth() {
    const auto block1 = render(0.79f, 0.15f, 0.5f, 0.0f, 0.0f, 0.35f, 1u);
    const auto block257 = render(0.79f, 0.15f, 0.5f, 0.0f, 0.0f, 0.35f, 257u);
    const auto longGrain = render(0.79f, 0.95f, 0.5f, 0.0f, 0.0f, 0.35f, 257u);
    const size_t start = 12000;
    const double blockError = rmsDifference(block1.left, block257.left, start);
    const double grainDifference = rmsDifference(block257.left, longGrain.left, start);
    std::cout << "Block RMS error: " << blockError << ", grain RMS difference: " << grainDifference << '\n';
    bool ok = true;
    ok &= require(blockError < 1.0e-7, "render changes with host block size");
    ok &= require(grainDifference > 1.0e-3, "Grain parameter does not materially change shifted audio");
    return ok;
}

bool testClickSafetyAndFiniteOutput() {
    const auto shifted = render(0.79f, 0.55f, 0.5f, 0.0f, 0.0f, 0.35f, 193u);
    const size_t start = 12000;
    double maxDelta = 0.0;
    double derivativeEnergy = 0.0;
    double signalEnergy = 0.0;
    size_t positiveCrossings = 0;
    bool finite = true;
    for (size_t i = start + 1; i < shifted.left.size(); ++i) {
        finite &= std::isfinite(shifted.left[i]) && std::isfinite(shifted.right[i]);
        const double delta = std::fabs(static_cast<double>(shifted.left[i]) - shifted.left[i - 1]);
        maxDelta = std::max(maxDelta, delta);
        derivativeEnergy += delta * delta;
        signalEnergy += static_cast<double>(shifted.left[i]) * shifted.left[i];
        if (shifted.left[i - 1] <= 0.0f && shifted.left[i] > 0.0f)
            ++positiveCrossings;
    }
    const double measuredFrames = static_cast<double>(shifted.left.size() - start - 1);
    const double derivativeRms = std::sqrt(derivativeEnergy / measuredFrames);
    const double signalRms = std::sqrt(signalEnergy / measuredFrames);
    const double measuredHz = static_cast<double>(positiveCrossings) * 48000.0 / measuredFrames;
    const double expectedHz = 440.0 * std::pow(2.0, 6.96 / 12.0);
    std::cout << "Shifted max delta: " << maxDelta << ", derivative RMS: " << derivativeRms
              << ", signal RMS: " << signalRms << ", pitch: " << measuredHz << " Hz\n";
    bool ok = true;
    ok &= require(finite, "shifted render produced NaN or Inf");
    ok &= require(signalRms > 0.05, "shifted render lost too much signal energy");
    ok &= require(std::fabs(measuredHz - expectedHz) / expectedHz < 0.05, "shifted pitch is outside 5% tolerance");
    ok &= require(maxDelta < 0.20, "shifted render contains a click-scale discontinuity");
    ok &= require(maxDelta < derivativeRms * 8.0, "shifted render has an outlier discontinuity");
    return ok;
}

bool testAutomationClickSafety() {
    constexpr uint32_t sampleRate = 48000;
    constexpr uint32_t frames = sampleRate * 2;
    constexpr uint32_t blockSize = 64;
    AestraDrift drift;
    drift.initialize(sampleRate, blockSize);
    drift.setParameter(AestraDrift::kPitch, 0.5f);
    drift.setParameter(AestraDrift::kGrain, 0.1f);
    drift.setParameter(AestraDrift::kMix, 1.0f);
    drift.setParameter(AestraDrift::kMotion, 0.0f);
    drift.activate();

    std::vector<float> input(frames);
    std::vector<float> outputL(frames);
    std::vector<float> outputR(frames);
    for (uint32_t i = 0; i < frames; ++i)
        input[i] = 0.25f * std::sin(static_cast<float>(2.0 * kPi * 440.0 * i / sampleRate));
    for (uint32_t offset = 0; offset < frames; offset += blockSize) {
        if (offset == sampleRate / 2)
            drift.setParameter(AestraDrift::kPitch, 0.8f);
        if (offset == sampleRate)
            drift.setParameter(AestraDrift::kGrain, 0.9f);
        if (offset == sampleRate + sampleRate / 2) {
            drift.setParameter(AestraDrift::kMotion, 0.8f);
            drift.setParameter(AestraDrift::kTexture, 1.0f);
        }
        const float* inputs[] = {input.data() + offset};
        float* outputs[] = {outputL.data() + offset, outputR.data() + offset};
        drift.process(inputs, outputs, 1u, 2u, blockSize);
    }

    double maxDelta = 0.0;
    for (size_t i = drift.getLatencySamples() + 1u; i < outputL.size(); ++i)
        maxDelta = std::max(maxDelta, std::fabs(static_cast<double>(outputL[i]) - outputL[i - 1]));
    std::cout << "Automation max delta: " << maxDelta << '\n';
    return require(maxDelta < 0.20, "Pitch/Grain/Motion/Texture automation produced a click-scale discontinuity");
}

bool testSampleRateExtremes() {
    bool ok = true;
    for (uint32_t sampleRate : {44100u, 96000u}) {
        AestraDrift drift;
        drift.initialize(sampleRate, 257u);
        drift.setParameter(AestraDrift::kPitch, 1.0f);
        drift.setParameter(AestraDrift::kGrain, 1.0f);
        drift.setParameter(AestraDrift::kFine, 1.0f);
        drift.setParameter(AestraDrift::kSpread, 1.0f);
        drift.setParameter(AestraDrift::kMotion, 1.0f);
        drift.setParameter(AestraDrift::kMotionRate, 1.0f);
        drift.activate();
        std::vector<float> input(4096);
        std::vector<float> outputL(4096);
        std::vector<float> outputR(4096);
        for (size_t i = 0; i < input.size(); ++i)
            input[i] = 0.2f * std::sin(static_cast<float>(2.0 * kPi * 330.0 * i / sampleRate));
        const float* inputs[] = {input.data()};
        float* outputs[] = {outputL.data(), outputR.data()};
        drift.process(inputs, outputs, 1u, 2u, static_cast<uint32_t>(input.size()));
        for (size_t i = 0; i < outputL.size(); ++i) {
            ok &= require(std::isfinite(outputL[i]) && std::isfinite(outputR[i]),
                          "sample-rate extreme produced NaN or Inf");
            if (!ok)
                return false;
        }
        ok &= require(drift.getLatencySamples() > 0u, "sample-rate-aware latency was not reported");
    }
    return ok;
}

// Bypass must be a pure delay of exactly getLatencySamples(), not a
// sample-exact copy. EffectChain::getTotalLatency() counts this plugin's
// latency whenever the slot is not host-bypassed and it cannot see the
// plugin's own Bypass knob, so a straight copy placed Drift's reported
// latency (up to ~964 samples) early against everything downstream in a
// delay-compensated chain. The priming block is silent so the expected output
// is exactly "input delayed by the reported latency".
bool testBypassParity() {
    AestraDrift drift;
    drift.initialize(48000.0, 8192u);
    drift.activate();
    drift.setParameter(AestraDrift::kBypass, 1.0f);

    constexpr uint32_t kFrames = 8192; // longer than the delay it checks
    const std::vector<float> silence(kFrames, 0.0f);
    {
        std::vector<float> outL(kFrames, 0.0f), outR(kFrames, 0.0f);
        const float* inputs[] = {silence.data(), silence.data()};
        float* outs[] = {outL.data(), outR.data()};
        drift.process(inputs, outs, 2u, 2u, kFrames);
    }

    const uint32_t latency = drift.getLatencySamples();
    std::vector<float> inputL(kFrames);
    std::vector<float> inputR(kFrames);
    std::vector<float> outputL(kFrames, std::numeric_limits<float>::quiet_NaN());
    std::vector<float> outputR(kFrames, std::numeric_limits<float>::quiet_NaN());
    for (size_t i = 0; i < inputL.size(); ++i) {
        inputL[i] = static_cast<float>(i) / static_cast<float>(inputL.size());
        inputR[i] = -inputL[i];
    }
    const float* inputs[] = {inputL.data(), inputR.data()};
    float* outputs[] = {outputL.data(), outputR.data()};
    drift.process(inputs, outputs, 2u, 2u, kFrames);

    for (size_t i = 0; i < inputL.size(); ++i) {
        const float expectL = (i >= latency) ? inputL[i - latency] : 0.0f;
        const float expectR = (i >= latency) ? inputR[i - latency] : 0.0f;
        if (std::fabs(outputL[i] - expectL) > 1e-6f)
            return require(false, "bypassed left channel is not the input delayed by the reported latency");
        if (std::fabs(outputR[i] - expectR) > 1e-6f)
            return require(false, "bypassed right channel is not the input delayed by the reported latency");
    }
    return require(true, "bypass is not latency-aligned");
}

bool testCenteredStereoSpread() {
    const auto spread = render(0.79f, 0.45f, 0.5f, 1.0f, 0.0f, 0.35f, 257u, true);
    constexpr size_t start = 12000;
    double energyL = 0.0;
    double energyR = 0.0;
    for (size_t i = start; i < spread.left.size(); ++i) {
        energyL += static_cast<double>(spread.left[i]) * spread.left[i];
        energyR += static_cast<double>(spread.right[i]) * spread.right[i];
    }
    const double levelRatio = std::sqrt(energyR / std::max(energyL, std::numeric_limits<double>::min()));
    const double stereoDifference = rmsDifference(spread.left, spread.right, start);
    std::cout << "Spread R/L ratio: " << levelRatio << ", stereo RMS difference: " << stereoDifference << '\n';
    bool ok = true;
    ok &= require(levelRatio > 0.98 && levelRatio < 1.02, "Spread shifts energy away from the stereo center");
    ok &= require(stereoDifference > 1.0e-3, "Spread does not create stereo decorrelation");
    return ok;
}

bool testTextureIsOptional() {
    constexpr size_t start = 12000;
    const auto clean = render(0.79f, 0.0f, 0.5f, 0.0f, 0.0f, 0.35f, 257u, true, false, 0.0f);
    const auto textured = render(0.79f, 0.0f, 0.5f, 0.0f, 0.0f, 0.35f, 257u, true, false, 1.0f);
    const double cleanVariation = envelopeVariation(clean.left, start);
    const double texturedVariation = envelopeVariation(textured.left, start);
    const double textureDifference = rmsDifference(clean.left, textured.left, start);
    double texturedMaxDelta = 0.0;
    for (size_t i = start + 1; i < textured.left.size(); ++i) {
        texturedMaxDelta =
            std::max(texturedMaxDelta, std::fabs(static_cast<double>(textured.left[i]) - textured.left[i - 1]));
    }
    std::cout << "Texture envelope variation clean/textured: " << cleanVariation << "/" << texturedVariation
              << ", RMS difference: " << textureDifference << ", max delta: " << texturedMaxDelta << '\n';
    bool ok = true;
    ok &= require(textureDifference > 1.0e-3, "Texture does not materially change shifted audio");
    ok &= require(cleanVariation < texturedVariation, "Texture OFF does not reduce cyclic envelope movement");
    ok &= require(texturedMaxDelta < 0.20, "Texture introduced a click-scale discontinuity");
    return ok;
}

// Everything in a stretch of sound that is not a steady tone at @p hz, in dB below that tone.
double restBelowTone(const std::vector<float>& x, size_t start, size_t count, double hz) {
    double re = 0.0, im = 0.0, weight = 0.0;
    const auto window = [&](size_t i) { return 0.5 - 0.5 * std::cos(2.0 * kPi * i / count); };
    for (size_t i = 0; i < count; ++i) {
        const double p = 2.0 * kPi * hz * i / 48000.0;
        re += x[start + i] * std::cos(p) * window(i);
        im += x[start + i] * std::sin(p) * window(i);
        weight += window(i);
    }
    re *= 2.0 / weight;
    im *= 2.0 / weight;
    double rest = 0.0, tone = 0.0;
    for (size_t i = 0; i < count; ++i) {
        const double p = 2.0 * kPi * hz * i / 48000.0, want = re * std::cos(p) + im * std::sin(p);
        rest += std::pow((x[start + i] - want) * window(i), 2);
        tone += std::pow(want * window(i), 2);
    }
    return 10.0 * std::log10((rest + 1.0e-20) / (tone + 1.0e-20));
}

// Drift with only its pitch moved, playing a held tone.
std::vector<float> playTone(double hz, const std::vector<std::pair<uint32_t, float>>& semitonesFrom, uint32_t frames,
                            float motion = 0.0f, float grain = 0.0f) {
    AestraDrift drift;
    drift.initialize(48000.0, 64);
    const auto norm = [](float st) { return (st + 12.0f) / 24.0f; };
    drift.setParameter(AestraDrift::kPitch, norm(semitonesFrom.front().second));
    drift.setParameter(AestraDrift::kMotion, motion);
    drift.setParameter(AestraDrift::kGrain, grain);
    drift.activate();
    std::vector<float> in(64), l(frames), r(frames);
    for (uint32_t at = 0; at + 64 <= frames; at += 64) {
        for (const auto& [from, st] : semitonesFrom)
            if (at >= from)
                drift.setParameter(AestraDrift::kPitch, norm(st));
        for (uint32_t i = 0; i < 64; ++i)
            in[i] = 0.25f * static_cast<float>(std::sin(2.0 * kPi * hz * (at + i) / 48000.0));
        const float* inputs[] = {in.data(), in.data()};
        float* outputs[] = {l.data() + at, r.data() + at};
        drift.process(inputs, outputs, 2u, 2u, 64u);
    }
    return l;
}

// With no grain a shifted note is that note, and only that note.
bool testPureShiftIsOneCleanNote() {
    bool ok = true;
    for (const double hz : {110.0, 220.0, 880.0}) {
        for (const float st : {-12.0f, -5.0f, 3.0f, 7.0f, 12.0f}) {
            const auto out = playTone(hz, {{0, st}}, 48000 * 2);
            const double rest = restBelowTone(out, 24000, 48000, hz * std::pow(2.0, st / 12.0));
            if (rest > -50.0) {
                std::cerr << hz << " Hz moved " << st << " st: everything else is at " << rest << " dB\n";
                ok = false;
            }
        }
    }
    return require(ok, "a purely shifted note is not one clean note");
}

// Leaving zero, coming back to it, and Motion swinging through it are all free of clicks.
bool testZeroIsReachedWithoutAClick() {
    constexpr double hz = 220.0;
    bool ok = true;
    const auto steepest = [&](const std::vector<float>& x) {
        double most = 0.0;
        for (size_t i = 12000; i + 64 < x.size(); ++i) // the bend of the wave, which a jump stands out of
            most = std::max(most, std::fabs(double(x[i + 1]) - 2.0 * x[i] + x[i - 1]));
        return most;
    };
    const double bend = 0.25 * std::pow(2.0 * kPi * hz * std::pow(2.0, 3.0 / 12.0) / 48000.0, 2);
    double there = 0.0;
    for (const float st : {1.3f, 2.1f, 3.0f}) // where the wave has got to by the time it returns differs for each
        there = std::max(there, steepest(playTone(hz, {{0, 0.0f}, {24000, st}, {72000, 0.0f}}, 48000 * 3)));
    ok &= require(there < bend * 2.0, "moving the pitch away from zero and back clicks");
    for (const float grain : {0.0f, 0.5f}) {
        const double swinging = steepest(playTone(hz, {{0, 0.0f}}, 48000 * 6, 0.3f, grain));
        std::cout << "Zero crossings: bend " << there / bend << "x moved, " << swinging / bend << "x with Motion, grain "
                  << grain << '\n';
        ok &= require(swinging < bend * 2.0, "Motion clicks as it swings through zero");
    }
    return ok;
}

// Back at zero, Drift is the sound that went in, not nearly that sound.
bool testBackAtZeroIsTheSoundItself() {
    AestraDrift drift;
    drift.initialize(48000.0, 64);
    const uint32_t late = drift.getLatencySamples();
    bool ok = true;
    for (const float grain : {0.0f, 0.5f}) {
        const auto out = playTone(220.0, {{0, 0.0f}, {24000, 2.1f}, {48000, 0.0f}}, 48000 * 3, 0.0f, grain);
        double worst = 0.0;
        for (uint32_t i = 48000 * 2; i < out.size(); ++i)
            worst = std::max(worst, std::fabs(out[i] - 0.25 * std::sin(2.0 * kPi * 220.0 * (i - late) / 48000.0)));
        ok &= require(worst < 1.0e-5, "back at zero the sound is not the one that went in");
    }
    return ok;
}

// Stopped and started again on a loud sound: nothing left over from before is heard.
bool testComingBackFromBypass() {
    AestraDrift drift;
    drift.initialize(48000.0, 64);
    drift.setParameter(AestraDrift::kPitch, 0.75f);
    drift.activate();
    std::vector<float> in(64), l(64), r(64);
    double worst = 0.0;
    for (uint32_t at = 0; at < 48000 * 3; at += 64) {
        if (at == 48000 - 48000 % 64)
            drift.setParameter(AestraDrift::kBypass, 1.0f);
        const bool silent = at >= 60000;
        if (at == 96000)
            drift.setParameter(AestraDrift::kBypass, 0.0f);
        for (uint32_t i = 0; i < 64; ++i)
            in[i] = silent ? 0.0f : 0.25f * static_cast<float>(std::sin(2.0 * kPi * 220.0 * (at + i) / 48000.0));
        const float* inputs[] = {in.data(), in.data()};
        float* outputs[] = {l.data(), r.data()};
        drift.process(inputs, outputs, 2u, 2u, 64u);
        if (at >= 96000)
            for (float x : l)
                worst = std::max(worst, std::fabs(double(x)));
    }
    return require(worst < 1.0e-6, "sound from before the bypass came back");
}

// The host lines tracks up by one number, so no knob may change it, and no amount of Grain may move the sound.
bool testEveryModeIsEquallyLate() {
    bool ok = true;
    for (const float grain : {0.0f, 0.5f, 1.0f}) {
        const auto out = render(0.5f, grain, 0.5f, 0.0f, 0.0f, 0.35f, 64u, true, true);
        const auto peak = std::max_element(out.left.begin(), out.left.end(),
                                           [](float a, float b) { return std::fabs(a) < std::fabs(b); });
        ok &= require(static_cast<uint32_t>(peak - out.left.begin()) == out.latency, "a mode is late or early");
    }
    return ok;
}

// Inverted under the pre-user format reset (FD-24). This used to assert that V1
// and V2 blobs load, that parameter IDs did not move across the migration, and
// that parameters added since then arrive at their defaults. All of that
// migration machinery is deleted by decision.
//
// What replaces it is the direction that matters and that nothing else checks:
// a pre-reset blob is REJECTED, and a rejected load leaves the plugin untouched
// at its declared defaults. Half-reading is the failure being guarded -- it
// silently accepts a short parameter array, leaves the remainder at defaults,
// and is indistinguishable from a successful load. Drift's deleted reader even
// had a v1 quirk (forcing kGrain to zero) that proves the shape: a version
// number was being interpreted as "this many parameters", which is exactly the
// assumption the canonical format removes.
bool testStateMigration() {
    constexpr uint32_t magic = 0x44524654;
    bool ok = true;

    // Declared defaults, read from the ParamSpec table rather than repeated here,
    // so this cannot drift from the table it is checking.
    // Defaults read off a freshly-initialized instance, so this compares against
    // what the ParamSpec table actually seeds rather than a second hand-written
    // copy of it that could drift.
    AestraDrift reference;
    reference.initialize(48000.0, 256);
    std::vector<float> declared(AestraDrift::kParamCount);
    for (uint32_t i = 0; i < AestraDrift::kParamCount; ++i)
        declared[i] = reference.getParameter(i);

    const auto expectsDeclaredDefaults = [&](const AestraDrift& d, const char* what) {
        for (uint32_t i = 0; i < AestraDrift::kParamCount; ++i) {
            if (std::fabs(d.getParameter(i) - declared[i]) > 1.0e-7f) {
                std::cerr << what << ": a rejected blob still mutated parameter " << i << " (" << d.getParameter(i)
                          << " vs declared " << declared[i] << ")\n";
                return false;
            }
        }
        return true;
    };

    // Pre-reset V1: 4 parameters, and a version field the old reader used as a
    // parameter count.
    {
        constexpr uint32_t version1 = 1;
        const float legacyValues[] = {0.75f, 0.2f, 0.8f, 0.0f};
        std::vector<uint8_t> legacy(sizeof(magic) + sizeof(version1) + sizeof(legacyValues));
        std::memcpy(legacy.data(), &magic, sizeof(magic));
        std::memcpy(legacy.data() + sizeof(magic), &version1, sizeof(version1));
        std::memcpy(legacy.data() + sizeof(magic) + sizeof(version1), legacyValues, sizeof(legacyValues));

        AestraDrift drift;
        drift.initialize(48000.0, 256);
        ok &= require(!drift.loadState(legacy), "pre-reset V1 state was accepted");
        ok &= expectsDeclaredDefaults(drift, "V1");
    }

    // Pre-reset V2: 9 parameters.
    {
        constexpr uint32_t version2 = 2;
        const float v2Values[] = {0.6f, 0.3f, 0.7f, 0.0f, 0.45f, 0.2f, 0.1f, 0.4f, 0.55f};
        std::vector<uint8_t> v2(sizeof(magic) + sizeof(version2) + sizeof(v2Values));
        std::memcpy(v2.data(), &magic, sizeof(magic));
        std::memcpy(v2.data() + sizeof(magic), &version2, sizeof(version2));
        std::memcpy(v2.data() + sizeof(magic) + sizeof(version2), v2Values, sizeof(v2Values));

        AestraDrift driftV2;
        driftV2.initialize(48000.0, 256);
        ok &= require(!driftV2.loadState(v2), "pre-reset V2 state was accepted");
        ok &= expectsDeclaredDefaults(driftV2, "V2");
    }

    // The canonical format still round-trips, including across a sample-rate
    // change -- that is the contract the reset has to preserve.
    AestraDrift drift;
    drift.initialize(48000.0, 256);
    for (uint32_t i = 0; i < AestraDrift::kParamCount; ++i)
        drift.setParameter(i, 0.1f + 0.8f * static_cast<float>(i) / static_cast<float>(AestraDrift::kParamCount - 1));
    const auto state = drift.saveState();

    uint32_t version = 0;
    std::memcpy(&version, state.data() + sizeof(uint32_t), sizeof(version));
    // v2 since the keyed format landed: each entry carries its own id, so a
    // parameter's identity no longer depends on its position in the table.
    ok &= require(version == 2u, "canonical Drift blob is written at the keyed version 2");

    AestraDrift restored;
    restored.initialize(96000.0, 511);
    ok &= require(restored.loadState(state), "current state round-trip was rejected");
    for (uint32_t i = 0; i < AestraDrift::kParamCount; ++i)
        ok &= require(std::fabs(restored.getParameter(i) - drift.getParameter(i)) < 1.0e-7f,
                      "current parameter failed state round-trip");
    return ok;
}
} // namespace

int main() {
    bool ok = true;
    ok &= testUnityAndMonoParity();
    ok &= testBlockInvarianceAndGrainTruth();
    ok &= testClickSafetyAndFiniteOutput();
    ok &= testAutomationClickSafety();
    ok &= testSampleRateExtremes();
    ok &= testBypassParity();
    ok &= testCenteredStereoSpread();
    ok &= testTextureIsOptional();
    ok &= testPureShiftIsOneCleanNote();
    ok &= testZeroIsReachedWithoutAClick();
    ok &= testBackAtZeroIsTheSoundItself();
    ok &= testComingBackFromBypass();
    ok &= testEveryModeIsEquallyLate();
    ok &= testStateMigration();
    if (!ok)
        return 1;
    std::cout << "AestraDrift quality contract passed.\n";
    return 0;
}
