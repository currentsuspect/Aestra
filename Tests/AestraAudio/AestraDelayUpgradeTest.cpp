// © 2026 Aestra Studios — All Rights Reserved.
// AestraDelayUpgradeTest — engine coverage for sync, ping-pong, and saturation behavior.

#include "Plugin/AestraDelay.h"

#include "KeyedBlobTestUtil.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <vector>

using Aestra::Audio::Plugins::AestraDelay;

namespace {

struct StereoBuffer {
    std::vector<float> left;
    std::vector<float> right;
};

StereoBuffer processStereo(AestraDelay& delay, const std::vector<float>& inL, const std::vector<float>& inR) {
    StereoBuffer out{std::vector<float>(inL.size(), 0.0f), std::vector<float>(inL.size(), 0.0f)};
    const float* inputs[] = {inL.data(), inR.data()};
    float* outputs[] = {out.left.data(), out.right.data()};
    delay.process(inputs, outputs, 2, 2, static_cast<uint32_t>(inL.size()));
    return out;
}

size_t peakIndexInRange(const std::vector<float>& buffer, size_t begin, size_t end) {
    end = std::min(end, buffer.size());
    size_t best = begin;
    float peak = 0.0f;
    for (size_t i = begin; i < end; ++i) {
        const float v = std::abs(buffer[i]);
        if (v > peak) {
            peak = v;
            best = i;
        }
    }
    return best;
}

bool testSyncedEighthAt120Bpm() {
    AestraDelay delay;
    delay.initialize(48000.0, 512);
    delay.setBPM(120.0f);
    delay.setParameter(AestraDelay::kSyncMode, 1.0f);
    delay.setParameter(AestraDelay::kNoteDivision, AestraDelay::noteDivisionParamFromIndex(AestraDelay::kDiv1_8));
    delay.setParameter(AestraDelay::kFeedback, 0.0f);
    delay.setParameter(AestraDelay::kDamping, 0.0f);
    delay.setParameter(AestraDelay::kStereoShift, 0.5f);
    delay.setParameter(AestraDelay::kModDepth, 0.0f);
    delay.setParameter(AestraDelay::kMix, 1.0f);
    delay.setParameter(AestraDelay::kBypass, 0.0f);
    delay.activate();

    std::vector<float> inL(13000, 0.0f);
    std::vector<float> inR(13000, 0.0f);
    inL[0] = 1.0f;
    inR[0] = 1.0f;

    auto out = processStereo(delay, inL, inR);
    constexpr size_t expected = 12000; // 120 BPM eighth note = 250ms at 48k.
    const size_t peak = peakIndexInRange(out.left, expected - 8, expected + 9);
    const float peakValue = std::abs(out.left[peak]);
    if (peakValue < 0.75f || std::abs(static_cast<int>(peak) - static_cast<int>(expected)) > 2) {
        std::cerr << "Synced 1/8 delay missed grid. peak=" << peak << " value=" << peakValue << " expected=" << expected
                  << "\n";
        return false;
    }
    return true;
}

bool testPingPongAlternates() {
    AestraDelay delay;
    delay.initialize(48000.0, 512);
    delay.setParameter(AestraDelay::kSyncMode, 0.0f);
    delay.setParameter(AestraDelay::kTime, 0.0f); // 10ms minimum.
    delay.setParameter(AestraDelay::kFeedback, 0.85f);
    delay.setParameter(AestraDelay::kDamping, 0.0f);
    delay.setParameter(AestraDelay::kStereoShift, 0.5f);
    delay.setParameter(AestraDelay::kStereoMode, 1.0f);
    delay.setParameter(AestraDelay::kModDepth, 0.0f);
    delay.setParameter(AestraDelay::kMix, 1.0f);
    delay.setParameter(AestraDelay::kBypass, 0.0f);
    delay.activate();

    std::vector<float> inL(1800, 0.0f);
    std::vector<float> inR(1800, 0.0f);
    inL[0] = 1.0f;
    inR[0] = 1.0f;

    auto out = processStereo(delay, inL, inR);
    const float firstL = std::abs(out.left[480]);
    const float firstR = std::abs(out.right[480]);
    const float secondL = std::abs(out.left[960]);
    const float secondR = std::abs(out.right[960]);

    if (firstL < 0.70f || firstR < 0.10f || firstR > 0.20f || secondR < 0.25f || secondL < 0.05f || secondL > 0.20f) {
        std::cerr << "Ping-pong image did not alternate with bleed. first L/R=" << firstL << "/" << firstR
                  << " second L/R=" << secondL << "/" << secondR << "\n";
        return false;
    }
    return true;
}

bool testPingPongSustainedInputDoesNotAccumulateLeft() {
    AestraDelay delay;
    delay.initialize(48000.0, 512);
    delay.setParameter(AestraDelay::kSyncMode, 0.0f);
    delay.setParameter(AestraDelay::kTime, 0.0f);
    delay.setParameter(AestraDelay::kFeedback, 0.5f);
    delay.setParameter(AestraDelay::kDamping, 0.0f);
    delay.setParameter(AestraDelay::kStereoShift, 0.5f);
    delay.setParameter(AestraDelay::kStereoMode, 1.0f);
    delay.setParameter(AestraDelay::kModDepth, 0.0f);
    delay.setParameter(AestraDelay::kMix, 1.0f);
    delay.setParameter(AestraDelay::kBypass, 0.0f);
    delay.activate();

    std::vector<float> inL(480 * 10, 1.2f);
    std::vector<float> inR(480 * 10, 0.8f);

    auto out = processStereo(delay, inL, inR);

    float energyL = 0.0f;
    float energyR = 0.0f;
    for (size_t i = 480; i < out.left.size(); ++i) {
        energyL += std::abs(out.left[i]);
        energyR += std::abs(out.right[i]);
    }

    const float ratio = energyR > 1.0e-6f ? energyL / energyR : 999.0f;
    if (ratio < 0.8f || ratio > 1.25f) {
        std::cerr << "Sustained ping-pong accumulated channel imbalance. energy L/R=" << energyL << "/" << energyR
                  << " ratio=" << ratio << "\n";
        return false;
    }
    return true;
}

// Owner's pick, 22 Dec 2026: "even pairs". The first echo is on the left wherever the hit falls (it used to depend on a
// clock that ran on its own), the second on the right at the same level, and the next pair is quieter.
bool testPingPongPairsStartLeftWheneverTheHitFalls() {
    for (const size_t at : {size_t{0}, size_t{300}, size_t{500}, size_t{777}, size_t{1300}}) {
        AestraDelay delay;
        delay.initialize(48000.0, 512);
        delay.setParameter(AestraDelay::kTime, 0.0f); // 480 samples
        delay.setParameter(AestraDelay::kFeedback, 0.5f);
        delay.setParameter(AestraDelay::kDamping, 0.0f);
        delay.setParameter(AestraDelay::kStereoMode, 1.0f);
        delay.setParameter(AestraDelay::kMix, 1.0f);
        delay.activate();
        std::vector<float> in(4096, 0.0f);
        in[at] = 1.0f;
        const auto out = processStereo(delay, in, in);
        const float first = out.left[at + 480], second = out.right[at + 960], third = out.left[at + 1440];
        if (first < 0.7f || first < 3.0f * out.right[at + 480] || second < 3.0f * out.left[at + 960] ||
            std::abs(second - first) > 0.05f * first || std::abs(third / first - 0.475f * 0.475f) > 0.02f) {
            std::cerr << "Ping-pong hit at " << at << ": first " << first << ", second " << second << ", third " << third
                      << "\n";
            return false;
        }
    }
    return true;
}

bool testPingPongDoesNotCutHeldNotes() {
    AestraDelay delay;
    delay.initialize(48000.0, 512);
    delay.setParameter(AestraDelay::kTime, 0.1f);
    delay.setParameter(AestraDelay::kFeedback, 0.0f);
    delay.setParameter(AestraDelay::kStereoMode, 1.0f);
    delay.setParameter(AestraDelay::kMix, 1.0f);
    delay.activate();
    std::vector<float> in(48000 * 2);
    constexpr float step = 2.0f * 3.14159265358979323846f * 210.0f / 48000.0f;
    for (size_t i = 0; i < in.size(); ++i)
        in[i] = 0.5f * std::sin(static_cast<float>(i) * step);
    const auto out = processStereo(delay, in, in);
    float jump = 0.0f;
    for (size_t i = 24001; i < in.size(); ++i)
        jump = std::max({jump, std::abs(out.left[i] - out.left[i - 1]), std::abs(out.right[i] - out.right[i - 1])});
    if (jump > 0.5f * step * 1.2f) { // 1.2: the two sides overlap through the bleed
        std::cerr << "A held note jumps by " << jump << ", its own steepest step is " << 0.5f * step << "\n";
        return false;
    }
    return true;
}

bool testTailCoversTheFirstEcho() {
    for (const float pingPong : {0.0f, 1.0f}) {
        AestraDelay delay;
        delay.initialize(48000.0, 512);
        delay.setParameter(AestraDelay::kTime, 0.0f);
        delay.setParameter(AestraDelay::kFeedback, 0.0f);
        delay.setParameter(AestraDelay::kStereoMode, pingPong);
        delay.activate();
        const uint32_t needed = pingPong > 0.5f ? 960u : 480u;
        if (delay.getTailSamples() < needed) {
            std::cerr << "Tail " << delay.getTailSamples() << " ends before the echo at " << needed << "\n";
            return false;
        }
    }
    return true;
}

bool testHighFeedbackStaysFinite() {
    AestraDelay delay;
    delay.initialize(48000.0, 512);
    delay.setParameter(AestraDelay::kTime, 0.0f);
    delay.setParameter(AestraDelay::kFeedback, 1.0f);
    delay.setParameter(AestraDelay::kDamping, 0.0f);
    delay.setParameter(AestraDelay::kStereoShift, 0.5f);
    delay.setParameter(AestraDelay::kModDepth, 0.0f);
    delay.setParameter(AestraDelay::kMix, 1.0f);
    delay.setParameter(AestraDelay::kBypass, 0.0f);
    delay.activate();

    std::vector<float> inL(4096, 0.0f);
    std::vector<float> inR(4096, 0.0f);
    for (size_t i = 0; i < 64; ++i) {
        inL[i] = 3.0f;
        inR[i] = 3.0f;
    }

    auto out = processStereo(delay, inL, inR);
    for (float v : out.left) {
        if (!std::isfinite(v) || std::abs(v) > 64.00001f) {
            std::cerr << "Feedback finite guard failed. sample=" << v << "\n";
            return false;
        }
    }
    for (float v : out.right) {
        if (!std::isfinite(v) || std::abs(v) > 64.00001f) {
            std::cerr << "Feedback finite guard failed. sample=" << v << "\n";
            return false;
        }
    }
    return true;
}

bool testHotWetRepeatIsClean() {
    AestraDelay delay;
    delay.initialize(48000.0, 512);
    delay.setParameter(AestraDelay::kTime, 0.0f);
    delay.setParameter(AestraDelay::kFeedback, 0.0f);
    delay.setParameter(AestraDelay::kDamping, 0.0f);
    delay.setParameter(AestraDelay::kStereoShift, 0.5f);
    delay.setParameter(AestraDelay::kModDepth, 0.0f);
    delay.setParameter(AestraDelay::kMix, 1.0f);
    delay.setParameter(AestraDelay::kBypass, 0.0f);
    delay.activate();

    std::vector<float> inL(1024, 0.0f);
    std::vector<float> inR(1024, 0.0f);
    inL[0] = 2.25f;
    inR[0] = -2.25f;

    auto out = processStereo(delay, inL, inR);
    if (std::abs(out.left[480] - 2.25f) > 1.0e-6f || std::abs(out.right[480] + 2.25f) > 1.0e-6f) {
        std::cerr << "Hot wet repeat was altered. L=" << out.left[480] << " R=" << out.right[480] << "\n";
        return false;
    }
    return true;
}

bool testModulationMaxStaysFinite() {
    AestraDelay delay;
    delay.initialize(48000.0, 512);
    delay.setParameter(AestraDelay::kTime, 0.0f);
    delay.setParameter(AestraDelay::kFeedback, 0.8f);
    delay.setParameter(AestraDelay::kDamping, 0.1f);
    delay.setParameter(AestraDelay::kStereoShift, 1.0f);
    delay.setParameter(AestraDelay::kModDepth, 1.0f);
    delay.setParameter(AestraDelay::kModRate, 1.0f);
    delay.setParameter(AestraDelay::kMix, 1.0f);
    delay.setParameter(AestraDelay::kBypass, 0.0f);
    delay.activate();

    std::vector<float> inL(8192, 0.0f);
    std::vector<float> inR(8192, 0.0f);
    for (size_t i = 0; i < inL.size(); ++i) {
        inL[i] = std::sin(static_cast<float>(i) * 0.07f) * 0.8f;
        inR[i] = std::sin(static_cast<float>(i) * 0.05f) * 0.8f;
    }

    auto out = processStereo(delay, inL, inR);
    for (float v : out.left) {
        if (!std::isfinite(v)) {
            std::cerr << "Max modulation produced non-finite left sample.\n";
            return false;
        }
    }
    for (float v : out.right) {
        if (!std::isfinite(v)) {
            std::cerr << "Max modulation produced non-finite right sample.\n";
            return false;
        }
    }
    return true;
}

bool testDelayTimeChangesAreCrossfaded() {
    AestraDelay delay;
    delay.initialize(48000.0, 512);
    delay.setParameter(AestraDelay::kSyncMode, 0.0f);
    delay.setParameter(AestraDelay::kTime, 0.0f); // Start at 10ms.
    delay.setParameter(AestraDelay::kFeedback, 0.0f);
    delay.setParameter(AestraDelay::kDamping, 0.0f);
    delay.setParameter(AestraDelay::kStereoShift, 0.5f);
    delay.setParameter(AestraDelay::kModDepth, 0.0f);
    delay.setParameter(AestraDelay::kMix, 1.0f);
    delay.setParameter(AestraDelay::kBypass, 0.0f);
    delay.activate();

    constexpr size_t firstFrames = 30000;
    constexpr size_t secondFrames = 2048;
    constexpr float omega = 2.0f * 3.14159265358979323846f * 437.0f / 48000.0f;
    std::vector<float> firstL(firstFrames, 0.0f);
    std::vector<float> firstR(firstFrames, 0.0f);
    for (size_t i = 0; i < firstFrames; ++i) {
        firstL[i] = std::sin(omega * static_cast<float>(i));
        firstR[i] = firstL[i];
    }
    const auto before = processStereo(delay, firstL, firstR);

    delay.setParameter(AestraDelay::kSyncMode, 1.0f);
    delay.setParameter(AestraDelay::kNoteDivision, AestraDelay::noteDivisionParamFromIndex(AestraDelay::kDiv1_4));
    std::vector<float> secondL(secondFrames, 0.0f);
    std::vector<float> secondR(secondFrames, 0.0f);
    for (size_t i = 0; i < secondFrames; ++i) {
        secondL[i] = std::sin(omega * static_cast<float>(firstFrames + i));
        secondR[i] = secondL[i];
    }
    const auto after = processStereo(delay, secondL, secondR);

    float maxDelta = std::abs(after.left.front() - before.left.back());
    for (size_t i = 1; i < 1024; ++i)
        maxDelta = std::max(maxDelta, std::abs(after.left[i] - after.left[i - 1]));
    if (maxDelta > 0.12f) {
        std::cerr << "Delay-time change produced a discontinuity. max delta=" << maxDelta << "\n";
        return false;
    }
    return true;
}

bool testBypassAdvancesDelayState() {
    AestraDelay delay;
    delay.initialize(48000.0, 512);
    delay.setParameter(AestraDelay::kTime, 0.0f);
    delay.setParameter(AestraDelay::kFeedback, 0.0f);
    delay.setParameter(AestraDelay::kStereoShift, 0.5f);
    delay.setParameter(AestraDelay::kModDepth, 0.0f);
    delay.setParameter(AestraDelay::kMix, 1.0f);
    delay.activate();

    std::vector<float> impulseL(100, 0.0f);
    std::vector<float> impulseR(100, 0.0f);
    impulseL[0] = 1.0f;
    impulseR[0] = 1.0f;
    processStereo(delay, impulseL, impulseR);

    delay.setParameter(AestraDelay::kBypass, 1.0f);
    std::vector<float> bypassL(600, 0.0f);
    std::vector<float> bypassR(600, 0.0f);
    const auto bypassed = processStereo(delay, bypassL, bypassR);
    if (*std::max_element(bypassed.left.begin(), bypassed.left.end()) != 0.0f) {
        std::cerr << "Bypass did not remain sample-transparent.\n";
        return false;
    }

    delay.setParameter(AestraDelay::kBypass, 0.0f);
    std::vector<float> resumedL(600, 0.0f);
    std::vector<float> resumedR(600, 0.0f);
    const auto resumed = processStereo(delay, resumedL, resumedR);
    float peak = 0.0f;
    for (float sample : resumed.left)
        peak = std::max(peak, std::abs(sample));
    if (peak > 1.0e-6f) {
        std::cerr << "A frozen pre-bypass repeat resurfaced after resume. peak=" << peak << "\n";
        return false;
    }
    return true;
}

bool testNonFiniteControlAndStateAreRejected() {
    AestraDelay delay;
    delay.initialize(48000.0, 512);
    delay.setParameter(AestraDelay::kFeedback, 0.42f);
    delay.setParameter(AestraDelay::kFeedback, std::nanf(""));
    if (std::abs(delay.getParameter(AestraDelay::kFeedback) - 0.42f) > 1.0e-6f) {
        std::cerr << "Non-finite parameter input changed the live value.\n";
        return false;
    }

    auto state = delay.saveState();
    const float nanValue = std::nanf("");
    // Find the entry by its id. The old `8 + 4 * id` offset was correct for v1's
    // positional layout and, under the keyed v2 layout, silently lands on an
    // entry's ID field instead of its value -- the reader then drops the
    // out-of-range id, the load succeeds, and this test reports a failure for a
    // load that was never poisoned. A test that cannot fail is worse than no
    // test, so the id lookup is the point, not the tidiness.
    if (!AestraTestBlob::setValueForId(state, AestraDelay::kFeedback, nanValue)) {
        std::cerr << "Delay blob has no entry for kFeedback; the NaN case cannot be exercised.\n";
        return false;
    }
    delay.setParameter(AestraDelay::kTime, 0.73f);
    if (delay.loadState(state)) {
        std::cerr << "Delay accepted a state containing NaN.\n";
        return false;
    }
    if (std::abs(delay.getParameter(AestraDelay::kTime) - 0.73f) > 1.0e-6f) {
        std::cerr << "Rejected state partially mutated parameters.\n";
        return false;
    }
    return true;
}

bool testNonFiniteAudioIsContained() {
    AestraDelay delay;
    delay.initialize(48000.0, 512);
    delay.setParameter(AestraDelay::kTime, 0.0f);
    delay.setParameter(AestraDelay::kFeedback, 1.0f);
    delay.setParameter(AestraDelay::kMix, 1.0f);
    delay.activate();

    std::vector<float> inL(1024, 0.0f);
    std::vector<float> inR(1024, 0.0f);
    inL[0] = std::nanf("");
    inR[1] = std::numeric_limits<float>::infinity();
    const auto out = processStereo(delay, inL, inR);
    for (size_t i = 0; i < out.left.size(); ++i) {
        if (!std::isfinite(out.left[i]) || !std::isfinite(out.right[i])) {
            std::cerr << "Non-finite audio escaped containment at sample " << i << ".\n";
            return false;
        }
    }
    return true;
}

// Owner, 2026-12-22: "moving time shifts the whole thing that I'm trying to delay instead of creating a copy". A new Delay
// started at 100% Mix, which is the echo without the sound. A fresh one must leave the sound where it is, loudest.
bool testAFreshDelayAddsACopy() {
    AestraDelay delay;
    delay.initialize(48000.0, 512);
    delay.setParameter(AestraDelay::kTime, 0.05f); // ~110 ms
    delay.activate();
    std::vector<float> in(24000, 0.0f);
    in[0] = 1.0f;
    const auto out = processStereo(delay, in, in);
    const float sound = std::abs(out.left[0]);
    const float echo = std::abs(out.left[peakIndexInRange(out.left, 1000, 24000)]);
    if (sound < 0.5f || echo < 0.1f || echo >= sound) {
        std::cerr << "A fresh Delay should keep the sound and add a quieter copy. sound=" << sound << " echo=" << echo << "\n";
        return false;
    }
    return true;
}

bool testDryPathIsNotSaturatedAtZeroMix() {
    AestraDelay delay;
    delay.initialize(48000.0, 512);
    delay.setParameter(AestraDelay::kMix, 0.0f);
    delay.setParameter(AestraDelay::kFeedback, 1.0f);
    delay.setParameter(AestraDelay::kBypass, 0.0f);
    delay.activate();

    std::vector<float> inL(512, 2.25f);
    std::vector<float> inR(512, -2.25f);
    auto out = processStereo(delay, inL, inR);
    if (std::abs(out.left.back() - 2.25f) > 1.0e-6f || std::abs(out.right.back() + 2.25f) > 1.0e-6f) {
        std::cerr << "Dry path was altered at zero mix. L=" << out.left.back() << " R=" << out.right.back() << "\n";
        return false;
    }
    return true;
}

bool testOutputTrimAppliesAtZeroMix() {
    AestraDelay delay;
    delay.initialize(48000.0, 512);
    delay.setParameter(AestraDelay::kMix, 0.0f);
    delay.setParameter(AestraDelay::kOutputTrim, 1.0f);
    delay.setParameter(AestraDelay::kBypass, 0.0f);
    delay.activate();

    std::vector<float> inL(64, 0.25f);
    std::vector<float> inR(64, -0.25f);
    auto out = processStereo(delay, inL, inR);
    const float expected = 0.25f * std::pow(10.0f, 12.0f / 20.0f);
    if (std::abs(out.left.back() - expected) > 1.0e-5f || std::abs(out.right.back() + expected) > 1.0e-5f) {
        std::cerr << "Output trim did not apply at zero mix. L=" << out.left.back() << " R=" << out.right.back()
                  << " expected=" << expected << "\n";
        return false;
    }
    return true;
}

bool testFeedbackHighpassReducesLowFrequencyRepeats() {
    auto renderEnergy = [](float lowCut) {
        AestraDelay delay;
        delay.initialize(48000.0, 512);
        delay.setParameter(AestraDelay::kTime, 0.0f);
        delay.setParameter(AestraDelay::kFeedback, 0.85f);
        delay.setParameter(AestraDelay::kDamping, 0.0f);
        delay.setParameter(AestraDelay::kStereoShift, 0.5f);
        delay.setParameter(AestraDelay::kModDepth, 0.0f);
        delay.setParameter(AestraDelay::kMix, 1.0f);
        delay.setParameter(AestraDelay::kFeedbackHighpass, lowCut);
        delay.setParameter(AestraDelay::kOutputTrim, 0.5f);
        delay.setParameter(AestraDelay::kBypass, 0.0f);
        delay.activate();

        std::vector<float> inL(4800, 0.0f);
        std::vector<float> inR(4800, 0.0f);
        for (size_t i = 0; i < 480; ++i) {
            inL[i] = 1.0f;
            inR[i] = 1.0f;
        }

        auto out = processStereo(delay, inL, inR);
        float energy = 0.0f;
        for (size_t i = 1440; i < out.left.size(); ++i) {
            energy += std::abs(out.left[i]) + std::abs(out.right[i]);
        }
        return energy;
    };

    const float lowCutMin = renderEnergy(0.0f);
    const float lowCutMax = renderEnergy(1.0f);
    if (!(lowCutMax < lowCutMin * 0.45f)) {
        std::cerr << "Feedback high-pass did not reduce low-frequency repeat energy. min/max=" << lowCutMin << "/"
                  << lowCutMax << "\n";
        return false;
    }
    return true;
}

// Inverted under the pre-user format reset (FD-24). This used to assert that a
// V2 blob loads and that parameters added since V2 arrive at their defaults.
// That migration path is deleted by decision, so the contract is now the
// opposite: a pre-reset blob is REJECTED rather than half-read. Half-reading is
// the failure worth guarding -- it silently loads a short parameter array and
// leaves the rest at defaults with no error, which is indistinguishable from a
// successful load.
bool testPreResetStateIsRejected() {
    struct LegacyStateBlobV2 {
        uint32_t magic;
        uint32_t version;
        float params[11];
    } blob{};

    // The magic value is the plugin's own, taken literally: the constant was
    // deleted with the reader that used it, and a test for a removed format
    // should not depend on a symbol the production code no longer carries.
    blob.magic = 0x444C5902; // 'DLY' v2
    blob.version = 2;
    blob.params[AestraDelay::kTime] = 0.2f;
    blob.params[AestraDelay::kFeedback] = 0.4f;
    blob.params[AestraDelay::kMix] = 0.7f;

    std::vector<uint8_t> state(sizeof(blob));
    std::memcpy(state.data(), &blob, sizeof(blob));

    AestraDelay delay;
    delay.initialize(48000.0, 512);
    if (delay.loadState(state)) {
        std::cerr << "A pre-reset V2 blob was accepted. Under FD-24 it must be rejected, not half-read.\n";
        return false;
    }
    // And the rejected load must leave the plugin at its declared defaults, not
    // carrying the values that were in the rejected blob.
    if (std::abs(delay.getParameter(AestraDelay::kTime) - 0.25f) > 1.0e-6f ||
        std::abs(delay.getParameter(AestraDelay::kMix) - 0.3f) > 1.0e-6f) {
        std::cerr << "A rejected blob still mutated parameters. time="
                  << delay.getParameter(AestraDelay::kTime) << " mix=" << delay.getParameter(AestraDelay::kMix)
                  << "\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    std::cout << "AestraDelay Upgrade Tests\n";
    if (!testAFreshDelayAddsACopy())
        return 1;
    if (!testSyncedEighthAt120Bpm())
        return 1;
    if (!testPingPongAlternates())
        return 1;
    if (!testPingPongSustainedInputDoesNotAccumulateLeft())
        return 1;
    if (!testPingPongPairsStartLeftWheneverTheHitFalls())
        return 1;
    if (!testPingPongDoesNotCutHeldNotes())
        return 1;
    if (!testTailCoversTheFirstEcho())
        return 1;
    if (!testHighFeedbackStaysFinite())
        return 1;
    if (!testHotWetRepeatIsClean())
        return 1;
    if (!testModulationMaxStaysFinite())
        return 1;
    if (!testDelayTimeChangesAreCrossfaded())
        return 1;
    if (!testBypassAdvancesDelayState())
        return 1;
    if (!testNonFiniteControlAndStateAreRejected())
        return 1;
    if (!testNonFiniteAudioIsContained())
        return 1;
    if (!testDryPathIsNotSaturatedAtZeroMix())
        return 1;
    if (!testOutputTrimAppliesAtZeroMix())
        return 1;
    if (!testFeedbackHighpassReducesLowFrequencyRepeats())
        return 1;
    if (!testPreResetStateIsRejected())
        return 1;
    std::cout << "All AestraDelay upgrade tests passed.\n";
    return 0;
}
