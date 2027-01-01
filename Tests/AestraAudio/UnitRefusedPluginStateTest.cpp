// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// UnitRefusedPluginStateTest: an Arsenal instrument that refuses the settings saved in the song must not run on its
// defaults, because the next save then wrote those defaults over the song's settings (AUD-09). Insert effects have had
// this rule since #1014 (EffectChainUnreadablePluginStateTest). It uses a real built-in instrument: the point is the
// plugin that is installed and refuses.

#include "AestraJSON.h"
#include "Models/UnitManager.h"
#include "Plugin/PluginManager.h"

#include <iostream>
#include <string>

using namespace Aestra::Audio;
using Aestra::JSON;

namespace {

int g_failures = 0;
const std::string kRumble = "com.Aestrastudios.rumble";
const std::string kNewerSettings = "4e455753455454494e4753"; // "NEWSETTINGS": what a later version might write

void check(bool condition, const std::string& what) {
    std::cout << (condition ? "[PASS] " : "[FAIL] ") << what << '\n';
    if (!condition) ++g_failures;
}

// A saved Arsenal with one Rumble unit, holding `stateHex` when given and the instrument's own settings otherwise.
std::string savedSong(const std::string& stateHex) {
    UnitManager units;
    const UnitID id = units.createUnit("Bass", UnitType::Instrument);
    auto rumble = PluginManager::getInstance().createInstanceById(kRumble);
    if (rumble) rumble->initialize(48000.0, 512);
    units.attachPlugin(id, kRumble, rumble);
    std::string text = units.saveToJSON().toString();
    const std::string key = "\"pluginStateHex\"";
    const size_t start = text.find('"', text.find(key) + key.size()) + 1;
    if (!stateHex.empty()) text.replace(start, text.find('"', start) - start, stateHex);
    return text;
}

std::string stateIn(const UnitManager& units) {
    const std::string text = units.saveToJSON().toString();
    const std::string key = "\"pluginStateHex\"";
    const size_t at = text.find(key);
    if (at == std::string::npos) return {};
    const size_t start = text.find('"', at + key.size()) + 1;
    return text.substr(start, text.find('"', start) - start);
}

} // namespace

int main() {
    auto& plugins = PluginManager::getInstance();
    plugins.initialize();
    check(plugins.findPlugin(kRumble) != nullptr, "the instrument is installed");

    {
        UnitManager units;
        units.loadFromJSON(JSON::parse(savedSong(kNewerSettings)));
        const UnitID id = units.getAllUnitIDs().front();
        check(stateIn(units) == kNewerSettings, "refused settings are saved back exactly as they came");
        check(units.getUnitPlugin(id) == nullptr, "the instrument does not play on its defaults");
        const auto refused = units.instrumentsThatRefusedTheirState();
        check(refused.size() == 1 && refused[0].first == kRumble && refused[0].second == "Bass", "the song load can name it");
        check(units.instrumentsNotRestored().empty(), "it is not reported as an instrument that is not installed");

        UnitManager again;
        again.loadFromJSON(units.saveToJSON());
        check(stateIn(again) == kNewerSettings, "a second open and save keeps them too");

        const UnitID copy = again.duplicateUnit(again.getAllUnitIDs().front());
        check(again.getUnit(copy) && !again.getUnitPlugin(copy) && again.getUnit(copy)->stateRefused,
              "a duplicate of it is kept the same way");

        auto fresh = plugins.createInstanceById(kRumble);
        fresh->initialize(48000.0, 512);
        units.attachPlugin(id, kRumble, fresh);
        check(units.getUnitPlugin(id) != nullptr && units.instrumentsThatRefusedTheirState().empty() &&
                  stateIn(units) != kNewerSettings,
              "choosing the instrument again starts it afresh");
    }
    {
        UnitManager units;
        units.loadFromJSON(JSON::parse(savedSong("")));
        check(units.getUnitPlugin(units.getAllUnitIDs().front()) != nullptr && units.instrumentsThatRefusedTheirState().empty(),
              "control: settings it does take still load");
    }

    std::cout << (g_failures == 0 ? "All passed\n" : std::to_string(g_failures) + " failed\n");
    return g_failures == 0 ? 0 : 1;
}
