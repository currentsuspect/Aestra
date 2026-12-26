// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// SandboxSlowRestoreTest — a sandboxed plugin that is slow to restore its sound.
//
// The song "Fiesta" uses the sfizz sampler, which reads all of its samples while it restores its state. That took longer than
// the five seconds the app allowed: the app stood still for all of them, then took the late reply for the next command's, marked
// the plugin crashed, opened the song without its guitar, and a save could write the plugin's empty state over the saved one.
// This drives the helper's echo fake, told to take its time over LOADSTATE (TESTSTATE).

#include "Plugin/OfflineRenderMode.h"
#include "Plugin/OutOfProcessPluginInstance.h"
#include "Plugin/PluginFactory.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace Aestra::Audio;
using Clock = std::chrono::steady_clock;

namespace {
int g_failures = 0;

void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << std::endl;
    if (!condition) ++g_failures;
}

double msSince(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

std::shared_ptr<OutOfProcessPluginInstance> makePlugin(const std::string& helper, const std::string& stateSetup) {
    PluginInfo info;
    info.id = "__aestra_test_echo__";
    info.name = info.id;
    info.format = PluginFormat::VST3;
    info.type = PluginType::Effect;
    info.path = "/tmp/aestra-test-plugin.vst3";
    info.numAudioInputs = 2;
    info.numAudioOutputs = 2;
    PluginInstancePtr created;
    OutOfProcessPluginFactory factory(helper);
    factory.createPluginAsync(info, [&](PluginInstancePtr instance) { created = std::move(instance); });
    auto plugin = std::static_pointer_cast<OutOfProcessPluginInstance>(created);
    if (!plugin || !plugin->initialize(48000.0, 256)) return nullptr;
    return plugin->sendRawCommandForTest("TESTSTATE " + stateSetup) == "OK" ? plugin : nullptr;
}

template <typename Predicate> bool waitFor(Predicate done, int milliseconds) {
    const auto start = Clock::now();
    while (!done()) {
        if (msSince(start) > milliseconds) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
}

const std::vector<uint8_t> kGuitar{0xCA, 0xFE, 0x12, 0x34};

/// What opening a song does to each plugin: restore, then switch on.
double restoreMs(OutOfProcessPluginInstance& plugin, bool& accepted) {
    const auto start = Clock::now();
    accepted = plugin.loadState(kGuitar);
    plugin.activate();
    return msSince(start);
}

float processOnce(OutOfProcessPluginInstance& plugin, float value) {
    std::vector<float> in(256, value), left(256, -1.0f), right(256, -1.0f);
    const float* inputs[2] = {in.data(), in.data()};
    float* outputs[2] = {left.data(), right.data()};
    plugin.process(inputs, outputs, 2, 2, 256);
    return left[128];
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !std::filesystem::exists(argv[1])) {
        std::cout << "AestraPluginHost not given or not found; skipping.\n";
        return 77;
    }
    const std::string helper = argv[1];
    bool accepted = false;

    { // Longer than the old limit of five seconds.
        auto plugin = makePlugin(helper, "6000 OK");
        if (!plugin) return 1;
        const double ms = restoreMs(*plugin, accepted);
        std::cout << "restore held the caller for " << ms << " ms\n";
        check(ms < 1000.0, "opening a song does not wait for a slow plugin");
        check(accepted && !plugin->isCrashed(), "and the plugin is not given up on");

        check(plugin->isStillLoading(), "the app can tell that it is still loading");
        std::vector<uint8_t> saved;
        check(plugin->saveStateWithResult(saved) && saved == kGuitar, "a save meanwhile keeps the song's own sound");
        const auto start = Clock::now();
        (void)plugin->getParameters();
        (void)plugin->getParameter(1);
        (void)plugin->initialize(44100.0, 256); // the audio device opened at another rate
        check(msSince(start) < 200.0, "nothing else the app asks meanwhile waits for it either");
        check(processOnce(*plugin, 0.5f) == 0.5f, "audio passes while it restores");

        check(waitFor([&] { return plugin->isActive(); }, 9000), "it switches on by itself once restored");
        // Switching it on is the restore's last step but one: "still loading" ends a moment after "active" begins.
        check(waitFor([&] { return !plugin->isStillLoading() && plugin->sendRawCommandForTest("STATUS") == "OK ACTIVE"; }, 1000),
              "and is no longer loading then");
        check(!plugin->isCrashed() && plugin->saveState() == kGuitar, "with the sound the song was saved with");
        check(plugin->sendRawCommandForTest("STATUS") == "OK ACTIVE", "and replies still belong to the question asked");
    }
    { // The plugin refuses the state, late.
        auto plugin = makePlugin(helper, "1500 ERR");
        if (!plugin) return 1;
        restoreMs(*plugin, accepted);
        check(waitFor([&] { return plugin->isCrashed(); }, 5000), "a late refusal is reported, not played on defaults");
        check(plugin->saveState() == kGuitar, "and a save after it still keeps the song's own sound");
    }
    { // Refused at once: the caller hears about it, as before.
        auto plugin = makePlugin(helper, "0 ERR");
        if (!plugin) return 1;
        check(!plugin->loadState(kGuitar) && !plugin->isCrashed(), "a refusal at once is still the caller's to handle");
    }
    { // Closing the song half-way through.
        auto plugin = makePlugin(helper, "9000 OK");
        if (!plugin) return 1;
        restoreMs(*plugin, accepted);
        const auto start = Clock::now();
        plugin.reset();
        std::cout << "closing took " << msSince(start) << " ms\n";
        check(msSince(start) < 2500.0, "closing the song does not wait for the plugin to finish");
    }
    { // Switched off again before it finished: it stays off.
        auto plugin = makePlugin(helper, "800 OK");
        if (!plugin) return 1;
        restoreMs(*plugin, accepted);
        plugin->deactivate();
        std::this_thread::sleep_for(std::chrono::milliseconds(1300));
        check(!plugin->isActive() && plugin->sendRawCommandForTest("STATUS") == "OK LOADED",
              "a plugin switched off while it restores stays off");
    }
    { // An export started meanwhile waits: a bounce without the instrument is worse than a slow one.
        auto plugin = makePlugin(helper, "1200 OK");
        if (!plugin) return 1;
        restoreMs(*plugin, accepted);
        OfflineRenderMode::setActive(true);
        processOnce(*plugin, 0.5f);
        OfflineRenderMode::setActive(false);
        check(plugin->isActive(), "an export waits for the plugin to be ready");
    }
    { // A command that timed out: its late reply is not taken for the next command's.
        auto plugin = makePlugin(helper, "0 OK");
        if (!plugin) return 1;
        plugin->sendRawCommandForTest("TESTSTATE 2600 OK");
        const std::string late = plugin->sendRawCommandForTest("LOADSTATE CAFE1234"); // gives up after 2 s
        check(late.empty(), "premise: the reply came too late");
        const std::string status = plugin->sendRawCommandForTest("STATUS");
        check(status == "OK LOADED", "the next command gets its own reply (got: " + status + ")");
    }

    std::cout << (g_failures ? "FAILED\n" : "sandbox slow restore passed\n");
    return g_failures ? 1 : 0;
}
