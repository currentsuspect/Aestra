// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// AestraDrift — real-time pitch shifter. With Grain, Texture and Spread at zero it moves every tone by itself
// (SpectralPitch); any of the three brings in the granular taps.

#pragma once

#include "DSP/SpectralPitch.h"
#include "Plugin/InternalPluginBase.h"
#include "RealtimeThreadGuard.h"
#include "Plugin/PluginHost.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {
namespace Plugins {

class AestraDrift : public InternalPluginBase {
public:
    enum Param : uint32_t {
        kPitch = 0, // -12 to +12 semitones
        kGrain,     // 0% to 100% — grain/overlap size
        kMix,       // 0% to 100%
        kBypass,
        kFine,       // -100 to +100 cents
        kSpread,     // stereo grain-phase spread
        kMotion,     // optional pitch-motion depth
        kMotionRate, // 0.05Hz to 2Hz
        kOutput,     // -12dB to +12dB
        kTexture,    // broad overlap character; 0=pure, 1=textured
        kParamCount
    };

    AestraDrift() = default;

    bool initialize(double sampleRate, uint32_t maxBlockSize) override {
        (void)maxBlockSize;
        m_sampleRate = std::max(1.0, sampleRate);
        pictureFeed()->setSampleRate(m_sampleRate);
        seedDefaultsOnce();
        const uint32_t maxGrainSamples =
            std::max(8u, static_cast<uint32_t>(std::ceil(kMaxGrainMilliseconds * 0.001 * m_sampleRate)));
        // One delay for every setting: the host lines tracks up by a single number.
        m_spectral.prepare(m_sampleRate);
        m_latencySamples = std::max(m_spectral.latency(), maxGrainSamples / 2u + 4u);
        const uint32_t requiredSamples = m_latencySamples + maxGrainSamples + 8u;
        uint32_t bufferSize = 1u;
        while (bufferSize < requiredSamples)
            bufferSize <<= 1u;
        m_bufferMask = static_cast<int>(bufferSize - 1u);
        m_buffer.assign(bufferSize, 0.0f);
        m_bufferR.assign(bufferSize, 0.0f);
        resetRuntimeState();
        return true;
    }

    void shutdown() override {}

    void activate() override {
        m_active.store(true, std::memory_order_relaxed);
        std::fill(m_buffer.begin(), m_buffer.end(), 0.0f);
        std::fill(m_bufferR.begin(), m_bufferR.end(), 0.0f);
        resetRuntimeState();
    }

    void deactivate() override { m_active.store(false, std::memory_order_relaxed); }
    bool isActive() const override { return m_active.load(std::memory_order_relaxed); }

