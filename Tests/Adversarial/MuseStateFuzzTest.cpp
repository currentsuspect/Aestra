// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// MuseStateFuzzTest — adversarial, schema-driven state fuzzer (QA campaign, Dec 2026).
//
// Drives a headless session through MuseService, the surface every edit an agent makes goes through
// (and the same CommandHistory the UI's Ctrl+Z walks), with random mutation verbs whose arguments come
// from MuseGrammar's own schema: valid ids, boundary values, out-of-range values, hostile strings. It is
// deterministic for a given --seed, so any failure replays exactly.
//
// Oracles, checked after every step against the serialized project (ProjectSerializer::serialize):
//   1. Atomicity: a refused verb (validation_error / execution_error / parse_error) leaves the project
//      byte-identical and the history unchanged.
//   2. Reversibility: a reference model records the snapshot at every history position; undo must restore
//      the previous snapshot and redo the next one, exactly. A refused undo/redo must agree with the model.
//   3. Bookkeeping: a mutation that changes the project must add exactly one undo step.
//   4. Persistence: every --roundtrip-every steps the snapshot is saved, loaded into a fresh session and
//      serialized again; the two must match.
//   5. Audio: every --audio-every steps the engine plays a few blocks; the output must be finite and the
//      engine must not report sanitized NaN samples.
//   6. Real-time safety: while the engine is inside processBlock, heap allocations and pthread mutex locks
//      on that thread are counted (steady-state blocks only; the first block after a play start is warmup).
//
// Findings are printed as FINDING lines with the seed and step, then the test fails. --keep-going keeps
// fuzzing after a finding (used for discovery runs); the default stops at the first one so CI stays fast.
//
// Usage: MuseStateFuzzTest [--seed N] [--steps N] [--seeds N] [--roundtrip-every N] [--audio-every N]
//                          [--keep-going] [--trace]

#include "../../Source/Core/ProjectSerializer.h"
#include "../Support/TestTempDirectory.h"
#include "AestraJSON.h"
#include "AudioEngine.h"
#include "Commands/CommandRegistry.h"
#include "Commands/MuseGrammar.h"
#include "Commands/MuseService.h"
#include "Core/PlaybackGraphController.h"
#include "Models/TrackManager.h"
#include "Plugin/PluginManager.h"
#include "RealtimeThreadGuard.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <new>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <malloc.h> // _aligned_malloc / _aligned_free: MSVC has no std::aligned_alloc
#endif

#if defined(__linux__)
#include <dlfcn.h>
#include <pthread.h>
#define AESTRA_FUZZ_LOCK_TRAP 1
#else
#define AESTRA_FUZZ_LOCK_TRAP 0
#endif

namespace fs = std::filesystem;
using namespace Aestra;
using namespace Aestra::Audio;

// =============================================================================
// Real-time trap: allocations and mutex locks on the processBlock thread.
// =============================================================================
namespace {
std::atomic<bool> g_rtTrapArmed{false};
std::atomic<uint64_t> g_rtAllocs{0};
std::atomic<uint64_t> g_rtLocks{0};
thread_local bool g_inTrap = false;

inline void noteRtAlloc() noexcept {
    if (g_rtTrapArmed.load(std::memory_order_relaxed) && !g_inTrap && Aestra::Audio::isRealtimeAudioThread()) {
        g_inTrap = true;
        g_rtAllocs.fetch_add(1, std::memory_order_relaxed);
        g_inTrap = false;
    }
}
} // namespace

