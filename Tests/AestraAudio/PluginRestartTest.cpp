// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PluginRestartTest — a plugin that stopped working is noticed at once, and restarting it gives the user their plugin back.
//
// Before: with the song stopped nobody noticed (the next audio block did), and the only way back was to remove the plugin and
// add it again, which lost its settings, its automation and its dry/wet. Drives the helper's echo fake through real exits.

#include "Models/UnitManager.h"
#include "Plugin/EffectChain.h"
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

namespace {
int g_failures = 0;
std::string g_helper;

void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << std::endl;
    if (!condition) ++g_failures;
}

using Plugin = std::shared_ptr<OutOfProcessPluginInstance>;

/// @p settings: what the fake does with settings it is given, OK or ERR.
Plugin makePlugin(PluginType type = PluginType::Effect, const std::string& settings = "OK") {
    PluginInfo info;
    info.id = "__aestra_test_echo__";
    info.name = info.id;
    info.format = PluginFormat::VST3;
    info.type = type;
    info.path = "/tmp/aestra-test-plugin.vst3";
    info.numAudioInputs = 2;
    info.numAudioOutputs = 2;
    PluginInstancePtr created;
    OutOfProcessPluginFactory factory(g_helper);
    factory.createPluginAsync(info, [&](PluginInstancePtr instance) { created = std::move(instance); });
    auto plugin = std::static_pointer_cast<OutOfProcessPluginInstance>(created);
    if (!plugin || !plugin->initialize(48000.0, 256)) return nullptr;
    return plugin->sendRawCommandForTest("TESTSTATE 0 " + settings) == "OK" ? plugin : nullptr;
}

/// The helper goes away with nothing playing. @return whether the app noticed, without a single audio block.
bool dieWhileStopped(const Plugin& plugin) {
    (void)plugin->sendRawCommandForTest("EXIT");
    for (int i = 0; i < 600 && !plugin->isCrashed(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return plugin->isCrashed();
}

const std::vector<uint8_t> kSound{0xCA, 0xFE, 0x12, 0x34};
const std::vector<uint8_t> kEdited{0xED, 0x17, 0x56, 0x78};
} // namespace

int main(int argc, char** argv) {
    if (argc < 2 || !std::filesystem::exists(argv[1])) {
        std::cout << "AestraPluginHost not given or not found; skipping.\n";
        return 77;
    }
    g_helper = argv[1];

    { // An effect in a mixer slot.
        EffectChain chain;
        chain.prepare(48000.0, 256);
        auto plugin = makePlugin();
        check(plugin && chain.insertPlugin(1, plugin) && plugin->loadState(kSound), "premise: an effect with settings");
        if (g_failures) return 1;
        (void)chain.saveState(); // an autosave
        chain.setSlotDryWetMix(1, 0.4f);
        chain.setSlotBypassed(1, true);
        const uint64_t identity = chain.getSlotInstanceId(1);

        check(!chain.restartPlugin(1, makePlugin()) && chain.getPlugin(1) == plugin, "a plugin that works is left alone");
        std::this_thread::sleep_for(std::chrono::milliseconds(600)); // past two looks at whether it is alive
        check(!plugin->isCrashed(), "and one that is only idle is not taken for dead");
        check(dieWhileStopped(plugin), "a plugin that dies while the song is stopped is noticed");
        check(!chain.restartPlugin(1, nullptr) && !chain.restartPlugin(0, makePlugin()) && !chain.restartPlugin(99, makePlugin()),
              "nothing to restart with, an empty slot and a slot that is not there are refused");

        check(!chain.restartPlugin(1, makePlugin(PluginType::Effect, "ERR")) && chain.getPlugin(1) == plugin,
              "one that refuses the settings does not take the slot: a save would write its defaults over them");

        auto fresh = makePlugin();
        check(chain.restartPlugin(1, fresh) && chain.getPlugin(1) == fresh, "restarting puts a fresh one in its place");
        check(!fresh->isCrashed() && fresh->isActive() && fresh->saveState() == kSound, "running, with the settings it had");
        check(chain.getSlotInstanceId(1) == identity, "its automation still finds it");
        check(chain.getSlotDryWetMix(1) == 0.4f && chain.isSlotBypassed(1), "its dry/wet and its power key are as they were");

        check(dieWhileStopped(fresh) && chain.restartPlugin(1, makePlugin()), "it can be restarted again, with no save in between");
        check(chain.getPlugin(1)->saveState() == kSound, "and still has its settings");

        // Autosave reads the settings ahead of writing them. Restart brings back what the newest one read.
        auto edited = chain.getPlugin(1);
        check(edited->loadState(kEdited), "premise: the sound was edited");
        PluginStatePreCapture ahead;
        ahead.targets = {edited};
        ahead.captureAll();
        auto capturer = ahead.capturer();
        (void)chain.saveState(&capturer);
        check(dieWhileStopped(std::dynamic_pointer_cast<OutOfProcessPluginInstance>(edited)) && chain.restartPlugin(1, makePlugin()) && chain.getPlugin(1)->saveState() == kEdited,
              "the settings of the last autosave come back, not those of the one before");
    }
    { // An instrument in the Arsenal.
        UnitManager units;
        const UnitID id = units.createUnit("Echo", UnitGroup::Synth);
        auto plugin = makePlugin(PluginType::Instrument);
        check(plugin && plugin->loadState(kSound), "premise: an instrument with settings");
        units.setUnitEnabled(id, true); // as the app does when it loads an instrument
        units.attachPlugin(id, "__aestra_test_echo__", plugin);

        auto spare = makePlugin(PluginType::Instrument);
        check(spare && !units.restartPlugin(id, spare), "an instrument that works is left alone");
        check(dieWhileStopped(plugin), "an instrument that dies while the song is stopped is noticed");
        check(units.restartPlugin(id, spare) && units.getUnitPlugin(id) == spare, "restarting puts a fresh one in its place");
        check(spare->isActive() && spare->saveState() == kSound, "running, with the sound it had, though nothing was saved since");
        check(spare->loadState(kEdited), "premise: the sound was edited");
        PluginStatePreCapture ahead;
        ahead.targets = {spare};
        ahead.captureAll();
        auto capturer = ahead.capturer();
        (void)units.saveToJSON(&capturer);
        check(dieWhileStopped(spare), "premise: it stops again");
        units.setSampleRate(96000.0);
        units.setBlockSize(1024);
        spare = makePlugin(PluginType::Instrument);
        check(units.restartPlugin(id, spare) && spare->saveState() == kEdited, "the settings of the last autosave come back");
        check(spare->preparedSampleRateForTest() == 96000.0, "and it is told the rate the Arsenal plays at");

        units.setUnitEnabled(id, false);
        auto quiet = makePlugin(PluginType::Instrument);
        check(dieWhileStopped(spare) && units.restartPlugin(id, quiet) && !quiet->isActive(), "a unit that is switched off stays off");
        check(units.getUnitPluginId(id) == "__aestra_test_echo__" && units.getUnit(id)->name == "Echo", "it is the same unit");
    }

    std::cout << (g_failures ? "FAILED" : "PASSED") << std::endl;
    return g_failures ? 1 : 0;
}