    // Bypass has to delay by the same amount getLatencySamples() reports.
    // EffectChain::getTotalLatency() counts this plugin's latency whenever the
    // slot is not host-bypassed, and it cannot see the plugin's own Bypass
    // knob — so a straight copy here would place Drift m_latencySamples early
    // against everything downstream in a delay-compensated chain. Routing
    // through the grain ring keeps the reported latency constant instead of
    // changing it with the knob, and keeps advancing so un-bypassing is
    // seamless.
    void bypassThroughGrainDelay(const float* const* inputs, float** outputs,
                                 uint32_t numInputChannels, uint32_t numOutputChannels,
                                 uint32_t numFrames) {
        if (m_buffer.empty() || m_bufferR.empty() || m_latencySamples == 0) {
            for (uint32_t ch = 0; ch < numOutputChannels; ++ch) {
                if (outputs[ch] && ch < numInputChannels && inputs[ch])
                    std::memcpy(outputs[ch], inputs[ch], numFrames * sizeof(float));
                else if (outputs[ch])
                    std::memset(outputs[ch], 0, numFrames * sizeof(float));
            }
            return;
        }

        // Output side and input side are decided separately: a mono-in /
        // stereo-out layout still has to fill outputs[1], and the wet path
        // duplicates the left input into the right, so the bypass does too.
        const bool stereoOut = numOutputChannels >= 2;
        const bool hasRightInput = numInputChannels >= 2 && inputs[1] != nullptr;
        const int mask = m_bufferMask;
        const int latency = static_cast<int>(m_latencySamples);
        int writePos = m_writePos;

        for (uint32_t i = 0; i < numFrames; ++i) {
            const float inL = (numInputChannels >= 1 && inputs[0]) ? inputs[0][i] : 0.0f;
            const float inR = hasRightInput ? inputs[1][i] : inL;
            m_buffer[writePos] = inL;
            m_bufferR[writePos] = inR;
            // Kept non-negative before the mask: bufferSize always exceeds
            // m_latencySamples, so adding the ring length first is a plain
            // modular read rather than a mask over a negative int.
            const int readPos = (writePos + mask + 1 - latency) & mask;
            if (outputs[0])
                outputs[0][i] = m_buffer[readPos];
            if (stereoOut && outputs[1])
                outputs[1][i] = m_bufferR[readPos];
            writePos = (writePos + 1) & mask;
        }
        m_writePos = writePos;
        // Switched back on, it fades out of this and gives the pure shift a fresh run-up.
        m_runUp = 0;
        m_restSamples = 0;
        m_grainLevel = m_dryLevel = 1.0f;

        for (uint32_t ch = 2; ch < numOutputChannels; ++ch) {
            if (outputs[ch])
                std::memset(outputs[ch], 0, numFrames * sizeof(float));
        }
    }

