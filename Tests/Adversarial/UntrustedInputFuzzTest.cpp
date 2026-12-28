// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// UntrustedInputFuzzTest — mutation fuzzer for the files Aestra reads from disk (QA campaign, Dec 2026).
//
// AGENTS.md: "Treat plugins, project files, and external input as untrusted." This harness takes valid seeds
// (the checked-in project fixtures, a project it builds itself, a WAV and a MIDI file) and feeds damaged
// copies to the real readers:
//   project  ProjectSerializer::load   (+ serialize -> load -> serialize must be stable when the load is ok,
//                                       + a few audio blocks from the loaded project must be finite)
//   journal  ProjectSerializer::replayJournalFile
//   wav      decodeAudioFile           (decoded data must be finite, channel count and rate sane)
//   midi     readStandardMidiFile      (documented: never reads out of bounds, malformed input -> ok=false)
//
// Mutations are token-aware for the JSON project (numbers, strings, containers replaced with hostile values,
// deep nesting, truncation) and byte-level for everything. Crashes and memory errors are caught by the
// sanitizer build; logic failures print FINDING lines. Deterministic per --seed; the failing input of a
// finding is written to --save-dir (default: the temp dir, kept with AESTRA_KEEP_TEST_ARTIFACTS=1).
//
// Usage: UntrustedInputFuzzTest [--seed N] [--iterations N] [--only project|journal|wav|midi]
//                               [--save-dir DIR] [--slow-ms N]

#include "../../Source/Core/ProjectSerializer.h"
#include "../Support/TestTempDirectory.h"
#include "AudioEngine.h"
#include "AestraJSON.h"
#include "Core/JournalCodec.h"
#include "Core/JournalManager.h"
#include <atomic>
#include <set>
#include <thread>
#include "Commands/MuseService.h"
#include "IO/MiniAudioDecoder.h"
#include "Midi/StandardMidiFile.h"
#include "Models/ClipSource.h"
#include "Models/PatternSource.h"
#include "Models/TrackManager.h"
#include "Plugin/PluginManager.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#ifndef AESTRA_PROJECT_FIXTURE_DIR
#define AESTRA_PROJECT_FIXTURE_DIR ""
#endif

namespace fs = std::filesystem;
using namespace Aestra;
using namespace Aestra::Audio;
using Clock = std::chrono::steady_clock;

