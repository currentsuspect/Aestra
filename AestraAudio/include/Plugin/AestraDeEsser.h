// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// AestraDeEsser V1 — turns down the sharp "s" of a voice and leaves the rest alone. Zero latency.
//
// Signal path (one detector for both channels, so a voice stays in its place):
//   in -> level above Frequency ("top") and level of the voice itself, 150 Hz to 3 kHz ("body")
//      -> an s has much more top than body, and is not far below how loud the voice usually is
//      -> up to Amount dB off, on a shelf that starts at Frequency
//
// It compares top with body instead of using a threshold: a quiet verse and a loud chorus need the same settings.
// The shelf is the trapezoidal state-variable one: it stays stable while its gain moves, and passes the sound
// through unchanged when the gain is 0 dB.

#pragma once

#include "Plugin/InternalPluginBase.h"
#include "Plugin/PluginHost.h"
#include "RealtimeThreadGuard.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

namespace Aestra {
namespace Audio {
namespace Plugins {

class AestraDeEsser : public InternalPluginBase {
public:
    static constexpr uint32_t kStateMagic = 0x44455331; // 'DES1'

    enum Param : uint32_t {
        kAmount = 0,  // 0 to 12 dB, the most an s is turned down
        kFrequency,   // 3 to 10 kHz, where the shelf starts
        kSensitivity, // -12 to +12 dB: how sharp a sound must be to count as an s
        kListen,      // only what is taken away
        kBypass,
        kParamCount,
    };

    inline static constexpr ParamSpec kSpecs[] = {
        {kAmount, "Amount", "AMT", "dB", 0.5f, 0.0f, 1.0f, true},
        {kFrequency, "Frequency", "FREQ", "Hz", 0.5f, 0.0f, 1.0f, true},
        {kSensitivity, "Sensitivity", "SENS", "dB", 0.5f, 0.0f, 1.0f, true},
        {kListen, "Listen", "LSN", "", 0.0f, 0.0f, 1.0f, true, false, false, 1},
        {kBypass, "Bypass", "BYP", "", 0.0f, 0.0f, 1.0f, true, true, false, 1},
    };

    AestraDeEsser() = default;

    bool initialize(double sampleRate, uint32_t maxBlockSize) override {
        (void)maxBlockSize;
        m_sampleRate = std::max(8000.0, sampleRate);
        pictureFeed()->setSampleRate(m_sampleRate);
        seedDefaultsOnce();
        reset();
        return true;
    }
    void shutdown() override {}
    void activate() override {
        m_active.store(true, std::memory_order_relaxed);
        reset();
    }
    void deactivate() override { m_active.store(false, std::memory_order_relaxed); }
    bool isActive() const override { return m_active.load(std::memory_order_relaxed); }

    void process(const float* const* inputs, float** outputs, uint32_t numInputChannels, uint32_t numOutputChannels,
                 uint32_t numFrames, const MidiBuffer* midiInput = nullptr,
                 MidiBuffer* midiOutput = nullptr) AESTRA_RT_NONBLOCKING override {
        (void)midiInput;
        (void)midiOutput;
        if (!m_active.load(std::memory_order_relaxed) || isBypassed()) {
            copyOrClear(inputs, outputs, numInputChannels, numOutputChannels, numFrames);
            m_wasBypassed = true;
            return;
        }
        if (m_wasBypassed) reset(); // nothing from before the bypass is heard

        float inPeak = 0.0f, outPeak = 0.0f, mostDb = 0.0f;
        const bool stereo = numInputChannels > 1 && inputs[1] && numOutputChannels > 1;
        for (uint32_t i = 0; i < numFrames; ++i) {
            if (m_untilControl == 0) {
                control();
                m_untilControl = kCtrlBlock;
            }
            --m_untilControl;
            float in[2];
            in[0] = clean(numInputChannels > 0 && inputs[0] ? inputs[0][i] : 0.0f);
            in[1] = stereo ? clean(inputs[1][i]) : in[0];
            inPeak = std::max({inPeak, std::abs(in[0]), std::abs(in[1])});

            // The detector: power above Frequency, and power of the voice's body, over the last few milliseconds.
            float top = 0.0f, body = 0.0f;
            for (int c = 0; c < 2; ++c) {
                Detector& d = m_detector[c];
                const float high = highPass(d.top[1], highPass(d.top[0], in[c], m_topCoeff), m_topCoeff);
                const float low = lowPass(d.body[1], highPass(d.body[0], in[c], m_bodyLowCoeff), m_bodyHighCoeff);
                top += high * high;
                body += low * low;
            }
            m_topPower += (top - m_topPower) * (top > m_topPower ? m_riseCoeff : m_fallCoeff);
            m_bodyPower += (body - m_bodyPower) * (body > m_bodyPower ? m_riseCoeff : m_fallCoeff);

            m_gainDb += (m_targetDb - m_gainDb) * (m_targetDb < m_gainDb ? m_downCoeff : m_upCoeff);
            mostDb = std::min(mostDb, m_gainDb);
            const Shelf shelf = shelfFor(m_gainDb);
            // Voice and Taken away cross over in 10 ms, or the switch would click.
            m_takenMix = m_listen ? std::min(1.0f, m_takenMix + m_takenStep) : std::max(0.0f, m_takenMix - m_takenStep);
            for (int c = 0; c < 2; ++c) {
                const float x = shelf.run(m_shelf[c], in[c]);
                const float out = settle(m_takenMix <= 0.0f ? x : m_takenMix >= 1.0f ? in[c] - x : x + m_takenMix * (in[c] - 2.0f * x));
                outPeak = std::max(outPeak, std::abs(out));
                if (static_cast<uint32_t>(c) < numOutputChannels && outputs[c]) outputs[c][i] = out;
            }
            for (uint32_t c = 2; c < numOutputChannels; ++c)
                if (outputs[c]) outputs[c][i] = c < numInputChannels && inputs[c] ? clean(inputs[c][i]) : 0.0f;
        }
        for (auto& channel : m_shelf)
            for (float& state : channel) state = settle(state);
        m_inputLevel.store(inPeak, std::memory_order_relaxed);
        m_outputLevel.store(outPeak, std::memory_order_relaxed);
        m_reductionDb.store(mostDb, std::memory_order_relaxed);
    }

