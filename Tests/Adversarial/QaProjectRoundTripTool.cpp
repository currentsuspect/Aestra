// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// QA campaign tool: loads a project file, then saves and reloads it N times, printing whether each pass
// changes the serialized project (hash lines ignored) and the first differing line. Used to triage the
// untrusted-input fuzzer's "project-unstable-roundtrip" findings (QA-016).
//
// Usage: QaProjectRoundTripTool <project.aes> [passes=3] [--grep TEXT]

#include "../../Source/Core/ProjectSerializer.h"
#include "Models/TrackManager.h"
#include "Plugin/PluginManager.h"

#include <filesystem>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>
#include <string>

using namespace Aestra::Audio;
namespace fs = std::filesystem;

static std::shared_ptr<TrackManager> makeManager() {
    auto tm = std::make_shared<TrackManager>();
    tm->setOutputSampleRate(48000);
    tm->setInputSampleRate(48000);
    tm->setInputChannelCount(0);
    tm->getUnitManager().setPatternManager(&tm->getPatternManager());
    tm->getPlaylistModel().setPatternManager(&tm->getPatternManager());
    return tm;
}

static std::string snapshot(const std::shared_ptr<TrackManager>& tm) {
    auto r = ProjectSerializer::serialize(tm, tm->getPlaylistModel().getBPM(), 0.0, 2);
    std::istringstream in(r.ok ? r.contents : std::string("<serialize failed>"));
    std::string line, out;
    while (std::getline(in, line))
        if (line.find("\"hash\":") == std::string::npos) out += line + "\n";
    return out;
}

static std::string firstDiff(const std::string& a, const std::string& b) {
    std::istringstream ia(a), ib(b);
    std::string la, lb;
    int n = 0;
    while (true) {
        const bool ga = static_cast<bool>(std::getline(ia, la)), gb = static_cast<bool>(std::getline(ib, lb));
        ++n;
        if (!ga && !gb) return {};
        if (!ga || !gb || la != lb) return "line " + std::to_string(n) + ": '" + (ga ? la : "<eof>") + "' -> '" + (gb ? lb : "<eof>") + "'";
    }
}

int main(int argc, char** argv) {
    if (argc < 2) { std::cerr << "usage: QaProjectRoundTripTool <project.aes> [passes] [--grep TEXT]\n"; return 2; }
    const std::string input = argv[1];
    int passes = 3;
    std::string grep;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--grep" && i + 1 < argc) grep = argv[++i];
        else passes = std::stoi(a);
    }
    PluginManager::getInstance().initialize();
    std::random_device rd;
    const fs::path dir = fs::temp_directory_path() / "Aestra_tests" / ("QaRoundTrip_" + std::to_string(rd()));
    fs::create_directories(dir);

    auto tm = makeManager();
    auto res = ProjectSerializer::load(input, tm);
    std::cout << "load input: " << (res.ok ? "ok" : "FAILED " + res.errorMessage) << "\n";
    if (!res.ok) return 1;
    std::string prev = snapshot(tm);
    auto show = [&](const std::string& snap, int pass) {
        if (grep.empty()) return;
        std::istringstream in(snap);
        std::string line;
        int n = 0;
        while (std::getline(in, line))
            if (++n, line.find(grep) != std::string::npos) std::cout << "  pass " << pass << " line " << n << ": " << line << "\n";
    };
    show(prev, 0);
    int changes = 0;
    for (int p = 1; p <= passes; ++p) {
        const fs::path file = dir / ("pass" + std::to_string(p) + ".aes");
        if (!ProjectSerializer::save(file.string(), tm, tm->getPlaylistModel().getBPM(), 0.0)) {
            std::cout << "pass " << p << ": SAVE FAILED\n";
            return 1;
        }
        tm = makeManager();
        res = ProjectSerializer::load(file.string(), tm);
        if (!res.ok) { std::cout << "pass " << p << ": LOAD FAILED " << res.errorMessage << "\n"; return 1; }
        const std::string now = snapshot(tm);
        show(now, p);
        const std::string d = firstDiff(prev, now);
        std::cout << "pass " << p << ": " << (d.empty() ? "stable" : "CHANGED " + d) << "\n";
        if (!d.empty()) ++changes;
        prev = now;
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
    return changes == 0 ? 0 : 1;
}
