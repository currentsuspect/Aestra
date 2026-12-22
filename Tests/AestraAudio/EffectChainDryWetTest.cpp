// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// An insert effect's dry/wet knob and on/off switch, through both ways a chain plays: the live chain and the snapshot
// the engine renders.
#include "Plugin/AestraDelay.h"
#include "Plugin/AestraFilter.h"
#include "Plugin/AestraSat.h"
#include "Plugin/EffectChain.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;
using namespace Aestra::Audio::Plugins;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what, double got) {
    std::printf("%s %s (%.6f)\n", ok ? "ok  " : "FAIL", what.c_str(), got);
    if (!ok) ++g_failures;
}

constexpr uint32_t kBlock = 256;
constexpr double kRate = 48000.0;

struct Rig {
    EffectChain chain;
    bool live;
    std::vector<float> dry = std::vector<float>(kBlock * 2);
    explicit Rig(bool useLive) : live(useLive) { chain.prepare(kRate, kBlock); }

    // Plays input[i] for i in 0..blocks*kBlock and returns the left side.
    template <class Input> std::vector<float> play(int blocks, Input input) {
        std::vector<float> out;
        for (int b = 0; b < blocks; ++b) {
            std::vector<float> l(kBlock), r(kBlock);
            for (uint32_t i = 0; i < kBlock; ++i) l[i] = r[i] = input(m_now++);
            float* channels[2] = {l.data(), r.data()};
            if (live)
                chain.process(channels, 2, kBlock);
            else
                chain.getSnapshot()->process(channels, 2, kBlock, nullptr, 0, dry.data());
            out.insert(out.end(), l.begin(), l.end());
        }
        return out;
    }
    size_t m_now = 0;
};

float sine(size_t i, double hz) { return 0.5f * static_cast<float>(std::sin(6.283185307179586 * hz * i / kRate)); }

double level(const std::vector<float>& x, size_t from) {
    double sum = 0.0;
    for (size_t i = from; i < x.size(); ++i) sum += x[i] * x[i];
    return std::sqrt(sum / static_cast<double>(x.size() - from));
}

// The sharpest bend in the sound: a click stands far above what a slow sine has.
double sharpest(const std::vector<float>& x) {
    double most = 0.0;
    for (size_t i = 2; i < x.size(); ++i) most = std::max(most, std::fabs(double(x[i]) - 2.0 * x[i - 1] + x[i - 2]));
    return most;
}

// A filter left wide open is the same sound, later. Half of it with half the original must not cancel anywhere.
void testHalfWetLosesNothing(bool live, const char* path) {
    double worst = 1.0e9;
    for (double hz : {300.0, 800.0, 1600.0, 2400.0, 3200.0}) {
        Rig rig(live);
        auto filter = std::make_shared<AestraFilter>();
        rig.chain.insertPlugin(0, filter);
        const double wet = level(rig.play(60, [&](size_t i) { return sine(i, hz); }), 8192);
        rig.chain.setSlotDryWetMix(0, 0.5f);
        rig.play(20, [&](size_t i) { return sine(i, hz); });
        const double half = level(rig.play(60, [&](size_t i) { return sine(i, hz); }), 0);
        const double plain = 0.5 / std::sqrt(2.0);
        worst = std::min(worst, half / std::min(wet, plain));
    }
    check(worst > 0.85, std::string(path) + ": half wet keeps every frequency", worst);
}

void testZeroWetIsTheSoundItself(bool live, const char* path) {
    Rig rig(live);
    auto sat = std::make_shared<AestraSat>();
    rig.chain.insertPlugin(0, sat);
    rig.chain.setSlotDryWetMix(0, 0.0f);
    const size_t late = sat->getLatencySamples();
    const auto out = rig.play(40, [](size_t i) { return sine(i, 440.0); });
    double error = 0.0;
    for (size_t i = 4096; i < out.size(); ++i) error = std::max(error, std::fabs(double(out[i]) - sine(i - late, 440.0)));
    check(late > 0 && error < 1.0e-6, std::string(path) + ": fully dry is the sound, as late as it reports", error);
}