namespace {

constexpr int kRate = 48000;

struct Options {
    uint64_t seed = 1;
    int iterations = 300;
    std::string only;
    fs::path saveDir;
    double slowMs = 3000.0;
};

int g_findings = 0;
std::map<std::string, int> g_kinds;
Options g_opt;

std::string readAll(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void writeAll(const fs::path& p, const std::string& data) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
}

void finding(const std::string& kind, int iter, const std::string& detail, const std::string& input,
             const std::string& ext) {
    ++g_findings;
    const int n = ++g_kinds[kind];
    std::string saved;
    if (!g_opt.saveDir.empty() && n <= 5) {
        fs::create_directories(g_opt.saveDir);
        const fs::path p = g_opt.saveDir / (kind + "_seed" + std::to_string(g_opt.seed) + "_iter" +
                                            std::to_string(iter) + ext);
        writeAll(p, input);
        saved = " (input saved to " + p.string() + ")";
    }
    if (n <= 5)
        std::cout << "FINDING [" << kind << "] seed=" << g_opt.seed << " iter=" << iter << ": " << detail << saved
                  << "\n";
}

std::string wavBytes(int frames, int channels, int bits, double freq) {
    std::string out;
    auto u32 = [&](uint32_t v) { out.append(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { out.append(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t bytesPerSample = static_cast<uint32_t>(bits / 8);
    const uint32_t dataSize = static_cast<uint32_t>(frames * channels) * bytesPerSample;
    out += "RIFF";
    u32(36u + dataSize);
    out += "WAVEfmt ";
    u32(16);
    u16(1);
    u16(static_cast<uint16_t>(channels));
    u32(kRate);
    u32(kRate * channels * bytesPerSample);
    u16(static_cast<uint16_t>(channels * bytesPerSample));
    u16(static_cast<uint16_t>(bits));
    out += "data";
    u32(dataSize);
    for (int i = 0; i < frames * channels; ++i) {
        const double x = 0.5 * std::sin(2.0 * 3.14159265358979323846 * freq * (i / channels) / kRate);
        if (bits == 16) {
            const auto s = static_cast<int16_t>(std::lround(x * 32767.0));
            out.append(reinterpret_cast<const char*>(&s), 2);
        } else {
            const auto s = static_cast<int32_t>(std::lround(x * 8388607.0));
            out.append(reinterpret_cast<const char*>(&s), 3);
        }
    }
    return out;
}

// --- Mutators ------------------------------------------------------------------------------------------

struct Span {
    size_t begin, end;
    char kind; // 'n' number, 's' string, 'o' container open
};

std::vector<Span> scanJsonTokens(const std::string& t) {
    std::vector<Span> spans;
    for (size_t i = 0; i < t.size();) {
        const char c = t[i];
        if (c == '"') {
            size_t j = i + 1;
            while (j < t.size() && t[j] != '"') {
                if (t[j] == '\\')
                    ++j;
                ++j;
            }
            // A string followed by ':' is a key; keys are mutated rarely and separately.
            size_t k = j + 1;
            while (k < t.size() && std::isspace(static_cast<unsigned char>(t[k])))
                ++k;
            spans.push_back({i, std::min(j + 1, t.size()), (k < t.size() && t[k] == ':') ? 'k' : 's'});
            i = j + 1;
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            size_t j = i + 1;
            while (j < t.size() && (std::isdigit(static_cast<unsigned char>(t[j])) || t[j] == '.' || t[j] == 'e' ||
                                    t[j] == 'E' || t[j] == '+' || t[j] == '-'))
                ++j;
            spans.push_back({i, j, 'n'});
            i = j;
        } else if (c == '{' || c == '[') {
            spans.push_back({i, i + 1, 'o'});
            ++i;
        } else {
            ++i;
        }
    }
    return spans;
}

// Find the end of the JSON value starting at `begin` (a container), naive bracket matching.
size_t containerEnd(const std::string& t, size_t begin) {
    int depth = 0;
    bool inStr = false;
    for (size_t i = begin; i < t.size(); ++i) {
        const char c = t[i];
        if (inStr) {
            if (c == '\\')
                ++i;
            else if (c == '"')
                inStr = false;
            continue;
        }
        if (c == '"')
            inStr = true;
        else if (c == '{' || c == '[')
            ++depth;
        else if (c == '}' || c == ']') {
            if (--depth == 0)
                return i + 1;
        }
    }
    return t.size();
}

class Mutator {
public:
    explicit Mutator(uint64_t seed) : m_rng(seed) {}
    int pick(int n) { return n <= 0 ? 0 : static_cast<int>(m_rng() % static_cast<uint64_t>(n)); }
    bool chance(int pct) { return pick(100) < pct; }

    std::string json(std::string t, std::string& what) {
        const int rounds = 1 + (chance(20) ? pick(6) : 0);
        for (int r = 0; r < rounds; ++r)
            t = jsonOnce(t, what);
        return t;
    }

    std::string bytes(std::string t, std::string& what) {
        if (t.empty())
            return t;
        switch (pick(5)) {
        case 0: { // flip bits
            const int n = 1 + pick(8);
            for (int i = 0; i < n; ++i)
                t[static_cast<size_t>(pick(static_cast<int>(t.size())))] ^= static_cast<char>(1 << pick(8));
            what = "bitflips";
            break;
        }
        case 1: // truncate
            t.resize(static_cast<size_t>(pick(static_cast<int>(t.size()))));
            what = "truncate to " + std::to_string(t.size());
            break;
        case 2: { // overwrite a 32-bit field with a hostile value
            static const uint32_t hostile[] = {0u, 1u, 0x7fffffffu, 0x80000000u, 0xffffffffu, 0xfffffff0u, 3u};
            if (t.size() >= 4) {
                const size_t at = static_cast<size_t>(pick(static_cast<int>(t.size() - 3)));
                const uint32_t v = hostile[pick(7)];
                std::memcpy(&t[at], &v, 4);
                what = "u32 at " + std::to_string(at) + " = " + std::to_string(v);
            }
            break;
        }
        case 3: { // overwrite a 16-bit field
            static const uint16_t hostile[] = {0, 1, 3, 0x7fff, 0xffff, 64, 255};
            if (t.size() >= 2) {
                const size_t at = static_cast<size_t>(pick(static_cast<int>(t.size() - 1)));
                const uint16_t v = hostile[pick(7)];
                std::memcpy(&t[at], &v, 2);
                what = "u16 at " + std::to_string(at) + " = " + std::to_string(v);
            }
            break;
        }
        default: { // splice a chunk of itself
            const size_t a = static_cast<size_t>(pick(static_cast<int>(t.size())));
            const size_t len = static_cast<size_t>(pick(static_cast<int>(std::min<size_t>(256, t.size() - a)) + 1));
            const size_t at = static_cast<size_t>(pick(static_cast<int>(t.size())));
            t.insert(at, t.substr(a, len));
            what = "splice";
        }
        }
        return t;
    }

private:
    std::string jsonOnce(const std::string& t, std::string& what) {
        const auto spans = scanJsonTokens(t);
        if (spans.empty() || chance(5)) {
            std::string w;
            auto r = bytes(t, w);
            what += "[" + w + "]";
            return r;
        }
        const Span& s = spans[static_cast<size_t>(pick(static_cast<int>(spans.size())))];
        static const char* numbers[] = {"0", "-1", "-0", "1e308", "-1e308", "1e999", "4294967296", "2147483648",
                                        "-2147483649", "9007199254740993", "0.0000001", "123456789012345678901234567890",
                                        "3.5", "65535", "18446744073709551616"};
        static const char* values[] = {"null", "true", "[]", "{}", "\"\"", "\"x\"", "[1,2,3]", "{\"a\":1}"};
        std::string repl;
        size_t end = s.end;
        if (s.kind == 'n') {
            repl = chance(75) ? numbers[pick(15)] : values[pick(8)];
            what += "[number->" + repl + "]";
        } else if (s.kind == 's') {
            switch (pick(7)) {
            case 0: repl = "\"\""; break;
            case 1: repl = "\"" + std::string(70000, 'A') + "\""; break;
            case 2: repl = "\"../../../../etc/passwd\""; break;
            case 3: repl = "\"\\u0000\\ud800\""; break;
            case 4: repl = "\"\xff\xfe\""; break;
            case 5: repl = numbers[pick(15)]; break;
            default: repl = values[pick(8)];
            }
            what += "[string->" + repl.substr(0, 24) + "]";
        } else if (s.kind == 'k') {
            repl = chance(50) ? "\"zz_unknown_key\"" : "\"\"";
            what += "[key->" + repl + "]";
        } else { // container
            end = containerEnd(t, s.begin);
            switch (pick(5)) {
            case 0:
                repl = t[s.begin] == '[' ? "[]" : "{}";
                what += "[container emptied]";
                break;
            case 1:
                repl = "null";
                what += "[container->null]";
                break;
            case 2: {
                const int depth = chance(50) ? 2000 : 100000;
                repl = std::string(static_cast<size_t>(depth), '[') + std::string(static_cast<size_t>(depth), ']');
                what += "[container->nesting " + std::to_string(depth) + "]";
                break;
            }
            case 3: { // duplicate the container's contents (bigger arrays, repeated ids)
                const std::string body = t.substr(s.begin, end - s.begin);
                if (t[s.begin] == '[' && body.size() > 2) {
                    const std::string inner = body.substr(1, body.size() - 2);
                    repl = "[" + inner + "," + inner + "]";
                } else {
                    repl = body;
                }
                what += "[container duplicated]";
                break;
            }
            default:
                repl = values[pick(8)];
                what += "[container->" + repl + "]";
            }
        }
        return t.substr(0, s.begin) + repl + t.substr(std::min(end, t.size()));
    }

    std::mt19937_64 m_rng;
};

std::string dropHash(const std::string& t) {
    std::istringstream in(t);
    std::string l, out;
    while (std::getline(in, l))
        if (l.find("\"hash\":") == std::string::npos)
            out += l + "\n";
    return out;
}

std::string lineDiff(const std::string& got, const std::string& want) {
    std::vector<std::string> g, w;
    std::string l;
    for (std::istringstream in(got); std::getline(in, l);)
        g.push_back(l);
    for (std::istringstream in(want); std::getline(in, l);)
        w.push_back(l);
    size_t i = 0;
    while (i < g.size() && i < w.size() && g[i] == w[i])
        ++i;
    auto at = [](const std::vector<std::string>& v, size_t k) { return k < v.size() ? v[k].substr(0, 140) : "<end>"; };
    return "line " + std::to_string(i + 1) + " after '" + (i ? at(g, i - 1) : "") + "': got '" + at(g, i) +
           "' want '" + at(w, i) + "'";
}

// --- Targets -------------------------------------------------------------------------------------------

std::shared_ptr<TrackManager> freshManager() {
    auto tm = std::make_shared<TrackManager>();
    tm->setOutputSampleRate(kRate);
    tm->setInputSampleRate(kRate);
    tm->setInputChannelCount(0);
    tm->getUnitManager().setPatternManager(&tm->getPatternManager());
    tm->getPlaylistModel().setPatternManager(&tm->getPatternManager());
    return tm;
}

void checkLoadedAudio(const std::shared_ptr<TrackManager>& tm, int iter, const std::string& input) {
    AudioEngine engine;
    engine.setSampleRate(kRate);
    engine.setBufferConfig(256, 2);
    MuseService::wireHeadlessEngine(tm, engine);
    if (!engine.initialize())
        return;
    engine.setTransportPlaying(true);
    std::vector<float> out(512, 0.0f);
    for (int b = 0; b < 16; ++b) {
        engine.performNonRealtimeMaintenance();
        engine.processBlock(out.data(), nullptr, 256, 0.0);
        for (float v : out)
            if (!std::isfinite(v)) {
                finding("project-audio-nonfinite", iter, "a damaged project that loaded renders NaN/Inf", input,
                        ".aes");
                engine.setTransportPlaying(false);
                return;
            }
    }
    engine.setTransportPlaying(false);
}

void fuzzProject(const std::vector<std::string>& seeds, const fs::path& dir) {
    Mutator m(g_opt.seed * 7919 + 1);
    int loaded = 0, refused = 0;
    double worstMs = 0.0;
    for (int i = 0; i < g_opt.iterations; ++i) {
        std::string what;
        const std::string& base = seeds[static_cast<size_t>(m.pick(static_cast<int>(seeds.size())))];
        const std::string input = m.json(base, what);
        const fs::path file = dir / "fuzz.aes";
        writeAll(file, input);
        auto tm = freshManager();
        const auto t0 = Clock::now();
        auto res = ProjectSerializer::load(file.string(), tm, dir.string());
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        worstMs = std::max(worstMs, ms);
        if (ms > g_opt.slowMs)
            finding("project-slow-load", i, what + " took " + std::to_string(ms) + " ms", input, ".aes");
        if (!res.ok) {
            ++refused;
            if (res.errorMessage.empty())
                finding("project-silent-refusal", i, what + " refused with an empty error message", input, ".aes");
            continue;
        }
        ++loaded;
        // A load that succeeded must be stable: serialize -> load -> serialize gives the same bytes.
        auto a = ProjectSerializer::serialize(tm, res.tempo, 0.0, 2);
        if (!a.ok) {
            finding("project-serialize-after-load", i, what + " loaded but cannot be serialized", input, ".aes");
            continue;
        }
        const fs::path again = dir / "again.aes";
        writeAll(again, a.contents);
        auto tm2 = freshManager();
        auto res2 = ProjectSerializer::load(again.string(), tm2, dir.string());
        if (!res2.ok) {
            finding("project-resave-unloadable", i,
                    what + " loaded, was re-saved, and the re-saved file no longer loads: " + res2.errorMessage, input,
                    ".aes");
            continue;
        }
        auto b = ProjectSerializer::serialize(tm2, res2.tempo, 0.0, 2);
        if (dropHash(b.contents) != dropHash(a.contents))
            finding("project-unstable-roundtrip", i,
                    what + " a loaded project changes again on its next save+load: " +
                        lineDiff(dropHash(b.contents), dropHash(a.contents)),
                    input, ".aes");
        if (!std::isfinite(res.tempo) || res.tempo <= 0.0 || res.tempo > 10000.0)
            finding("project-tempo-accepted", i, what + " load accepted tempo " + std::to_string(res.tempo), input,
                    ".aes");
        checkLoadedAudio(tm, i, input);
    }
    std::cout << "project: " << g_opt.iterations << " inputs, " << loaded << " loaded, " << refused
              << " refused, slowest " << worstMs << " ms\n";
}

// Writes a real journal (one full frame, then diff frames) through JournalManager, the app's writer.
// Returns the snapshot after each frame so replay results can be checked against them.
std::string writeRealJournal(const fs::path& path, const std::string& base, std::vector<std::string>& snapshots) {
    std::atomic<int> gen{0};
    // Each generation changes one field and carries a valid integrity hash, as the app's serializer does.
    auto make = [&base](int g) {
        Aestra::JSON root = Aestra::JSON::parse(base);
        root.set("zz_generation", Aestra::JSON(static_cast<double>(g)));
        root.set("integrity", Aestra::JSON::object());
        root["integrity"].set("algo", Aestra::JSON("fnv1a64"));
        root["integrity"].set("hash", Aestra::JSON(JournalCodec::canonicalHashHex(root)));
        return root.toString(0);
    };
    JournalManager manager;
    JournalManager::Config cfg;
    cfg.journalPath = path.string();
    cfg.tickInterval = std::chrono::milliseconds(20);
    cfg.debounce = std::chrono::milliseconds(1);
    cfg.serializer = [&](std::string& out) {
        out = make(gen.load());
        return true;
    };
    manager.initialize(cfg);
    for (int g = 0; g < 4; ++g) {
        gen.store(g);
        snapshots.push_back(make(g));
        const auto sizeBefore = fs::exists(path) ? fs::file_size(path) : 0;
        manager.markDirty();
        manager.flushNow();
        // The writer thread appends asynchronously; wait for this generation's frame.
        for (int t = 0; t < 300 && (fs::exists(path) ? fs::file_size(path) : 0) == sizeBefore; ++t)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    manager.shutdown();
    return readAll(path);
}

void fuzzJournal(const fs::path& dir, const std::string& projectSeed) {
    Mutator m(g_opt.seed * 104729 + 3);
    std::vector<std::string> snaps;
    const std::string base = writeRealJournal(dir / "seed.aesj", projectSeed, snaps);
    {
        std::string snap;
        uint64_t upTo = 0;
        const bool ok = ProjectSerializer::replayJournalFile((dir / "seed.aesj").string(), snap, upTo);
        std::cout << "journal seed: " << base.size() << " bytes, replays " << (ok ? "ok" : "FAILED")
                  << (ok && snap == snaps.back() ? " to the last snapshot" : " (not the last snapshot)") << "\n";
        // The unmodified seed must replay to its last snapshot, or a reader that refuses every journal would pass.
        if (!ok || snap != snaps.back()) {
            finding("journal-seed", -1,
                    ok ? "the unmodified journal replays to a different state than its last snapshot"
                       : "the unmodified journal does not replay",
                    base, ".aesj");
            return;
        }
    }
    const std::set<std::string> valid(snaps.begin(), snaps.end());
    int ok = 0, refused = 0;
    for (int i = 0; i < g_opt.iterations; ++i) {
        std::string what;
        const std::string input = m.bytes(base, what);
        writeAll(dir / "fuzz.aesj", input);
        std::string snap;
        uint64_t upTo = 0;
        if (!ProjectSerializer::replayJournalFile((dir / "fuzz.aesj").string(), snap, upTo)) {
            ++refused;
            continue;
        }
        ++ok;
        // Replay stops at the first bad frame, so whatever it returns must be one of the states really written.
        if (!valid.count(snap))
            finding("journal-corrupt-accepted", i,
                    what + " replayed to a snapshot that was never written (" + std::to_string(snap.size()) +
                        " bytes)",
                    input, ".aesj");
    }
    std::cout << "journal: " << g_opt.iterations << " inputs, " << ok << " replayed to a written state, " << refused
              << " refused\n";
}

void fuzzWav(const fs::path& dir) {
    Mutator m(g_opt.seed * 31337 + 5);
    const std::vector<std::string> seeds = {wavBytes(4800, 1, 16, 440), wavBytes(2400, 2, 24, 220),
                                            wavBytes(1, 1, 16, 440), wavBytes(0, 2, 16, 440)};
    int ok = 0;
    double worstMs = 0;
    for (int i = 0; i < g_opt.iterations; ++i) {
        std::string what;
        const std::string input = m.bytes(seeds[static_cast<size_t>(m.pick(4))], what);
        const fs::path file = dir / "fuzz.wav";
        writeAll(file, input);
        std::vector<float> data;
        uint32_t rate = 0, channels = 0;
        const auto t0 = Clock::now();
        const bool decoded = decodeAudioFile(file.string(), data, rate, channels);
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
        worstMs = std::max(worstMs, ms);
        if (ms > g_opt.slowMs)
            finding("wav-slow-decode", i, what + " took " + std::to_string(ms) + " ms", input, ".wav");
        if (!decoded)
            continue;
        ++ok;
        if (channels == 0 || channels > 64 || rate == 0 || rate > 1536000)
            finding("wav-insane-format", i,
                    what + " decoded with channels=" + std::to_string(channels) + " rate=" + std::to_string(rate),
                    input, ".wav");
        if (channels && data.size() % channels)
            finding("wav-partial-frame", i, what + " decoded a sample count that is not a whole number of frames",
                    input, ".wav");
        for (float v : data)
            if (!std::isfinite(v)) {
                finding("wav-nonfinite", i, what + " decoded NaN/Inf samples", input, ".wav");
                break;
            }
        if (data.size() > input.size() * 8 + 1024)
            finding("wav-amplification", i,
                    what + " decoded " + std::to_string(data.size()) + " samples from " +
                        std::to_string(input.size()) + " bytes",
                    input, ".wav");
    }
    std::cout << "wav: " << g_opt.iterations << " inputs, " << ok << " decoded, slowest " << worstMs << " ms\n";
}

std::string midiBytes() {
    Midi::SmfData data;
    data.tempos.push_back({0.0, 128.0});
    data.tempos.push_back({8.0, 90.0});
    data.timeSignatures.push_back({0.0, 7, 8});
    for (int t = 0; t < 2; ++t) {
        Midi::SmfTrack track;
        track.name = t ? "Bass" : "Lead";
        for (int i = 0; i < 16; ++i) {
            Midi::SmfNote n;
            n.note.pitch = 48 + t * 12 + i % 12;
            n.note.startBeat = 0.25 * i;
            n.note.durationBeats = 0.25;
            n.note.velocity = 0.8f;
            n.channel = static_cast<uint8_t>(t);
            track.notes.push_back(n);
        }
        data.tracks.push_back(track);
    }
    auto b = Midi::writeStandardMidiFile(data);
    return std::string(b.begin(), b.end());
}

void fuzzMidi() {
    Mutator m(g_opt.seed * 6151 + 7);
    const std::string base = midiBytes();
    int ok = 0;
    for (int i = 0; i < g_opt.iterations * 4; ++i) {
        std::string what;
        const std::string input = m.bytes(base, what);
        const auto res = Midi::readStandardMidiFile(reinterpret_cast<const uint8_t*>(input.data()), input.size());
        if (!res.ok) {
            if (res.error.empty())
                finding("midi-silent-refusal", i, what + " refused with an empty error", input, ".mid");
            continue;
        }
        ++ok;
        bool bad = false;
        for (const auto& t : res.data.tempos)
            if (!std::isfinite(t.bpm) || t.bpm <= 0.0 || !std::isfinite(t.beat) || t.beat < 0.0) {
                finding("midi-bad-tempo", i, what + " produced tempo bpm=" + std::to_string(t.bpm), input, ".mid");
                bad = true;
                break;
            }
        for (const auto& ts : res.data.timeSignatures)
            if (!bad && (ts.numerator <= 0 || ts.denominator <= 0)) {
                finding("midi-bad-timesig", i,
                        what + " produced time signature " + std::to_string(ts.numerator) + "/" +
                            std::to_string(ts.denominator),
                        input, ".mid");
                bad = true;
            }
        for (const auto& tr : res.data.tracks) {
            for (const auto& sn : tr.notes) {
                const auto& n = sn.note;
                if (bad)
                    break;
                if (!std::isfinite(n.startBeat) || !std::isfinite(n.durationBeats) || n.durationBeats < 0.0 ||
                    n.startBeat < 0.0 || n.pitch < 0 || n.pitch > 127 || !(n.velocity >= 0.0f && n.velocity <= 1.0f) ||
                    sn.channel > 15) {
                    finding("midi-bad-note", i,
                            what + " produced a note pitch=" + std::to_string(n.pitch) + " start=" +
                                std::to_string(n.startBeat) + " dur=" + std::to_string(n.durationBeats) +
                                " vel=" + std::to_string(n.velocity),
                            input, ".mid");
                    bad = true;
                }
            }
        }
    }
    std::cout << "midi: " << g_opt.iterations * 4 << " inputs, " << ok << " read\n";
}

// A project with a bit of everything, saved by the real serializer, as an extra seed.
std::string buildRichProject(const fs::path& dir) {
    const fs::path wav = dir / "tone.wav";
    writeAll(wav, wavBytes(kRate, 1, 16, 440));
    auto tm = freshManager();
    ClipSourceID src = tm->getSourceManager().getOrCreateSource(wav.string());
    AudioSlicePayload payload;
    payload.audioSourceId = src;
    AudioSlice slice;
    slice.startSamples = 0.0;
    slice.lengthSamples = static_cast<double>(kRate);
    payload.slices.push_back(slice);
    PatternID pat = tm->getPatternManager().createAudioPattern("Tone", 2.0, payload);
    auto& playlist = tm->getPlaylistModel();
    playlist.setBPM(128.0);
    PlaylistLaneID lane = playlist.createLane("Tone");
    tm->addChannel("Tone");
    tm->addChannel("Bus");
    playlist.addClipFromPattern(lane, pat, 0.0, 2.0);
    playlist.addClipFromPattern(lane, pat, 4.0, 2.0);
    const auto unit = tm->getUnitManager().createUnit("Kick", UnitType::Instrument);
    (void)unit;
    const fs::path out = dir / "rich.aes";
    ProjectSerializer::save(out.string(), tm, 128.0, 1.5);
    return readAll(out);
}

} // namespace

int main(int argc, char** argv) {
#ifndef _WIN32
    // Run by hand too, its bounces must not land in the person's own Documents/Aestra/Renders.
    ::setenv("HOME", Aestra::Tests::makeUniqueTempDirectory("fuzz_home").string().c_str(), 1);
#endif
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--seed")
            g_opt.seed = std::stoull(next());
        else if (a == "--iterations")
            g_opt.iterations = std::stoi(next());
        else if (a == "--only")
            g_opt.only = next();
        else if (a == "--save-dir")
            g_opt.saveDir = next();
        else if (a == "--slow-ms")
            g_opt.slowMs = std::stod(next());
    }
    const Tests::ScopedTempDirectory tmp{"UntrustedInputFuzz"};
    if (g_opt.saveDir.empty())
        g_opt.saveDir = tmp.path() / "findings";
    PluginManager::getInstance().initialize();

    std::vector<std::string> projectSeeds;
    const fs::path fixtures = AESTRA_PROJECT_FIXTURE_DIR;
    std::vector<fs::path> fixturePaths;
    if (!fixtures.empty() && fs::exists(fixtures))
        for (const auto& e : fs::recursive_directory_iterator(fixtures))
            if (e.is_regular_file() && e.path().extension() == ".aes")
                fixturePaths.push_back(e.path());
    std::sort(fixturePaths.begin(), fixturePaths.end()); // enumeration order varies; a seed must not
    for (const auto& path : fixturePaths)
        projectSeeds.push_back(readAll(path));
    projectSeeds.push_back(buildRichProject(tmp.path()));
    std::cout << "project seeds: " << projectSeeds.size() << "\n";

    if (g_opt.only.empty() || g_opt.only == "midi")
        fuzzMidi();
    if (g_opt.only.empty() || g_opt.only == "wav")
        fuzzWav(tmp.path());
    if (g_opt.only.empty() || g_opt.only == "journal")
        fuzzJournal(tmp.path(), projectSeeds.back());
    if (g_opt.only.empty() || g_opt.only == "project")
        fuzzProject(projectSeeds, tmp.path());

    std::cout << "SUMMARY findings=" << g_findings;
    for (const auto& kv : g_kinds)
        std::cout << " " << kv.first << "=" << kv.second;
    std::cout << "\n";
    return g_findings == 0 ? 0 : 1;
}
