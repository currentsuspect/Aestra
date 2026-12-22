// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// AestraVerb — Modulated FDN stereo reverb with predelay and pre-diffusion.

#pragma once

#include "Plugin/InternalPluginBase.h"
#include "Plugin/AestraVerbDecay.h"
#include "DSP/FastMath.h"
#include "DSP/ReverbSIMD.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

// MSVC does not define M_PI by default
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include <cstring>
#include <iomanip>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#ifdef AESTRA_REVERB_PROFILE
#include <chrono>
#endif

namespace Aestra {
namespace Audio {
namespace Plugins {

// Lab-only profiling macros. Zero overhead when AESTRA_REVERB_PROFILE is undefined.
#ifdef AESTRA_REVERB_PROFILE
#define AESTRA_PROFILE_STAGE(stageEnum) \
    auto _aestra_prof_t0_##stageEnum = std::chrono::high_resolution_clock::now()
#define AESTRA_PROFILE_STAGE_END(stageEnum) \
    do { \
        auto _aestra_prof_t1_##stageEnum = std::chrono::high_resolution_clock::now(); \
        size_t _aestra_prof_idx_##stageEnum = static_cast<size_t>(ProfileStage::stageEnum); \
        this->m_profileData[_aestra_prof_idx_##stageEnum].totalNs += static_cast<uint64_t>( \
            std::chrono::duration_cast<std::chrono::nanoseconds>( \
                _aestra_prof_t1_##stageEnum - _aestra_prof_t0_##stageEnum).count()); \
        this->m_profileData[_aestra_prof_idx_##stageEnum].sampleCount++; \
    } while(0)
#else
#define AESTRA_PROFILE_STAGE(stageEnum) do { } while(0)
#define AESTRA_PROFILE_STAGE_END(stageEnum) do { } while(0)
#endif

// Lab-only output-level diagnostics. Zero overhead when AESTRA_REVERB_DIAGNOSTICS
// is undefined. Named for what they actually measure: the output is *sanitized*
// (NaN and denormals flushed to zero, and any |value| >= 32 muted to zero as a
// blow-up guard), not clamped at +/-1 — so these track pre/post-sanitize peaks
// and count samples at or above unity (headroom info), not clips.
#ifdef AESTRA_REVERB_DIAGNOSTICS
#define AESTRA_DIAG_PRE_SANITIZE(l, r) \
    do { \
        const float _absL = std::abs(l); \
        const float _absR = std::abs(r); \
        const float _pk = _absL > _absR ? _absL : _absR; \
        if (_pk > m_diagPreSanitizePeak) m_diagPreSanitizePeak = _pk; \
    } while(0)
#define AESTRA_DIAG_POST_SANITIZE(l, r) \
    do { \
        const float _absL = std::abs(l); \
        const float _absR = std::abs(r); \
        const float _pk = _absL > _absR ? _absL : _absR; \
        if (_pk > m_diagPostSanitizePeak) m_diagPostSanitizePeak = _pk; \
        if (_absL >= 1.0f) ++m_diagSamplesAtOrAboveUnity; \
        if (_absR >= 1.0f) ++m_diagSamplesAtOrAboveUnity; \
        m_diagTotalSamples += 2; \
    } while(0)
#define AESTRA_DIAG_WET_OUTPUT(l, r) \
    do { \
        const float _absL = std::abs(l); \
        const float _absR = std::abs(r); \
        const float _pk = _absL > _absR ? _absL : _absR; \
        if (_pk > m_diagWetOutputPeak) m_diagWetOutputPeak = _pk; \
    } while(0)
#else
#define AESTRA_DIAG_PRE_SANITIZE(l, r) do { } while(0)
#define AESTRA_DIAG_POST_SANITIZE(l, r) do { } while(0)
#define AESTRA_DIAG_WET_OUTPUT(l, r) do { } while(0)
#endif

// Lab-only modulation trace. Records the exact per-line delay-read offset (in
// fractional samples) the modulator applies, so measurement harnesses can
// characterize the real modulator — frequency, per-line correlation, excursion,
// bandwidth — instead of inferring it from the summed output. Zero overhead when
// AESTRA_REVERB_MOD_TRACE is undefined. When enabled, a bounded conditional
// store into a preallocated caller buffer (RT-safe, no allocation).
#ifdef AESTRA_REVERB_MOD_TRACE
#define AESTRA_MOD_TRACE(off) \
    do { \
        if (m_modTraceBuf && m_modTracePos < m_modTraceCap) m_modTraceBuf[m_modTracePos++] = (off); \
    } while(0)
#else
#define AESTRA_MOD_TRACE(off) do { } while(0)
#endif

class AestraVerb : public InternalPluginBase {
public:
    static constexpr uint32_t kStateMagic = 0x52564205; // 'RVB' v5

    enum Param : uint32_t {
        kDecay = 0,
        kDamping,
        kPredelayMs,
        kWidth,
        kMix,
        kBypass,
        kSize,
        kDiffusion,
        kModRate,
        kModDepth,
        kMode,
        kLowCut,
        kHighCut,
        kFreeze,
        kAttack,
        kShape,
        kPredelaySync,
        kModCharacter,
        kParamCount
    };

    enum class Mode : int {
        Room = 0,
        Hall = 1,
        Plate = 2,
        Cathedral = 3,
        Chamber = 4,
        BrightHall = 5,
        Ambience = 6,
        Scoring = 7,
        SmoothPlate = 8
    };

    static constexpr int kModeCount = 9;

    // Canonical inverse of modeIndex(). modeIndex() decodes the kMode parameter
    // as round(param * (kModeCount - 1)), so modeParam(i) round-trips exactly to
    // mode i. Use this — NOT hand-picked 0.0/0.5/1.0 constants — to select a
    // specific mode in tests, labs, and presets: param 0.5 decodes to Chamber
    // (mode 4), not Hall, and 1.0 decodes to SmoothPlate (mode 8), not Plate.
    static constexpr float modeParam(int index) {
        return static_cast<float>(index) / static_cast<float>(kModeCount - 1);
    }
    static constexpr float modeParam(Mode mode) {
        return modeParam(static_cast<int>(mode));
    }

    enum class PredelaySync : int {
        Off = 0,
        Sixteenth = 1,   // 1/16 note
        Eighth = 2,      // 1/8 note
        Quarter = 3,     // 1/4 note
        Half = 4,        // 1/2 note
        Whole = 5,       // 1 bar
        TwoBars = 6      // 2 bars
    };

    static constexpr int kPredelaySyncCount = 7;

    enum class ModCharacter : int {
        Random = 0,      // Smooth random modulation
        Chorus = 1,      // Chorused, pitched modulation
        Chaotic = 2      // Wow-and-flutter, chaotic
    };

    static constexpr int kModCharacterCount = 3;

    static constexpr size_t kFDNLineCount = 8;
    static constexpr size_t kDiffuserCount = 4;
    static constexpr size_t kPlatePostAllpassCount = 2;
    static constexpr size_t kEarlyTapCount = 12;
    static constexpr float kReferenceSampleRate = 44100.0f;
    static constexpr float kMaxPredelayMs = 500.0f;
    // Wet makeup gain. With kWetCompGain this can push the full-wet output above
    // unity on hot input (measured wet peaks up to ~1.56). That is intentional
    // float headroom, not clipping — the path never clamps at +/-1. See
    // Aestra-Internals: aestra-docs/design/aestra-verb-gain-staging.md (N4).
    static constexpr float kWetMakeupGain = 4.2f;
    // Index: 0=Room, 1=Hall, 2=Plate, 3=Cathedral, 4=Chamber, 5=BrightHall, 6=Ambience, 7=Scoring, 8=SmoothPlate.
    // Per-mode wet level, re-matched to the old wet loudness (pink noise, LUFS) when the decay became per band
    // and came out 2.2-4.2 dB hotter. Old value x correction in each comment.
    static constexpr std::array<float, kModeCount> kWetCompGain = {
        0.834f,   // Room (1.096 x 0.761)
        0.739f,   // Hall (0.96 x 0.77)
        0.691f,   // Plate (1.122 x 0.616)
        0.692f,   // Cathedral (0.92 x 0.752)
        0.795f,   // Chamber (1.04 x 0.764)
        0.89f,   // Bright Hall (1.15 x 0.774)
        0.882f,   // Ambience (1.2 x 0.735)
        0.745f,   // Scoring (0.98 x 0.76)
        0.696f   // Smooth Plate (1.1 x 0.633)
    };
    static constexpr float kTwoPi = 6.28318530718f;
    static constexpr uint32_t kControlInterval = 64;
    // F8 tail dormancy thresholds. Input samples below kSilenceThreshold count as
    // silence; when the wet tail's tracked peak falls below kDormantThreshold
    // (-140 dBFS, below the 24-bit noise floor and inaudible) and the input is
    // silent, the wet pipeline sleeps. The floor is set this low deliberately:
    // it keeps dormancy transparent to the tail-decay and modulation-purity
    // measurements (which analyze the tail down to very low levels), so the
    // feature can never shorten a measured T60 or splatter into the tail.
    static constexpr float kSilenceThreshold = 1.0e-6f;
    static constexpr float kDormantThreshold = 1.0e-7f;
    static constexpr std::array<float, kFDNLineCount> kLfoBaseRates = {
        0.158f, 0.278f, 0.398f, 0.533f, 0.668f, 0.803f, 0.923f, 1.058f
    };
    // Input diffusers: Dattorro's plate diffusers ("Effect Design Part 1", 1997), converted to this table's
    // 44.1 kHz reference. His published lengths, 142/107/379/277, are samples at 29761 Hz; this table used them
    // as-is at 44.1 kHz, so every diffuser ran at 0.67x its intended delay (2.4-8.6 ms instead of 3.6-12.7 ms).
    // Shorter allpass chains ring at higher, more audible periods: the early part of every mode measured twice the
    // short-lag periodicity of a reference Dattorro plate. 142·44100/29761 = 210.4 -> 211, 158.6 -> 157,
    // 561.6 -> 563, 410.5 -> 409 (nearest primes).
    static constexpr std::array<uint32_t, kDiffuserCount> kBaseDiffuserLengths = {
        211, 157, 563, 409
    };
    static constexpr std::array<uint32_t, kPlatePostAllpassCount> kPlatePostAllpassLengths = {
        89, 67
    };
    static constexpr std::array<float, kFDNLineCount> kLfoSecondaryRates = {
        0.062f, 0.095f, 0.130f, 0.172f, 0.211f, 0.253f, 0.292f, 0.332f
    };
    // Chaotic ("wow & flutter") character: one deterministic oscillator built from
    // three incommensurate low-frequency components, read per line at fixed phase
    // offsets so the eight lines decorrelate. Base rate scales with Mod Rate and is
    // normalized by sample rate; all components stay well under 10 Hz, so there is
    // no audio-rate or sample-rate-dependent content. Replaces the old shared
    // ~183 Hz phase that advanced 8x per sample and ignored Mod Rate.
    static constexpr float kChaoticBaseHz = 0.70f;      // at Mod Rate 0.5 (scalar 1.0)
    static constexpr float kChaoticRatioB = 1.31f;      // incommensurate 2nd component
    static constexpr float kChaoticRatioC = 1.73f;      // incommensurate 3rd component
    static constexpr std::array<float, kFDNLineCount> kChaoticOffsetA = {
        0.00f, 0.79f, 1.57f, 2.36f, 3.14f, 3.93f, 4.71f, 5.50f
    };
    static constexpr std::array<float, kFDNLineCount> kChaoticOffsetB = {
        1.27f, 2.58f, 3.94f, 5.21f, 0.43f, 1.72f, 3.05f, 4.33f
    };
    static constexpr std::array<float, kFDNLineCount> kChaoticOffsetC = {
        2.71f, 0.94f, 4.52f, 1.13f, 5.02f, 2.24f, 0.31f, 3.63f
    };
    // Session 004: per-mode mud cleanup HP cutoff frequencies (Hz).
    // Index: 0=Room, 1=Hall, 2=Plate, 3=Cathedral, 4=Chamber, 5=BrightHall, 6=Ambience, 7=Scoring, 8=SmoothPlate.
    static constexpr std::array<float, kModeCount> kMudHpCutoffHz = {
        110.0f, 86.0f, 100.0f, 80.0f, 105.0f, 92.0f, 120.0f, 85.0f, 95.0f
    };
    // Session 006: reduce mud HP blend — Session 004 values were too aggressive,
    // thinning the low-end especially on Room. Keep only gentle rumble cleanup.
    static constexpr std::array<float, kModeCount> kMudHpBlend = {
        0.40f, 0.36f, 0.35f, 0.34f, 0.38f, 0.36f, 0.42f, 0.35f, 0.37f
    };
    static constexpr std::array<float, kFDNLineCount> kInjectL = {
        0.93f, -0.37f, 0.61f, -0.79f, 0.23f, 0.84f, -0.51f, 0.42f
    };
    static constexpr std::array<float, kFDNLineCount> kInjectR = {
        0.29f, 0.88f, -0.73f, -0.19f, 0.96f, -0.44f, 0.57f, -0.82f
    };
    static constexpr std::array<float, kFDNLineCount> kOutputL = {
        0.42f, -0.31f, 0.37f, 0.23f, -0.36f, 0.29f, 0.33f, -0.27f
    };
    // Output vector R re-derived for mono compatibility (F6). The original R
    // correlated -0.557 with kOutputL, which mapped the FDN lines to L/R strongly
    // anti-correlated and cost 4.4-5.1 dB of tail energy on mono fold-down (every
    // mode except Hall). This set correlates -0.29 with kOutputL (measured),
    // pulling worst-case mono fold-down to ~-4.0 dB while keeping the tail wide
    // (side/mid ~1.13). The diff-boost and width matrix downstream are
    // mono-preserving, so the fold-down is governed here. See
    // labs/reverb/stereo/f6_candidates.md for the candidate comparison.
    static constexpr std::array<float, kFDNLineCount> kOutputR = {
        0.347f, 0.294f, -0.241f, 0.411f, 0.191f, -0.331f, 0.342f, 0.328f
    };

    static uint32_t nextPowerOfTwo(uint32_t v) {
        v--;
        v |= v >> 1;
        v |= v >> 2;
        v |= v >> 4;
        v |= v >> 8;
        v |= v >> 16;
        v++;
        return v;
    }

    AestraVerb() = default;

    bool initialize(double sampleRate, uint32_t maxBlockSize) override {
        (void)maxBlockSize;
        m_sampleRate = sampleRate > 1.0 ? sampleRate : 48000.0;
        pictureFeed()->setSampleRate(m_sampleRate);
        seedDefaultsOnce();
        // Snap smoothed values to the current (preserved-or-default) params.
        // Runs on every initialize, not just the first, because a re-prepare
        // must re-align the smoothers to preserved values rather than leave
        // them ramping from whatever was there before.
        for (const ParamSpec* spec = paramSpecs(); spec != paramSpecs() + paramSpecCount(); ++spec) {
            m_smoothedParams[spec->id] = paramValue(spec->id);
        }
        prepareDelayLines(true);
        resolveSimdCapabilities();
        return true;
    }

    /// Resolves CPU feature flags on the preparing thread and stores them as
    /// plain members, so process() never has to ask.
    ///
    /// The #ifdefs mirror the ones guarding the call sites, which is what keeps
    /// a non-x86 build unchanged: on ARM neither macro is defined, no SIMD path
    /// is compiled, and these stay false.
    ///
    /// CPUID is a VM exit on virtualised hosts. Called from the audio thread it
    /// was unbounded work inside a callback; called from here it is once, on a
    /// thread with no deadline. Issue #1009.
    void resolveSimdCapabilities() {
        DSP::ReverbSIMD::resolveSimdCapabilities();
#ifdef AESTRA_REVERB_HAS_AVX2
        m_useAVX2 = DSP::ReverbSIMD::g_useAVX2;
#else
        m_useAVX2 = false;
#endif
#ifdef AESTRA_REVERB_HAS_SSE
        m_useSSE = DSP::ReverbSIMD::g_useSSE41;
#else
        m_useSSE = false;
#endif
    }

    void shutdown() override {}

    void setBPM(float bpm) { m_bpm.store(std::clamp(bpm, 20.0f, 999.0f), std::memory_order_relaxed); }
    float getBPM() const { return m_bpm.load(std::memory_order_relaxed); }
    void activate() override {
        if (!m_active.load(std::memory_order_acquire)) {
            clearBuffers(true);
            m_active.store(true, std::memory_order_release);
        }
    }
    void deactivate() override { m_active.store(false, std::memory_order_release); }
    bool isActive() const override { return m_active.load(std::memory_order_acquire); }

    void process(const float* const* inputs, float** outputs,
                 uint32_t numInputChannels, uint32_t numOutputChannels,
                 uint32_t numFrames, const MidiBuffer* midiInput = nullptr,
                 MidiBuffer* midiOutput = nullptr) AESTRA_RT_NONBLOCKING override {
        (void)midiInput;
        (void)midiOutput;

        if (!m_active.load(std::memory_order_acquire) ||
            isBypassed()) {
            copyDry(inputs, outputs, numInputChannels, numOutputChannels, numFrames);
            return;
        }

        // Buffer storage is rebuilt only while inactive. Runtime control changes are atomic scalars.

        if (m_predelayL.empty() || m_delayLines[0].empty()) {
            copyDry(inputs, outputs, numInputChannels, numOutputChannels, numFrames);
            return;
        }

        // F8 tail dormancy: when the whole input block is silent, the wet tail
        // has already decayed below audibility, and freeze is not holding a tail,
        // skip the entire wet pipeline for this block and emit only the dry path
        // (the wet contribution would be inaudible anyway). The FDN state is left
        // untouched — it is near zero, so processing resumes seamlessly on the
        // first non-silent block. This makes idle reverb instances nearly free,
        // which matters most when many are inserted on a low-core target.
        bool fadeToSleep = false;
        {
            bool inputSilent = true;
            for (uint32_t ch = 0; ch < numInputChannels && inputSilent; ++ch) {
                if (!inputs[ch]) continue;
                for (uint32_t i = 0; i < numFrames; ++i) {
                    if (std::abs(inputs[ch][i]) > kSilenceThreshold) { inputSilent = false; break; }
                }
            }
            if (inputSilent) {
                m_silentSamples = (m_silentSamples > 0xFFFFFFFFu - numFrames) ? 0xFFFFFFFFu
                                                                             : m_silentSamples + numFrames;
            } else {
                m_silentSamples = 0;
            }

            if (!inputSilent) m_sleepFaded = false;

            const bool freezeHeld = paramValue(kFreeze) > 0.5f;
            const uint32_t guardSamples = static_cast<uint32_t>(0.75f * static_cast<float>(m_sampleRate));
            const bool wantSleep = inputSilent && !freezeHeld && m_tailEnv < kDormantThreshold &&
                                   m_silentSamples > guardSamples;
            if (wantSleep && m_sleepFaded) {
                // Keep the smoothed control state current while asleep. The wet
                // pipeline is skipped, so its smoothing never runs; without this
                // an automation move during dormancy (e.g. Mix, Decay, Size) would
                // leave stale targets and the first wake block would ramp from the
                // pre-sleep value. Snapping is inaudible here because the output is
                // silent, and it makes the wake start from the latest automation.
                for (uint32_t p = 0; p < kParamCount; ++p) {
                    m_smoothedParams[p] = paramValue(p);
                }

                // Fully dormant: emit only the dry path (silent input -> silence),
                // skipping the entire wet pipeline. The FDN state is untouched and
                // near zero, so the first non-silent block resumes seamlessly.
                const float mix = paramValue(kMix);
                const float dryGain = std::cos(mix * (kTwoPi * 0.25f));
                for (uint32_t i = 0; i < numFrames; ++i) {
                    const float inL = (numInputChannels > 0 && inputs[0]) ? inputs[0][i] : 0.0f;
                    const float inR = (numInputChannels > 1 && inputs[1]) ? inputs[1][i] : inL;
                    if (numOutputChannels > 0 && outputs[0]) outputs[0][i] = inL * dryGain;
                    if (numOutputChannels > 1 && outputs[1]) outputs[1][i] = inR * dryGain;
                }
                return;
            }
            // If sleep is wanted but not yet faded, process this block normally
            // but ramp the wet to zero across it, then sleep next block.
            fadeToSleep = wantSleep && !m_sleepFaded;
        }

        const Mode mode = currentMode();
        const ModeConstants constants = constantsForMode(mode);
        const float sampleScale = static_cast<float>(m_sampleRate) / kReferenceSampleRate;
        const float blockSmoothingCoeff = 1.0f - std::exp(-4.0f / std::max(1.0f, static_cast<float>(m_sampleRate) * 0.015f));
        const float lowDampCoeff = 1.0f - std::exp(-kTwoPi * 110.0f / static_cast<float>(m_sampleRate));
        const float srFloat = static_cast<float>(m_sampleRate);
        // Session 006: restore random modulation smoothing coefficient.
        const float randomCoeff = 1.0f - std::exp(-1.0f / std::max(1.0f, static_cast<float>(m_sampleRate) * 0.22f));
        const int preMask = m_predelayMask;

        int predelayPos = m_predelayPos;
        int earlyPos = m_earlyPos;
        auto delayPos = m_delayPos;
        auto diffuserPos = m_diffuserPos;
        auto platePostPos = m_platePostPos;
        auto dampingState = m_dampingState;
        auto lowDampState = m_lowDampState;
        auto lfoSin = m_lfoSin;
        auto lfoCos = m_lfoCos;
        auto lfoSin2 = m_lfoSin2;
        auto lfoCos2 = m_lfoCos2;
        auto randomMod = m_randomMod;
        auto randomTarget = m_randomTarget;
        auto randomCounter = m_randomCounter;
        auto randomState = m_randomState;
        auto smoothedParams = m_smoothedParams;
        float chaoticPhaseA = m_chaoticPhaseA;
        float chaoticPhaseB = m_chaoticPhaseB;
        float chaoticPhaseC = m_chaoticPhaseC;

        // F8: track the loudest wet sample this block to decide dormancy next block.
        float blockWetPeak = 0.0f;

        predelayPos &= m_predelayMask;
        earlyPos &= m_earlyMask;
        for (size_t line = 0; line < kFDNLineCount; ++line) {
            delayPos[line] &= m_delayLineMasks[line];
        }
        for (size_t stage = 0; stage < kDiffuserCount; ++stage) {
            diffuserPos[stage] &= m_diffuserMasks[stage];
        }
        for (size_t stage = 0; stage < kPlatePostAllpassCount; ++stage) {
            platePostPos[stage] &= m_platePostMasks[stage];
        }

        std::array<float*, kFDNLineCount> delayPtrs{};
        std::array<int, kFDNLineCount> delayMasks{};
        for (size_t line = 0; line < kFDNLineCount; ++line) {
            delayPtrs[line] = m_delayLines[line].data();
            delayMasks[line] = m_delayLineMasks[line];
        }

        std::array<float*, kDiffuserCount> diffuserPtrsL{};
        std::array<float*, kDiffuserCount> diffuserPtrsR{};
        std::array<int, kDiffuserCount> diffuserMasks{};
        for (size_t stage = 0; stage < kDiffuserCount; ++stage) {
            diffuserPtrsL[stage] = m_diffuserL[stage].data();
            diffuserPtrsR[stage] = m_diffuserR[stage].data();
            diffuserMasks[stage] = m_diffuserMasks[stage];
        }

        std::array<float, kFDNLineCount> lineOut{};
        ControlCache control{};
        uint32_t controlCountdown = 0;

        // Hoist mode-dependent constants out of sample loop
        const int modeIdx = static_cast<int>(mode);
        const float mudAlpha = m_mudHpCoeff[static_cast<size_t>(modeIdx)];
        const float mudBlend = kMudHpBlend[static_cast<size_t>(modeIdx)];
        const bool isPlateMode = (mode == Mode::Plate || mode == Mode::SmoothPlate);
        // Late-tail width boost, per mode. Scaled x0.75 when the feedback matrix became Hadamard: its lines are
        // mutually independent, so the tail is wider before the boost, and the old amounts (tuned against the
        // Householder lines' correlation) overshot: width 1.22-1.38 and mono fold-down down to -4.8 dB. At x0.75
        // width and fold-down land back on their pre-change values (ReverbStereoTest).
        float kDecorr = 0.0f;
        switch (mode) {
            case Mode::Room:       kDecorr = 0.165f; break;
            case Mode::Plate:      kDecorr = 0.195f; break;
            case Mode::Cathedral:  kDecorr = 0.15f; break;
            case Mode::Chamber:    kDecorr = 0.18f; break;
            case Mode::BrightHall: kDecorr = 0.135f; break;
            case Mode::Ambience:   kDecorr = 0.21f; break;
            case Mode::Scoring:    kDecorr = 0.143f; break;
            case Mode::SmoothPlate:kDecorr = 0.188f; break;
            default:               break;
        }

        uint32_t smoothCountdown = 0;
        for (uint32_t i = 0; i < numFrames; ++i) {
            AESTRA_PROFILE_STAGE(kParamSmooth);
            if (smoothCountdown == 0) {
                for (uint32_t p = 0; p < kParamCount; ++p) {
                    if (p == kBypass || p == kMode || p == kFreeze) {
                        // Stepped and hold controls snap rather than glide.
                        smoothedParams[p] = paramValue(p);
                        continue;
                    }
                    const float target = paramValue(p);
                    smoothedParams[p] += (target - smoothedParams[p]) * blockSmoothingCoeff;
                }
                smoothCountdown = kSmoothBlock;
            }
            --smoothCountdown;
            AESTRA_PROFILE_STAGE_END(kParamSmooth);

            AESTRA_PROFILE_STAGE(kLFOControl);
            if (controlCountdown == 0) {
#ifdef AESTRA_REVERB_HAS_AVX2
                if (m_useAVX2) {
                    DSP::ReverbSIMD::normalizeLFOsAVX2(lfoSin.data(), lfoCos.data());
                    DSP::ReverbSIMD::normalizeLFOsAVX2(lfoSin2.data(), lfoCos2.data());
                } else
#endif
                {
                    for (size_t line = 0; line < kFDNLineCount; ++line) {
                        normalizeOscillator(lfoSin[line], lfoCos[line]);
                        normalizeOscillator(lfoSin2[line], lfoCos2[line]);
                    }
                }
                updateControlCache(control, smoothedParams, constants, mode, sampleScale);
                controlCountdown = kControlInterval;
            }
            --controlCountdown;
            AESTRA_PROFILE_STAGE_END(kLFOControl);

            AESTRA_PROFILE_STAGE(kInputPrep);
            const float inL = (numInputChannels > 0 && inputs[0]) ? inputs[0][i] : 0.0f;
            const float inR = (numInputChannels > 1 && inputs[1]) ? inputs[1][i] : inL;
            const float dryL = inL;
            const float dryR = inR;

            // Freeze: hard-mute the input. The frozen loop is lossless, so any
            // residual injection (the old 0.001 scale) accumulates without
            // bound; capture-and-hold is the predictable behavior.
            const bool freezeActive = smoothedParams[kFreeze] > 0.5f;
            const float inputScale = freezeActive ? 0.0f : 1.0f;

            m_predelayL[predelayPos] = inL * inputScale;
            m_predelayR[predelayPos] = inR * inputScale;

            // Predelay: the effective length (manual or BPM-synced) is resolved
            // at control rate in updateControlCache; just read it here.
            int predelayRead = (predelayPos - control.predelaySamples) & preMask;
            float delayedL = m_predelayL[predelayRead];
            float delayedR = m_predelayR[predelayRead];
            predelayPos = (predelayPos + 1) & preMask;
            AESTRA_PROFILE_STAGE_END(kInputPrep);

            AESTRA_PROFILE_STAGE(kEarlyReflections);
            float earlyL = 0.0f;
            float earlyR = 0.0f;
            processEarlyReflections(delayedL, delayedR, control, earlyL, earlyR, earlyPos);
            AESTRA_PROFILE_STAGE_END(kEarlyReflections);

            AESTRA_PROFILE_STAGE(kDiffuser);
            if (control.diffusionEnabled) {
#ifdef AESTRA_REVERB_HAS_SSE
                if (m_useSSE) {
                    DSP::ReverbSIMD::processDiffusersSSE(delayedL, delayedR, control.diffusionG,
                                                         diffuserPtrsL.data(), diffuserPtrsR.data(),
                                                         diffuserPos.data(), diffuserMasks.data(),
                                                         control.diffuserLengths.data(), kDiffuserCount);
                } else
#endif
                {
                    processDiffusers(delayedL, delayedR, control, diffuserPos);
                }
            }

            AESTRA_PROFILE_STAGE_END(kDiffuser);

            // Early-to-late blend: attack=0 → mostly late (0.08), attack=1 → mostly early (0.44)
            const float earlyInjectGain = 0.08f + control.earlyBlend * 0.36f;
            delayedL += earlyL * earlyInjectGain;
            delayedR += earlyR * earlyInjectGain;

            AESTRA_PROFILE_STAGE(kModulationLFO);
            // Vectorized LFO updates (sin/cos quadrature oscillators)
            if (control.modulationEnabled) {
#ifdef AESTRA_REVERB_HAS_AVX2
                if (m_useAVX2) {
                    // NOTE argument order: the kernels take (sinInc, cosInc).
                    // These were passed swapped, which rotated every LFO by
                    // ~pi/2 per sample: the "0.3 Hz" modulators actually ran
                    // at sr/4 (12 kHz at 48k), FM-ing all delay lines at audio
                    // rate and imaging the tail's low-mid modes to 11-13 kHz
                    // at ~-30 dB — the audible metallic "top ring".
                    DSP::ReverbSIMD::updateLFOsAVX2(
                        lfoSin.data(), lfoCos.data(),
                        lfoSin2.data(), lfoCos2.data(),
                        control.lfoSinInc.data(), control.lfoCosInc.data(),
                        control.lfoSinInc2.data(), control.lfoCosInc2.data());
                } else
#endif
#ifdef AESTRA_REVERB_HAS_SSE
                {
                    // Same (sinInc, cosInc) order as above.
                    DSP::ReverbSIMD::updateLFOsSSE(lfoSin.data(), lfoCos.data(),
                                                   control.lfoSinInc.data(), control.lfoCosInc.data());
                    DSP::ReverbSIMD::updateLFOsSSE(&lfoSin[4], &lfoCos[4],
                                                   &control.lfoSinInc[4], &control.lfoCosInc[4]);
                    DSP::ReverbSIMD::updateLFOsSSE(lfoSin2.data(), lfoCos2.data(),
                                                   control.lfoSinInc2.data(), control.lfoCosInc2.data());
                    DSP::ReverbSIMD::updateLFOsSSE(&lfoSin2[4], &lfoCos2[4],
                                                   &control.lfoSinInc2[4], &control.lfoCosInc2[4]);
                }
#else
                {
                    for (size_t line = 0; line < kFDNLineCount; ++line) {
                        const float nextSin = lfoSin[line] * control.lfoCosInc[line] + lfoCos[line] * control.lfoSinInc[line];
                        const float nextCos = lfoCos[line] * control.lfoCosInc[line] - lfoSin[line] * control.lfoSinInc[line];
                        lfoSin[line] = nextSin;
                        lfoCos[line] = nextCos;
                        const float nextSin2 = lfoSin2[line] * control.lfoCosInc2[line] + lfoCos2[line] * control.lfoSinInc2[line];
                        const float nextCos2 = lfoCos2[line] * control.lfoCosInc2[line] - lfoSin2[line] * control.lfoSinInc2[line];
                        lfoSin2[line] = nextSin2;
                        lfoCos2[line] = nextCos2;
                    }
                }
#endif
                // Advance the chaotic-character oscillator ONCE per sample (not
                // once per line as the old shared phase did). Three incommensurate
                // low-frequency accumulators; the per-line decorrelation comes from
                // fixed phase offsets at read time.
                chaoticPhaseA += control.chaoticIncA;
                chaoticPhaseB += control.chaoticIncB;
                chaoticPhaseC += control.chaoticIncC;
                if (chaoticPhaseA >= kTwoPi) chaoticPhaseA -= kTwoPi;
                if (chaoticPhaseB >= kTwoPi) chaoticPhaseB -= kTwoPi;
                if (chaoticPhaseC >= kTwoPi) chaoticPhaseC -= kTwoPi;
            }

            AESTRA_PROFILE_STAGE_END(kModulationLFO);

            AESTRA_PROFILE_STAGE(kFDNDelayRead);
            for (size_t line = 0; line < kFDNLineCount; ++line) {
                float lfoOffset = 0.0f;
                if (control.modulationEnabled) {
                    // Session 006: restore random/aperiodic modulation component.
                    // Blend: 0.40 primary LFO + 0.48 secondary LFO + 0.12 random.
                    // The random component provides organic, non-periodic motion.
                    if (--randomCounter[line] <= 0) {
                        randomTarget[line] = nextRandomBipolar(randomState[line]);
                        randomCounter[line] = std::max(64, static_cast<int>((0.075f + 0.013f * static_cast<float>(line)) * srFloat));
                    }
                    randomMod[line] += (randomTarget[line] - randomMod[line]) * randomCoeff;

                    // Mod character: 0=Random, 1=Chorus, 2=Chaotic
                    float multi;
                    if (control.modCharacter == 1) {
                        // Chorus: more LFO-driven, pitched modulation
                        multi = lfoSin[line] * 0.62f + lfoSin2[line] * 0.30f + randomMod[line] * 0.08f;
                    } else if (control.modCharacter == 2) {
                        // Chaotic (wow & flutter): read the shared deterministic
                        // oscillator (advanced once per sample above) at this line's
                        // fixed phase offsets, so all eight lines wander below ~2 Hz
                        // but decorrelated. No shared audio-rate phase.
                        //
                        // fastSin only wraps its argument once (valid ~[-PI, 3PI]),
                        // so the phase+offset sum (both in [0, 2PI) → up to 4PI) must
                        // be reduced into [0, 2PI) first; otherwise the polynomial is
                        // evaluated out of domain and returns |value| > 1, blowing the
                        // excursion past its intended bound.
                        float aA = chaoticPhaseA + kChaoticOffsetA[line];
                        float aB = chaoticPhaseB + kChaoticOffsetB[line];
                        float aC = chaoticPhaseC + kChaoticOffsetC[line];
                        if (aA >= kTwoPi) aA -= kTwoPi;
                        if (aB >= kTwoPi) aB -= kTwoPi;
                        if (aC >= kTwoPi) aC -= kTwoPi;
                        multi = Aestra::Audio::FastMath::fastSin(aA) * 0.50f +
                                Aestra::Audio::FastMath::fastSin(aB) * 0.30f +
                                Aestra::Audio::FastMath::fastSin(aC) * 0.20f;
                    } else {
                        // Random: smooth random modulation (default)
                        multi = lfoSin[line] * 0.40f + lfoSin2[line] * 0.48f + randomMod[line] * 0.12f;
                    }
                    lfoOffset = multi * control.modDepthSamples;
                }
                // Interleaved by line: [f0l0..f0l7, f1l0..f1l7, ...]
                AESTRA_MOD_TRACE(lfoOffset);
                lineOut[line] = readDelayLine(delayPtrs[line], delayMasks[line], delayPos[line], static_cast<float>(control.lineLengths[line]) + lfoOffset);
            }
            AESTRA_PROFILE_STAGE_END(kFDNDelayRead);

            AESTRA_PROFILE_STAGE(kFDNFeedbackMatrix);
            float wetL = 0.0f;
            float wetR = 0.0f;

            // SIMD-accelerated FDN Householder matrix + feedback + output mixing
            // Falls back to scalar path on non-SIMD platforms.
            {
                DSP::ReverbSIMD::processFDNSample(
                    lineOut.data(), delayedL, delayedR,
                    dampingState.data(), lowDampState.data(),
                    delayPtrs.data(), delayPos.data(), delayMasks.data(),
                    control.feedbackGains.data(),
                    kInjectL.data(), kInjectR.data(),
                    kOutputL.data(), kOutputR.data(),
                    control.lineDampingCoeffs.data(), lowDampCoeff, control.lineLowDampAmounts.data(),
                    wetL, wetR);
            }
            AESTRA_PROFILE_STAGE_END(kFDNFeedbackMatrix);

            AESTRA_PROFILE_STAGE(kOutputMix);
            // Shape: higher attack → sharper early reflections in output
            const float earlyOutputGain = 0.12f + control.attackShape * 0.15f;
            wetL += earlyL * earlyOutputGain;
            wetR += earlyR * earlyOutputGain;

            wetL *= kWetMakeupGain;
            wetR *= kWetMakeupGain;

            // Session 004: per-mode wet compensation for box-cut/air energy loss
            {
                const int modeIdx = static_cast<int>(mode);
                wetL *= kWetCompGain[modeIdx];
                wetR *= kWetCompGain[modeIdx];
            }

            // Session 004: mud cleanup — gentle one-pole HP filter, mode-dependent
            {
                // One-pole HP: y[n] = x[n] - state; state += (1-alpha)*y[n]
                const float hpL = wetL - m_mudHpStateL;
                const float hpR = wetR - m_mudHpStateR;
                m_mudHpStateL += (1.0f - mudAlpha) * hpL;
                m_mudHpStateR += (1.0f - mudAlpha) * hpR;
                wetL = wetL + (hpL - wetL) * mudBlend;
                wetR = wetR + (hpR - wetR) * mudBlend;
            }

            if (isPlateMode) {
                AESTRA_PROFILE_STAGE(kPlatePostAllpass);
                processPlatePostAllpass(wetL, wetR, platePostPos);
                AESTRA_PROFILE_STAGE_END(kPlatePostAllpass);

            }

            processWetVoicing(wetL, wetR, mode, control);

            // Late-tail stereo decorrelation (Session 011).
            // Anti-correlated diff boost: wetL' = wetL + k*(wetL-wetR), wetR' = wetR - k*(wetL-wetR).
            // Preserves mono fold-down exactly: (wetL+diff) + (wetR-diff) = wetL + wetR.
            if (kDecorr > 0.0f) {
                const float diff = (wetL - wetR) * kDecorr;
                wetL += diff;
                wetR -= diff;
            }

            const float widthL = wetL * control.widthMain + wetR * control.widthCross;
            const float widthR = wetR * control.widthMain + wetL * control.widthCross;
            wetL = widthL * 0.5f;
            wetR = widthR * 0.5f;

            // Post-reverb EQ: Low Cut (one-pole HP) + High Cut (one-pole LP).
            // Textbook one-pole forms with the alpha from the control cache;
            // no output blending. (The previous code fed the HP integrator
            // with exp(-w) instead of alpha — an inverted coefficient — and
            // crossfaded both filters against the dry wet signal with ad-hoc
            // alpha-derived amounts, which made the High Cut a dead knob above
            // ~1.8 kHz and the Low Cut response neither the displayed cutoff
            // nor a clean high-pass shape.)
            // The filter states always track the signal, so toggling the
            // enabled flags at the range extremes is click-free.
            {
                // Low Cut one-pole HP: y[n] = x[n] - lp[n]; lp[n] += alpha*y[n]
                const float hpL = wetL - m_lowCutStateL;
                const float hpR = wetR - m_lowCutStateR;
                m_lowCutStateL += control.lowCutCoeff * hpL;
                m_lowCutStateR += control.lowCutCoeff * hpR;
                if (control.lowCutEnabled) {
                    wetL = hpL;
                    wetR = hpR;
                }

                // High Cut one-pole LP: y[n] += alpha * (x[n] - y[n])
                m_highCutStateL += control.highCutCoeff * (wetL - m_highCutStateL);
                m_highCutStateR += control.highCutCoeff * (wetR - m_highCutStateR);
                if (control.highCutEnabled) {
                    wetL = m_highCutStateL;
                    wetR = m_highCutStateR;
                }
            }

            wetL = sanitize(wetL);
            wetR = sanitize(wetR);

            // F8: on the transition-to-dormant block, ramp the wet linearly to
            // zero across the block so the ~-100 dBFS residual reaches exactly
            // zero with no step before the pipeline is skipped next block.
            if (fadeToSleep) {
                const float g = 1.0f - static_cast<float>(i) / static_cast<float>(numFrames);
                wetL *= g;
                wetR *= g;
            }

            // F8: the post-EQ, pre-mix wet is the tail's actual contribution.
            blockWetPeak = std::max(blockWetPeak, std::max(std::abs(wetL), std::abs(wetR)));

            AESTRA_DIAG_WET_OUTPUT(wetL, wetR);

            const float sumL = dryL * control.dryGain + wetL * control.wetGain;
            const float sumR = dryR * control.dryGain + wetR * control.wetGain;

            AESTRA_DIAG_PRE_SANITIZE(sumL, sumR);

            const float outL = sanitize(sumL);
            const float outR = sanitize(sumR);

            AESTRA_DIAG_POST_SANITIZE(outL, outR);

            if (numOutputChannels > 0 && outputs[0]) {
                outputs[0][i] = outL;
            }
            if (numOutputChannels > 1 && outputs[1]) {
                outputs[1][i] = outR;
            }
            AESTRA_PROFILE_STAGE_END(kOutputMix);
        }

        m_predelayPos = predelayPos;
        m_earlyPos = earlyPos;
        m_delayPos = delayPos;
        m_diffuserPos = diffuserPos;
        m_platePostPos = platePostPos;
        m_dampingState = dampingState;
        m_lowDampState = lowDampState;
        m_lfoSin = lfoSin;
        m_lfoCos = lfoCos;
        m_lfoSin2 = lfoSin2;
        m_lfoCos2 = lfoCos2;
        m_randomMod = randomMod;
        m_randomTarget = randomTarget;
        m_randomCounter = randomCounter;
        m_randomState = randomState;
        m_smoothedParams = smoothedParams;
        m_chaoticPhaseA = chaoticPhaseA;
        m_chaoticPhaseB = chaoticPhaseB;
        m_chaoticPhaseC = chaoticPhaseC;
        // F8: remember this block's wet peak; the next block sleeps if this
        // decayed below the dormant floor (and the input is silent).
        m_tailEnv = blockWetPeak;
        if (fadeToSleep) m_sleepFaded = true;
    }

    // The base stores, guards and clamps; this hook exists because the reverb
    // smooths every parameter on the audio thread, so a value that changes
    // while inactive must be snapped immediately or the next block ramps to it
    // from the wrong place.
    void onParameterChanged(uint32_t id, float value) AESTRA_RT_NONBLOCKING override {
        if (!m_active.load(std::memory_order_relaxed) && id < kParamCount) {
            m_smoothedParams[id] = value;
        }
    }

    /// Decay time at @p hz with the current knobs, for the editor's picture.
    float decaySecondsAt(float hz) const {
        const ModeConstants constants = constantsForMode(currentMode());
        const float damping = std::clamp(getParameter(kDamping) * constants.dampingScalar, 0.0f, 0.98f);
        return VerbDecay::secondsAt(hz, (0.3f + getParameter(kDecay) * 9.7f) * constants.decayScalar,
                                    VerbDecay::lowRatio(modeIndex()), VerbDecay::highRatio(damping),
                                    static_cast<float>(m_sampleRate));
    }

    std::string getParameterDisplay(uint32_t id) const override {
        if (id >= kParamCount) return "";
        const float v = getParameter(id);
        switch (id) {
        case kDecay: {
            // Truthful display: include the current mode's decay scalar. Since the decay became per-band
            // (26 Oct) this is the measured mid-band T60; before, the in-loop filters cut every tail to about
            // half of what this read (Room "6.8s" measured 3.6 s at 500 Hz, 3.0 s full-band).
            const float scalar = constantsForMode(currentMode()).decayScalar;
            return formatCompactFloat(static_cast<int>((0.3f + v * 9.7f) * scalar * 10.0f) / 10.0f, 1) + "s";
        }
        case kDamping: return std::to_string(static_cast<int>(v * 100)) + "%";
        case kPredelayMs: return std::to_string(static_cast<int>(v * kMaxPredelayMs)) + "ms";
        case kWidth: return std::to_string(static_cast<int>(v * 100)) + "%";
        case kMix: return std::to_string(static_cast<int>(v * 100)) + "%";
        case kBypass: return v > 0.5f ? "ON" : "OFF";
        case kSize: {
            const float size = 0.1f + v * 1.9f;
            return formatCompactFloat(static_cast<int>(size * 100.0f) / 100.0f, 2) + "x";
        }
        case kDiffusion: return std::to_string(static_cast<int>(v * 100)) + "%";
        case kModRate: return std::to_string(static_cast<int>(v * 200)) + "%";
        case kModDepth: {
            // Truthful display: mirror the DSP's compressive depth curve and
            // per-mode scalar (updateControlCache). The old "v * 8 smp" text
            // matched neither the previous x7 mapping nor the current one.
            const float scalar = constantsForMode(currentMode()).modDepthScalar;
            // Includes the always-on floor (3.5 smp at 44.1 kHz, scaled to the session rate like the DSP), faded in over 5%.
            const float floorSmp = 3.5f * static_cast<float>(m_sampleRate) / kReferenceSampleRate * std::min(1.0f, v / 0.05f);
            const float smp = floorSmp + (v <= 0.0f ? 0.0f : std::pow(v, 0.6f)) * 12.5f * scalar;
            return formatCompactFloat(static_cast<int>(smp * 10.0f) / 10.0f, 1) + " smp";
        }
        case kMode: {
            static const char* modeNames[] = {
                "Room", "Hall", "Plate", "Cathedral", "Chamber",
                "Bright Hall", "Ambience", "Scoring", "Smooth Plate"
            };
            const int idx = modeIndex();
            return (idx >= 0 && idx < kModeCount) ? modeNames[idx] : "Room";
        }
        case kLowCut: {
            const float hz = v < 0.001f ? 20.0f : 20.0f * std::pow(100.0f, v);
            return std::to_string(static_cast<int>(hz)) + "Hz";
        }
        case kHighCut: {
            const float hz = v > 0.999f ? 20000.0f : 200.0f * std::pow(100.0f, v);
            return std::to_string(static_cast<int>(hz)) + "Hz";
        }
        case kFreeze: return v > 0.5f ? "ON" : "OFF";
        case kAttack: return std::to_string(static_cast<int>(v * 100)) + "%";
        case kShape: return std::to_string(static_cast<int>(v * 100)) + "%";
        case kPredelaySync: {
            static const char* syncNames[] = { "OFF", "1/16", "1/8", "1/4", "1/2", "1 bar", "2 bars" };
            const int idx = std::clamp(static_cast<int>(std::round(v * static_cast<float>(kPredelaySyncCount - 1))), 0, kPredelaySyncCount - 1);
            if (idx == 0) return syncNames[0];
            // Truthful display: the predelay buffer caps at m_maxPredelaySamples
            // (~500 ms), so long note values at slow tempos can't be realized.
            // Show the actual resulting time and flag when it is capped, rather
            // than a nominal division the engine silently clamps. (N3.)
            const float bpm = std::clamp(m_bpm.load(std::memory_order_relaxed), 20.0f, 999.0f);
            const float divRatio = static_cast<float>(1 << (idx - 1)) / 4.0f; // beats
            const float wantMs = (60.0f / bpm) * divRatio * 1000.0f;
            const float sr = static_cast<float>(m_sampleRate > 0 ? m_sampleRate : 48000);
            const float maxMs = (m_maxPredelaySamples > 1) ? (static_cast<float>(m_maxPredelaySamples) / sr * 1000.0f)
                                                           : (kMaxPredelayMs);
            std::string label = syncNames[idx];
            if (wantMs > maxMs + 0.5f) {
                label += " (" + std::to_string(static_cast<int>(std::round(maxMs))) + "ms max)";
            } else {
                label += " (" + std::to_string(static_cast<int>(std::round(wantMs))) + "ms)";
            }
            return label;
        }
        case kModCharacter: {
            static const char* charNames[] = { "Random", "Chorus", "Chaotic" };
            const int idx = std::clamp(static_cast<int>(std::round(v * static_cast<float>(kModCharacterCount - 1))), 0, kModCharacterCount - 1);
            return charNames[idx];
        }
        default: return "";
        }
    }

    static std::string formatCompactFloat(float value, int precision) {
        std::ostringstream stream;
        stream << std::fixed << std::setprecision(precision) << value;
        std::string text = stream.str();
        if (text.find('.') != std::string::npos) {
            while (!text.empty() && text.back() == '0') {
                text.pop_back();
            }
            if (!text.empty() && text.back() == '.') {
                text.pop_back();
            }
        }
        return text;
    }

    // Canonical base format, version 1. This plugin previously wrote version 5 and
    // carried readers for v1 through v5; those readers are gone by decision, not
    // omission — see the format-reset note in this PR. A pre-reset Verb blob is
    // now rejected rather than half-read.
    inline static constexpr ParamSpec kSpecs[] = {
        {kDecay, "Decay", "DEC", "", 0.56f, 0.0f, 1.0f, true},
        {kDamping, "Damping", "DMP", "", 0.50f, 0.0f, 1.0f, true},
        {kPredelayMs, "Predelay", "PRE", "ms", 0.02f, 0.0f, 1.0f, true},
        {kWidth, "Width", "WID", "", 0.68f, 0.0f, 1.0f, true},
        {kMix, "Mix", "MIX", "%", 0.36f, 0.0f, 1.0f, true},
        {kBypass, "Bypass", "BYP", "", 0.0f, 0.0f, 1.0f, true, true, false, 1},
        {kSize, "Size", "SIZ", "x", 0.52f, 0.0f, 1.0f, true},
        {kDiffusion, "Diffusion", "DIF", "%", 0.64f, 0.0f, 1.0f, true},
        {kModRate, "Mod Rate", "RTE", "x", 0.42f, 0.0f, 1.0f, true},
        {kModDepth, "Mod Depth", "DEP", "smpl", 0.07f, 0.0f, 1.0f, true},
        {kMode, "Mode", "MOD", "", 0.0f, 0.0f, 1.0f, true, false, false, kModeCount - 1},
        {kLowCut, "Low Cut", "LO", "Hz", 0.0f, 0.0f, 1.0f, true},
        {kHighCut, "High Cut", "HI", "Hz", 1.0f, 0.0f, 1.0f, true},
        {kFreeze, "Freeze", "FRZ", "", 0.0f, 0.0f, 1.0f, true, false, false, 1, true},
        {kAttack, "Attack", "ATK", "", 0.0f, 0.0f, 1.0f, true},
        {kShape, "Shape", "SHP", "", 0.5f, 0.0f, 1.0f, true},
        {kPredelaySync, "Pre Sync", "PSYNC", "", 0.0f, 0.0f, 1.0f, true, false, false, kPredelaySyncCount - 1},
        {kModCharacter, "Mod Char", "MCHR", "", 0.0f, 0.0f, 1.0f, true, false, false, kModCharacterCount - 1},
    };

    const ParamSpec* paramSpecs() const override { return kSpecs; }
    uint32_t paramSpecCount() const override { return kParamCount; }
    AESTRA_VALIDATE_PARAM_SPECS(kSpecs, kParamCount);
    uint32_t stateMagic() const override { return kStateMagic; }

    // Kept as overrides, not deleted. The base reports hasEditor() == false and
    // a zero size; this plugin has a real editor at 760x560, and dropping these
    // would have silently taken it away.
    bool hasEditor() const override { return false; }
    bool openEditor(void*) override { return false; }
    void closeEditor() override {}
    bool isEditorOpen() const override { return false; }
    std::pair<int, int> getEditorSize() const override { return {760, 560}; }
    bool resizeEditor(int, int) override { return false; }

    const PluginInfo& getInfo() const override { return m_info; }
    uint32_t getLatencySamples() const override { return 0; }
    uint32_t getTailSamples() const override { return static_cast<uint32_t>(m_sampleRate * 20.0); }
    WatchdogStats getWatchdogStats() const override { return {}; }
    void resetWatchdog() override {}
    bool isBypassedByWatchdog() const override { return false; }
    bool isCrashed() const override { return false; }

    void setInfo(const PluginInfo& info) { m_info = info; }

    // ============================================================================
    // Lab-only stage profiler (compile-time gated, zero overhead when disabled)
    // ============================================================================
#ifdef AESTRA_REVERB_PROFILE
public:
    enum class ProfileStage : uint8_t {
        kInputPrep = 0,
        kParamSmooth,
        kLFOControl,
        kEarlyReflections,
        kDiffuser,
        kModulationLFO,
        kFDNDelayRead,
        kFDNFeedbackMatrix,
        kPlatePostAllpass,
        kOutputMix,
        kStageCount
    };

    struct StageProfileData {
        uint64_t totalNs = 0;
        uint64_t sampleCount = 0;
    };

    void resetProfileData() {
        for (auto& s : m_profileData) {
            s.totalNs = 0;
            s.sampleCount = 0;
        }
    }

    const std::array<StageProfileData, static_cast<size_t>(ProfileStage::kStageCount)>& getProfileData() const {
        return m_profileData;
    }

    static const char* stageName(ProfileStage stage) {
        switch (stage) {
        case ProfileStage::kInputPrep: return "Input/Predelay";
        case ProfileStage::kParamSmooth: return "Parameter Smoothing";
        case ProfileStage::kLFOControl: return "LFO Normalize + Control";
        case ProfileStage::kEarlyReflections: return "Early Reflections";
        case ProfileStage::kDiffuser: return "Diffuser";
        case ProfileStage::kModulationLFO: return "Modulation/LFO";
        case ProfileStage::kFDNDelayRead: return "FDN Delay Read";
        case ProfileStage::kFDNFeedbackMatrix: return "FDN Feedback/Matrix";
        case ProfileStage::kPlatePostAllpass: return "Plate Post-Allpass";
        case ProfileStage::kOutputMix: return "Output/Mix";
        default: return "Unknown";
        }
    }

private:
#else
    // Dummy types for non-profile builds so member declaration is valid
    struct StageProfileData { uint64_t totalNs = 0; uint64_t sampleCount = 0; };
    enum class ProfileStage : uint8_t { kStageCount = 10 };
#endif

    // ============================================================================
    // Lab-only output-level diagnostics (compile-time gated, zero overhead when
    // disabled). The output is sanitized (NaN and denormals flushed to zero, and
    // any |value| >= 32 muted to zero as a blow-up guard), NOT clamped at +/-1 —
    // so these report sanitize peaks and a count of samples at or above unity
    // (headroom info), not a clip count.
    // ============================================================================
#ifdef AESTRA_REVERB_DIAGNOSTICS
public:
    struct OutputLevelDiagnostics {
        float preSanitizePeak = 0.0f;        // Peak |value| of the final mix before sanitize()
        float postSanitizePeak = 0.0f;       // Peak |value| of the output after sanitize()
        float wetOutputPeak = 0.0f;          // Peak |value| of the wet signal before the dry/wet mix
        uint64_t samplesAtOrAboveUnity = 0;  // Output samples with |value| >= 1.0 (headroom, not clipping)
        uint64_t totalSamples = 0;           // Total output samples processed
        float sourcePeak = 0.0f;             // Peak of the dry input source
    };

    void resetDiagnostics() {
        m_diagPreSanitizePeak = 0.0f;
        m_diagPostSanitizePeak = 0.0f;
        m_diagWetOutputPeak = 0.0f;
        m_diagSamplesAtOrAboveUnity = 0;
        m_diagTotalSamples = 0;
        m_diagSourcePeak = 0.0f;
    }

    void setSourcePeak(float peak) { m_diagSourcePeak = peak; }

    OutputLevelDiagnostics getOutputLevelDiagnostics() const {
        OutputLevelDiagnostics d;
        d.preSanitizePeak = m_diagPreSanitizePeak;
        d.postSanitizePeak = m_diagPostSanitizePeak;
        d.wetOutputPeak = m_diagWetOutputPeak;
        d.samplesAtOrAboveUnity = m_diagSamplesAtOrAboveUnity;
        d.totalSamples = m_diagTotalSamples;
        d.sourcePeak = m_diagSourcePeak;
        return d;
    }

private:
    float m_diagPreSanitizePeak = 0.0f;
    float m_diagPostSanitizePeak = 0.0f;
    float m_diagWetOutputPeak = 0.0f;
    uint64_t m_diagSamplesAtOrAboveUnity = 0;
    uint64_t m_diagTotalSamples = 0;
    float m_diagSourcePeak = 0.0f;
#endif

    // ============================================================================
    // Lab-only modulation trace (compile-time gated, zero overhead when disabled)
    // ============================================================================
#ifdef AESTRA_REVERB_MOD_TRACE
public:
    // Point the modulator at a caller-owned buffer. The engine appends each
    // per-line delay-read offset (fractional samples), interleaved by line
    // ([f0l0..f0l7, f1l0..], kFDNLineCount per frame), until the buffer fills.
    void beginModTrace(float* buffer, size_t capacity) {
        m_modTraceBuf = buffer;
        m_modTraceCap = capacity;
        m_modTracePos = 0;
    }
    size_t modTraceCount() const { return m_modTracePos; }

private:
    float* m_modTraceBuf = nullptr;
    size_t m_modTraceCap = 0;
    size_t m_modTracePos = 0;
#endif

    struct ModeConstants {
        std::array<uint32_t, kFDNLineCount> fdnBase{};
        float dampingScalar{1.0f};
        float modDepthScalar{1.0f};
        float diffusionScalar{1.0f};
        float decayScalar{1.0f};
    };

    struct ControlCache {
        float dampingCoeff{0.7f};   // unused by the loop since per-line damping; kept for freeze/diagnostics
        float lowDampAmount{0.45f};
        float highDecayRatio{0.5f}; // 8 kHz decay time / mid decay time, from Damping
        float lowDecayRatio{0.9f};  // decay time below ~110 Hz / mid decay time, per mode
        std::array<float, kFDNLineCount> lineDampingCoeffs{};   // each line's, scaled to its length
        std::array<float, kFDNLineCount> lineLowDampAmounts{};
        float diffusionG{0.7f};
        float modDepthSamples{2.5f};
        float wetToneCoeff{0.6f};
        float wetAirBlend{0.2f};
        float dryGain{0.0f};
        float wetGain{1.0f};
        float widthMain{1.7f};
        float widthCross{0.3f};
        int predelaySamples{0};
        bool modulationEnabled{true};
        bool diffusionEnabled{true};
        bool freezeActive{false};
        float lowCutCoeff{0.0f};   // one-pole HP alpha for Low Cut
        float highCutCoeff{1.0f};  // one-pole LP alpha for High Cut
        bool lowCutEnabled{false}; // true bypass below the bottom of the range
        bool highCutEnabled{false};// true bypass at the top of the range
        float earlyBlend{0.22f};  // early-to-late balance (0=late-dominant, 1=early-dominant)
        float attackShape{0.0f};  // envelope attack shape (0=soft, 1=hard/sharp)
        int predelaySyncDiv{0};   // 0=off, 1-6=note divisions
        int modCharacter{0};      // 0=Random, 1=Chorus, 2=Chaotic
        std::array<int, kFDNLineCount> lineLengths{};
        std::array<float, kFDNLineCount> feedbackGains{};
        std::array<float, kFDNLineCount> lfoSinInc{};
        std::array<float, kFDNLineCount> lfoCosInc{};
        std::array<float, kFDNLineCount> lfoSinInc2{};
        std::array<float, kFDNLineCount> lfoCosInc2{};
        // Chaotic-character phase increments (radians/sample), one per incommensurate
        // component. SR-normalized and Mod-Rate-driven; see kChaotic* constants.
        float chaoticIncA{0.0f};
        float chaoticIncB{0.0f};
        float chaoticIncC{0.0f};
        std::array<int, kDiffuserCount> diffuserLengths{};
        std::array<int, kEarlyTapCount> earlyDelayL{};
        std::array<int, kEarlyTapCount> earlyDelayR{};
        std::array<float, kEarlyTapCount> earlyGains{};
    };

    // decayScalar (last field) was rescaled when the decay became per band, so each mode's full-band T30 at the
    // default Decay matches the old one (the old in-loop filters silently shortened every tail by 0.39-0.65x).
    static ModeConstants constantsForMode(Mode mode) {
        switch (mode) {
        case Mode::Hall:
            return {{{2557, 2617, 2491, 2422, 2277, 2356, 2188, 2116}}, 1.18f, 0.64f, 0.96f, 0.857f};
        case Mode::Plate:
            return {{{1313, 1451, 1247, 1163, 1123, 1219, 1043, 977}}, 1.38f, 0.50f, 0.98f, 0.566f};
        case Mode::Cathedral:
            return {{{3117, 3217, 2991, 2882, 2777, 2856, 2688, 2616}}, 1.25f, 0.58f, 0.88f, 0.989f};
        case Mode::Chamber:
            return {{{1817, 1877, 1751, 1682, 1577, 1656, 1488, 1416}}, 1.15f, 0.52f, 0.90f, 0.71f};
        case Mode::BrightHall:
            return {{{2417, 2477, 2351, 2282, 2177, 2256, 2088, 2016}}, 1.10f, 0.70f, 1.02f, 0.849f};
        case Mode::Ambience:
            return {{{917, 977, 851, 782, 737, 816, 688, 616}}, 1.05f, 0.40f, 0.78f, 0.452f};
        case Mode::Scoring:
            return {{{2817, 2917, 2691, 2582, 2477, 2556, 2388, 2316}}, 1.22f, 0.62f, 0.92f, 0.931f};
        case Mode::SmoothPlate:
            return {{{1413, 1551, 1347, 1263, 1223, 1319, 1143, 1077}}, 1.42f, 0.48f, 0.94f, 0.561f};
        case Mode::Room:
        default:
            // Session 006: restore modDepthScalar from 0.15 to 0.45.
            // 0.15 made Room modulation effectively inaudible.
            return {{{1557, 1617, 1491, 1422, 1277, 1356, 1188, 1116}}, 1.22f, 0.45f, 0.82f, 0.612f};
        }
    }

    int modeIndex() const AESTRA_RT_NONBLOCKING {
        return std::clamp(static_cast<int>(std::round(getParameter(kMode) * static_cast<float>(kModeCount - 1))), 0, kModeCount - 1);
    }

    Mode currentMode() const AESTRA_RT_NONBLOCKING {
        return static_cast<Mode>(modeIndex());
    }

    float sizeScalar() const {
        return 0.1f + std::clamp(getParameter(kSize), 0.0f, 1.0f) * 1.9f;
    }

    static uint32_t maxFdnBaseForLine(size_t line) {
        uint32_t maxVal = 0;
        for (int m = 0; m < kModeCount; ++m) {
            maxVal = std::max(maxVal, constantsForMode(static_cast<Mode>(m)).fdnBase[line]);
        }
        return maxVal;
    }

    // Early-reflection tap times and gains. Hoisted to class scope from function-
    // local `static constexpr`: Clang refuses ANY static local inside a function
    // annotated AESTRA_RT_NONBLOCKING, because thread-safe static initialisation
    // is a guard variable, and a guard on an audio-thread path is a lock. These
    // were compile-time constants either way, so hoisting them changes nothing
    // about the generated code -- it only removes the guard the compiler is
    // right to refuse.
    // Control-rate block interval for parameter smoothing. Hoisted for the same
    // reason as the tap tables: a static local is a guard variable, and a guard
    // on the audio thread is a lock, however constexpr the value is.
    inline static constexpr uint32_t kSmoothBlock = 4;

    inline static constexpr std::array<float, kEarlyTapCount> kTapMs = {
        5.1f, 7.9f, 11.3f, 13.7f, 17.1f, 19.9f, 23.5f, 29.7f, 34.1f, 41.9f, 53.3f, 67.7f
    };
    inline static constexpr std::array<float, kEarlyTapCount> kTapGain = {
        0.34f, -0.24f, 0.21f, 0.18f, -0.16f, 0.14f, -0.12f, 0.105f, 0.092f, -0.078f, 0.062f, -0.052f
    };

    void updateControlCache(ControlCache& cache,
                            const std::array<float, kParamCount>& smoothedParams,
                            const ModeConstants& constants,
                            Mode mode,
                            float sampleScale) const AESTRA_RT_NONBLOCKING {
        const float sr = static_cast<float>(m_sampleRate);
        const float size = 0.1f + std::clamp(smoothedParams[kSize], 0.0f, 1.0f) * 1.9f;
        const float decayTime = (0.3f + smoothedParams[kDecay] * 9.7f) * constants.decayScalar;
        const float dampingParam = std::clamp(smoothedParams[kDamping], 0.0f, 1.0f);
        const float damping = std::clamp(dampingParam * constants.dampingScalar, 0.0f, 0.98f);
        // 'damping' is the one-pole pole position at the 44.1k reference rate.
        // Re-pitch the pole for the actual sample rate (pole' = pole^(refSR/sr))
        // so the damping filter's cutoff stays fixed in Hz: without this the
        // cutoff scales with the sample rate and T60 drifts ~25% at 96k for
        // identical parameters. Identity at the reference rate by construction.
        const float dampingPole =
            damping <= 0.0f ? 0.0f : std::pow(damping, kReferenceSampleRate / sr);
        cache.dampingCoeff = 1.0f - dampingPole;
        // Damping sets how much faster the top decays than the mids: 0 -> same (1.0), 0.98 -> ~0.13x at 8 kHz.
        cache.highDecayRatio = VerbDecay::highRatio(damping);

        // Per-mode low-end decay, as a ratio of the mid decay time (see the per-line damping below).
        cache.lowDecayRatio = VerbDecay::lowRatio(static_cast<int>(mode));

        // Per-mode tone cutoff
        float toneCutHz;
        switch (mode) {
            case Mode::Hall:       toneCutHz = 8600.0f - dampingParam * 2300.0f; break;
            case Mode::Plate:      toneCutHz = 9300.0f - dampingParam * 1800.0f; break;
            case Mode::Cathedral:  toneCutHz = 8200.0f - dampingParam * 2500.0f; break;
            case Mode::Chamber:    toneCutHz = 9000.0f - dampingParam * 2100.0f; break;
            case Mode::BrightHall: toneCutHz = 10500.0f - dampingParam * 1800.0f; break;
            case Mode::Ambience:   toneCutHz = 10000.0f - dampingParam * 2000.0f; break;
            case Mode::Scoring:    toneCutHz = 8400.0f - dampingParam * 2400.0f; break;
            case Mode::SmoothPlate:toneCutHz = 9100.0f - dampingParam * 1900.0f; break;
            default:               toneCutHz = 9600.0f - dampingParam * 3000.0f; break;
        }
        cache.wetToneCoeff = 1.0f - std::exp(-kTwoPi * std::clamp(toneCutHz, 4800.0f, 14000.0f) / sr);

        // Per-mode air blend
        switch (mode) {
            case Mode::Hall:       cache.wetAirBlend = 0.21f; break;
            case Mode::Plate:      cache.wetAirBlend = 0.18f; break;
            case Mode::Cathedral:  cache.wetAirBlend = 0.19f; break;
            case Mode::Chamber:    cache.wetAirBlend = 0.17f; break;
            case Mode::BrightHall: cache.wetAirBlend = 0.24f; break;
            case Mode::Ambience:   cache.wetAirBlend = 0.16f; break;
            case Mode::Scoring:    cache.wetAirBlend = 0.20f; break;
            case Mode::SmoothPlate:cache.wetAirBlend = 0.18f; break;
            default:               cache.wetAirBlend = 0.15f; break;
        }

        const float predelayMs = std::clamp(smoothedParams[kPredelayMs], 0.0f, 1.0f) * kMaxPredelayMs;
        cache.predelaySamples = std::clamp(static_cast<int>(std::round((predelayMs / 1000.0f) * sr)),
                                           0, std::max(0, m_maxPredelaySamples));

        cache.diffusionG = std::clamp(smoothedParams[kDiffusion] * 0.74f * constants.diffusionScalar, 0.0f, 0.78f);
        cache.diffusionEnabled = cache.diffusionG > 0.0001f;

        const float modRateScalar = smoothedParams[kModRate] * 2.0f;
        // Depth re-range after the SIMD LFO argument-swap fix. The historical
        // linear multipliers (Session 006: 5.0 -> 7.0) were tuned against the
        // broken modulator, which ran at sr/4 instead of sub-Hz — what was
        // audible then was the FM artifact, not chorusing. With the real
        // modulator, x7 measured 0.18 cents of pitch motion at the default
        // depth and only 0.9 cents at MAX (audibility ~2-5 cents), and gave no
        // small-room mode smearing (47 dB -> 46 dB ring prominence).
        // The measured wobble-vs-depth response is strongly superlinear, so a
        // linear multiplier cannot make the default audible without pushing
        // max into flange territory (x24: max 10.2 cents). A compressive knob
        // curve (depth^0.6 x 12.5) lands: default (0.14) 0.46 cents (present,
        // subtle), 0.6 depth ~1.9 cents, max 3.9 cents — classic hall chorus,
        // not flange (all measured, 1 kHz zero-crossing wobble p5..p95).
        // Max read offset is 12.5 x 0.70 (largest mode scalar) = +/-8.75 smp;
        // the logicalFdnLength margin (28) covers it with room to spare, and
        // the minimum length (100) keeps the shortest modulated delay clear of
        // the write head. pow() runs at control rate, not per sample.
        // Default depth retuned 0.14 -> 0.07 (owner-confirmed by ear). The
        // audible "tremolo/sheet" was the FDN's narrow peaks/notches being MOVED
        // across sustained source harmonics by the LFO (individual harmonics
        // swing even though the broadband tail loudness barely changes). Measured
        // per-harmonic swing dropped from ~2.7 dB (Plate) / ~2.3 dB (Room) at 0.14
        // to ~2.0 / ~1.7 dB at 0.07 — below the tremolo audibility knee — while
        // still smearing the static modes (swing at depth 0 collapses to ~0.1 dB,
        // re-exposing the ring). See labs/reverb/tremolo/. Higher settings remain
        // available for anyone who wants overt motion.
        const float depthParam = std::clamp(smoothedParams[kModDepth], 0.0f, 1.0f);
        const float depthCurve = depthParam <= 0.0f ? 0.0f : std::pow(depthParam, 0.6f);
        // A floor of slow delay movement under Mod Depth: eight lines can't hold enough resonances to overlap
        // (Hall ~0.4/Hz, each ~0.7 Hz wide), so a still network rings at each. 3.5 samples (~1 cent at most)
        // smears them; it fades in over the first 5% of the control, so Depth 0 is still fully static.
        constexpr float kModFloorSamples = 3.5f;
        const float floorAmount = std::min(1.0f, depthParam / 0.05f);
        cache.modDepthSamples =
            kModFloorSamples * sampleScale * floorAmount + depthCurve * 12.5f * constants.modDepthScalar;
        cache.modulationEnabled = cache.modDepthSamples > 0.0001f && modRateScalar > 0.0001f;

        const float width = std::clamp(smoothedParams[kWidth], 0.0f, 1.0f);
        cache.widthMain = 1.0f + width;
        cache.widthCross = 1.0f - width;

        const float mix = std::clamp(smoothedParams[kMix], 0.0f, 1.0f);
        const float mixAngle = mix * (kTwoPi * 0.25f);
        cache.dryGain = std::cos(mixAngle);
        cache.wetGain = std::sin(mixAngle);

        for (size_t line = 0; line < kFDNLineCount; ++line) {
            cache.lineLengths[line] = logicalFdnLength(line, constants, sampleScale, size);
            const float delaySeconds = static_cast<float>(cache.lineLengths[line]) / sr;
            cache.feedbackGains[line] = std::pow(10.0f, -3.0f * delaySeconds / std::max(0.1f, decayTime));

            const float inc = (kTwoPi * kLfoBaseRates[line] * modRateScalar) / sr;
            cache.lfoSinInc[line] = std::sin(inc);
            cache.lfoCosInc[line] = std::cos(inc);

            const float inc2 = (kTwoPi * kLfoSecondaryRates[line] * modRateScalar) / sr;
            cache.lfoSinInc2[line] = std::sin(inc2);
            cache.lfoCosInc2[line] = std::cos(inc2);
        }

        // Frequency-dependent decay, per line (Jot). The damping low-pass and low shelf used to remove a FIXED
        // amount every pass (the shelf -5 dB a pass) whatever Decay or line length: the decay peaked at 500 Hz
        // (lows 0.33-0.49x, 2 kHz 0.31-0.60x, 8 kHz ~0.1x), so long tails collapsed into a metallic mid ring.
        // Now mid decay = Decay, lows = lowDecayRatio of it, 8 kHz = highDecayRatio of it, each line's per-pass
        // loss derived from its own length so all eight decay alike (ReverbDecayBalanceTest).
        {
            const float t60 = std::max(0.1f, decayTime);
            const float hfFreq = std::min(8000.0f, 0.45f * sr);
            const float w = kTwoPi * hfFreq / sr;
            const float cosW = std::cos(w);
            for (size_t line = 0; line < kFDNLineCount; ++line) {
                const float lineSeconds = static_cast<float>(cache.lineLengths[line]) / sr;
                // Extra loss per pass beyond the broadband feedback gain, for a band whose decay is ratio * t60.
                const auto extraGain = [&](float ratio) {
                    if (ratio >= 1.0f) return 1.0f;
                    return std::pow(10.0f, -3.0f * lineSeconds * (1.0f / (std::max(0.02f, ratio) * t60) - 1.0f / t60));
                };
                // One-pole low-pass y += c(x - y), unity at DC; choose its pole p = 1 - c so |H| = a at hfFreq:
                // a²(1 - 2p·cos w + p²) = (1 - p)²  ->  (a²-1)p² + 2(1 - a²cos w)p + (a²-1) = 0, root in [0, 1).
                const float a = extraGain(cache.highDecayRatio);
                float pole = 0.0f;
                if (a < 0.9999f) {
                    const float qa = a * a - 1.0f;
                    const float qb = 2.0f * (1.0f - a * a * cosW);
                    const float disc = std::max(0.0f, qb * qb - 4.0f * qa * qa);
                    pole = std::clamp((-qb + std::sqrt(disc)) / (2.0f * qa), 0.0f, 0.999f);
                }
                cache.lineDampingCoeffs[line] = 1.0f - pole;
                // Low shelf: feedback - amount·LP110(feedback), so its gain below ~110 Hz is 1 - amount.
                cache.lineLowDampAmounts[line] = 1.0f - extraGain(cache.lowDecayRatio);
            }
        }

        // Chaotic-character oscillator: three incommensurate low-frequency
        // components, base rate scaled by Mod Rate and normalized by sample rate.
        // Advanced once per sample (not once per line) so the frequency is
        // sample-rate-independent and stays well below 10 Hz.
        const float chaoticHz = kChaoticBaseHz * modRateScalar;
        cache.chaoticIncA = (kTwoPi * chaoticHz) / sr;
        cache.chaoticIncB = (kTwoPi * chaoticHz * kChaoticRatioB) / sr;
        cache.chaoticIncC = (kTwoPi * chaoticHz * kChaoticRatioC) / sr;

        // Freeze: make the feedback loop lossless so the tail sustains
        // indefinitely. Unity feedback gains alone are NOT enough — the
        // in-loop damping low-pass and the low-damp shelf subtraction each
        // bleed energy every pass (measured ~22 dB decay over 6 s). Damping
        // coeff 1.0 makes the LP transparent (state snaps to input) and
        // lowDampAmount 0 disables the shelf, leaving only the orthogonal
        // feedback matrix in the loop.
        cache.freezeActive = smoothedParams[kFreeze] > 0.5f;
        if (cache.freezeActive) {
            cache.feedbackGains.fill(1.0f);
            cache.dampingCoeff = 1.0f;
            cache.lowDampAmount = 0.0f;
            cache.lineDampingCoeffs.fill(1.0f);
            cache.lineLowDampAmounts.fill(0.0f);
            // Freeze the modulation as well: with modulation active the
            // fractional cubic-Hermite delay reads are not energy-exact and
            // the unity loop slowly GROWS (~+1 dB/s measured). Zero modulation
            // makes every read integer-exact, so the loop is truly lossless
            // and the frozen tail holds level indefinitely.
            cache.modulationEnabled = false;
        }

        for (size_t stage = 0; stage < kDiffuserCount; ++stage) {
            cache.diffuserLengths[stage] = logicalDiffuserLength(stage, sampleScale, size);
        }

        // Hall wants a dense front edge, not an obvious second echo before the tail blooms.
        // Per-mode early reflection spread and level
        float modeSpread;
        float modeLevel;
        switch (mode) {
            case Mode::Hall:       modeSpread = 1.14f; modeLevel = 0.42f; break;
            case Mode::Plate:      modeSpread = 0.55f; modeLevel = 0.40f; break;
            case Mode::Cathedral:  modeSpread = 1.28f; modeLevel = 0.38f; break;
            case Mode::Chamber:    modeSpread = 0.90f; modeLevel = 0.52f; break;
            case Mode::BrightHall: modeSpread = 1.10f; modeLevel = 0.44f; break;
            case Mode::Ambience:   modeSpread = 0.65f; modeLevel = 0.72f; break;
            case Mode::Scoring:    modeSpread = 1.22f; modeLevel = 0.40f; break;
            case Mode::SmoothPlate:modeSpread = 0.58f; modeLevel = 0.42f; break;
            default:               modeSpread = 0.82f; modeLevel = 0.68f; break;
        }
        const float sizeTerm = std::sqrt(std::max(0.1f, size));
        const int ringSize = static_cast<int>(m_earlyL.size());
        const int maxDelay = std::max(1, ringSize - 1);
        for (size_t tap = 0; tap < kEarlyTapCount; ++tap) {
            const int delay = std::clamp(
                static_cast<int>(std::round(kTapMs[tap] * modeSpread * sizeTerm * sr / 1000.0f)),
                1,
                maxDelay
            );
            const int decorrelate = static_cast<int>((tap % 3U) + 1U);
            cache.earlyDelayL[tap] = delay;
            cache.earlyDelayR[tap] = std::min(maxDelay, delay + decorrelate);
            cache.earlyGains[tap] = kTapGain[tap] * modeLevel;
        }

        // Post-reverb EQ: Low Cut (one-pole HP) and High Cut (one-pole LP).
        // Both use the SAME logarithmic mapping as getParameterDisplay so the
        // knob reads the true cutoff. (The DSP previously used 20*1000^v
        // clamped to 2000 Hz while the display showed 20*100^v — the knob
        // lied by up to 3.2x and its top third was a clamped dead zone.)
        // Low Cut: 20 Hz (0.0) to 2000 Hz (1.0), logarithmic
        const float lowCutParam = std::clamp(smoothedParams[kLowCut], 0.0f, 1.0f);
        const float lowCutHz = 20.0f * std::pow(100.0f, lowCutParam);
        cache.lowCutCoeff = 1.0f - std::exp(-kTwoPi * std::clamp(lowCutHz, 20.0f, 2000.0f) / sr);
        // True bypass at the bottom of the range (the filter state still
        // tracks the signal so engaging is click-free).
        cache.lowCutEnabled = lowCutParam > 0.001f;

        // High Cut: 200 Hz (0.0) to 20000 Hz (1.0), logarithmic
        const float highCutParam = std::clamp(smoothedParams[kHighCut], 0.0f, 1.0f);
        const float highCutHz = highCutParam > 0.999f ? 20000.0f : 200.0f * std::pow(100.0f, highCutParam);
        // One-pole LP: alpha = 1 - exp(-2*pi*fc/fs)
        cache.highCutCoeff = 1.0f - std::exp(-kTwoPi * std::clamp(highCutHz, 200.0f, 20000.0f) / sr);
        cache.highCutEnabled = highCutParam < 0.999f;

        // Attack: early-to-late balance. 0=late-dominant (default), 1=early-dominant
        cache.earlyBlend = std::clamp(smoothedParams[kAttack], 0.0f, 1.0f);

        // Shape: attack envelope shape. 0=soft onset, 1=hard/sharp onset
        cache.attackShape = std::clamp(smoothedParams[kShape], 0.0f, 1.0f);

        // Predelay sync division
        cache.predelaySyncDiv = std::clamp(
            static_cast<int>(std::round(smoothedParams[kPredelaySync] * static_cast<float>(kPredelaySyncCount - 1))),
            0, kPredelaySyncCount - 1);

        // When tempo sync is active, resolve the BPM-synced predelay here at
        // control rate instead of recomputing (BPM load + divide + round) every
        // sample in the hot loop — the tempo only changes at control rate. The
        // per-sample path then just reads cache.predelaySamples.
        if (cache.predelaySyncDiv > 0) {
            const float bpm = std::clamp(m_bpm.load(std::memory_order_relaxed), 20.0f, 999.0f);
            const float beatSeconds = 60.0f / bpm;
            // Division: 1=1/16, 2=1/8, 3=1/4, 4=1/2, 5=1bar, 6=2bars
            const float divRatio = static_cast<float>(1 << (cache.predelaySyncDiv - 1)) / 4.0f;
            cache.predelaySamples = std::clamp(
                static_cast<int>(std::round(beatSeconds * divRatio * sr)),
                0, std::max(0, m_maxPredelaySamples));
        }

        // Modulation character: 0=Random, 1=Chorus, 2=Chaotic
        cache.modCharacter = std::clamp(
            static_cast<int>(std::round(smoothedParams[kModCharacter] * static_cast<float>(kModCharacterCount - 1))),
            0, kModCharacterCount - 1);
    }

    void prepareDelayLines(bool randomizeLfos) {
        const float sampleScale = static_cast<float>(m_sampleRate) / kReferenceSampleRate;

        m_maxPredelaySamples = std::max(1, static_cast<int>(std::ceil(m_sampleRate * 0.5)));
        const uint32_t predelayPow2 = nextPowerOfTwo(static_cast<uint32_t>(m_maxPredelaySamples) + 1);
        m_predelayL.assign(static_cast<size_t>(predelayPow2), 0.0f);
        m_predelayR.assign(static_cast<size_t>(predelayPow2), 0.0f);
        m_predelayMask = static_cast<int>(predelayPow2) - 1;

        for (size_t line = 0; line < kFDNLineCount; ++line) {
            const int maxLength = std::max(
                128,
                static_cast<int>(std::ceil(maxFdnBaseForLine(line) * sampleScale * 2.0f)) + 64
            );
            const uint32_t pow2Size = nextPowerOfTwo(static_cast<uint32_t>(maxLength));
            m_delayLines[line].assign(static_cast<size_t>(pow2Size), 0.0f);
            m_delayLineMasks[line] = static_cast<int>(pow2Size) - 1;
            m_delayLengths[line] = std::min(maxLength - 2, std::max(100, maxLength / 2));
        }

        for (size_t stage = 0; stage < kDiffuserCount; ++stage) {
            const int maxLength = std::max(
                2,
                static_cast<int>(std::ceil(kBaseDiffuserLengths[stage] * sampleScale * 2.0f)) + 8
            );
            const uint32_t pow2Size = nextPowerOfTwo(static_cast<uint32_t>(maxLength));
            m_diffuserLengths[stage] = maxLength / 2;
            m_diffuserL[stage].assign(static_cast<size_t>(pow2Size), 0.0f);
            m_diffuserR[stage].assign(static_cast<size_t>(pow2Size), 0.0f);
            m_diffuserMasks[stage] = static_cast<int>(pow2Size) - 1;
        }

        for (size_t stage = 0; stage < kPlatePostAllpassCount; ++stage) {
            const int maxLength = std::max(
                2,
                static_cast<int>(std::ceil(kPlatePostAllpassLengths[stage] * sampleScale)) + 4
            );
            const uint32_t pow2Size = nextPowerOfTwo(static_cast<uint32_t>(maxLength));
            m_platePostL[stage].assign(static_cast<size_t>(pow2Size), 0.0f);
            m_platePostR[stage].assign(static_cast<size_t>(pow2Size), 0.0f);
            m_platePostDelayLengths[stage] = maxLength;
            m_platePostMasks[stage] = static_cast<int>(pow2Size) - 1;
        }

        const int earlyMaxSamples = std::max(2, static_cast<int>(std::ceil(m_sampleRate * 0.14)));
        const uint32_t earlyPow2 = nextPowerOfTwo(static_cast<uint32_t>(earlyMaxSamples));
        m_earlyL.assign(static_cast<size_t>(earlyPow2), 0.0f);
        m_earlyR.assign(static_cast<size_t>(earlyPow2), 0.0f);
        m_earlyMask = static_cast<int>(earlyPow2) - 1;

        const float sr = static_cast<float>(m_sampleRate);

        // Session 004: precompute per-mode mud HP filter coefficients (one-pole)
        for (size_t m = 0; m < kModeCount; ++m) {
            const float omega = kTwoPi * kMudHpCutoffHz[m] / sr;
            m_mudHpCoeff[m] = std::exp(-omega);
        }

        clearBuffers(randomizeLfos);
    }

    void clearBuffers(bool randomizeLfos) {
        for (auto& b : m_delayLines) std::fill(b.begin(), b.end(), 0.0f);
        for (auto& b : m_diffuserL) std::fill(b.begin(), b.end(), 0.0f);
        for (auto& b : m_diffuserR) std::fill(b.begin(), b.end(), 0.0f);
        for (auto& b : m_platePostL) std::fill(b.begin(), b.end(), 0.0f);
        for (auto& b : m_platePostR) std::fill(b.begin(), b.end(), 0.0f);
        std::fill(m_earlyL.begin(), m_earlyL.end(), 0.0f);
        std::fill(m_earlyR.begin(), m_earlyR.end(), 0.0f);
        std::fill(m_predelayL.begin(), m_predelayL.end(), 0.0f);
        std::fill(m_predelayR.begin(), m_predelayR.end(), 0.0f);
        m_delayPos.fill(0);
        m_diffuserPos.fill(0);
        m_platePostPos.fill(0);
        m_dampingState.fill(0.0f);
        m_lowDampState.fill(0.0f);
        m_predelayPos = 0;
        m_earlyPos = 0;

        m_chaoticPhaseA = 0.0f;
        m_chaoticPhaseB = 0.0f;
        m_chaoticPhaseC = 0.0f;
        // Start non-dormant: the first block always processes so a just-prepared
        // instance can build a tail even if its opening samples are quiet.
        m_tailEnv = 1.0f;
        m_silentSamples = 0;
        m_sleepFaded = false;

        if (randomizeLfos) {
            std::mt19937 rng{0xAE57A000u}; // deterministic seed for reproducible tests
            std::uniform_real_distribution<float> dist(0.0f, kTwoPi);
            // Seed the quadrature oscillators at random initial phases. The phases
            // are only needed here; the oscillators carry themselves forward by
            // rotation, so no per-sample phase accumulator is kept. Draw order is
            // preserved (all primary phases, then all secondary, then the random
            // states) so Random/Chorus stay bit-identical to before this change.
            std::array<float, kFDNLineCount> phase1{}, phase2{};
            for (auto& p : phase1) p = dist(rng);
            for (auto& p : phase2) p = dist(rng);
            for (size_t line = 0; line < kFDNLineCount; ++line) {
                m_lfoSin[line] = std::sin(phase1[line]);
                m_lfoCos[line] = std::cos(phase1[line]);
                m_lfoSin2[line] = std::sin(phase2[line]);
                m_lfoCos2[line] = std::cos(phase2[line]);
            }
            std::uniform_int_distribution<uint32_t> stateDist(1U, 0x7fffffffU);
            for (auto& state : m_randomState) state = stateDist(rng);
        } else {
            // Non-randomizing path (e.g. state load on a fresh instance): start the
            // quadrature oscillators at phase 0, matching the prior behavior.
            m_lfoSin.fill(0.0f);
            m_lfoCos.fill(1.0f);
            m_lfoSin2.fill(0.0f);
            m_lfoCos2.fill(1.0f);
        }
        m_randomMod.fill(0.0f);
        m_randomTarget.fill(0.0f);
        m_randomCounter.fill(0);

        m_wetToneStateL = 0.0f;
        m_wetToneStateR = 0.0f;
        m_mudHpStateL = 0.0f;
        m_mudHpStateR = 0.0f;
        m_lowCutStateL = 0.0f;
        m_lowCutStateR = 0.0f;
        m_highCutStateL = 0.0f;
        m_highCutStateR = 0.0f;
    }

    void copyDry(const float* const* inputs, float** outputs, uint32_t numInputChannels,
                 uint32_t numOutputChannels, uint32_t numFrames) const {
        for (uint32_t ch = 0; ch < numOutputChannels; ++ch) {
            if (outputs[ch] && ch < numInputChannels && inputs[ch]) {
                std::memcpy(outputs[ch], inputs[ch], numFrames * sizeof(float));
            } else if (outputs[ch]) {
                std::memset(outputs[ch], 0, numFrames * sizeof(float));
            }
        }
    }

    float readDelayLine(const float* buffer, int mask, int writePos, float delaySamples) const {
        if (mask <= 0) return 0.0f;

        float readPosF = static_cast<float>(writePos) - delaySamples;
        int readPosI = static_cast<int>(readPosF);
        float frac = readPosF - static_cast<float>(readPosI);
        if (frac < 0.0f) {
            frac += 1.0f;
            --readPosI;
        }
        readPosI &= mask;

        if (Aestra::Audio::DSP::ReverbSIMD::g_forceLinearInterpolation) {
            const int i2 = (readPosI + 1) & mask;
            return buffer[static_cast<size_t>(readPosI)] * (1.0f - frac) +
                   buffer[static_cast<size_t>(i2)] * frac;
        } else {
            const int i0 = (readPosI - 1) & mask;
            const int i2 = (readPosI + 1) & mask;
            const int i3 = (readPosI + 2) & mask;
            return Aestra::Audio::DSP::ReverbSIMD::cubicHermite(
                buffer[static_cast<size_t>(i0)],
                buffer[static_cast<size_t>(readPosI)],
                buffer[static_cast<size_t>(i2)],
                buffer[static_cast<size_t>(i3)],
                frac);
        }
    }

    int logicalFdnLength(size_t line, const ModeConstants& constants, float sampleScale, float size) const {
        const int maxSize = static_cast<int>(m_delayLines[line].size());
        // Margin covers the deepest modulated Hermite read: max LFO offset
        // (24 x 0.70 mode scalar = +/-16.8 samples) plus the interpolator's
        // extra tap behind the read point, with slack. Was 12, sized for the
        // old x7 depth multiplier.
        return std::clamp(
            static_cast<int>(std::round(constants.fdnBase[line] * sampleScale * size)),
            100,
            std::max(100, maxSize - 28)
        );
    }

    int logicalDiffuserLength(size_t stage, float sampleScale, float size) const {
        const int maxSize = static_cast<int>(m_diffuserL[stage].size());
        return std::clamp(
            static_cast<int>(std::round(kBaseDiffuserLengths[stage] * sampleScale * size)),
            1,
            std::max(1, maxSize - 1)
        );
    }

    void processEarlyReflections(float left, float right, const ControlCache& control,
                                 float& earlyL, float& earlyR, int& pos) {
        if (m_earlyMask <= 0) return;

        const int mask = m_earlyMask;
        pos &= mask;

        m_earlyL[static_cast<size_t>(pos)] = left;
        m_earlyR[static_cast<size_t>(pos)] = right;

        for (size_t tap = 0; tap < kEarlyTapCount; ++tap) {
            const int readL = (pos - control.earlyDelayL[tap]) & mask;
            const int readR = (pos - control.earlyDelayR[tap]) & mask;
            const float gain = control.earlyGains[tap];
            earlyL += m_earlyL[static_cast<size_t>(readL)] * gain +
                      m_earlyR[static_cast<size_t>(readR)] * gain * 0.28f;
            earlyR += m_earlyR[static_cast<size_t>(readR)] * gain -
                      m_earlyL[static_cast<size_t>(readL)] * gain * 0.22f;
        }

        pos = (pos + 1) & mask;
    }

    void processDiffusers(float& left, float& right, const ControlCache& control,
                          std::array<int, kDiffuserCount>& pos) {
        for (size_t stage = 0; stage < kDiffuserCount; ++stage) {
            auto& bufL = m_diffuserL[stage];
            auto& bufR = m_diffuserR[stage];
            if (bufL.empty() || bufR.empty()) continue;

            const int mask = m_diffuserMasks[stage];
            const int len = control.diffuserLengths[stage];
            int p = pos[stage] & mask;
            const int readP = (p - len) & mask;

            const float delayedL = bufL[static_cast<size_t>(readP)];
            const float delayedR = bufR[static_cast<size_t>(readP)];
            const float yL = delayedL - control.diffusionG * left;
            const float yR = delayedR - control.diffusionG * right;
            bufL[static_cast<size_t>(p)] = left + control.diffusionG * yL;
            bufR[static_cast<size_t>(p)] = right + control.diffusionG * yR;
            left = yL;
            right = yR;
            pos[stage] = (p + 1) & mask;
        }
    }

    void processPlatePostAllpass(float& left, float& right,
                                 std::array<int, kPlatePostAllpassCount>& pos) {
        const float g = 0.32f;
        for (size_t stage = 0; stage < kPlatePostAllpassCount; ++stage) {
            auto& bufL = m_platePostL[stage];
            auto& bufR = m_platePostR[stage];
            if (bufL.empty() || bufR.empty()) continue;

            const int mask = m_platePostMasks[stage];
            const int delayLength = m_platePostDelayLengths[stage];
            const int p = pos[stage] & mask;
            const int readP = (p - delayLength) & mask;

            const float delayedL = bufL[static_cast<size_t>(readP)];
            const float delayedR = bufR[static_cast<size_t>(readP)];
            const float yL = delayedL - g * left;
            const float yR = delayedR - g * right;
            bufL[static_cast<size_t>(p)] = left + g * yL;
            bufR[static_cast<size_t>(p)] = right + g * yR;
            left = yL;
            right = yR;
            pos[stage] = (p + 1) & mask;
        }
    }

    // The per-mode "box cut" peaking EQs (-2.5..-3.5 dB at 400-550 Hz, 1.1-1.25 kHz on the plates) and plate's
    // -5.5 dB cut at 620 Hz "to tame metallic ringing" are gone: they treated the mid-peaked decay (see the
    // per-line damping), which no longer exists, and on a balanced tail they only carved a hole in the mids.
    void processWetVoicing(float& left, float& right, Mode mode, const ControlCache& control) {
        (void)mode;
        m_wetToneStateL += control.wetToneCoeff * (left - m_wetToneStateL);
        m_wetToneStateR += control.wetToneCoeff * (right - m_wetToneStateR);
        left = m_wetToneStateL + (left - m_wetToneStateL) * control.wetAirBlend;
        right = m_wetToneStateR + (right - m_wetToneStateR) * control.wetAirBlend;

        left = sanitize(left);
        right = sanitize(right);
    }

    static int wrapIndex(int index, int size) {
        if (size <= 0) return 0;
        index %= size;
        if (index < 0) index += size;
        return index;
    }

    static float sanitize(float value) {
        if (value != value || value <= -32.0f || value >= 32.0f ||
            (value > -1.0e-20f && value < 1.0e-20f)) {
            return 0.0f;
        }
        return value;
    }

    // Session 006: restored for random modulation component.
    static float nextRandomBipolar(uint32_t& state) {
        state = state * 1664525u + 1013904223u;
        const float normalized = static_cast<float>((state >> 8) & 0x00ffffffu) / static_cast<float>(0x00ffffffu);
        return normalized * 2.0f - 1.0f;
    }

    static void normalizeOscillator(float& s, float& c) {
        const float mag2 = s * s + c * c;
        if (mag2 > 0.25f && mag2 < 4.0f) {
            const float scale = 1.0f / std::sqrt(mag2);
            s *= scale;
            c *= scale;
        } else {
            s = 0.0f;
            c = 1.0f;
        }
    }

    // Compute peaking EQ coefficients (b0,b1,b2,a1,a2 with a0 normalized to 1).
    // dbGain: positive = boost, negative = cut.  Q: bandwidth at -3dB (or -dBgain/2 for peaking).
    // Uses standard RBJ Audio EQ Cookbook formula (same equation works for boost and cut).
    PluginInfo m_info;
    double m_sampleRate = 48000.0;

    // SIMD capability, resolved once on the preparing thread (see
    // resolveSimdCapabilities). Plain bools rather than function-local statics:
    // the statics carried a thread-safe-initialisation guard, and their
    // initializer called CPUDetection::get() -- itself a guarded singleton whose
    // constructor runs __cpuid/__cpidex/xgetbv. The first audio-thread pass
    // through process() therefore took two guard variables and a CPUID, which is
    // a VM exit on a virtualised host and unbounded work on the callback.
    // initialize() already runs off the audio thread and is the established
    // place for one-time setup. See issue #1009.
    //
    // These are written before the instance is published to the audio thread and
    // only read afterwards, so a plain bool is sound: no concurrent write, so no
    // atomic needed.
    bool m_useAVX2 = false;
    bool m_useSSE = false;

    std::atomic<bool> m_active{false};
    std::array<float, kParamCount> m_smoothedParams{};

    std::array<std::vector<float>, kFDNLineCount> m_delayLines;
    std::array<int, kFDNLineCount> m_delayLineMasks{};
    std::array<int, kFDNLineCount> m_delayLengths{};
    std::array<int, kFDNLineCount> m_delayPos{};
    std::array<float, kFDNLineCount> m_dampingState{};
    std::array<float, kFDNLineCount> m_lowDampState{};
    std::array<float, kFDNLineCount> m_lfoSin{};
    std::array<float, kFDNLineCount> m_lfoCos{};
    std::array<float, kFDNLineCount> m_lfoSin2{};
    std::array<float, kFDNLineCount> m_lfoCos2{};
    std::array<float, kFDNLineCount> m_randomMod{};
    std::array<float, kFDNLineCount> m_randomTarget{};
    std::array<int, kFDNLineCount> m_randomCounter{};
    std::array<uint32_t, kFDNLineCount> m_randomState{};

    std::array<std::vector<float>, kDiffuserCount> m_diffuserL;
    std::array<std::vector<float>, kDiffuserCount> m_diffuserR;
    std::array<int, kDiffuserCount> m_diffuserLengths{};
    std::array<int, kDiffuserCount> m_diffuserMasks{};
    std::array<int, kDiffuserCount> m_diffuserPos{};

    std::array<std::vector<float>, kPlatePostAllpassCount> m_platePostL;
    std::array<std::vector<float>, kPlatePostAllpassCount> m_platePostR;
    std::array<int, kPlatePostAllpassCount> m_platePostDelayLengths{};
    std::array<int, kPlatePostAllpassCount> m_platePostMasks{};
    std::array<int, kPlatePostAllpassCount> m_platePostPos{};

    std::vector<float> m_earlyL;
    std::vector<float> m_earlyR;
    int m_earlyMask = 0;
    int m_earlyPos = 0;

    std::vector<float> m_predelayL;
    std::vector<float> m_predelayR;
    int m_maxPredelaySamples = 1;
    int m_predelayMask = 0;
    int m_predelayPos = 0;

    // Session 012: gentle peaking EQ to tame Plate metallic ringing (~562 Hz).
    // Coefficients precomputed at init; only applied in Plate/SmoothPlate mode.
    float m_wetToneStateL = 0.0f;
    float m_wetToneStateR = 0.0f;
    // Session 004: mud cleanup one-pole HP filter state
    std::array<float, kModeCount> m_mudHpCoeff{};  // per-mode alpha coefficients
    float m_mudHpStateL = 0.0f;
    float m_mudHpStateR = 0.0f;
    // Post-reverb EQ state (Low Cut / High Cut one-pole filters)
    float m_lowCutStateL = 0.0f;
    float m_lowCutStateR = 0.0f;
    float m_highCutStateL = 0.0f;
    float m_highCutStateR = 0.0f;

    // Predelay sync: BPM for tempo-synced predelay
    std::atomic<float> m_bpm{120.0f};

    // Mod character: random modulation state for Chaotic mode
    float m_chaoticPhaseA = 0.0f;
    float m_chaoticPhaseB = 0.0f;
    float m_chaoticPhaseC = 0.0f;

    // F8 tail dormancy: peak of the wet signal seen in the last processed block.
    // When the input goes silent and this decays below the dormant floor, the
    // whole wet pipeline (FDN, diffusers, early reflections, modulation, EQ) is
    // skipped and only the dry path is emitted. Reset high on clearBuffers so a
    // freshly prepared instance never starts falsely dormant.
    float m_tailEnv = 1.0f;
    // Consecutive silent-input samples. Dormancy is only allowed once this
    // exceeds the guard (max predelay + buildup margin), so we never sleep while
    // freshly injected energy is still traversing the predelay line and building
    // in the FDN — the wet peak can momentarily read ~0 during that window.
    uint32_t m_silentSamples = 0;
    // Set once the wet has been faded to zero over a transition block, after
    // which the wet pipeline is fully skipped. Fading (rather than hard-cutting)
    // the ~-100 dBFS residual keeps the sleep transition free of a broadband
    // step, so it can't splatter into the tail or the decay measurement.
    bool m_sleepFaded = false;

#ifdef AESTRA_REVERB_PROFILE
    mutable std::array<StageProfileData, static_cast<size_t>(ProfileStage::kStageCount)> m_profileData{};
#endif
};

// modeIndex() decodes as round(param * (kModeCount - 1)). Because i/8 is exactly
// representable in float for i in [0, 8], modeParam(i) * 8 recovers i exactly,
// so the round-trip is lossless. Lock the two historically mis-mapped anchors at
// compile time: 0.5 is NOT Hall, and 1.0 is NOT Plate. (These live at namespace
// scope because a constexpr member function cannot be evaluated inside its own
// still-incomplete class definition.)
static_assert(AestraVerb::modeParam(AestraVerb::Mode::Room) == 0.0f,
              "Room must map to param 0.0");
static_assert(AestraVerb::modeParam(AestraVerb::Mode::SmoothPlate) == 1.0f,
              "SmoothPlate must map to param 1.0");
static_assert(AestraVerb::modeParam(AestraVerb::Mode::Hall) * static_cast<float>(AestraVerb::kModeCount - 1) == 1.0f,
              "Hall must decode to mode index 1");
static_assert(AestraVerb::modeParam(AestraVerb::Mode::Plate) * static_cast<float>(AestraVerb::kModeCount - 1) == 2.0f,
              "Plate must decode to mode index 2");

} // namespace Plugins
} // namespace Audio
} // namespace Aestra
