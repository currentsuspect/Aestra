// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// BuiltInPassThroughTest — every built-in effect's pass-through (inactive or
// bypassed) must give the same samples whether the host renders in place or
// into separate buffers.
//
// EffectChain renders in place: it hands a plugin the same buffer as input and
// output. Several effects used to memcpy a channel onto itself there, which is
// undefined behaviour (the ASan build reports memcpy-param-overlap). The sample
// comparison below holds either way; the sanitizer build is what catches the
// overlap, so this test is meant to run in ci-asan too.

#include "Plugin/AestraComp.h"
#include "Plugin/AestraDeEsser.h"
#include "Plugin/AestraDelay.h"
#include "Plugin/AestraDrift.h"
#include "Plugin/AestraFilter.h"
#include "Plugin/AestraLFO.h"
#include "Plugin/AestraLimit.h"
#include "Plugin/AestraOTT.h"
#include "Plugin/AestraSat.h"
#include "Plugin/AestraTransient.h"
#include "Plugin/AestraVerb.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;
using namespace Aestra::Audio::Plugins;

namespace {

constexpr double kSampleRate = 48000.0;
constexpr uint32_t kBlock = 256;
constexpr uint32_t kBlocks = 3;
// Three channels, so the ">= 2 channels pass through" tails run as well.
constexpr uint32_t kChannels = 3;

std::vector<std::vector<float>> makeSignal() {
    std::vector<std::vector<float>> sig(kChannels, std::vector<float>(kBlock * kBlocks));
    for (uint32_t ch = 0; ch < kChannels; ++ch) {
        for (uint32_t i = 0; i < sig[ch].size(); ++i) {
            sig[ch][i] = 0.4f * std::sin(0.01f * static_cast<float>((ch + 1) * i)) + 0.05f * static_cast<float>(ch);
        }
    }
    return sig;
}

enum class Mode { Inactive, Bypassed };

// Runs the plugin over the signal block by block, either in place or into separate buffers.
template <typename Plugin> std::vector<std::vector<float>> run(Mode mode, bool inPlace, uint32_t bypassId) {
    auto plugin = std::make_unique<Plugin>();
    plugin->initialize(kSampleRate, kBlock);
    if (mode == Mode::Bypassed) {
        plugin->setParameter(bypassId, 1.0f);
        plugin->activate();
    }

    const auto input = makeSignal();
    std::vector<std::vector<float>> output(kChannels, std::vector<float>(kBlock * kBlocks, 0.0f));
    std::vector<std::vector<float>> io = input;

    for (uint32_t b = 0; b < kBlocks; ++b) {
        const float* ins[kChannels];
        float* outs[kChannels];
        for (uint32_t ch = 0; ch < kChannels; ++ch) {
            if (inPlace) {
                ins[ch] = io[ch].data() + b * kBlock;
                outs[ch] = io[ch].data() + b * kBlock;
            } else {
                ins[ch] = input[ch].data() + b * kBlock;
                outs[ch] = output[ch].data() + b * kBlock;
            }
        }
        plugin->process(ins, outs, kChannels, kChannels, kBlock);
    }
    return inPlace ? io : output;
}

template <typename Plugin> bool check(const char* name, uint32_t bypassId) {
    bool ok = true;
    for (Mode mode : {Mode::Inactive, Mode::Bypassed}) {
        const auto separate = run<Plugin>(mode, false, bypassId);
        const auto inPlace = run<Plugin>(mode, true, bypassId);
        for (uint32_t ch = 0; ch < kChannels && ok; ++ch) {
            for (uint32_t i = 0; i < separate[ch].size(); ++i) {
                if (separate[ch][i] != inPlace[ch][i] || !std::isfinite(inPlace[ch][i])) {
                    std::cerr << "FAIL " << name << (mode == Mode::Inactive ? " inactive" : " bypassed") << ": channel "
                              << ch << " sample " << i << " in place " << inPlace[ch][i] << " vs separate "
                              << separate[ch][i] << "\n";
                    ok = false;
                    break;
                }
            }
        }
    }
    if (ok)
        std::cout << "ok " << name << "\n";
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok &= check<AestraComp>("AestraComp", AestraComp::kBypass);
    ok &= check<AestraDeEsser>("AestraDeEsser", AestraDeEsser::kBypass);
    ok &= check<AestraDelay>("AestraDelay", AestraDelay::kBypass);
    ok &= check<AestraDrift>("AestraDrift", AestraDrift::kBypass);
    ok &= check<AestraFilter>("AestraFilter", AestraFilter::kBypass);
    ok &= check<AestraLFO>("AestraLFO", AestraLFO::kBypass);
    ok &= check<AestraLimit>("AestraLimit", AestraLimit::kBypass);
    ok &= check<AestraOTT>("AestraOTT", AestraOTT::kBypass);
    ok &= check<AestraSat>("AestraSat", AestraSat::kBypass);
    ok &= check<AestraTransient>("AestraTransient", AestraTransient::kBypass);
    ok &= check<AestraVerb>("AestraVerb", AestraVerb::kBypass);
    std::cout << (ok ? "BuiltInPassThroughTest: all passed\n" : "BuiltInPassThroughTest: FAILED\n");
    return ok ? 0 : 1;
}
