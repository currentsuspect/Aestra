// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// KitFolderLoadTest: "Browse a folder" in the Arsenal loads a folder of sounds into a sampler (owner, 16 Dec 2026).
// Which sounds a kit folder holds and in what order (nested folders included, the first one is the one that loads),
// which unit a browse loads into (a second sampler adds a kit and leaves the first alone), the question before
// replacing a unit's sounds, and one undo taking the whole load back, kit folder included.

#include "../../Source/Core/KitFolderLoad.h"
#include "../Support/TestTempDirectory.h"
#include "Commands/LoadSampleCommand.h"
#include "Models/UnitManager.h"
#include "Plugin/BuiltInPlugins.h"
#include "Plugin/PluginManager.h"
#include "Plugin/SamplerPlugin.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

} // namespace

int main() {
    namespace fs = std::filesystem;
    using Aestra::KitFolderLoad;
    const Aestra::Tests::ScopedTempDirectory tempDirScope{"KitFolderLoad"};
    const auto kit = tempDirScope.path() / "808 Pack";
    std::error_code ec;
    fs::create_directories(kit / "Kicks" / "Hard", ec);
    fs::create_directories(kit / "claps", ec);
    fs::create_directories(kit / ".cache", ec);
    const auto touch = [](const fs::path& p) { std::ofstream(p) << "x"; };
    touch(kit / "Snare 2.wav");
    touch(kit / "open hat.FLAC");
    touch(kit / "notes.txt");
    touch(kit / ".hidden.wav");
    touch(kit / "Kicks" / "kick b.wav");
    touch(kit / "Kicks" / "Kick A.aif");
    touch(kit / "Kicks" / "Hard" / "slam.mp3");
    touch(kit / "claps" / "clap.ogg");
    touch(kit / ".cache" / "ghost.wav");

    std::cout << "A kit folder's sounds, nested folders included, in the order you meet them\n";
    {
        const auto s = KitFolderLoad::sounds(kit.string());
        const std::vector<fs::path> want{kit / "open hat.FLAC", kit / "Snare 2.wav", kit / "claps" / "clap.ogg",
                                         kit / "Kicks" / "Kick A.aif", kit / "Kicks" / "kick b.wav",
                                         kit / "Kicks" / "Hard" / "slam.mp3"};
        bool same = s.size() == want.size();
        for (size_t i = 0; same && i < want.size(); ++i) same = fs::path(s[i]) == want[i];
        check(same, "the folder's own sounds first, then each folder inside it, by name whatever the case");
        check(!s.empty() && fs::path(s.front()) == kit / "open hat.FLAC", "the first sound is the one that loads");
        check(KitFolderLoad::sounds((kit / "Kicks" / "Hard").string()).size() == 1, "a folder with one sound gives one");
        check(KitFolderLoad::sounds((kit / "not there").string()).empty(), "a folder that is not there gives none");
        check(KitFolderLoad::sounds({}).empty(), "no folder gives none");
        const auto empty = tempDirScope.path() / "Empty";
        fs::create_directories(empty / "inner", ec);
        touch(empty / "inner" / "readme.txt");
        check(KitFolderLoad::sounds(empty.string()).empty(), "a folder with no sounds anywhere gives none");
    }

    std::cout << "A link to a folder is not walked, so a loop cannot hang the load\n";
    {
        const auto loop = tempDirScope.path() / "Loop";
        fs::create_directories(loop, ec);
        touch(loop / "a.wav");
        fs::create_directory_symlink(loop, loop / "back up", ec);
        if (ec) {
            std::cout << "  (skipped: this system cannot make folder links)\n";
        } else {
            check(KitFolderLoad::sounds(loop.string()).size() == 1, "the linked folder adds nothing");
        }
    }

    std::cout << "A very big folder stops at the ceiling\n";
    {
        const auto big = tempDirScope.path() / "Big";
        fs::create_directories(big, ec);
        for (size_t i = 0; i < KitFolderLoad::kMaxSounds + 5; ++i) touch(big / ("s" + std::to_string(10000 + i) + ".wav"));
        check(KitFolderLoad::sounds(big.string()).size() == KitFolderLoad::kMaxSounds, "at most the ceiling of sounds");
    }

    std::cout << "Which unit a browse loads into\n";
    {
        using Row = KitFolderLoad::Row;
        using Kind = KitFolderLoad::Target::Kind;
        const std::vector<Row> rows{{1, true, true}, {2, false, false}, {3, true, false}, {4, true, false}};
        auto t = KitFolderLoad::target(rows, 3);
        check(t.kind == Kind::Unit && t.unit == 3 && !t.replaces, "the chosen empty sampler, without asking");
        t = KitFolderLoad::target(rows, 1);
        check(t.kind == Kind::Unit && t.unit == 1 && t.replaces, "the chosen sampler with a sound: ask before replacing");
        t = KitFolderLoad::target(rows, 2);
        check(t.kind == Kind::Unit && t.unit == 3 && !t.replaces,
              "a chosen unit that is not a sampler: the first empty sampler, so the first kit is left alone");
        t = KitFolderLoad::target(rows, 0);
        check(t.kind == Kind::Unit && t.unit == 3, "nothing chosen: the first empty sampler");
        t = KitFolderLoad::target({{1, true, true}, {2, false, false}}, 0);
        check(t.kind == Kind::NewSampler, "every sampler already plays something: a new sampler");
        t = KitFolderLoad::target({}, 0);
        check(t.kind == Kind::NewSampler, "an empty Arsenal: a new sampler");
        const uint64_t big = 4294967297ULL;  // unit ids are 64 bits; this one is 1 if cut to 32
        t = KitFolderLoad::target({{1, true, false}, {big, true, false}}, big);
        check(t.kind == Kind::Unit && t.unit == big, "a unit id past 32 bits stays itself");
    }

    std::cout << "The words\n";
    {
        check(KitFolderLoad::pickerTitle("Sampler 2") == "Load sounds into Sampler 2", "the picker says where the sounds go");
        check(KitFolderLoad::pickerTitle({}) == "Load sounds into a new sampler", "or that a new sampler gets them");
        const auto q = KitFolderLoad::replaceQuestion("Drums", "808 Pack", true);
        check(q.title == "Replace the sounds in Drums?" && q.confirm == "Replace", "the question names the unit");
        check(q.message.find("808 Pack") != std::string::npos && q.message.find("Undo") != std::string::npos,
              "and says what replaces them and that Undo brings them back");
        check(std::string(KitFolderLoad::kHint).find("Nothing loads") != std::string::npos,
              "the picker says hearing a sound loads nothing");
    }

    std::cout << "One undo takes a kit load back, kit folder and sound set included\n";
    {
        Aestra::Audio::UnitManager units;
        const auto id = units.createUnit("Sampler", Aestra::Audio::UnitGroup::Unknown);
        units.setUnitAudioClip(id, (kit / "Snare 2.wav").string());
        units.setUnitSoundSet(id, "Trap hats");
        const auto before = units.getUnit(id)->audioClipPath;
        const auto first = KitFolderLoad::sounds(kit.string()).front();

        // As the async load commits: the unit takes the new sound and kit, then the command records it.
        units.setUnitAudioClip(id, first);
        units.setUnitSoundFolder(id, kit.string());
        units.setUnitSoundSet(id, {});
        Aestra::Audio::LoadSampleCommand cmd(units, id, first);
        cmd.setSoundSource({}, "Trap hats", kit.string());
        cmd.markExecuted(before, "Sampler", true);

        cmd.undo();
        const auto* u = units.getUnit(id);
        check(u->audioClipPath == before && u->soundFolder.empty() && u->soundSet == "Trap hats",
              "undo puts the old sound, no kit folder and the old set back");
        cmd.redo();
        u = units.getUnit(id);
        check(u->audioClipPath == first && u->soundFolder == kit.string() && u->soundSet.empty(),
              "redo loads the kit again and clears the set");

        Aestra::Audio::LoadSampleCommand single(units, id, before);
        single.setSoundSource(kit.string(), {}, {});
        single.execute();
        u = units.getUnit(id);
        check(u->audioClipPath == before && u->soundFolder.empty(), "Load this sound leaves no kit folder behind");
        single.undo();
        check(units.getUnit(id)->soundFolder == kit.string(), "and its undo brings the kit back");
    }

    std::cout << "Undo gives back what the row played before\n";
    {
        namespace A = Aestra::Audio;
        auto& plugins = A::PluginManager::getInstance();
        check(plugins.initialize(), "the plugin list is ready");
        A::UnitManager units;
        const auto id = units.createUnit("Lead", A::UnitGroup::Unknown);
        auto synth = plugins.createInstanceById(A::BuiltInPlugins::driftInfo().id);
        check(synth && synth->initialize(48000.0, 512), "a synth to put on the row");
        units.attachPlugin(id, A::BuiltInPlugins::driftInfo().id, synth);
        synth->setParameter(0, 0.123f); // the patch

        const auto sound = (kit / "Snare 2.wav").string();
        A::LoadSampleCommand cmd(units, id, sound);
        cmd.execute();
        check(units.getUnit(id)->plugin != synth, "a dropped sample puts a sampler there");
        cmd.undo();
        check(units.getUnit(id)->plugin == synth && units.getUnit(id)->pluginId == A::BuiltInPlugins::driftInfo().id &&
                  units.getUnit(id)->audioClipPath.empty(),
              "undo puts the synth back, with its patch");
        cmd.redo();
        check(units.getUnit(id)->audioClipPath == sound, "redo loads the sample again");
        cmd.undo();
        check(units.getUnit(id)->plugin == synth, "and undo works twice");

        const auto empty = units.createUnit("New", A::UnitGroup::Unknown);
        const bool hadNone = !units.getUnit(empty)->plugin;
        A::LoadSampleCommand first(units, empty, sound);
        first.execute();
        first.undo();
        check(!hadNone || (!units.getUnit(empty)->plugin && units.getUnit(empty)->pluginState.empty()),
              "a row that had no instrument has none again");

        const auto drum = units.createUnit("Drum", A::UnitGroup::Unknown);
        units.setUnitAudioClip(drum, sound);
        auto sampler = std::dynamic_pointer_cast<A::Plugins::SamplerPlugin>(units.getUnit(drum)->plugin);
        sampler->setParameter(3, 0.777f); // release
        A::LoadSampleCommand swap(units, drum, KitFolderLoad::sounds(kit.string()).front());
        swap.execute();
        sampler->setParameter(3, 0.1f);
        swap.undo();
        check(units.getUnit(drum)->audioClipPath == sound && std::abs(sampler->getRelease() - 0.777f) < 1e-3f,
              "the old sample comes back with its envelope");
    }

    std::cout << "A sound dropped on a plugin's row can be flicked through its folder, like any other sound\n";
    {
        namespace A = Aestra::Audio;
        A::UnitManager units;
        const auto sound = (kit / "Snare 2.wav").string();
        const auto onPlugin = [&] {
            const auto id = units.createUnit("Lead", A::UnitType::Instrument);
            auto synth = A::PluginManager::getInstance().createInstanceById(A::BuiltInPlugins::driftInfo().id);
            synth->initialize(48000.0, 512);
            units.attachPlugin(id, A::BuiltInPlugins::driftInfo().id, synth);
            return id;
        };
        const auto id = onPlugin();
        units.setUnitSoundFolder(id, "/an/old/kit");
        A::LoadSampleCommand cmd(units, id, sound);
        cmd.execute();
        check(units.getUnitType(id) == A::UnitType::Sampler, "the row is a sampler row, so it has the sound strip");
        check(units.getUnit(id)->group == A::UnitGroup::Drums, "and it is grouped by what the sound is");
        check(units.getUnit(id)->soundFolder.empty(), "the arrows walk the dropped sound's folder, not an older kit");
        cmd.undo();
        check(units.getUnitType(id) == A::UnitType::Instrument && units.getUnit(id)->group == A::UnitGroup::Synth &&
                  units.getUnit(id)->soundFolder == "/an/old/kit",
              "undo makes it the plugin's row again");
        cmd.redo();
        check(units.getUnitType(id) == A::UnitType::Sampler, "redo makes it a sampler row again");

        const auto dropped = onPlugin(); // the way the app loads a dropped sound: decoded first
        check(units.setUnitAudioClipFromDecoded(dropped, sound, std::vector<float>(4800, 0.1f), 48000, 1, {}, 0.1),
              "a decoded sound loads");
        check(units.getUnitType(dropped) == A::UnitType::Sampler, "and that row is a sampler row too");

        units.setUnitType(dropped, A::UnitType::Instrument); // what a song saved before this holds
        A::UnitManager reopened;
        reopened.loadFromJSON(units.saveToJSON());
        check(reopened.getUnitType(dropped) == A::UnitType::Sampler, "a song saved before this opens with it as one");
        const auto synthRow = onPlugin();
        A::UnitManager again;
        again.loadFromJSON(units.saveToJSON());
        check(again.getUnitType(synthRow) == A::UnitType::Instrument, "a plugin's row stays a plugin's row");
    }

    if (g_failures) {
        std::cout << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "[PASS] KitFolderLoadTest\n";
    return 0;
}