    void process(const float* const* inputs, float** outputs, uint32_t numInputChannels,
                 uint32_t numOutputChannels, uint32_t numFrames, const MidiBuffer* midiInput = nullptr,
                 MidiBuffer* midiOutput = nullptr) AESTRA_RT_NONBLOCKING override {
        (void)midiInput;
        (void)midiOutput;

        if (!m_active.load(std::memory_order_relaxed) || isBypassed()) {
            bypassThroughGrainDelay(inputs, outputs, numInputChannels, numOutputChannels, numFrames);
            return;
        }

        const uint32_t channels = std::min<uint32_t>(2, numOutputChannels);
        const bool stereo = channels >= 2 && numInputChannels >= 2;
        if (m_buffer.empty() || m_bufferR.empty()) {
            for (uint32_t ch = 0; ch < numOutputChannels; ++ch) {
                if (outputs[ch])
                    std::memset(outputs[ch], 0, numFrames * sizeof(float));
            }
            return;
        }
        int writePos = m_writePos;
        std::array<float, kTapCount> tapPhase = m_tapPhase;
        float motionPhase = m_motionPhase;
        const int bufferMask = m_bufferMask;
        const float latencySamples = static_cast<float>(m_latencySamples);

        const float twoPi = 2.0f * kPi;

        // Per-sample one-pole smoothing for the automatable params (Pitch, Mix),
        // so automation or fast knob moves glide instead of zippering. Coeff is
        // computed once per block; ~8 ms time constant.
        const float smoothCoeff = 1.0f - std::exp(-1.0f / (static_cast<float>(m_sampleRate) * 0.008f));
        // Once the smoother is within this of its target, snap exactly onto it.
        // A one-pole only asymptotes, so without this the residual decays into
        // denormal floats — a CPU penalty on the audio thread. 1e-6 is far below
        // the audible resolution of these normalized (0..1) params.
        constexpr float kSmoothSnapEps = 2.0e-5f; // above the step where a float near 0.5 stops moving
        const float pitchTarget = paramValue(kPitch);
        const float grainTarget = paramValue(kGrain);
        const float mixTarget = paramValue(kMix);
        const float fineTarget = paramValue(kFine);
        const float spreadTarget = paramValue(kSpread);
        const float motionTarget = paramValue(kMotion);
        const float motionRateTarget = paramValue(kMotionRate);
        const float outputTarget = paramValue(kOutput);
        const float textureTarget = paramValue(kTexture);
        float pitchSmoothed = m_pitchSmoothed;
        float grainSmoothed = m_grainSmoothed;
        float mixSmoothed = m_mixSmoothed;
        float fineSmoothed = m_fineSmoothed;
        float spreadSmoothed = m_spreadSmoothed;
        float motionSmoothed = m_motionSmoothed;
        float motionRateSmoothed = m_motionRateSmoothed;
        float outputSmoothed = m_outputSmoothed;
        float textureSmoothed = m_textureSmoothed;

        const bool wantsGrain = grainTarget > 0.001f || textureTarget > 0.001f || spreadTarget > 0.001f;
        const float fadeStep = 1.0f / (0.020f * static_cast<float>(m_sampleRate));
        const uint32_t late = m_latencySamples;

        for (uint32_t i = 0; i < numFrames; ++i) {
            const float inL = (numInputChannels > 0 && inputs[0]) ? inputs[0][i] : 0.0f;
            const float inR = stereo ? ((numInputChannels > 1 && inputs[1]) ? inputs[1][i] : inL) : inL;

            m_buffer[writePos] = inL;
            m_bufferR[writePos] = inR;

            pitchSmoothed += smoothCoeff * (pitchTarget - pitchSmoothed);
            if (std::fabs(pitchTarget - pitchSmoothed) < kSmoothSnapEps)
                pitchSmoothed = pitchTarget;
            grainSmoothed += smoothCoeff * (grainTarget - grainSmoothed);
            if (std::fabs(grainTarget - grainSmoothed) < kSmoothSnapEps)
                grainSmoothed = grainTarget;
            mixSmoothed += smoothCoeff * (mixTarget - mixSmoothed);
            if (std::fabs(mixTarget - mixSmoothed) < kSmoothSnapEps)
                mixSmoothed = mixTarget;
            fineSmoothed += smoothCoeff * (fineTarget - fineSmoothed);
            if (std::fabs(fineTarget - fineSmoothed) < kSmoothSnapEps)
                fineSmoothed = fineTarget;
            spreadSmoothed += smoothCoeff * (spreadTarget - spreadSmoothed);
            if (std::fabs(spreadTarget - spreadSmoothed) < kSmoothSnapEps)
                spreadSmoothed = spreadTarget;
            motionSmoothed += smoothCoeff * (motionTarget - motionSmoothed);
            if (std::fabs(motionTarget - motionSmoothed) < kSmoothSnapEps)
                motionSmoothed = motionTarget;
            motionRateSmoothed += smoothCoeff * (motionRateTarget - motionRateSmoothed);
            if (std::fabs(motionRateTarget - motionRateSmoothed) < kSmoothSnapEps)
                motionRateSmoothed = motionRateTarget;
            outputSmoothed += smoothCoeff * (outputTarget - outputSmoothed);
            if (std::fabs(outputTarget - outputSmoothed) < kSmoothSnapEps)
                outputSmoothed = outputTarget;
            textureSmoothed += smoothCoeff * (textureTarget - textureSmoothed);
            if (std::fabs(textureTarget - textureSmoothed) < kSmoothSnapEps)
                textureSmoothed = textureTarget;

            const float grainSamples =
                std::max(8.0f, grainMsFromNorm(grainSmoothed) * 0.001f * static_cast<float>(m_sampleRate));
            const float baseDelay = latencySamples + grainSamples * 0.5f;

            const float pitchNorm = pitchSmoothed;
            const float coarseSemitones = -12.0f + pitchNorm * 24.0f;
            const float fineSemitones = fineSmoothed * 2.0f - 1.0f;
            const float motionDepthSemitones = motionSmoothed * motionSmoothed * 0.25f;
            const float motionRateHz = 0.05f * std::pow(40.0f, motionRateSmoothed);
            motionPhase += motionRateHz / static_cast<float>(m_sampleRate);
            if (motionPhase >= 1.0f)
                motionPhase -= 1.0f;
            const float pitchSemitones =
                coarseSemitones + fineSemitones + std::sin(twoPi * motionPhase) * motionDepthSemitones;
            const float pitchRatio = std::pow(2.0f, pitchSemitones / 12.0f);
            const float delta = pitchRatio - 1.0f;
            const bool atZero = pitchSemitones == 0.0f && motionDepthSemitones == 0.0f;

            // The pure shift needs a run-up as long as its delay before it can be heard.
            if (!wantsGrain || m_grainLevel < 1.0f)
                m_runUp = std::min(m_runUp + 1u, late);
            else
                m_runUp = 0;
            const bool grainWanted = wantsGrain || m_runUp < late;
            m_grainLevel = std::clamp(m_grainLevel + (grainWanted ? fadeStep : -fadeStep), 0.0f, 1.0f);
            float pureL = 0.0f, pureR = 0.0f;
            if (m_runUp > 0) {
                if (m_runUp == 1)
                    m_spectral.reset();
                m_spectral.process(inL, inR, atZero ? 1.0 : static_cast<double>(pitchRatio), pureL, pureR);
            }

            float grainL = 0.0f, grainR = 0.0f;
            if (m_grainLevel > 0.0f) {
                // Complementary Hann taps crossfade at their zero-energy wrap points.
                // The normalized grain phase makes this behavior sample-rate independent.
                // When one normalized tap wraps, its window is ~0
                // and the other tap dominates. No audible discontinuity.
                float winSumL = 0.0f;
                float winSumR = 0.0f;
                const float stereoPhaseOffset = spreadSmoothed * 0.0625f;
                for (size_t t = 0; t < kTapCount; ++t) {
                    float phaseNormL = tapPhase[t] - stereoPhaseOffset;
                    float phaseNormR = tapPhase[t] + stereoPhaseOffset;
                    if (phaseNormL < 0.0f)
                        phaseNormL += 1.0f;
                    if (phaseNormR >= 1.0f)
                        phaseNormR -= 1.0f;
                    // Texture OFF raises the Hann window to the sixth power, narrowing
                    // the overlap region where phase interference causes cyclic color.
                    // Texture blends toward the broader Hann overlap for users who want
                    // that motion as an intentional character control.
                    const float baseWinL = 0.5f * (1.0f - std::cos(twoPi * phaseNormL));
                    const float baseWinR = 0.5f * (1.0f - std::cos(twoPi * phaseNormR));
                    const float baseSquaredL = baseWinL * baseWinL;
                    const float baseSquaredR = baseWinR * baseWinR;
                    const float pureWinL = baseSquaredL * baseSquaredL * baseSquaredL;
                    const float pureWinR = baseSquaredR * baseSquaredR * baseSquaredR;
                    const float winL = pureWinL + textureSmoothed * (baseWinL - pureWinL);
                    const float winR = pureWinR + textureSmoothed * (baseWinR - pureWinR);
                    winSumL += winL;
                    winSumR += winR;

                    const float readPosL = static_cast<float>(writePos) - baseDelay + phaseNormL * grainSamples;
                    const float readPosR = static_cast<float>(writePos) - baseDelay + phaseNormR * grainSamples;
                    grainL += readBuffer(m_buffer, readPosL, bufferMask) * winL;
                    grainR += readBuffer(m_bufferR, readPosR, bufferMask) * winR;
                }
                grainL /= std::max(winSumL, 0.001f);
                grainR /= std::max(winSumR, 0.001f);

            }
            for (size_t t = 0; t < kTapCount; ++t) {
                tapPhase[t] += delta / grainSamples;
                // Wrap: when one tap wraps, its Hann window is near 0
                if (tapPhase[t] >= 1.0f)
                    tapPhase[t] -= 1.0f;
                if (tapPhase[t] < 0.0f)
                    tapPhase[t] += 1.0f;
            }

            const auto dryPos = static_cast<size_t>((writePos - static_cast<int>(late)) & bufferMask);
            const float dryL = m_buffer[dryPos];
            const float dryR = m_bufferR[dryPos];

            // At rest at zero the sound is the one that came in, faded to once every moved frame has been heard.
            m_restSamples = atZero ? std::min(m_restSamples + 1u, 2u * late) : 0u;
            const bool rested = m_restSamples >= (m_grainLevel > 0.0f ? 1u : 2u * late);
            m_dryLevel = std::clamp(m_dryLevel + (rested ? fadeStep : -fadeStep), 0.0f, 1.0f);
            if (m_dryLevel == 1.0f && m_restSamples == 2u * late)
                m_spectral.settle();
            const auto rounded = [](float x) { return x * x * (3.0f - 2.0f * x); };
            const float grainShare = rounded(m_grainLevel), dryShare = rounded(m_dryLevel);
            float outL = pureL + grainShare * (grainL - pureL);
            float outR = pureR + grainShare * (grainR - pureR);
            outL += dryShare * (dryL - outL);
            outR += dryShare * (dryR - outR);

            writePos = (writePos + 1) & bufferMask;

            const float mix = mixSmoothed;
            const float wet = mix;
            const float dry = 1.0f - wet;
            const float outputGain = std::pow(10.0f, (outputSmoothed * 24.0f - 12.0f) / 20.0f);

            if (numOutputChannels > 0 && outputs[0])
                outputs[0][i] = sanitizeOutput((dryL * dry + outL * wet) * outputGain);
            if (numOutputChannels > 1 && outputs[1])
                outputs[1][i] = sanitizeOutput((dryR * dry + outR * wet) * outputGain);
            for (uint32_t ch = 2; ch < numOutputChannels; ++ch) {
                if (outputs[ch])
                    outputs[ch][i] = 0.0f;
            }
        }

        m_writePos = writePos;
        m_tapPhase = tapPhase;
        m_motionPhase = motionPhase;
        m_shownMotionPhase.store(motionPhase, std::memory_order_relaxed);
        m_pitchSmoothed = pitchSmoothed;
        m_grainSmoothed = grainSmoothed;
        m_mixSmoothed = mixSmoothed;
        m_fineSmoothed = fineSmoothed;
        m_spreadSmoothed = spreadSmoothed;
        m_motionSmoothed = motionSmoothed;
        m_motionRateSmoothed = motionRateSmoothed;
        m_outputSmoothed = outputSmoothed;
        m_textureSmoothed = textureSmoothed;
    }