void testTurningTheKnobDoesNotClick(bool live, const char* path) {
    Rig rig(live);
    auto filter = std::make_shared<AestraFilter>();
    filter->setParameter(AestraFilter::kCutoff, 0.0f); // nearly silent, so the two sides differ as much as they can
    rig.chain.insertPlugin(0, filter);
    const auto tone = [](size_t i) { return sine(i, 200.0); };
    rig.play(40, tone);
    std::vector<float> heard;
    for (float mix : {0.0f, 1.0f, 0.3f, 0.9f, 0.0f}) {
        rig.chain.setSlotDryWetMix(0, mix);
        const auto part = rig.play(7, tone);
        heard.insert(heard.end(), part.begin(), part.end());
    }
    check(sharpest(heard) < 0.003, std::string(path) + ": turning dry/wet does not click", sharpest(heard));
}

void testTheSwitchDoesNotClick(bool live, const char* path) {
    Rig rig(live);
    auto filter = std::make_shared<AestraFilter>();
    filter->setParameter(AestraFilter::kCutoff, 0.0f);
    rig.chain.insertPlugin(0, filter);
    const auto tone = [](size_t i) { return sine(i, 200.0); };
    rig.play(40, tone);
    std::vector<float> heard;
    for (bool off : {true, false, true, false}) {
        rig.chain.setSlotBypassed(0, off);
        const auto part = rig.play(9, tone);
        heard.insert(heard.end(), part.begin(), part.end());
    }
    check(sharpest(heard) < 0.003, std::string(path) + ": switching an effect off and on does not click", sharpest(heard));
}

void testOldEchoesDoNotComeBack(bool live, const char* path) {
    Rig rig(live);
    auto delay = std::make_shared<AestraDelay>();
    rig.chain.insertPlugin(0, delay);
    const auto silence = [](size_t) { return 0.0f; };
    rig.play(100, [](size_t i) { return sine(i, 440.0); });
    const double echo = level(rig.play(100, silence), 0);
    rig.chain.setSlotBypassed(0, true);
    rig.play(200, silence);
    rig.chain.setSlotBypassed(0, false);
    const double after = level(rig.play(200, silence), 0);
    check(echo > 0.001, std::string(path) + ": the delay was echoing", echo);
    check(after < 1.0e-5, std::string(path) + ": switched on again, it does not play old echoes", after);
}

// A render resets the chain first. What was switched or turned while stopped must be in place from its first sample.
void testARenderStartsAsTheProjectIs(bool live, const char* path) {
    for (bool off : {true, false}) {
        Rig rig(live);
        auto filter = std::make_shared<AestraFilter>();
        filter->setParameter(AestraFilter::kCutoff, 0.0f);
        rig.chain.insertPlugin(0, filter);
        rig.chain.setSlotBypassed(0, !off);
        const auto level1 = [](size_t) { return 0.5f; };
        rig.play(20, level1);
        rig.chain.setSlotBypassed(0, off);
        rig.chain.reset();
        const float first = rig.play(1, level1)[0];
        const float want = off ? 0.5f : 0.0f; // the sound itself, or the filter's, which has not arrived yet
        check(std::fabs(first - want) < 0.001f, std::string(path) + (off ? ": a render starts with a switched-off effect off"
                                                                         : ": a render starts with a switched-on effect on"),
              first);
    }
}

void testFullyWetIsUntouched(bool live, const char* path) {
    Rig rig(live);
    rig.chain.insertPlugin(0, std::make_shared<AestraSat>());
    AestraSat alone;
    alone.initialize(kRate, kBlock);
    alone.activate();
    const auto out = rig.play(20, [](size_t i) { return sine(i, 440.0); });
    double error = 0.0;
    for (size_t at = 0; at < out.size(); at += kBlock) {
        std::vector<float> l(kBlock), r(kBlock);
        for (uint32_t i = 0; i < kBlock; ++i) l[i] = r[i] = sine(at + i, 440.0);
        float* channels[2] = {l.data(), r.data()};
        alone.process(channels, channels, 2, 2, kBlock);
        for (uint32_t i = 0; i < kBlock; ++i) error = std::max(error, std::fabs(double(l[i]) - out[at + i]));
    }
    check(error == 0.0, std::string(path) + ": fully wet is the effect's own sound, bit for bit", error);
}
} // namespace

int main() {
    for (bool live : {true, false}) {
        const char* path = live ? "live chain" : "snapshot";
        testHalfWetLosesNothing(live, path);
        testZeroWetIsTheSoundItself(live, path);
        testTurningTheKnobDoesNotClick(live, path);
        testTheSwitchDoesNotClick(live, path);
        testOldEchoesDoNotComeBack(live, path);
        testARenderStartsAsTheProjectIs(live, path);
        testFullyWetIsUntouched(live, path);
    }
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
