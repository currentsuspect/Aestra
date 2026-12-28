// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// QA campaign (Dec 2026) scaling benchmark. For each track count N (default 1,5,10,25,50,100) it builds a
// project through Muse, the same command surface the app and the agent use:
//   N playlist lanes, each with a 2-second 48 kHz mono audio clip at bar 1 and bar 3, and
//   N sampler units, each loaded with that sample and playing a 16-note pattern arranged on its lane.
// Then it measures, for that project:
//   - build time (all Muse requests), serialize time, save time, load time, saved file size;
//   - resident memory after the build (from /proc/self/statm, Linux only; 0 elsewhere);
//   - processBlock wall time for --blocks steady-state blocks of --block frames: avg, p50, p95, p99, max,
//     share of the real-time budget, and the count of blocks over budget (an offline "xrun" count).
// Output: one JSON object per N on stdout (and in --json FILE as a JSON array). Nothing here asserts a
// target: the campaign records numbers; it does not invent pass/fail thresholds.
//
// Usage: QaScalingBench [--tracks 1,5,10] [--blocks 2000] [--block 256] [--json out.json]

#include "../../Source/Core/ProjectSerializer.h"
#include "AestraJSON.h"
#include "AudioEngine.h"
#include "Commands/CommandRegistry.h"
#include "Core/PlaybackGraphController.h"
#include "Commands/MuseService.h"
#include "Models/TrackManager.h"
#include "Plugin/PluginManager.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>
#if defined(__linux__)
#include <unistd.h>
#endif

using namespace Aestra;
using namespace Aestra::Audio;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

constexpr uint32_t kRate = 48000;