    // Declarative parameter table: the whole plugin-side surface now. The rows are
    // the table this plugin already shipped in getParameters(), unchanged, so
    // this is a type rename rather than a behavioural change.
    inline static constexpr ParamSpec kSpecs[] = {
        {kPitch, "Pitch", "PIT", "st", 0.5f, 0.0f, 1.0f, true},
        {kGrain, "Grain", "GRN", "ms", 0.0f, 0.0f, 1.0f, true},
        {kMix, "Mix", "MIX", "%", 1.0f, 0.0f, 1.0f, true},
        {kBypass, "Bypass", "BYP", "", 0.0f, 0.0f, 1.0f, true, true, false, 1},
        {kFine, "Fine Tune", "FINE", "ct", 0.5f, 0.0f, 1.0f, true},
        {kSpread, "Stereo Spread", "SPRD", "%", 0.0f, 0.0f, 1.0f, true},
        {kMotion, "Motion", "MOT", "ct", 0.0f, 0.0f, 1.0f, true},
        {kMotionRate, "Motion Rate", "RATE", "Hz", 0.35f, 0.0f, 1.0f, true},
        {kOutput, "Output", "OUT", "dB", 0.5f, 0.0f, 1.0f, true},
        {kTexture, "Texture", "TEX", "%", 0.0f, 0.0f, 1.0f, true},
    };