void* operator new(std::size_t size) {
    noteRtAlloc();
    if (void* p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) {
    noteRtAlloc();
    if (void* p = std::malloc(size ? size : 1))
        return p;
    throw std::bad_alloc();
}
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    noteRtAlloc();
    return std::malloc(size ? size : 1);
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    noteRtAlloc();
    return std::malloc(size ? size : 1);
}
void* operator new(std::size_t size, std::align_val_t al) {
    noteRtAlloc();
    std::size_t a = static_cast<std::size_t>(al);
    std::size_t rounded = ((size ? size : 1) + a - 1) / a * a;
#if defined(_WIN32)
    if (void* p = _aligned_malloc(rounded, a))
#else
    if (void* p = std::aligned_alloc(a, rounded))
#endif
        return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
#if defined(_WIN32)
void operator delete(void* p, std::align_val_t) noexcept { _aligned_free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { _aligned_free(p); }
#else
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }
#endif

#if AESTRA_FUZZ_LOCK_TRAP
namespace {
using MutexLockFn = int (*)(pthread_mutex_t*);
MutexLockFn g_realMutexLock = nullptr;
} // namespace
extern "C" int pthread_mutex_lock(pthread_mutex_t* m) {
    if (!g_realMutexLock)
        g_realMutexLock = reinterpret_cast<MutexLockFn>(dlsym(RTLD_NEXT, "pthread_mutex_lock"));
    if (g_rtTrapArmed.load(std::memory_order_relaxed) && !g_inTrap && Aestra::Audio::isRealtimeAudioThread()) {
        g_inTrap = true;
        g_rtLocks.fetch_add(1, std::memory_order_relaxed);
        g_inTrap = false;
    }
    return g_realMutexLock(m);
}
#endif

namespace {

constexpr int kRate = 48000;
constexpr uint32_t kBlock = 256;

struct Options {
    uint64_t seed = 1;
    int seeds = 1;
    int steps = 400;
    int roundtripEvery = 25;
    int audioEvery = 10;
    bool keepGoing = false;
    bool trace = false;
    std::set<std::string> skipVerbs; // --skip-verbs a,b: steer away from verbs with a known open finding
    bool strictRoundtrip = false;    // --strict-roundtrip: do not mask QA-003 (lane with no track gains one on load)
    std::string script; // --script FILE: run these JSON requests in order and print each step's effect
    bool bootstrap = false; // --bootstrap: with --script, start from the same project a fuzz seed starts from
};

int g_findings = 0;
std::map<std::string, int> g_findingKinds;

void finding(const std::string& kind, uint64_t seed, int step, const std::string& detail) {
    ++g_findings;
    ++g_findingKinds[kind];
    if (g_findingKinds[kind] <= 3) // first few of each kind in full; the summary counts the rest
        std::cout << "FINDING [" << kind << "] seed=" << seed << " step=" << step << ": " << detail << "\n";
}

bool writeToneWav(const fs::path& path, int numSamples, double freq) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;
    auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t dataSize = static_cast<uint32_t>(numSamples) * 2u;
    out.write("RIFF", 4);
    u32(36u + dataSize);
    out.write("WAVE", 4);
    out.write("fmt ", 4);
    u32(16);
    u16(1);
    u16(1);
    u32(kRate);
    u32(kRate * 2);
    u16(2);
    u16(16);
    out.write("data", 4);
    u32(dataSize);
    for (int i = 0; i < numSamples; ++i) {
        const double x = 0.5 * std::sin(2.0 * 3.14159265358979323846 * freq * i / kRate);
        const auto s = static_cast<int16_t>(std::lround(x * 32767.0));
        out.write(reinterpret_cast<const char*>(&s), sizeof(s));
    }
    return static_cast<bool>(out);
}

// A headless session wired the way MuseRepl wires one.
// Fields that legitimately differ between equal projects: the file's own integrity hash (derived from the
// rest) and id allocators, which by design never hand an id out twice, even after undo.
std::string normalizeSnapshot(const std::string& text) {
    std::istringstream in(text);
    std::string line, out;
    while (std::getline(in, line)) {
        if (line.find("\"hash\":") != std::string::npos || line.find("\"nextId\":") != std::string::npos)
            continue;
        out += line;
        out += '\n';
    }
    return out;
}

// QA-003: a lane created with no owning track (Muse add_lane) is given a track on load, so the "tracks"
// block and lanes' "trackId" differ after one save+load. Masked by default so the round-trip oracle keeps
// finding other drift; --strict-roundtrip turns the mask off.
std::string maskQa003(const std::string& text) {
    std::istringstream in(text);
    std::string line, out;
    int skipDepth = 0;
    while (std::getline(in, line)) {
        if (skipDepth > 0) {
            for (char ch : line)
                skipDepth += (ch == '[' || ch == '{') ? 1 : (ch == ']' || ch == '}') ? -1 : 0;
            continue;
        }
        if (line.find("\"tracks\": [") != std::string::npos && line.find(']') == std::string::npos) {
            skipDepth = 1;
            continue;
        }
        if (line.find("\"tracks\": []") != std::string::npos || line.find("\"trackId\":") != std::string::npos)
            continue;
        out += line;
        out += '\n';
    }
    return out;
}

struct Session {
    std::shared_ptr<TrackManager> tm = std::make_shared<TrackManager>();
    AudioEngine engine;
    std::unique_ptr<MuseService> service;

    Session() {
        tm->setOutputSampleRate(kRate);
        tm->setInputSampleRate(kRate);
        tm->setInputChannelCount(0);
        tm->getUnitManager().setPatternManager(&tm->getPatternManager());
        tm->getPlaylistModel().setPatternManager(&tm->getPatternManager());
        engine.setSampleRate(kRate);
        engine.setBufferConfig(kBlock, 2);
        MuseService::wireHeadlessEngine(tm, engine);
        engine.initialize();
        service = std::make_unique<MuseService>(tm.get(), &engine);
        // Unlimited history, so the reference model and the stack stay aligned.
        tm->getCommandHistory().setMaxHistorySize(0);
        tm->getCommandHistory().setMaxHistoryMemory(0);
    }

    JSON call(const std::string& verb, const JSON& args = JSON::object()) {
        JSON req = JSON::object();
        req.set("id", JSON(1.0));
        req.set("verb", JSON(verb));
        req.set("args", args);
        return JSON::parse(service->handleRequest(req.toString()));
    }

    // Empty unless the last snapshot() could not serialize the project (QA-001 class of failure). Callers
    // report it instead of storing the returned text as a project state.
    std::string snapshotError;

    std::string snapshot() {
        snapshotError.clear();
        ProjectSerializer::SerializeResult ser;
        try {
            ser = ProjectSerializer::serialize(tm, tm->getPlaylistModel().getBPM(), 0.0, 2);
        } catch (const std::exception& e) {
            snapshotError = std::string("serialize threw: ") + e.what();
            return "<" + snapshotError + ">";
        }
        if (!ser.ok) {
            snapshotError = "serialize failed";
            return "<serialize failed>";
        }
        return normalizeSnapshot(ser.contents) + "\nengineBpm=" + std::to_string(engine.getBPM());
    }
};

// Pools of live identifiers, refreshed from the read-only queries before each step.
struct Pools {
    int trackCount = 0;
    int laneCount = 0;
    std::vector<double> unitIds;
    std::vector<double> patternIds;
    std::vector<std::string> clipIds;
    std::vector<std::string> laneIds;
    std::vector<std::string> pluginIds;

    void refresh(Session& s) {
        unitIds.clear();
        patternIds.clear();
        clipIds.clear();
        laneIds.clear();
        JSON tracks = s.call("list_tracks");
        trackCount = tracks["result"].has("tracks") ? static_cast<int>(tracks["result"]["tracks"].size()) : 0;
        JSON units = s.call("list_units");
        if (units["result"].has("units"))
            for (size_t i = 0; i < units["result"]["units"].size(); ++i)
                unitIds.push_back(units["result"]["units"][i]["id"].asNumber());
        JSON patterns = s.call("list_patterns");
        if (patterns["result"].has("patterns"))
            for (size_t i = 0; i < patterns["result"]["patterns"].size(); ++i)
                patternIds.push_back(patterns["result"]["patterns"][i]["id"].asNumber());
        JSON clips = s.call("list_clips");
        laneCount = 0;
        if (clips["result"].has("lanes")) {
            const JSON& lanes = clips["result"]["lanes"];
            laneCount = static_cast<int>(lanes.size());
            for (size_t i = 0; i < lanes.size(); ++i) {
                if (lanes[i].has("id") && lanes[i]["id"].isString())
                    laneIds.push_back(lanes[i]["id"].asString());
                if (!lanes[i].has("clips"))
                    continue;
                for (size_t c = 0; c < lanes[i]["clips"].size(); ++c)
                    if (lanes[i]["clips"][c]["id"].isString())
                        clipIds.push_back(lanes[i]["clips"][c]["id"].asString());
            }
        }
        // Ids carry a per-process random prefix and a creation counter; sort them so the pick by index does
        // not depend on the engine's container iteration order (keeps a seed's run reproducible).
        std::sort(laneIds.begin(), laneIds.end());
        std::sort(clipIds.begin(), clipIds.end());
        if (pluginIds.empty()) {
            JSON plugins = s.call("list_plugins");
            if (plugins["result"].has("plugins"))
                for (size_t i = 0; i < plugins["result"]["plugins"].size(); ++i)
                    pluginIds.push_back(plugins["result"]["plugins"][i]["id"].asString());
        }
    }
};

class ArgGen {
public:
    ArgGen(std::mt19937_64& rng, Pools& pools, std::vector<std::string> files)
        : m_rng(rng), m_pools(pools), m_files(std::move(files)) {}

    int pick(int n) { return n <= 0 ? 0 : static_cast<int>(m_rng() % static_cast<uint64_t>(n)); }
    bool chance(int percent) { return pick(100) < percent; }
    double uniform(double lo, double hi) { return std::uniform_real_distribution<double>(lo, hi)(m_rng); }

    JSON build(const CommandSchema& schema) {
        JSON args = JSON::object();
        for (const auto& flag : schema.flags) {
            if (!flag.required && chance(50))
                continue;
            if (flag.required && chance(2))
                continue; // a missing required flag must be refused cleanly
            args.set(flag.name, value(schema, flag));
        }
        if (chance(2))
            args.set("bogus_flag", JSON(1.0)); // unknown flags must be refused
        return args;
    }

private:
    JSON value(const CommandSchema& schema, const FlagSchema& flag) {
        const std::string& n = flag.name;
        // Wrong JSON type, now and then: the grammar must refuse it, not coerce it into something odd.
        if (chance(3))
            return chance(50) ? JSON(std::string("not-a-number")) : JSON(1.0e300);

        switch (flag.type) {
        case FlagType::Id:
            return JSON(idFor(schema, n));
        case FlagType::Bool:
            return JSON(chance(50));
        case FlagType::Int:
            return JSON(static_cast<double>(intFor(n, flag)));
        case FlagType::Float:
            return JSON(floatFor(n, flag));
        case FlagType::String:
            return JSON(stringFor(schema, n));
        }
        return JSON();
    }

    std::string idFor(const CommandSchema& schema, const std::string& name) {
        const bool garbage = chance(8);
        if (garbage) {
            static const char* bad[] = {"", "0", "ffffffffffffffffffffffffffffffff", "zz", "-1",
                                        "00000000000000000000000000000000"};
            return bad[pick(6)];
        }
        if (name == "lane" || (schema.category == CommandCategory::Clip && name != "id" && name != "clip"))
            return m_pools.laneIds.empty() ? std::string("") : m_pools.laneIds[pick((int)m_pools.laneIds.size())];
        return m_pools.clipIds.empty() ? std::string("") : m_pools.clipIds[pick((int)m_pools.clipIds.size())];
    }

    long long intFor(const std::string& name, const FlagSchema& flag) {
        if (chance(6)) {
            static const long long hostile[] = {-1, 0, 2147483647LL, -2147483648LL, 9007199254740993LL, 1000000};
            return hostile[pick(6)];
        }
        if (name == "track" || name == "to") {
            if (chance(10))
                return -1; // master
            return pick(std::max(1, m_pools.trackCount + 1)); // one past the end now and then
        }
        if (name == "pattern")
            return m_pools.patternIds.empty() ? 1 : static_cast<long long>(m_pools.patternIds[pick((int)m_pools.patternIds.size())]);
        if (name == "unit")
            return m_pools.unitIds.empty() ? 1 : static_cast<long long>(m_pools.unitIds[pick((int)m_pools.unitIds.size())]);
        if (name == "lane")
            return pick(std::max(1, m_pools.laneCount + 1));
        if (name == "pitch")
            return chance(10) ? (chance(50) ? 0 : 127) : 36 + pick(48);
        if (name == "bar")
            return chance(10) ? 9999 : 1 + pick(16);
        double lo = std::isnan(flag.minValue) ? 0.0 : flag.minValue;
        double hi = std::isnan(flag.maxValue) ? lo + 16.0 : flag.maxValue;
        if (chance(15))
            return static_cast<long long>(chance(50) ? lo : hi);
        return static_cast<long long>(lo) + pick(static_cast<int>(std::max(1.0, hi - lo + 1)));
    }

    double floatFor(const std::string& name, const FlagSchema& flag) {
        if (chance(6)) {
            static const double hostile[] = {-1.0, 0.0, 1e-300, 1e12, -1e12, 4294967296.0};
            return hostile[pick(6)];
        }
        double lo = std::isnan(flag.minValue) ? 0.0 : flag.minValue;
        double hi = std::isnan(flag.maxValue) ? (name == "start" || name == "position" ? 64.0 : lo + 8.0)
                                                : flag.maxValue;
        if (name == "value" && std::isnan(flag.maxValue))
            hi = 300.0; // bpm-ish
        if (chance(15))
            return chance(50) ? lo : hi;
        if (chance(5))
            return chance(50) ? std::nextafter(lo, -1e308) : std::nextafter(hi, 1e308); // one ulp outside
        return uniform(lo, hi);
    }

    std::string stringFor(const CommandSchema& schema, const std::string& name) {
        if (name == "file") {
            if (chance(80) && !m_files.empty())
                return m_files[pick((int)m_files.size())];
            // AESTRA_QA_AVOID_QA004=1 swaps "." (QA-004, miniaudio over-read on paths ending in '.') for another
            // directory, so long sanitizer runs are not stopped by an already-known finding.
            static const char* dotPath = std::getenv("AESTRA_QA_AVOID_QA004") ? "/tmp" : ".";
            const char* bad[] = {"", "/nonexistent/x.wav", "/dev/null", "/etc/passwd", dotPath, "C:\\nul"};
            return bad[pick(6)];
        }
        if (name == "notes")
            return notes();
        if (name == "steps")
            return steps();
        if (name == "type")
            return chance(80) ? (chance(50) ? "sampler" : "808") : (chance(50) ? "" : "SAMPLER");
        if (name == "param")
            return chance(70) ? std::to_string(pick(12)) : (chance(50) ? "mix" : "no such param");
        if (name == "value" && schema.verb == "set_effect_param") {
            static const char* vals[] = {"0", "1", "0.5", "-0.1", "1.5", "3.5k", "-1.0 dB", "2:1", "nan", "inf",
                                         "1e309", "", "36"};
            return vals[pick(13)];
        }
        if (name == "id" || name == "plugin" || name == "effect")
            return m_pools.pluginIds.empty() || chance(10) ? "nope" : m_pools.pluginIds[pick((int)m_pools.pluginIds.size())];
        return hostileName();
    }

    std::string hostileName() {
        switch (pick(9)) {
        case 0:
            return "";
        case 1:
            return std::string(4096, 'A');
        case 2:
            return "Kick \xF0\x9F\xA5\x81 ドラム";
        case 3:
            return "quote\" back\\slash\nnewline";
        case 4:
            return std::string("nul\0byte", 8);
        case 5:
            return "\xFF\xFE invalid utf8";
        case 6:
            return "../../etc/passwd";
        default:
            return "Track " + std::to_string(pick(1000));
        }
    }

    std::string notes() {
        std::ostringstream ss;
        const int n = chance(5) ? 0 : 1 + pick(chance(5) ? 300 : 8);
        for (int i = 0; i < n; ++i) {
            if (i)
                ss << ";";
            const double start = chance(10) ? 0.0 : uniform(0.0, chance(5) ? 4000.0 : 16.0);
            const int pitch = chance(5) ? (chance(50) ? -1 : 128) : 36 + pick(48);
            const double dur = chance(5) ? (chance(50) ? 0.0 : 1e-9) : uniform(0.01, 4.0);
            ss << start << "," << pitch << "," << dur;
            if (chance(50))
                ss << "," << (chance(5) ? 2.0 : uniform(0.0, 1.0));
        }
        if (chance(3))
            ss << ";garbage";
        return ss.str();
    }

    std::string steps() {
        static const char alphabet[] = "xX123456789-. ?";
        const int n = chance(5) ? 0 : 1 + pick(chance(5) ? 512 : 32);
        std::string s;
        for (int i = 0; i < n; ++i)
            s += alphabet[pick(chance(3) ? 15 : 14)];
        return s;
    }

    std::mt19937_64& m_rng;
    Pools& m_pools;
    std::vector<std::string> m_files;
};

// Where two snapshots first differ, with some context on each side.
std::vector<std::string> splitLines(const std::string& s) {
    std::vector<std::string> v;
    std::istringstream in(s);
    std::string l;
    while (std::getline(in, l))
        v.push_back(l);
    return v;
}

// Line diff of two pretty-printed snapshots: the JSON path context before the first difference, then the
// differing lines on each side (trimmed), so a finding names the field that changed.
std::string diffSummary(const std::string& got, const std::string& want) {
    const auto g = splitLines(got), w = splitLines(want);
    size_t i = 0;
    while (i < g.size() && i < w.size() && g[i] == w[i])
        ++i;
    size_t gEnd = g.size(), wEnd = w.size();
    while (gEnd > i && wEnd > i && g[gEnd - 1] == w[wEnd - 1]) {
        --gEnd;
        --wEnd;
    }
    auto trim = [](std::string x) {
        x.erase(0, x.find_first_not_of(' '));
        return x.size() > 120 ? x.substr(0, 120) + "..." : x;
    };
    std::string out = "at line " + std::to_string(i + 1) + " after [";
    for (size_t k = i >= 3 ? i - 3 : 0; k < i; ++k)
        out += trim(g[k]) + " ";
    out += "] got " + std::to_string(gEnd - i) + " line(s): {";
    for (size_t k = i; k < gEnd && k < i + 6; ++k)
        out += trim(g[k]) + " ";
    out += "} want " + std::to_string(wEnd - i) + " line(s): {";
    for (size_t k = i; k < wEnd && k < i + 6; ++k)
        out += trim(w[k]) + " ";
    return out + "}";
}

bool isTransportVerb(const std::string& verb) {
    return verb == "play" || verb == "stop";
}

// Plays a few blocks and checks the output. Returns false on a finding.
// How many audio checks ran and how many produced any signal: a check that only ever renders silence
// proves little, so the summary reports both.
int g_audioChecks = 0;
int g_audibleChecks = 0;

void exerciseAudio(Session& s, uint64_t seed, int step, bool trapRt) {
    // Start playback the way the app does: publish the slot map and the audio graph (AestraApp::run drains
    // graph rebuilds continuously), then TrackManager::play(), which schedules timeline pattern clips. An
    // engine-only setTransportPlaying(true) renders audio clips but leaves pattern clips silent (QA-008).
    s.tm->buildAndShareSlotMap();
    if (auto slotMap = s.tm->getChannelSlotMapShared())
        s.engine.setChannelSlotMap(slotMap);
    {
        PlaybackGraphController graph;
        graph.setTrackManager(s.tm.get());
        graph.setAudioEngine(&s.engine);
        graph.requestRebuild(GraphDirtyReason::TimelineChanged);
        graph.drainIfDirty(static_cast<double>(kRate));
    }
    // Start where the arrangement starts, so the check renders content rather than empty bars.
    double firstBeat = -1.0;
    JSON clips = s.call("list_clips");
    if (clips["result"].has("lanes")) {
        const JSON& lanes = clips["result"]["lanes"];
        for (size_t i = 0; i < lanes.size(); ++i) {
            if (!lanes[i].has("clips"))
                continue;
            for (size_t c = 0; c < lanes[i]["clips"].size(); ++c) {
                const JSON& clip = lanes[i]["clips"][c];
                if (clip.has("startBeat") && clip["startBeat"].isNumber()) {
                    const double b = clip["startBeat"].asNumber();
                    if (std::isfinite(b) && b >= 0.0 && (firstBeat < 0.0 || b < firstBeat))
                        firstBeat = b;
                }
            }
        }
    }
    const double bpm = std::max(1.0, static_cast<double>(s.tm->getPlaylistModel().getBPM()));
    s.tm->setPosition(firstBeat > 0.0 ? firstBeat * 60.0 / bpm : 0.0);
    s.tm->play();
    std::vector<float> out(kBlock * 2, 0.0f);
    float peak = 0.0f;
    bool invalid = false;
    for (int b = 0; b < 24; ++b) {
        s.engine.performNonRealtimeMaintenance();
        const uint64_t allocs0 = g_rtAllocs.load();
        const uint64_t locks0 = g_rtLocks.load();
        g_rtTrapArmed.store(trapRt && b >= 2); // first blocks after a play start are warmup
        std::fill(out.begin(), out.end(), 0.0f);
        s.engine.processBlock(out.data(), nullptr, kBlock, 0.0);
        g_rtTrapArmed.store(false);
        const uint64_t allocs = g_rtAllocs.load() - allocs0;
        const uint64_t locks = g_rtLocks.load() - locks0;
        if (allocs)
            finding("rt-alloc", seed, step, std::to_string(allocs) + " heap allocations in steady-state block " +
                                                std::to_string(b));
        if (locks)
            finding("rt-lock", seed, step, std::to_string(locks) + " mutex locks in steady-state block " +
                                               std::to_string(b));
        for (float v : out) {
            if (!std::isfinite(v))
                invalid = true;
            else
                peak = std::max(peak, std::fabs(v));
        }
    }
    s.tm->stop();
    for (int b = 0; b < 2; ++b) {
        s.engine.performNonRealtimeMaintenance();
        s.engine.processBlock(out.data(), nullptr, kBlock, 0.0);
    }
    ++g_audioChecks;
    if (peak > 1e-6f)
        ++g_audibleChecks;
    if (invalid)
        finding("audio-nonfinite", seed, step, "engine output contains NaN/Inf");
    if (peak > 8.0f)
        finding("audio-peak", seed, step, "output peak " + std::to_string(peak) + " (> +18 dBFS)");
}

// Every seed starts from a small audible project (one audio clip and one sampler pattern at bar 1), so the
// audio checks render content; history is then cleared so undo cannot step below this start. Script replay
// with --bootstrap runs the same setup. Returns an empty string, or what refused.
std::string bootstrapProject(Session& s, const std::vector<std::string>& files) {
    if (files.empty())
        return {};
    std::string refused;
    auto must = [&](const std::string& verb, const JSON& args) {
        JSON r = s.call(verb, args);
        if (r["status"].asString() != "ok" && refused.empty())
            refused = verb + ": " + (r.has("message") ? r["message"].asString() : r["status"].asString());
        return r;
    };
    JSON a = JSON::object();
    must("add_lane", a);
    a.set("track", JSON(0.0));
    a.set("file", JSON(files[0]));
    a.set("bar", JSON(1.0));
    must("add_clip", a);
    JSON u = must("add_unit", JSON::object());
    JSON unitId = u["result"].has("createdId") ? u["result"]["createdId"] : JSON(1.0);
    // add_unit creates the unit's own MIDI pattern; its id is not fixed (the clip above has its own pattern).
    JSON patternId;
    JSON units = s.call("list_units")["result"];
    const JSON& list = units.isArray() ? units : units["units"];
    for (size_t i = 0; list.isArray() && i < list.size(); ++i)
        if (list[i]["id"].toString() == unitId.toString())
            patternId = list[i]["defaultPatternId"];
    if (patternId.isNull() && refused.empty())
        refused = "list_units: no defaultPatternId for the new unit";
    JSON ls = JSON::object();
    ls.set("unit", unitId);
    ls.set("file", JSON(files[0]));
    must("load_sample", ls);
    JSON n = JSON::object();
    n.set("pattern", patternId);
    n.set("unit", unitId);
    n.set("notes", JSON(std::string("0,60,1;1,64,1;2,67,1;3,72,1")));
    must("add_notes", n);
    JSON ap = JSON::object();
    ap.set("pattern", patternId);
    ap.set("track", JSON(0.0));
    ap.set("start", JSON(0.0));
    must("arrange_pattern", ap);
    s.tm->getCommandHistory().clear();
    return refused;
}

int runSeed(const Options& opt, uint64_t seed, const fs::path& dir, const std::vector<std::string>& files) {
    const int findingsBefore = g_findings;
    std::mt19937_64 rng(seed);
    Session s;
    Pools pools;
    ArgGen gen(rng, pools, files);

    // Weighted verb list: structural verbs that create things are heavier early so later steps have
    // material to work on.
    const auto& commands = MuseGrammar::allCommands();
    std::vector<const CommandSchema*> verbs;
    for (const auto& c : commands) {
        if (c.verb == "denoise_clip")
            continue; // needs the external deep-filter binary; not available headless
        if (opt.skipVerbs.count(c.verb))
            continue;
        verbs.push_back(&c);
    }

    if (verbs.empty()) {
        std::cerr << "--skip-verbs leaves no verbs to generate\n";
        return 1;
    }
    auto filtered = [&](const char* name) -> const CommandSchema* {
        for (const auto* c : verbs)
            if (c->verb == name)
                return c;
        return nullptr;
    };
    if (const std::string refused = bootstrapProject(s, files); !refused.empty())
        finding("setup-refused", seed, -1, "seed setup step refused: " + refused);
    std::vector<std::string> states{s.snapshot()};
    if (!s.snapshotError.empty()) {
        finding("serialize-failed", seed, -1, "the seed's starting project does not serialize: " + s.snapshotError);
        return g_findings - findingsBefore;
    }
    size_t pos = 0; // index into states of the current history position
    double nanBaseline = 0.0;

    std::map<std::string, int> okCount, refusedCount;

    for (int step = 0; step < opt.steps; ++step) {
        pools.refresh(s);
        const std::string before = s.snapshot();
        if (!s.snapshotError.empty()) {
            finding("serialize-failed", seed, step, "the project no longer serializes: " + s.snapshotError);
            break;
        }
        const auto& history = s.tm->getCommandHistory();
        const size_t undo0 = history.getUndoStack().size();
        const auto top0 = undo0 ? history.getUndoStack().back().get() : nullptr;
        const size_t redo0 = history.getRedoStack().size();

        // 15%: walk the history instead of editing.
        std::string verb;
        JSON args = JSON::object();
        const int roll = gen.pick(100);
        if (roll < 9)
            verb = "undo";
        else if (roll < 15)
            verb = "redo";
        else if (roll < 18)
            verb = "batch";
        else {
            const CommandSchema* c = verbs[gen.pick((int)verbs.size())];
            // Bias towards creators while the project is small.
            // Bias towards creators while the project is small, from the --skip-verbs filtered list only.
            if (pools.trackCount < 3 && gen.chance(30) && filtered("add_track"))
                c = filtered("add_track");
            else if (pools.unitIds.size() < 2 && gen.chance(30) && filtered("add_unit"))
                c = filtered("add_unit");
            else if (pools.clipIds.size() < 2 && gen.chance(25) && filtered("add_clip"))
                c = filtered("add_clip");
            verb = c->verb;
            args = gen.build(*c);
        }
        if (verb == "batch") {
            JSON list = JSON::array();
            const int n = gen.chance(5) ? 0 : 1 + gen.pick(gen.chance(5) ? 70 : 4);
            for (int i = 0; i < n; ++i) {
                const CommandSchema* c = verbs[gen.pick((int)verbs.size())];
                JSON member = JSON::object();
                member.set("verb", JSON(c->verb));
                member.set("args", gen.build(*c));
                list.push(member);
            }
            args.set("commands", list);
        }

        JSON req = JSON::object();
        req.set("id", JSON(static_cast<double>(step)));
        req.set("verb", JSON(verb));
        req.set("args", args);
        const std::string line = req.toString();
        if (opt.trace)
            std::cout << "STEP " << step << " " << line << std::endl;
        JSON resp = JSON::parse(s.service->handleRequest(line));
        const std::string status = resp.has("status") ? resp["status"].asString() : "<no status>";
        const bool ok = status == "ok";
        (ok ? okCount : refusedCount)[verb]++;
        if (status != "ok" && status != "validation_error" && status != "execution_error" &&
            status != "parse_error")
            finding("protocol", seed, step, verb + " returned status '" + status + "'");

        const std::string after = s.snapshot();
        if (!s.snapshotError.empty()) {
            finding("serialize-failed", seed, step, verb + " " + line.substr(0, 300) + " -> " + status +
                                                        ", then the project no longer serializes: " + s.snapshotError);
            break; // every later snapshot would fail the same way; nothing below can be checked
        }
        const size_t undo1 = history.getUndoStack().size();
        const auto top1 = undo1 ? history.getUndoStack().back().get() : nullptr;
        if (opt.trace)
            std::cout << "  -> " << status << " undo=" << undo1 << " pos=" << pos << " "
                      << (resp.has("message") ? resp["message"].asString().substr(0, 160) : "") << "\n";
        const std::string ctx = verb + " " + line.substr(0, 300) + " -> " + status + " " +
                                (resp.has("message") ? resp["message"].asString().substr(0, 160) : "");

        if (verb == "undo" || verb == "redo") {
            const bool expectPossible = verb == "undo" ? pos > 0 : pos + 1 < states.size();
            if (ok != expectPossible)
                finding("history-model", seed, step,
                        ctx + " (model expected " + (expectPossible ? "ok" : "refusal") + ")");
            if (ok && expectPossible) {
                pos = verb == "undo" ? pos - 1 : pos + 1;
                if (after != states[pos]) {
                    finding(verb == "undo" ? "undo-mismatch" : "redo-mismatch", seed, step,
                            ctx + " | " + diffSummary(after, states[pos]));
                    states[pos] = after; // resync so one bug doesn't cascade
                }
            }
        } else if (!ok) {
            if (after != before)
                finding("refusal-not-atomic", seed, step, ctx + " (project changed although the verb was refused) | " + diffSummary(after, before));
            if (undo1 != undo0 || top1 != top0)
                finding("refusal-history", seed, step, ctx + " (history changed although the verb was refused)");
        } else {
            if (isTransportVerb(verb) && (undo1 != undo0 || top1 != top0 ||
                                          history.getRedoStack().size() != redo0))
                finding("transport-history", seed, step,
                        ctx + " (transport changed the undo/redo history; QA-002 class)"); // model resyncs below
            const bool newEntry = undo1 == undo0 + 1 || (undo1 == undo0 && top1 != top0);
            if (newEntry) {
                states.resize(pos + 1);
                states.push_back(after);
                pos = states.size() - 1;
                if (after == before && !isTransportVerb(verb))
                    ; // a no-op step is allowed (e.g. setting the same value); not a finding
            } else if (after != before && !isTransportVerb(verb)) {
                finding("unrecorded-change", seed, step, ctx + " (project changed with no undo step)");
                states[pos] = after;
            } else if (undo1 < undo0) {
                finding("history-shrank", seed, step, ctx);
            }
            if (isTransportVerb(verb) && after != before)
                states[pos] = after;
        }

        // Persistence round trip.
        if (opt.roundtripEvery > 0 && step % opt.roundtripEvery == opt.roundtripEvery - 1) {
            const fs::path file = dir / ("rt_" + std::to_string(seed) + ".aes");
            const double bpm = s.tm->getPlaylistModel().getBPM();
            bool saved = false;
            try {
                saved = ProjectSerializer::save(file.string(), s.tm, bpm, 0.0);
            } catch (const std::exception& e) {
                finding("save-throws", seed, step, std::string("ProjectSerializer::save threw: ") + e.what());
                if (!opt.keepGoing)
                    return 1;
                break; // the session cannot be saved any more; later steps would only repeat this
            }
            if (!saved) {
                finding("save-failed", seed, step, "ProjectSerializer::save returned false");
                if (const char* dump = std::getenv("AESTRA_QA_DUMP")) {
                    auto ser = ProjectSerializer::serialize(s.tm, bpm, 0.0, 2);
                    std::ofstream(fs::path(dump) / ("save_failed_" + std::to_string(seed) + "_" +
                                                    std::to_string(step) + ".json"))
                        << ser.contents;
                }
            } else {
                Session fresh;
                auto res = ProjectSerializer::load(file.string(), fresh.tm);
                if (!res.ok) {
                    finding("load-failed", seed, step, "reload of a just-saved project failed: " + res.errorMessage);
                } else {
                    auto mask = [&](const std::string& t) { return opt.strictRoundtrip ? t : maskQa003(t); };
                    auto a = normalizeSnapshot(ProjectSerializer::serialize(s.tm, bpm, 0.0, 2).contents);
                    auto b = normalizeSnapshot(ProjectSerializer::serialize(fresh.tm, res.tempo, 0.0, 2).contents);
                    if (mask(a) != mask(b))
                        finding("roundtrip-mismatch", seed, step,
                                "save+load changed the project, " + diffSummary(mask(b), mask(a)));
                    // Second generation must be a fixed point, with no masking: save the reloaded project again.
                    const fs::path file2 = dir / ("rt2_" + std::to_string(seed) + ".aes");
                    std::error_code rmEc;
                    fs::remove(file2, rmEc); // never let a failed save leave the previous checkpoint to load
                    if (!ProjectSerializer::save(file2.string(), fresh.tm, res.tempo, 0.0)) {
                        finding("save2-failed", seed, step, "saving the reloaded project failed");
                    } else {
                        Session third;
                        auto res2 = ProjectSerializer::load(file2.string(), third.tm);
                        if (!res2.ok) {
                            finding("reload2-failed", seed, step,
                                    "second-generation reload failed: " + res2.errorMessage);
                        } else {
                            auto c = normalizeSnapshot(
                                ProjectSerializer::serialize(third.tm, res2.tempo, 0.0, 2).contents);
                            if (b != c)
                                finding("roundtrip-unstable", seed, step,
                                        "a reloaded project changes again on its next save+load, " +
                                            diffSummary(c, b));
                        }
                    }
                }
            }
        }

        // Audio.
        if (opt.audioEvery > 0 && step % opt.audioEvery == opt.audioEvery - 1) {
            exerciseAudio(s, seed, step, true);
            JSON health = s.call("get_audio_health");
            const double nan = health["result"]["signal"]["nanSamplesSanitized"].asNumber();
            if (nan > nanBaseline)
                finding("audio-nan-sanitized", seed, step,
                        "engine sanitized " + std::to_string(nan - nanBaseline) + " NaN samples");
            nanBaseline = nan;
        }

        if (!opt.keepGoing && g_findings > findingsBefore)
            break;
    }

    std::cout << "seed " << seed << ": " << (g_findings - findingsBefore) << " findings; verbs ok/refused:";
    for (const auto& v : okCount)
        std::cout << " " << v.first << "=" << v.second << "/" << refusedCount[v.first];
    std::cout << "\n";
    return g_findings - findingsBefore;
}

} // namespace

