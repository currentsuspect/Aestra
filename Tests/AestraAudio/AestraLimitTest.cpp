// © 2026 Aestra Studios — All Rights Reserved.
// AestraLimitTest — DSP contract tests for the brickwall limiter.

#include "Plugin/AestraLimit.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

using Aestra::Audio::Plugins::AestraLimit;

namespace {

constexpr uint32_t kSampleRate = 48000;
constexpr uint32_t kBlockSize = 512;

struct StereoBuffer {
    std::vector<float> left;
    std::vector<float> right;
};

void initAndActivate(AestraLimit& lim) {
    lim.initialize(kSampleRate, kBlockSize);
    lim.activate();
}

StereoBuffer processStereo(AestraLimit& lim, const std::vector<float>& inL, const std::vector<float>& inR) {
    StereoBuffer out{std::vector<float>(inL.size(), 0.0f), std::vector<float>(inR.size(), 0.0f)};
    const float* inputs[] = {inL.data(), inR.data()};
    float* outputs[] = {out.left.data(), out.right.data()};
    lim.process(inputs, outputs, 2, 2, static_cast<uint32_t>(inL.size()));
    return out;
}

std::vector<float> makeSine(uint32_t numSamples, float freq, float amp, double sampleRate) {
    std::vector<float> buf(numSamples);
    for (uint32_t i = 0; i < numSamples; ++i)
        buf[i] = amp * std::sin(2.0f * 3.14159265f * freq * static_cast<float>(i) / static_cast<float>(sampleRate));
    return buf;
}

std::vector<float> makeSilence(uint32_t numSamples) {
    return std::vector<float>(numSamples, 0.0f);
}

float peakAmplitude(const std::vector<float>& buf) {
    float peak = 0.0f;
    for (float s : buf) peak = std::max(peak, std::abs(s));
    return peak;
}

float oversampledPeak(const std::vector<float>& buf, uint32_t osRatio) {
    float peak = 0.0f;
    for (size_t i = 0; i + 1 < buf.size(); ++i) {
        for (uint32_t t = 0; t < osRatio; ++t) {
            const float frac = static_cast<float>(t) / static_cast<float>(osRatio);
            const float interp = buf[i] + frac * (buf[i + 1] - buf[i]);
            peak = std::max(peak, std::abs(interp));
        }
    }
    return peak;
}

// Bypass must be a pure delay of exactly getLatencySamples(), not a straight
// copy. EffectChain::getTotalLatency() counts this plugin's latency whenever
// the slot is not host-bypassed and it cannot see the plugin's own Bypass
// knob, so an undelayed bypass placed the limiter's lookahead early against
// everything downstream in a delay-compensated chain. The priming block is
// silent so the expected output is exactly "input delayed by the reported
// latency" with nothing stale ahead of it.
bool testBypassIsLatencyAligned() {
    AestraLimit lim;
    initAndActivate(lim);
    lim.setParameter(AestraLimit::kBypass, 1.0f);

    processStereo(lim, makeSilence(1024), makeSilence(1024)); // prime the ring
    const uint32_t latency = lim.getLatencySamples();

    const auto inL = makeSine(1024, 1000.0f, 0.5f, kSampleRate);
    const auto inR = makeSine(1024, 1000.0f, 0.5f, kSampleRate);
    auto out = processStereo(lim, inL, inR);

    for (uint32_t i = 0; i < inL.size(); ++i) {
        const float expectL = (i >= latency) ? inL[i - latency] : 0.0f;
        const float expectR = (i >= latency) ? inR[i - latency] : 0.0f;
        if (std::abs(out.left[i] - expectL) > 1e-6f) return false;
        if (std::abs(out.right[i] - expectR) > 1e-6f) return false;
    }
    return true;
}

bool testSilenceProducesSilence() {
    AestraLimit lim;
    initAndActivate(lim);

    const auto inL = makeSilence(1024);
    const auto inR = makeSilence(1024);
    auto out = processStereo(lim, inL, inR);

    for (uint32_t i = 0; i < inL.size(); ++i) {
        if (std::abs(out.left[i]) > 1e-10f) return false;
        if (std::abs(out.right[i]) > 1e-10f) return false;
    }
    return true;
}

bool testTruePeakDoesNotExceedCeiling() {
    AestraLimit lim;
    initAndActivate(lim);
    lim.setParameter(AestraLimit::kCeiling, 0.5f);

    const float ceilingDb = -24.0f + 0.5f * 24.0f;
    const float internalCeilingLinear = std::pow(10.0f, (ceilingDb - 0.1f) / 20.0f);

    const auto silence = makeSilence(kBlockSize);
    processStereo(lim, silence, silence);

    const auto inL = makeSine(kBlockSize, 1000.0f, 1.0f, kSampleRate);
    const auto inR = makeSine(kBlockSize, 1000.0f, 1.0f, kSampleRate);
    auto out = processStereo(lim, inL, inR);

    const float peakL = oversampledPeak(out.left, AestraLimit::kOsRatio);
    const float peakR = oversampledPeak(out.right, AestraLimit::kOsRatio);
    float outPeak = std::max(peakL, peakR);
    return outPeak <= internalCeilingLinear + 0.01f;
}

bool testGainReductionApplied() {
    AestraLimit lim;
    initAndActivate(lim);
    lim.setParameter(AestraLimit::kCeiling, 0.25f);

    const auto silence = makeSilence(kBlockSize);
    processStereo(lim, silence, silence);

    const auto inL = makeSine(kBlockSize, 1000.0f, 1.0f, kSampleRate);
    const auto inR = makeSine(kBlockSize, 1000.0f, 1.0f, kSampleRate);
    auto out = processStereo(lim, inL, inR);

    const float ceilingDb = -24.0f + 0.25f * 24.0f;
    const float expectedMax = std::pow(10.0f, ceilingDb / 20.0f) + 0.05f;
    const float outPeak = peakAmplitude(out.left);
    return outPeak < expectedMax;
}

bool testStateSaveLoadRoundtrip() {
    AestraLimit lim;
    lim.initialize(kSampleRate, kBlockSize);
    lim.setParameter(AestraLimit::kCeiling, 0.3f);
    lim.setParameter(AestraLimit::kReleaseMode, 1.0f);
    lim.setParameter(AestraLimit::kRelease, 0.7f);

    const auto state = lim.saveState();
    assert(state.size() > 8);

    AestraLimit lim2;
    lim2.initialize(kSampleRate, kBlockSize);
    lim2.activate();
    assert(lim2.loadState(state));

    const float epsilon = 1e-5f;
    if (std::abs(lim2.getParameter(AestraLimit::kCeiling) - 0.3f) > epsilon) return false;
    if (std::abs(lim2.getParameter(AestraLimit::kReleaseMode) - 1.0f) > epsilon) return false;
    if (std::abs(lim2.getParameter(AestraLimit::kRelease) - 0.7f) > epsilon) return false;
    return true;
}

bool testStateRejectsBadMagic() {
    AestraLimit lim;
    lim.initialize(kSampleRate, kBlockSize);

    std::vector<uint8_t> badState(64, 0xFF);
    return !lim.loadState(badState);
}

bool testStateRejectsTooShort() {
    AestraLimit lim;
    lim.initialize(kSampleRate, kBlockSize);

    std::vector<uint8_t> shortState(4, 0x00);
    return !lim.loadState(shortState);
}

bool testParameterCount() {
    AestraLimit lim;
    return lim.getParameterCount() == AestraLimit::kParamCount;
}

bool testParameterClamping() {
    AestraLimit lim;
    lim.initialize(kSampleRate, kBlockSize);
    lim.setParameter(AestraLimit::kCeiling, -0.5f);
    if (lim.getParameter(AestraLimit::kCeiling) != 0.0f) return false;
    lim.setParameter(AestraLimit::kCeiling, 2.0f);
    if (lim.getParameter(AestraLimit::kCeiling) != 1.0f) return false;
    return true;
}

bool testSanitizeNanInput() {
    AestraLimit lim;
    initAndActivate(lim);

    float nanVal = std::nanf("");
    const float* inputs[] = {&nanVal, &nanVal};
    float outL = 0.0f, outR = 0.0f;
    float* outputs[] = {&outL, &outR};
    lim.process(inputs, outputs, 2, 2, 1);

    return std::isfinite(outL) && std::isfinite(outR);
}

// The reported latency has to match the delay the signal path actually
// applies, not the size of the lookahead ring. This used to compare
// getLatencySamples() against ceil(lookahead * sampleRate) — a constant that
// agreed with a plugin reporting one sample more than it delayed, so the lie
// passed. Measuring the delay with an impulse and comparing it to the report
// cannot drift that way again.
bool testLatencyMatchesLookahead() {
    AestraLimit lim;
    initAndActivate(lim);

    constexpr uint32_t kBlock = 1024;
    const auto silence = makeSilence(kBlock);
    processStereo(lim, silence, silence); // prime the ring with silence

    std::vector<float> inL(kBlock, 0.0f);
    inL[0] = 1.0f;
    auto out = processStereo(lim, inL, inL);

    uint32_t measured = UINT32_MAX;
    for (uint32_t i = 0; i < kBlock; ++i) {
        if (std::fabs(out.left[i]) > 1e-6f) {
            measured = i;
            break;
        }
    }
    if (measured == UINT32_MAX)
        return false; // an impulse in produced nothing at all

    return lim.getLatencySamples() == measured;
}

bool testMeteringUpdatesAfterProcess() {
    AestraLimit lim;
    initAndActivate(lim);

    const auto silence = makeSilence(kBlockSize);
    processStereo(lim, silence, silence);

    const auto inL = makeSine(kBlockSize, 1000.0f, 0.8f, kSampleRate);
    const auto inR = makeSine(kBlockSize, 1000.0f, 0.8f, kSampleRate);
    processStereo(lim, inL, inR);

    return lim.getInputLevel() > 0.0f;
}

bool testOutputClipperBoundsOutput() {
    AestraLimit lim;
    initAndActivate(lim);
    lim.setParameter(AestraLimit::kCeiling, 0.9f);

    const auto silence = makeSilence(kBlockSize);
    processStereo(lim, silence, silence);

    const auto inL = makeSine(kBlockSize, 1000.0f, 2.0f, kSampleRate);
    const auto inR = makeSine(kBlockSize, 1000.0f, 2.0f, kSampleRate);
    auto out = processStereo(lim, inL, inR);

    const float outPeak = std::max(peakAmplitude(out.left), peakAmplitude(out.right));
    return outPeak <= 1.01f;
}

bool testZeroInputLatencyRamp() {
    AestraLimit lim;
    initAndActivate(lim);
    lim.setParameter(AestraLimit::kCeiling, 0.5f);

    const uint32_t latency = lim.getLatencySamples();
    const auto silence = makeSilence(latency + kBlockSize);
    auto out = processStereo(lim, silence, silence);

    for (uint32_t i = 0; i < out.left.size(); ++i) {
        if (std::abs(out.left[i]) > 1e-6f) return false;
    }
    return true;
}

// The ceiling glides to a new value so a change under sounding audio does not click. With nothing sounding there is
// nothing to click, and a glide only lets the next hit through at the old ceiling: a first-beat hit in an export came
// out 1.7 dB over (#1442).
bool testCeilingSetInSilenceHoldsTheFirstHit() {
    for (const bool silentBlockFirst : {false, true}) {
        AestraLimit lim;
        initAndActivate(lim); // ceiling near 0 dB
        if (silentBlockFirst) {
            const auto silence = makeSilence(kBlockSize);
            processStereo(lim, silence, silence);
        }
        lim.setParameter(AestraLimit::kCeiling, 0.6f); // -9.6 dB
        const std::vector<float> hit(kBlockSize, 1.0f);
        const auto out = processStereo(lim, hit, hit);
        const float peakDb = 20.0f * std::log10(std::max(peakAmplitude(out.left), peakAmplitude(out.right)));
        if (peakDb > -9.6f + 0.3f || peakDb < -9.6f - 1.0f) {
            std::cout << "  first hit peaks at " << peakDb << " dB against a -9.6 dB ceiling\n";
            return false;
        }
    }
    return true;
}

// The glide itself must survive: raising the ceiling under a held level may not step the output.
bool testCeilingStillGlidesUnderSound() {
    AestraLimit lim;
    initAndActivate(lim);
    lim.setParameter(AestraLimit::kCeiling, 0.9f);
    const std::vector<float> held(kBlockSize * 4, 1.0f);
    const auto before = processStereo(lim, held, held);
    lim.setParameter(AestraLimit::kCeiling, 0.4f);
    const auto after = processStereo(lim, held, held);
    float previous = before.left.back(), largestStep = 0.0f;
    for (const float sample : after.left) {
        largestStep = std::max(largestStep, std::abs(sample - previous));
        previous = sample;
    }
    return largestStep < 0.05f && after.left.back() < before.left.back() * 0.5f;
}

} // namespace