    const ParamSpec* paramSpecs() const override { return kSpecs; }
    uint32_t paramSpecCount() const override { return kParamCount; }
    AESTRA_VALIDATE_PARAM_SPECS(kSpecs, kParamCount);
    uint32_t stateMagic() const override { return kStateMagic; }

    std::string getParameterDisplay(uint32_t id) const override {
        if (id >= kParamCount)
            return "";
        const float v = getParameter(id);
        switch (id) {
        case kPitch: {
            const float st = -12.0f + v * 24.0f;
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%+.1f st", st);
            return buf;
        }
        case kGrain: {
            if (v <= 0.001f)
                return "PURE";
            const float ms = grainMsFromNorm(v);
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.0f ms", ms);
            return buf;
        }
        case kMix:
            return std::to_string(static_cast<int>(std::round(v * 100.0f))) + "%";
        case kBypass:
            return v > 0.5f ? "ON" : "OFF";
        case kFine: {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%+.0f ct", v * 200.0f - 100.0f);
            return buf;
        }
        case kSpread:
            return std::to_string(static_cast<int>(std::round(v * 100.0f))) + "%";
        case kMotion: {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.0f ct", v * v * 25.0f);
            return buf;
        }
        case kMotionRate: {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.2f Hz", 0.05f * std::pow(40.0f, v));
            return buf;
        }
        case kOutput: {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%+.1f dB", v * 24.0f - 12.0f);
            return buf;
        }
        case kTexture:
            return v <= 0.001f ? "OFF" : std::to_string(static_cast<int>(std::round(v * 100.0f))) + "%";
        default:
            return "";
        }
    }

// Canonical base format, version 1. This plugin previously wrote version 3 and
    // carried readers for v1, v2 and v3, including a v1 quirk that forced kGrain
    // to zero because "V1 stored this value but never applied it to DSP". Those
    // are deleted by decision, not omission -- see FD-24 and the format-reset
    // note in this PR. A pre-reset Drift blob is now rejected, not half-read.