int main(int argc, char** argv) {
#ifndef _WIN32
    // Run by hand too, its bounces must not land in the person's own Documents/Aestra/Renders.
    ::setenv("HOME", Aestra::Tests::makeUniqueTempDirectory("fuzz_home").string().c_str(), 1);
#endif
    Options opt;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--seed")
            opt.seed = std::stoull(next());
        else if (a == "--seeds")
            opt.seeds = std::stoi(next());
        else if (a == "--steps")
            opt.steps = std::stoi(next());
        else if (a == "--roundtrip-every")
            opt.roundtripEvery = std::stoi(next());
        else if (a == "--audio-every")
            opt.audioEvery = std::stoi(next());
        else if (a == "--keep-going")
            opt.keepGoing = true;
        else if (a == "--trace")
            opt.trace = true;
        else if (a == "--script")
            opt.script = next();
        else if (a == "--bootstrap")
            opt.bootstrap = true;
        else if (a == "--strict-roundtrip")
            opt.strictRoundtrip = true;
        else if (a == "--skip-verbs") {
            std::stringstream ss(next());
            for (std::string v; std::getline(ss, v, ',');)
                opt.skipVerbs.insert(v);
        }
    }
#if AESTRA_FUZZ_LOCK_TRAP
    g_realMutexLock = reinterpret_cast<MutexLockFn>(dlsym(RTLD_NEXT, "pthread_mutex_lock"));
