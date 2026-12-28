// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// SandboxReplyWakeTest — the app picks up a block's reply as soon as the helper sends it, even when the plugin is slow (#1597).
//
// On Windows the reply wait yielded for 3 ms and then napped with sleep_for(1 ms), and at the default timer resolution a nap
// lasts a whole 15.6 ms tick. A plugin that took more than 3 ms over a block was answered up to 15.6 ms late, past the next
// callback (5.8 ms at 256 frames), so that callback played the block dry: a click. On CI it showed as SandboxOfflineRenderTest
// failing on the Windows plugin lane about every other run. TESTREPLYDELAY makes the helper's echo fake take 4 ms over each
// block (past the 3 ms of yielding), and every reply must be read within a couple of milliseconds of being sent.

#include "Plugin/OutOfProcessPluginInstance.h"
#include "Plugin/PluginFactory.h"
#include "Plugin/PluginHostTestHooks.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {
int g_failures = 0;

void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << std::endl;
    if (!condition) {
        ++g_failures;
    }
}

PluginInfo echoInfo() {
    PluginInfo info;
    info.id = "__aestra_test_echo__";
    info.name = info.id;
    info.vendor = "Aestra Test";
    info.version = "1";
    info.category = "Effect";
    info.format = PluginFormat::VST3;
    info.type = PluginType::Effect;
    info.path = "/tmp/aestra-test-plugin.vst3";
    info.numAudioInputs = 2;
    info.numAudioOutputs = 2;
    return info;
}

std::string blockCommand(uint32_t frames) {
    std::vector<float> samples(static_cast<size_t>(frames) * 2, 0.25f);
    static const char* digits = "0123456789ABCDEF";
    std::string hex;
    const auto* bytes = reinterpret_cast<const unsigned char*>(samples.data());
    for (size_t i = 0; i < samples.size() * sizeof(float); ++i) {
        hex.push_back(digits[bytes[i] >> 4]);
        hex.push_back(digits[bytes[i] & 15]);
    }
    return "PROCESS 2 " + std::to_string(frames) + " " + hex;
}

double timedMs(OutOfProcessPluginInstance& instance, const std::string& command, std::string& reply) {
    const auto start = std::chrono::steady_clock::now();
    reply = instance.sendRawCommandForTest(command);
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

double median(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    return values.empty() ? 0.0 : values[values.size() / 2];
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !std::filesystem::exists(argv[1])) {
        std::cout << "AestraPluginHost not given or not found; skipping.\n";
        return 77;
    }
    OutOfProcessPluginFactory factory(argv[1]);
    PluginInstancePtr created;
    factory.createPluginAsync(echoInfo(), [&](PluginInstancePtr instance) { created = std::move(instance); });
    if (!created || !created->initialize(44100.0, 256)) {
        std::cerr << "could not start the echo plugin\n";
        return 1;
    }
    created->activate();
    auto& instance = *static_cast<OutOfProcessPluginInstance*>(created.get());
    const std::string block = blockCommand(256);
    std::string reply;

    // Premise: a fast plugin's block comes straight back.
    check(timedMs(instance, block, reply) < 200.0 && reply.rfind("OK", 0) == 0, "premise: an idle helper answers a block");

    constexpr double kPluginMs = 4.0; // longer than the reply wait's 3 ms of yielding
    check(instance.sendRawCommandForTest("TESTREPLYDELAY " + std::to_string(static_cast<int>(kPluginMs * 1000))) == "OK",
          "premise: the echo fake can be made slow");

    constexpr int kBlocks = 40;
    std::vector<double> lateness;
    int answered = 0, early = 0;
    for (int k = 0; k < kBlocks; ++k) {
        const double ms = timedMs(instance, block, reply);
        if (reply.rfind("OK", 0) != 0) continue;
        ++answered;
        if (ms < kPluginMs) ++early;
        lateness.push_back(ms - kPluginMs); // time between the helper finishing and this process reading the reply
    }
    instance.sendRawCommandForTest("TESTREPLYDELAY 0");

    check(answered == kBlocks, "every slow block is answered (" + std::to_string(answered) + " of " + std::to_string(kBlocks) + ")");
    check(early == 0, "premise: the helper really takes its 4 ms over each block (" + std::to_string(early) + " came back sooner)");
    const double typical = median(lateness);
    const double worst = lateness.empty() ? 0.0 : *std::max_element(lateness.begin(), lateness.end());
    // A 15.6 ms nap makes the typical reply about 8 ms late. Read promptly it is a fraction of a millisecond; 2 ms leaves room
    // for a busy runner and still fails the nap every time.
    check(typical < 2.0, "a slow plugin's reply is read as soon as it is sent (typically " + std::to_string(typical) +
                             " ms after, worst " + std::to_string(worst) + " ms)");
    check(!created->isCrashed(), "and the plugin is not crash-marked");

    if (g_failures > 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "sandbox reply wake passed\n";
    return 0;
}