int main() {
    std::cout << "AestraLimit Tests\n";
    if (!testBypassIsLatencyAligned()) { std::cout << "FAIL: bypass latency alignment\n"; return 1; }
    if (!testSilenceProducesSilence()) { std::cout << "FAIL: silence\n"; return 1; }
    if (!testTruePeakDoesNotExceedCeiling()) { std::cout << "FAIL: true peak ceiling\n"; return 1; }
    if (!testGainReductionApplied()) { std::cout << "FAIL: gain reduction\n"; return 1; }
    if (!testStateSaveLoadRoundtrip()) { std::cout << "FAIL: state roundtrip\n"; return 1; }
    if (!testStateRejectsBadMagic()) { std::cout << "FAIL: bad magic\n"; return 1; }
    if (!testStateRejectsTooShort()) { std::cout << "FAIL: short state\n"; return 1; }
    if (!testParameterCount()) { std::cout << "FAIL: param count\n"; return 1; }
    if (!testParameterClamping()) { std::cout << "FAIL: param clamping\n"; return 1; }
    if (!testSanitizeNanInput()) { std::cout << "FAIL: NaN sanitize\n"; return 1; }
    if (!testLatencyMatchesLookahead()) { std::cout << "FAIL: latency\n"; return 1; }
    if (!testMeteringUpdatesAfterProcess()) { std::cout << "FAIL: metering\n"; return 1; }
    if (!testOutputClipperBoundsOutput()) { std::cout << "FAIL: output clipper\n"; return 1; }
    if (!testZeroInputLatencyRamp()) { std::cout << "FAIL: zero input latency\n"; return 1; }
    if (!testCeilingSetInSilenceHoldsTheFirstHit()) { std::cout << "FAIL: ceiling set in silence\n"; return 1; }
    if (!testCeilingStillGlidesUnderSound()) { std::cout << "FAIL: ceiling glide\n"; return 1; }
    std::cout << "All AestraLimit tests passed.\n";
    return 0;
}
