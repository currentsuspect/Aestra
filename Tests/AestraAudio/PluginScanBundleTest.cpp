// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// PluginScanBundleTest — a VST3 bundle is one plugin, not two.
//
// On Windows the file inside a bundle ends in .vst3 as well, and the scan took it for another plugin: every bundled VST3 was
// in the list twice (seen with real plugins on Windows, 26 Dec 2026). Folder names say it all, so this runs on every system.

#include "../Support/TestTempDirectory.h"
#include "Plugin/PluginScanner.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>

namespace fs = std::filesystem;
using namespace Aestra::Audio;

namespace {
int g_failures = 0;
void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << std::endl;
    if (!condition) ++g_failures;
}
void touch(const fs::path& file) {
    fs::create_directories(file.parent_path());
    std::ofstream(file) << "not a plugin";
}
template <typename T> void put(std::ofstream& f, const T& v) { f.write(reinterpret_cast<const char*>(&v), sizeof v); }
void put(std::ofstream& f, const std::string& s) {
    put(f, static_cast<uint32_t>(s.size()));
    f.write(s.data(), static_cast<std::streamsize>(s.size()));
}
} // namespace

int main() {
    const Aestra::Tests::ScopedTempDirectory scope{"PluginScanBundle"};
    const fs::path root = scope.path() / "plugins";
    const fs::path inner = root / "Maker" / "Synth.vst3" / "Contents" / "x86_64-win" / "Synth.vst3";
    touch(inner);
    touch(root / "Single.vst3");             // the older kind: one file
    touch(root / "Shop.vst3" / "Flat.vst3"); // a folder that only looks like a bundle
    touch(root / "Effect.clap");
    {
        PluginScanner scanner;
        scanner.clearSearchPaths();
        scanner.addSearchPath(root);
        std::multiset<std::string> asked; // every plugin the scan finds is asked about first: the folder is not a trusted one
        scanner.setFirstLoadWarningCallback([&](const fs::path& path, const std::string&) {
            asked.insert(path.lexically_relative(root).generic_string());
            return false;
        });
        scanner.scanBlocking();
        check(asked.count("Maker/Synth.vst3") == 1, "the bundle is found");
        check(asked.count("Maker/Synth.vst3/Contents/x86_64-win/Synth.vst3") == 0, "the file inside it is not a second plugin");
        check(asked.count("Single.vst3") == 1 && asked.count("Effect.clap") == 1, "single files are found");
        check(asked.count("Shop.vst3/Flat.vst3") == 1, "and one in a folder that is no bundle");
    }
    {
        // A list an older Aestra saved holds both.
        const fs::path cache = scope.path() / "scan.cache";
        {
            std::ofstream f(cache, std::ios::binary);
            f.write("NPSC", 4);
            put(f, uint32_t{2});
            put(f, uint32_t{2});
            for (const fs::path& path : {root / "Maker" / "Synth.vst3", inner}) {
                PluginInfo p;
                for (const std::string& text : {std::string("maker.synth"), std::string("Synth"), std::string("Maker"), std::string("1"), std::string("Synth"), path.string()})
                    put(f, text);
                put(f, PluginFormat::VST3);
                put(f, PluginType::Instrument);
                put(f, p.numAudioInputs);
                put(f, p.numAudioOutputs);
                put(f, p.hasMidiInput);
                put(f, p.hasMidiOutput);
                put(f, p.hasEditor);
                put(f, uint64_t{0}); // no time to compare
            }
        }
        PluginScanner scanner;
        check(scanner.loadScanCache(cache), "premise: the saved list is read");
        int listed = 0;
        for (const auto& p : scanner.getScannedPlugins()) listed += p.id == "maker.synth";
        check(listed == 1, "a saved list with doubles shows the plugin once (" + std::to_string(listed) + ")");
    }
    std::cout << (g_failures ? "FAILED" : "plugin scan bundle passed") << std::endl;
    return g_failures ? 1 : 0;
}
