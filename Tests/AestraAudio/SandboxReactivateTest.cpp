// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// SandboxReactivateTest — deactivating and activating a sandboxed CLAP plugin leaves it working.
//
// A double stop calls AudioEngine::panic(), which calls EffectChain::reset(): deactivate() then activate() on every plugin,
// to clear delay lines and reverb tails. For a CLAP plugin in the sandbox helper, DEACTIVATE really deactivated it, but
// ACTIVATE only set a flag and never activated the plugin again, so the next audio block failed. The app treats a failed
// block as a crash and bypasses the plugin for good. Seen on the real RF-201 delay: after the reset every block returned ERR.
// This drives the helper's fake CLAP plugin through the real ClapModule.

#include "Plugin/OutOfProcessPluginInstance.h"
#include "Plugin/PluginFactory.h"
#include "Plugin/PluginHostTestHooks.h"

#include <cstdint>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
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

PluginInfo fakeClapInfo() {
    PluginInfo info;
    info.id = "__aestra_test_clap_midi__";
    info.name = info.id;
    info.vendor = "Aestra Test";
    info.version = "1";
    info.category = "Effect";
    info.format = PluginFormat::CLAP;
    info.type = PluginType::Effect;
    info.path = "/tmp/aestra-test-plugin.clap";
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

/// Sends a block and returns the answer. BUSY is not a failure: the plugin's own timer has its turn, and the app's worker sends
/// the block again. This test's timers never stop, and on Windows they often had the turn just then.
std::string playBlock(OutOfProcessPluginInstance& instance, const std::string& block) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    std::string answer;
    do {
        answer = instance.sendRawCommandForTest(block);
    } while (answer == "BUSY" && std::chrono::steady_clock::now() < deadline);
    return answer;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !std::filesystem::exists(argv[1])) {
        std::cout << "AestraPluginHost not given or not found; skipping.\n";
        return 77;
    }
    OutOfProcessPluginFactory factory(argv[1]);
    PluginInstancePtr created;
    factory.createPluginAsync(fakeClapInfo(), [&](PluginInstancePtr instance) { created = std::move(instance); });
    if (!created || !created->initialize(48000.0, 256)) {
        std::cerr << "could not start the fake CLAP plugin\n";
        return 1;
    }
    created->activate();
    auto& instance = *static_cast<OutOfProcessPluginInstance*>(created.get());
    const std::string block = blockCommand(64);

    check(instance.sendRawCommandForTest(block).rfind("OK", 0) == 0, "premise: an active plugin processes a block");

    // What EffectChain::reset() does to every plugin on a double stop.
    created->deactivate();
    created->activate();

    check(!created->isCrashed(), "after deactivate and activate the plugin is not marked crashed");
    const std::string after = instance.sendRawCommandForTest(block);
    check(after.rfind("OK", 0) == 0, "and it processes the next block (got: " + after.substr(0, 40) + ")");
    check(instance.sendRawCommandForTest(block).rfind("OK", 0) == 0, "and the one after");

    // The reset runs on the main thread while the audio thread may still hand the plugin a block that was already queued.
    // That block reaches the helper while the plugin is deactivated; it must be dropped, not taken for a crash.
    created->deactivate();
    {
        float inL[64] = {}, inR[64] = {}, outL[64] = {}, outR[64] = {};
        const float* in[2] = {inL, inR};
        float* out[2] = {outL, outR};
        for (int i = 0; i < 8; ++i) {
            instance.process(in, out, 2, 2, 64);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    check(!created->isCrashed(), "blocks that reach a deactivated plugin are dropped, not taken for a crash");
    created->activate();
    check(instance.sendRawCommandForTest(block).rfind("OK", 0) == 0, "and the plugin works once it is activated again");

    // A CLAP plugin changes its latency by asking to be activated again; the request used to be ignored, so its delay stayed
    // uncompensated until the project was reopened. The fake's latency is 100 samples per activation.
    {
        const auto latency = [&] { return instance.sendRawCommandForTest("LATENCY"); };
        const std::string before = latency();
        check(before.rfind("OK LATENCY ", 0) == 0 && latency() == before, "nothing asked: the plugin is left alone (" + before + ")");
        instance.sendRawCommandForTest("TESTASK RESTART");
        const std::string restarted = latency();
        check(restarted == "OK LATENCY " + std::to_string(std::stoul(before.substr(11)) + 100),
              "a restart it asked for is carried out, and its new latency read (" + restarted + ")");
        check(latency() == restarted, "once");
        check(instance.sendRawCommandForTest(block).rfind("OK", 0) == 0, "and it plays on");
        instance.sendRawCommandForTest("TESTASK RESCAN");
        check(latency() == restarted + " P", "a plugin whose knobs changed is reported, so the app reads them again");
        check(latency() == restarted, "once");
    }

    // Riverflux's CLAP plugins rebuild their sound in a timer, and crashed when a block was playing just then. The helper runs
    // timers and blocks on two threads; with no window open they take turns. A callback the plugin asks for in a block is made
    // on its main thread, as CLAP has it: it used to be made on the audio thread.
    {
        instance.sendRawCommandForTest("TESTASK TIMER");
        for (int i = 0; i < 300; ++i) {
            instance.sendRawCommandForTest(block);
            std::this_thread::sleep_for(std::chrono::microseconds(i % 7 * 500)); // so they meet at every point of the timer
        }
        std::istringstream seen(instance.sendRawCommandForTest("TESTASK REPORT").substr(11));
        uint32_t timers = 0, callbacks = 0, met = 0, wrongThread = 0;
        seen >> timers >> callbacks >> met >> wrongThread;
        std::cout << timers << " timers, " << callbacks << " callbacks, " << met << " met a block, " << wrongThread << " on the wrong thread\n";
        check(timers > 30 && callbacks > 30, "premise: timers and callbacks ran between the blocks");
        check(met == 0, "a plugin's timer never runs while it plays a block");
        check(wrongThread == 0, "a callback it asked for comes on its main thread");
    }

    // The race itself, hammered: the audio path keeps handing blocks over while the plugin is deactivated and activated over
    // and over, as a double stop does. Checking "is it active" and then sending is not enough when deactivate() can run in
    // between; the helper answers ERR for a deactivated plugin and the failure marks the plugin crashed. Many cycles, because
    // the window is narrow.
    {
        created->activate();
        float inL[64] = {}, inR[64] = {}, outL[64] = {}, outR[64] = {};
        const float* in[2] = {inL, inR};
        float* out[2] = {outL, outR};
        std::atomic<bool> stop{false};
        std::thread audio([&] {
            while (!stop.load()) {
                instance.process(in, out, 2, 2, 64);
                std::this_thread::sleep_for(std::chrono::microseconds(300));
            }
        });
        for (int cycle = 0; cycle < 300 && !created->isCrashed(); ++cycle) {
            created->deactivate();
            created->activate();
        }
        stop = true;
        audio.join();
        check(!created->isCrashed(), "300 deactivate/activate cycles under audio traffic never mark the plugin crashed");
    }

    // Activating a plugin that is already active changes nothing.
    created->activate();
    const std::string again = playBlock(instance, block);
    check(again.rfind("OK", 0) == 0, "activating an active plugin again leaves it working (got: \"" + again.substr(0, 40) + "\")");

    // The same with the plugin certainly busy: the first answer is BUSY, and the block plays when it is sent again.
    check(instance.sendRawCommandForTest("LATER TESTHOLD 400") == "OK LATER", "premise: the plugin was given something to do");
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const std::string first = instance.sendRawCommandForTest(block);
    check(first == "BUSY", "premise: a block for a busy plugin is answered BUSY (got: \"" + first.substr(0, 40) + "\")");
    check(playBlock(instance, block).rfind("OK", 0) == 0, "and plays when it is sent again");

    if (g_failures > 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "sandbox reactivate passed\n";
    return 0;
}