    const ParamSpec* paramSpecs() const override { return kSpecs; }
    uint32_t paramSpecCount() const override { return kParamCount; }
    AESTRA_VALIDATE_PARAM_SPECS(kSpecs, kParamCount);
    uint32_t stateMagic() const override { return kStateMagic; }

    std::string getParameterDisplay(uint32_t id) const override {
        if (id >= kParamCount) return "";
        const float v = getParameter(id);
        char text[32];
        switch (id) {
        case kAmount: std::snprintf(text, sizeof(text), "%.1f dB", amountDb(v)); return text;
        case kFrequency: std::snprintf(text, sizeof(text), "%.1f kHz", frequencyHz(v) / 1000.0f); return text;
        case kSensitivity: std::snprintf(text, sizeof(text), "%+.1f dB", sensitivityDb(v)); return text;
        default: return v > 0.5f ? "ON" : "OFF";
        }
    }

    bool hasEditor() const override { return true; }
    std::pair<int, int> getEditorSize() const override { return {560, 360}; }
    const PluginInfo& getInfo() const override { return m_info; }
    uint32_t getLatencySamples() const override { return 0; }
    void setInfo(const PluginInfo& info) { m_info = info; }

    float getInputLevel() const { return m_inputLevel.load(std::memory_order_relaxed); }
    float getOutputLevel() const { return m_outputLevel.load(std::memory_order_relaxed); }
    float getReductionDb() const { return m_reductionDb.load(std::memory_order_relaxed); } ///< the most in the last block, 0 or below

    static float amountDb(float v) { return 12.0f * std::clamp(v, 0.0f, 1.0f); }
    static float frequencyHz(float v) { return 3000.0f * std::pow(10.0f / 3.0f, std::clamp(v, 0.0f, 1.0f)); }
    static float sensitivityDb(float v) { return 24.0f * std::clamp(v, 0.0f, 1.0f) - 12.0f; }

private:
    static constexpr uint32_t kCtrlBlock = 16; ///< the decision is made this often; its gain moves every sample

    struct Detector {
        float top[2]{}, body[2]{};
    };

    /// High shelf, Q 0.707 (Simper's state-variable form).
    struct Shelf {
        float a1, a2, a3, m0, m1, m2;
        float run(std::array<float, 2>& state, float in) const {
            const float v3 = in - state[1];
            const float v1 = a1 * state[0] + a2 * v3;
            const float v2 = state[1] + a2 * state[0] + a3 * v3;
            state = {2.0f * v1 - state[0], 2.0f * v2 - state[1]};
            return m0 * in + m1 * v1 + m2 * v2;
        }
    };
    Shelf shelfFor(float gainDb) const {
        constexpr float k = 1.41421356f;
        const float a = std::exp(gainDb * 0.05756462732485115f); // 10^(dB / 40)
        const float g = m_shelfTan * std::sqrt(a);
        const float a1 = 1.0f / (1.0f + g * (g + k));
        return {a1, g * a1, g * g * a1, a * a, k * (1.0f - a) * a, 1.0f - a * a};
    }

    // First order, trapezoidal: stable at any frequency, and in = low + high exactly.
    static float lowPass(float& state, float in, float coeff) {
        const float step = (in - state) * coeff, low = state + step;
        state = low + step;
        return low;
    }
    static float highPass(float& state, float in, float coeff) { return in - lowPass(state, in, coeff); }
    float tanFor(float hz) const {
        return static_cast<float>(std::tan(3.14159265358979 * std::min(static_cast<double>(hz), 0.45 * m_sampleRate) / m_sampleRate));
    }
    float coeffFor(float hz) const { return tanFor(hz) / (1.0f + tanFor(hz)); }
    void tuneTo(float hz) {
        m_hz = hz;
        m_shelfTan = tanFor(hz);
        m_topCoeff = m_shelfTan / (1.0f + m_shelfTan);
    }
    float coeffForSeconds(float seconds) const { return 1.0f - std::exp(-1.0f / (seconds * static_cast<float>(m_sampleRate))); }
    static float powerDb(float power) { return 10.0f * std::log10(power + 1.0e-12f); }
    static float clean(float x) { return std::isfinite(x) ? std::clamp(x, -16.0f, 16.0f) : 0.0f; }
    static float settle(float x) { return std::abs(x) < 1.0e-20f ? 0.0f : x; }