#endif

    const Tests::ScopedTempDirectory tmp{"MuseStateFuzz"};
    std::vector<std::string> files;
    const fs::path tone = tmp.path() / "tone.wav";
    const fs::path tiny = tmp.path() / "tiny.wav";
    const fs::path uni = tmp.path() / "s\xC3\xBC\xC3\x9F \xF0\x9F\x8E\xB5.wav";
    const fs::path empty = tmp.path() / "empty.wav";
    writeToneWav(tone, kRate, 440.0);
    writeToneWav(tiny, 1, 440.0);
    writeToneWav(uni, kRate / 4, 220.0);
    writeToneWav(empty, 0, 440.0);
    files = {tone.string(), tiny.string(), uni.string(), empty.string()};

    PluginManager::getInstance().initialize();
    CommandRegistry::initialize();

    if (!opt.script.empty()) {
        // Replay mode, for minimising a finding: $DIR in a request is replaced by the temp dir holding
        // tone.wav / tiny.wav / empty.wav. "save_reload" as a line saves, reloads into a fresh session and
        // diffs. Prints every step's status and what it changed.
        Session s;
        std::ifstream in(opt.script);
        if (!in) {
            std::cerr << "cannot open script " << opt.script << "\n";
            return 2;
        }
        std::string idPrefix;
        if (opt.bootstrap) {
            if (const std::string refused = bootstrapProject(s, files); !refused.empty())
                std::cout << "bootstrap: " << refused << "\n";
            // The bootstrap's lane and clip ids carry this process's prefix (unit ids are plain numbers);
            // learn it so $IDP lines that edit the bootstrapped clip resolve.
            const JSON lanes = s.call("list_clips")["result"]["lanes"];
            for (size_t i = 0; idPrefix.empty() && lanes.isArray() && i < lanes.size(); ++i)
                if (lanes[i]["id"].isString() && lanes[i]["id"].asString().size() == 32)
                    idPrefix = lanes[i]["id"].asString().substr(0, 16);
            if (idPrefix.empty())
                std::cout << "bootstrap: could not learn the id prefix; $IDP lines will not resolve\n";
        }
        std::string line;
        bool serializeFailed = false;
        std::vector<std::string> history{s.snapshot()};
        serializeFailed |= !s.snapshotError.empty();
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#')
                continue;
            // Accept raw --trace output too: "STEP <n> {json}" lines replay, "  -> ..." and summaries are skipped.
            if (line.rfind("STEP ", 0) == 0) {
                const size_t sp = line.find(' ', 5);
                line = sp == std::string::npos ? std::string() : line.substr(sp + 1);
            } else if (line[0] != '{' && line != "save_reload" && line.rfind("verify_file ", 0) != 0) {
                continue;
            }
            if (line.empty())
                continue;
            for (size_t p; (p = line.find("$DIR")) != std::string::npos;)
                line.replace(p, 4, tmp.path().string());
            // Engine ids are a per-process random 16-hex prefix plus a counter; extract.py writes the prefix
            // as $IDP and the replay substitutes the prefix this process uses (learned from the first createdId).
            for (size_t p; !idPrefix.empty() && (p = line.find("$IDP")) != std::string::npos;)
                line.replace(p, 4, idPrefix);
            const std::string before = s.snapshot();
            if (line.rfind("verify_file ", 0) == 0) {
                // Diagnostic: run the save-time verifier and the loader on an existing project file.
                const std::string path = line.substr(12);
                std::cout << "verify_file: verifier=" << (ProjectSerializer::verifyWrittenProject(path) ? "pass" : "FAIL");
                Session probe;
                auto res = ProjectSerializer::load(path, probe.tm);
                std::cout << " load=" << (res.ok ? "ok" : "refused: " + res.errorMessage) << "\n";
                continue;
            }
            if (line == "save_reload") {
                const fs::path file = tmp.path() / "script.aes";
                const double bpm = s.tm->getPlaylistModel().getBPM();
                std::error_code ec;
                fs::remove(file, ec);
                const bool savedOk = ProjectSerializer::save(file.string(), s.tm, bpm, 0.0);
                if (!savedOk)
                    std::cout << "save_reload: SAVE FAILED\n";
                Session fresh;
                auto res = ProjectSerializer::load(file.string(), fresh.tm);
                const auto a = normalizeSnapshot(ProjectSerializer::serialize(s.tm, bpm, 0.0, 2).contents);
                const auto b = normalizeSnapshot(ProjectSerializer::serialize(fresh.tm, res.tempo, 0.0, 2).contents);
                if (const char* dump = std::getenv("AESTRA_QA_DUMP")) {
                    std::ofstream(fs::path(dump) / "before_save.json") << a;
                    std::ofstream(fs::path(dump) / "after_reload.json") << b;
                }
                std::cout << "save_reload: load " << (res.ok ? "ok" : "FAILED " + res.errorMessage) << ", "
                          << (a == b ? "identical" : "CHANGED " + diffSummary(b, a)) << "\n";
                continue;
            }
            JSON resp = JSON::parse(s.service->handleRequest(line));
            if (idPrefix.empty()) {
                const auto& rr = resp["result"];
                if (rr.isObject() && rr.has("createdId") && rr["createdId"].isString() &&
                    rr["createdId"].asString().size() == 32)
                    idPrefix = rr["createdId"].asString().substr(0, 16);
            }
            const std::string after = s.snapshot();
            if (!s.snapshotError.empty()) {
                std::cout << "SERIALIZE FAILED: " << s.snapshotError << "\n";
                serializeFailed = true;
            }
            if (resp["status"].asString() != "ok" && after != before)
                std::cout << "REFUSED-BUT-CHANGED\n";
            std::cout << line.substr(0, 200) << "\n  -> " << resp.toString().substr(0, 300) << "\n  undo="
                      << s.tm->getCommandHistory().getUndoStack().size()
                      << " redo=" << s.tm->getCommandHistory().getRedoStack().size() << " "
                      << (after == before ? "unchanged" : "changed: " + diffSummary(after, before)) << "\n";
            for (size_t k = 0; k < history.size(); ++k)
                if (history[k] == after && after != before)
                    std::cout << "  (state equals state #" << k << ")\n";
            history.push_back(after);
        }
        if (in.bad()) {
            std::cerr << "read error in script " << opt.script << "\n";
            return 2;
        }
        std::cout << "FINAL\n" << s.snapshot() << "\n";
        return serializeFailed ? 1 : 0;
    }

    int total = 0;
    for (int k = 0; k < opt.seeds; ++k)
        total += runSeed(opt, opt.seed + static_cast<uint64_t>(k), tmp.path(), files);

    std::cout << "SUMMARY findings=" << total;
    for (const auto& kv : g_findingKinds)
        std::cout << " " << kv.first << "=" << kv.second;
    std::cout << " audioChecks=" << g_audioChecks << " audible=" << g_audibleChecks << "\n";
    return total == 0 ? 0 : 1;
}