    // Kept as overrides: the base's editor stubs report hasEditor() == false and
    // size {0,0}, and this plugin has a real editor at 720x440.
    bool hasEditor() const override { return true; }
    bool openEditor(void*) override { return false; }
    void closeEditor() override {}
    bool isEditorOpen() const override { return false; }
    std::pair<int, int> getEditorSize() const override { return {720, 440}; }
    bool resizeEditor(int, int) override { return false; }

    const PluginInfo& getInfo() const override { return m_info; }
    /// Where the Motion wave is in its cycle now, 0..1, for the editor's picture.
    float getMotionPhase() const { return m_shownMotionPhase.load(std::memory_order_relaxed); }
    uint32_t getLatencySamples() const override { return m_latencySamples; }
    uint32_t getTailSamples() const override { return m_latencySamples * 2u; }
    WatchdogStats getWatchdogStats() const override { return {}; }
    void resetWatchdog() override {}
    bool isBypassedByWatchdog() const override { return false; }
    bool isCrashed() const override { return false; }

    void setInfo(const PluginInfo& info) { m_info = info; }

    // Public because stateMagic() is the base's contract for it, and the blob
    // test asserts against it: a magic that cannot be read from outside is a
    // magic nothing can verify.
    static constexpr uint32_t kStateMagic = 0x44524654;

private:
    static constexpr size_t kTapCount = 2;
    static constexpr float kPi = 3.14159265358979323846f;
    static constexpr float kMaxGrainMilliseconds = 40.0f;

    static float grainMsFromNorm(float norm) { return kMaxGrainMilliseconds - norm * 35.0f; }

    static float sanitizeOutput(float value) { return std::isfinite(value) ? value : 0.0f; }