    void control() {
        m_listen = getParameter(kListen) > 0.5f;
        const float wanted = frequencyHz(getParameter(kFrequency));
        if (std::abs(wanted - m_hz) > 0.5f) tuneTo(m_hz + (wanted - m_hz) * m_glideCoeff);
        const float top = powerDb(m_topPower), body = powerDb(m_bodyPower);
        // How loud this voice usually is: up at once, down over seconds, so the s between two words is still judged by it.
        m_usualDb = std::max({body, m_usualDb - m_usualFall, kQuietestVoiceDb});
        const float sharp = std::clamp((top - body + kSharpFrom + sensitivityDb(getParameter(kSensitivity))) / kSharpOver, 0.0f, 1.0f);
        const float loudEnough = std::clamp((top - (m_usualDb - kBelowVoice)) / 8.0f, 0.0f, 1.0f);
        m_targetDb = -amountDb(getParameter(kAmount)) * sharp * loudEnough;
    }

    void reset() {
        m_detector = {};
        m_shelf = {};
        m_topPower = m_bodyPower = m_gainDb = m_targetDb = 0.0f;
        m_usualDb = kQuietestVoiceDb;
        m_untilControl = 0;
        m_wasBypassed = false;
        tuneTo(frequencyHz(getParameter(kFrequency)));
        m_bodyLowCoeff = coeffFor(150.0f);
        m_bodyHighCoeff = coeffFor(3000.0f);
        m_riseCoeff = coeffForSeconds(0.0007f);
        m_fallCoeff = coeffForSeconds(0.010f);
        m_downCoeff = coeffForSeconds(0.001f);
        m_upCoeff = coeffForSeconds(0.012f);
        const float block = static_cast<float>(kCtrlBlock) / static_cast<float>(m_sampleRate);
        m_glideCoeff = 1.0f - std::exp(-block / 0.01f);
        m_usualFall = 4.0f * block; // 4 dB a second
        m_listen = getParameter(kListen) > 0.5f;
        m_takenMix = m_listen ? 1.0f : 0.0f;
        m_takenStep = 1.0f / (0.010f * static_cast<float>(m_sampleRate));
        m_inputLevel.store(0.0f, std::memory_order_relaxed);
        m_outputLevel.store(0.0f, std::memory_order_relaxed);
        m_reductionDb.store(0.0f, std::memory_order_relaxed);
    }

    static void copyOrClear(const float* const* inputs, float** outputs, uint32_t numInputChannels,
                            uint32_t numOutputChannels, uint32_t numFrames) {
        for (uint32_t c = 0; c < numOutputChannels; ++c) {
            if (!outputs[c]) continue;
            if (c < numInputChannels && inputs[c]) {
                if (inputs[c] != outputs[c]) std::memcpy(outputs[c], inputs[c], numFrames * sizeof(float));
            } else {
                std::memset(outputs[c], 0, numFrames * sizeof(float));
            }
        }
    }

    // Set on a real voiceover (29 Dec 2026): Amount 6 dB takes 5 dB off an s, 0.2 dB off a vowel's top, nothing below.
    static constexpr float kSharpFrom = 12.0f; ///< top this far under the body: nothing yet
    static constexpr float kSharpOver = 10.0f; ///< and this much more: all of Amount
    static constexpr float kBelowVoice = 30.0f; ///< a hiss this far under the voice is a breath or the room
    static constexpr float kQuietestVoiceDb = -50.0f;

    PluginInfo m_info;
    double m_sampleRate = 48000.0;
    std::atomic<bool> m_active{false};
    std::array<Detector, 2> m_detector{};
    std::array<std::array<float, 2>, 2> m_shelf{}; ///< channel, state
    float m_topPower = 0.0f, m_bodyPower = 0.0f, m_usualDb = kQuietestVoiceDb;
    float m_gainDb = 0.0f, m_targetDb = 0.0f, m_hz = 5477.0f;
    float m_shelfTan = 0.0f, m_topCoeff = 0.0f, m_bodyLowCoeff = 0.0f, m_bodyHighCoeff = 0.0f;
    float m_riseCoeff = 0.0f, m_fallCoeff = 0.0f, m_downCoeff = 0.0f, m_upCoeff = 0.0f, m_glideCoeff = 0.0f, m_usualFall = 0.0f;
    uint32_t m_untilControl = 0;
    bool m_listen = false;
    float m_takenMix = 0.0f, m_takenStep = 0.0f; ///< 0 the voice, 1 what was taken away
    bool m_wasBypassed = false;
    std::atomic<float> m_inputLevel{0.0f}, m_outputLevel{0.0f}, m_reductionDb{0.0f};
};

} // namespace Plugins
} // namespace Audio
} // namespace Aestra