double msSince(Clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

double residentMiB() {
#if defined(__linux__)
    std::ifstream f("/proc/self/statm");
    long pages = 0, resident = 0;
    if (f >> pages >> resident)
        return static_cast<double>(resident) * static_cast<double>(sysconf(_SC_PAGESIZE)) / (1024.0 * 1024.0);
#endif
    return 0.0;
}

void writeTone(const fs::path& p, uint32_t frames) {
    std::ofstream f(p, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    f.write("RIFF", 4);
    u32(36 + frames * 2);
    f.write("WAVEfmt ", 8);
    u32(16);
    u16(1);
    u16(1);
    u32(kRate);
    u32(kRate * 2);
    u16(2);
    u16(16);
    f.write("data", 4);
    u32(frames * 2);
    for (uint32_t i = 0; i < frames; ++i) {
        const double s = 0.25 * std::sin(2.0 * 3.14159265358979 * 220.0 * i / kRate);
        u16(static_cast<uint16_t>(static_cast<int16_t>(s * 32767.0)));
    }
}

std::shared_ptr<TrackManager> makeManager() {
    auto tm = std::make_shared<TrackManager>();
    tm->setOutputSampleRate(kRate);
    tm->setInputSampleRate(kRate);
    tm->setInputChannelCount(0);
    tm->getUnitManager().setPatternManager(&tm->getPatternManager());
    tm->getPlaylistModel().setPatternManager(&tm->getPatternManager());
    return tm;
}

struct Result {
    int tracks = 0;
    int failedRequests = 0;
    double buildMs = 0, serializeMs = 0, saveMs = 0, loadMs = 0;
    uintmax_t fileBytes = 0;
    double rssMiB = 0;
    double avgUs = 0, p50Us = 0, p95Us = 0, p99Us = 0, maxUs = 0, budgetUs = 0;
    int overBudget = 0;
    bool finite = true;
    double peak = 0;
};

double percentile(std::vector<double> v, double q) {
    if (v.empty())
        return 0.0;
    std::sort(v.begin(), v.end());
    const size_t i = std::min(v.size() - 1, static_cast<size_t>(q * static_cast<double>(v.size() - 1) + 0.5));
    return v[i];
}

Result runOne(int n, int blocks, uint32_t block, const fs::path& dir, const fs::path& tone) {
    Result r;
    r.tracks = n;
    auto tm = makeManager();
    AudioEngine engine;
    engine.setSampleRate(kRate);
    engine.setBufferConfig(block, 2);
    MuseService::wireHeadlessEngine(tm, engine);
    engine.initialize();
    MuseService service(tm.get(), &engine);
    int reqId = 0;
    auto call = [&](const std::string& verb, JSON args) {
        JSON req = JSON::object();
        req.set("id", JSON(static_cast<double>(++reqId)));
        req.set("verb", JSON(verb));
        req.set("args", args);
        JSON resp = JSON::parse(service.handleRequest(req.toString()));
        if (!resp.has("status") || resp["status"].asString() != "ok") {
            ++r.failedRequests;
            std::cerr << "  request refused: " << verb << " -> " << resp.toString().substr(0, 200) << "\n";
        }
        return resp;
    };

    const auto t0 = Clock::now();
    for (int i = 0; i < n; ++i) {
        call("add_lane", JSON::object());
        for (double bar : {1.0, 3.0}) {
            if (std::getenv("QA_BENCH_NO_AUDIO_CLIPS"))
                break; // diagnostic: pattern clips only
            JSON a = JSON::object();
            a.set("track", JSON(static_cast<double>(i)));
            a.set("file", JSON(tone.string()));
            a.set("bar", JSON(bar));
            call("add_clip", a);
        }
        JSON u = call("add_unit", JSON::object());
        const double unitId = u["result"].has("createdId") ? u["result"]["createdId"].asNumber() : (i + 1);
        JSON ls = JSON::object();
        ls.set("unit", JSON(unitId));
        ls.set("file", JSON(tone.string()));
        call("load_sample", ls);
        // The unit's default pattern id, from list_units.
        double patternId = 0;
        JSON units = call("list_units", JSON::object());
        const JSON& list = units["result"]["units"];
        for (size_t k = 0; k < list.size(); ++k)
            if (list[k]["id"].asNumber() == unitId && list[k].has("defaultPatternId"))
                patternId = list[k]["defaultPatternId"].asNumber();
        std::string notes;
        for (int s = 0; s < 16; ++s)
            notes += (s ? ";" : "") + std::to_string(s * 0.25) + "," + std::to_string(48 + (s * 7 + i) % 24) + ",0.25";
        JSON an = JSON::object();
        an.set("pattern", JSON(patternId));
        an.set("unit", JSON(unitId));
        an.set("notes", JSON(notes));
        call("add_notes", an);
        JSON ap = JSON::object();
        ap.set("pattern", JSON(patternId));
        ap.set("track", JSON(static_cast<double>(i)));
        ap.set("start", JSON(0.0));
        call("arrange_pattern", ap);
    }
    r.buildMs = msSince(t0);
    r.rssMiB = residentMiB();

    const double bpm = tm->getPlaylistModel().getBPM();
    auto t1 = Clock::now();
    auto ser = ProjectSerializer::serialize(tm, bpm, 0.0, 2);
    r.serializeMs = msSince(t1);
    const fs::path file = dir / ("scale_" + std::to_string(n) + ".aes");
    t1 = Clock::now();
    if (!ProjectSerializer::save(file.string(), tm, bpm, 0.0))
        ++r.failedRequests;
    r.saveMs = msSince(t1);
    std::error_code ec;
    r.fileBytes = fs::file_size(file, ec);
    {
        auto fresh = makeManager();
        t1 = Clock::now();
        auto res = ProjectSerializer::load(file.string(), fresh);
        r.loadMs = msSince(t1);
        if (!res.ok)
            ++r.failedRequests;
    }

    // Playback the way the app starts it: publish the channel slot map and the audio graph (AestraApp::run
    // drains graph rebuilds continuously; headless we drain here), then TrackManager::play(), which schedules
    // the timeline's pattern clips and sends the transport command the engine drains in processBlock.
    tm->buildAndShareSlotMap();
    if (auto slotMap = tm->getChannelSlotMapShared())
        engine.setChannelSlotMap(slotMap);
    PlaybackGraphController graph;
    graph.setTrackManager(tm.get());
    graph.setAudioEngine(&engine);
    graph.requestRebuild(GraphDirtyReason::TimelineChanged);
    graph.drainIfDirty(static_cast<double>(kRate));
    if (std::getenv("QA_BENCH_MUSE_PLAY"))
        call("play", JSON::object()); // diagnostic: the Muse play verb instead of TrackManager::play
    else
        tm->play();
    // Steady-state render: the first 8 blocks after play are warmup and not timed.
    std::vector<float> out(static_cast<size_t>(block) * 2, 0.0f);
    std::vector<double> times;
    times.reserve(static_cast<size_t>(blocks));
    r.budgetUs = 1e6 * block / kRate;
    for (int b = 0; b < blocks + 8; ++b) {
        engine.performNonRealtimeMaintenance();
        const auto tb = Clock::now();
        engine.processBlock(out.data(), nullptr, block, 0.0);
        const double us = std::chrono::duration<double, std::micro>(Clock::now() - tb).count();
        for (float v : out) {
            if (!std::isfinite(v))
                r.finite = false;
            else
                r.peak = std::max(r.peak, static_cast<double>(std::fabs(v)));
        }
        if (b >= 8)
            times.push_back(us);
    }
    tm->stop();
    double sum = 0;
    for (double t : times) {
        sum += t;
        if (t > r.budgetUs)
            ++r.overBudget;
    }
    r.avgUs = times.empty() ? 0 : sum / static_cast<double>(times.size());
    r.p50Us = percentile(times, 0.50);
    r.p95Us = percentile(times, 0.95);
    r.p99Us = percentile(times, 0.99);
    r.maxUs = times.empty() ? 0 : *std::max_element(times.begin(), times.end());
    return r;
}

std::string toJson(const Result& r, int blocks, uint32_t block) {
    std::ostringstream o;
    o.setf(std::ios::fixed);
    o.precision(2);
    o << "{\"tracks\":" << r.tracks << ",\"failedRequests\":" << r.failedRequests << ",\"buildMs\":" << r.buildMs
      << ",\"serializeMs\":" << r.serializeMs << ",\"saveMs\":" << r.saveMs << ",\"loadMs\":" << r.loadMs
      << ",\"fileBytes\":" << r.fileBytes << ",\"rssMiB\":" << r.rssMiB << ",\"block\":" << block
      << ",\"blocks\":" << blocks << ",\"budgetUs\":" << r.budgetUs << ",\"avgUs\":" << r.avgUs
      << ",\"p50Us\":" << r.p50Us << ",\"p95Us\":" << r.p95Us << ",\"p99Us\":" << r.p99Us << ",\"maxUs\":" << r.maxUs
      << ",\"avgLoadPct\":" << (100.0 * r.avgUs / r.budgetUs) << ",\"overBudget\":" << r.overBudget
      << ",\"finite\":" << (r.finite ? "true" : "false") << ",\"peak\":" << r.peak << "}";
    return o.str();
}

} // namespace

int main(int argc, char** argv) {
    PluginManager::getInstance().initialize();
    CommandRegistry::initialize();
    std::vector<int> counts = {1, 5, 10, 25, 50, 100};
    int blocks = 2000;
    uint32_t block = 256;
    std::string jsonOut;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--tracks") {
            counts.clear();
            std::stringstream ss(next());
            for (std::string t; std::getline(ss, t, ',');)
                counts.push_back(std::stoi(t));
        } else if (a == "--blocks") {
            blocks = std::stoi(next());
        } else if (a == "--block") {
            const int b = std::stoi(next());
            if (b <= 0) {
                std::cerr << "--block must be positive\n";
                return 2;
            }
            block = static_cast<uint32_t>(b);
        } else if (a == "--json") {
            jsonOut = next();
        } else {
            std::cerr << "unknown option " << a << "\n";
            return 2;
        }
    }
    std::random_device rd;
    const fs::path dir = fs::temp_directory_path() / "Aestra_tests" / ("QaScalingBench_" + std::to_string(rd()));
    fs::create_directories(dir);
    const fs::path tone = dir / "tone2s.wav";
    writeTone(tone, 2 * kRate);

    std::vector<std::string> rows;
    int failures = 0;
    for (int n : counts) {
        const Result r = runOne(n, blocks, block, dir, tone);
        rows.push_back(toJson(r, blocks, block));
        std::cout << rows.back() << std::endl;
        failures += r.failedRequests + (r.finite ? 0 : 1);
    }
    if (!jsonOut.empty()) {
        std::ofstream f(jsonOut);
        if (f) {
            f << "[\n";
            for (size_t i = 0; i < rows.size(); ++i)
                f << "  " << rows[i] << (i + 1 < rows.size() ? ",\n" : "\n");
            f << "]\n";
            f.close();
        }
        if (!f) {
            std::cerr << "could not write " << jsonOut << "\n";
            ++failures;
        }
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
    return failures ? 1 : 0;
}