    // Cubic Hermite interpolation
    static float readBuffer(const std::vector<float>& buf, float readPos, int bufferMask) {
        const int i1 = static_cast<int>(std::floor(readPos)) & bufferMask;
        const int i0 = (i1 - 1) & bufferMask;
        const int i2 = (i1 + 1) & bufferMask;
        const int i3 = (i2 + 1) & bufferMask;
        const float frac = readPos - std::floor(readPos);
        const float y0 = buf[static_cast<size_t>(i0)];
        const float y1 = buf[static_cast<size_t>(i1)];
        const float y2 = buf[static_cast<size_t>(i2)];
        const float y3 = buf[static_cast<size_t>(i3)];
        const float a = -0.5f * y0 + 1.5f * y1 - 1.5f * y2 + 0.5f * y3;
        const float b = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c = -0.5f * y0 + 0.5f * y2;
        return ((a * frac + b) * frac + c) * frac + y1;
    }

    void resetRuntimeState() {
        m_writePos = 0;
        for (size_t i = 0; i < kTapCount; ++i)
            m_tapPhase[i] = static_cast<float>(i) / static_cast<float>(kTapCount);
        m_motionPhase = 0.0f;
        m_spectral.reset();
        const bool grains = paramValue(kGrain) > 0.001f || paramValue(kTexture) > 0.001f || paramValue(kSpread) > 0.001f;
        const bool atZero = paramValue(kPitch) == 0.5f && paramValue(kFine) == 0.5f && paramValue(kMotion) == 0.0f;
        m_grainLevel = grains ? 1.0f : 0.0f;
        m_runUp = grains ? 0u : m_latencySamples;
        m_dryLevel = atZero ? 1.0f : 0.0f;
        m_restSamples = atZero ? 2u * m_latencySamples : 0u;
        // Snap smoothers to the current targets so load/activate doesn't glide.
        m_pitchSmoothed = paramValue(kPitch);
        m_grainSmoothed = paramValue(kGrain);
        m_mixSmoothed = paramValue(kMix);
        m_fineSmoothed = paramValue(kFine);
        m_spreadSmoothed = paramValue(kSpread);
        m_motionSmoothed = paramValue(kMotion);
        m_motionRateSmoothed = paramValue(kMotionRate);
        m_outputSmoothed = paramValue(kOutput);
        m_textureSmoothed = paramValue(kTexture);
    }

    PluginInfo m_info;
    double m_sampleRate = 48000.0;
    std::atomic<bool> m_active{false};

    std::vector<float> m_buffer;
    std::vector<float> m_bufferR;
    int m_bufferMask = 0;
    uint32_t m_latencySamples = 0;
    int m_writePos = 0;
    std::array<float, kTapCount> m_tapPhase{0.0f, 0.5f};
    float m_motionPhase = 0.0f;
    SpectralPitch m_spectral;
    float m_grainLevel = 0.0f;   ///< 1 = all taps, 0 = the pure shift
    uint32_t m_runUp = 0;        ///< samples the pure shift has been fed, up to its delay
    float m_dryLevel = 0.0f;     ///< 1 = the sound that came in, at rest at zero
    uint32_t m_restSamples = 0;  ///< how long the pitch has rested at zero
    std::atomic<float> m_shownMotionPhase{0.0f};

    // Smoothed automatable params. Drift reads Pitch/Grain/Mix per-sample; without
    // smoothing, automating Mix (a dry/wet gain crossfade) or Pitch/Grain zippers.
    // setParameter only stores the atomic target; process() ramps toward it,
    // matching the smoothing contract the other internal plugins follow.
    float m_pitchSmoothed = 0.5f;
    float m_grainSmoothed = 0.0f;
    float m_mixSmoothed = 1.0f;
    float m_fineSmoothed = 0.5f;
    float m_spreadSmoothed = 0.0f;
    float m_motionSmoothed = 0.0f;
    float m_motionRateSmoothed = 0.35f;
    float m_outputSmoothed = 0.5f;
    float m_textureSmoothed = 0.0f;
};

} // namespace Plugins
} // namespace Audio
} // namespace Aestra
