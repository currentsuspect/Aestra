// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Opening a project decodes its audio in parallel (IO/ProjectAssetDecode.h), and the app's opener can hand the
// loader audio it already decoded on a background thread. Whatever path the audio takes, every source must end
// up with exactly the samples a plain decode gives, and the loader must fall back to decoding itself whenever the
// handed-over audio is missing or out of date.

#include "../../Source/Core/ProjectAssetPaths.h"
#include "../../Source/Core/ProjectSerializer.h"
#include "../Support/TestTempDirectory.h"
#include "AestraJSON.h"
#include "IO/MiniAudioDecoder.h"
#include "IO/ProjectAssetDecode.h"
#include "Models/ClipSource.h"
#include "Models/TrackManager.h"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

using namespace Aestra;
using namespace Aestra::Audio;
namespace fs = std::filesystem;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::cerr << "[FAIL] " << what << std::endl;
        ++g_failures;
    }
}

/// A WAV of @p frames frames: 16- or 24-bit PCM, or 32-bit float (bits == 32). @p seed varies the content.
bool writeWav(const fs::path& path, int channels, int bits, int frames, int seed) {
    const bool isFloat = bits == 32;
    const int bytes = bits / 8;
    const uint32_t dataSize = static_cast<uint32_t>(frames * channels * bytes);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;
    const auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    const auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    out.write("RIFF", 4);
    u32(36u + dataSize);
    out.write("WAVE", 4);
    out.write("fmt ", 4);
    u32(16);
    u16(isFloat ? 3 : 1);
    u16(static_cast<uint16_t>(channels));
    u32(48000);
    u32(static_cast<uint32_t>(48000 * channels * bytes));
    u16(static_cast<uint16_t>(channels * bytes));
    u16(static_cast<uint16_t>(bits));
    out.write("data", 4);
    u32(dataSize);
    for (int i = 0; i < frames * channels; ++i) {
        const int v = ((i * 37 + seed * 101) % 2000) - 1000; // deterministic, both signs
        if (bits == 16) {
            const int16_t s = static_cast<int16_t>(v * 30);
            out.write(reinterpret_cast<const char*>(&s), 2);
        } else if (bits == 24) {
            const int32_t s = v * 7000;
            const char b[3] = {static_cast<char>(s & 0xFF), static_cast<char>((s >> 8) & 0xFF), static_cast<char>((s >> 16) & 0xFF)};
            out.write(b, 3);
        } else {
            const float f = static_cast<float>(v) / 1234.5f * 0.7f;
            out.write(reinterpret_cast<const char*>(&f), 4);
        }
    }
    return out.good();
}

struct Fixture {
    Tests::ScopedTempDirectory dir{"ProjectParallelDecode"};
    fs::path project;
    std::vector<fs::path> files; // one per source id 1..N, in order (ids 5 and 6 share a file)
};

/// A project whose sources cover mono/stereo, 16/24-bit and float, a missing file, an undecodable one, and two
/// sources on one file (stored once relative, once absolute).
void makeProject(Fixture& f) {
    const fs::path d = f.dir.path();
    const fs::path mono16 = d / "mono16.wav", stereo24 = d / "stereo24.wav", stereoFloat = d / "float.wav",
                   mono24 = d / "mono24.wav", shared = d / "shared.wav", missing = d / "missing.wav",
                   broken = d / "broken.wav";
    writeWav(mono16, 1, 16, 48000, 1);
    writeWav(stereo24, 2, 24, 96000, 2);
    writeWav(stereoFloat, 2, 32, 24000, 3);
    writeWav(mono24, 1, 24, 12000, 4);
    writeWav(shared, 2, 16, 30000, 5);
    std::ofstream(broken, std::ios::binary) << "not audio at all";
    f.files = {mono16, stereo24, stereoFloat, mono24, shared, shared, missing, broken};

    std::string sources;
    for (size_t i = 0; i < f.files.size(); ++i) {
        // Relative paths for most, as projects store them; two absolute. Source 6 names source 5's file by its
        // absolute path, so the project holds two sources (deduplication is by the stored text) on one file.
        const std::string stored =
            (i == 1 || i == 5) ? f.files[i].generic_string() : f.files[i].filename().generic_string();
        sources += (i ? "," : "") + std::string("{\"id\": ") + std::to_string(i + 1) +
                   ", \"path\": " + Aestra::JSON::quoted(stored) + ", \"name\": \"s" + std::to_string(i + 1) + "\"}";
    }
    f.project = d / "project.aes";
    std::ofstream(f.project) << R"({"version": 1, "tempo": 120.0, "playhead": 0.0, "sources": [)" << sources
                             << R"(], "patterns": [{"id": 1, "name": "P", "type": "midi", "length": 4.0, "notes": []}],
        "lanes": [{"name": "Track 1", "color": "4294967295", "volume": 1.0, "pan": 0.0, "clips": []}],
        "arsenal": {"nextId": 1, "units": []}})";
}

/// Samples as a plain single-threaded decode gives them (the loader's behaviour before this change).
std::vector<float> plainDecode(const fs::path& path, uint64_t& frames) {
    std::vector<float> data;
    uint32_t rate = 0, channels = 0;
    if (!decodeAudioFile(path.string(), data, rate, channels, nullptr))
        return {};
    frames = data.size() / (channels ? channels : 1);
    return data;
}

ClipSource* sourceFor(TrackManager& tm, uint64_t id) {
    return tm.getSourceManager().getSource(ClipSourceID{id});
}

void checkSourcesMatchPlainDecode(TrackManager& tm, const Fixture& f, const std::string& label) {
    for (uint64_t id = 1; id <= 6; ++id) {
        ClipSource* source = sourceFor(tm, id);
        check(source && source->isReady(), label + ": source " + std::to_string(id) + " is loaded");
        if (!source || !source->isReady())
            continue;
        uint64_t frames = 0;
        const std::vector<float> want = plainDecode(f.files[id - 1], frames);
        const auto buffer = source->getBuffer();
        check(buffer->numFrames == frames, label + ": source " + std::to_string(id) + " has every frame");
        check(buffer->toFloat() == want, label + ": source " + std::to_string(id) + " has the exact samples");
    }
    check(!sourceFor(tm, 7) || !sourceFor(tm, 7)->isReady(), label + ": the missing file stays unloaded");
    check(!sourceFor(tm, 8) || !sourceFor(tm, 8)->isReady(), label + ": the undecodable file stays unloaded");
}

void testLoadDecodesEverySourceExactly() {
    Fixture f;
    makeProject(f);
    auto tm = std::make_shared<TrackManager>();
    const auto result = ProjectSerializer::load(f.project.string(), tm);
    check(result.ok, "plain load succeeds");
    checkSourcesMatchPlainDecode(*tm, f, "plain load");
    check(result.missingAssets.size() == 2, "the missing and the undecodable file are both reported");
    // 16/24-bit mono and stereo are packed losslessly, as setBuffer did on the main thread before.
    check(sourceFor(*tm, 1)->getBuffer()->isCompact() == clipSourceCompactionEnabled(), "16-bit mono is compacted");
    check(sourceFor(*tm, 2)->getBuffer()->isCompact() == clipSourceCompactionEnabled(), "24-bit stereo is compacted");
    check(!sourceFor(*tm, 3)->getBuffer()->isCompact(), "float audio stays float");
    // Two sources on one file each own their buffer (an edit to one must not reach the other).
    check(sourceFor(*tm, 5)->getBuffer() != sourceFor(*tm, 6)->getBuffer(), "sources sharing a file get their own buffers");
}

void testPredecodedAudioIsUsedAndStaleAudioIsNot() {
    Fixture f;
    makeProject(f);
    const auto paths = ProjectAssets::listProjectAudioAssets(f.project.string(), f.project.string());
    check(paths.size() == 7, "the listing has every existing audio file, the undecodable one included");
    ProjectAssetDecodeProgress progress;
    const DecodedProjectAssets predecoded = decodeProjectAssets(paths, &progress);
    check(predecoded.size() == 5, "the five decodable files decode (the shared file once)");
    check(progress.filesTotal == 6 && progress.filesDone == 6, "progress counts every distinct file");
    check(progress.bytesDone == progress.bytesTotal && progress.fraction() == 1.0f, "progress ends full");

    // One file changes after the background decode: the loader must not use the old audio for it.
    writeWav(f.files[3], 1, 24, 6000, 9);
    auto tm = std::make_shared<TrackManager>();
    const auto result = ProjectSerializer::load(f.project.string(), tm, f.project.string(), &predecoded);
    check(result.ok, "load with predecoded audio succeeds");
    checkSourcesMatchPlainDecode(*tm, f, "predecoded load");
    const auto* first = predecoded.findFresh(f.files[0].string());
    check(first && sourceFor(*tm, 1)->getBuffer() == first->buffer, "an unchanged file's predecoded buffer is attached as is");
    check(!predecoded.findFresh(f.files[3].string()), "a file changed since the decode is not fresh");
    check(sourceFor(*tm, 4)->getBuffer()->numFrames == 6000, "the changed file is decoded again and loads its new length");
}

void testWorkerCountDoesNotChangeResults() {
    Fixture f;
    makeProject(f);
    const auto paths = ProjectAssets::listProjectAudioAssets(f.project.string(), f.project.string());
    const DecodedProjectAssets one = decodeProjectAssets(paths, nullptr, 1);
    const DecodedProjectAssets four = decodeProjectAssets(paths, nullptr, 4);
    check(one.size() == four.size(), "one and four workers decode the same files");
    for (const auto& p : paths) {
        const auto* a = one.findFresh(p);
        const auto* b = four.findFresh(p);
        check((a == nullptr) == (b == nullptr), "both decode or both fail: " + p);
        if (a && b)
            check(a->buffer->toFloat() == b->buffer->toFloat() && a->buffer->storage == b->buffer->storage,
                  "identical samples and storage: " + p);
    }
}

void testCancelStopsBeforeTheNextFile() {
    Fixture f;
    makeProject(f);
    ProjectAssetDecodeProgress progress;
    progress.cancel = true;
    const auto paths = ProjectAssets::listProjectAudioAssets(f.project.string(), f.project.string());
    const DecodedProjectAssets none = decodeProjectAssets(paths, &progress);
    check(none.size() == 0 && progress.filesDone == 0, "a cancelled decode starts no file");
}

void testListingSkipsWhatIsNotAProject() {
    const Tests::ScopedTempDirectory dir{"ProjectParallelDecodeListing"};
    const fs::path bad = dir.path() / "bad.aes";
    std::ofstream(bad) << "{ not json";
    check(ProjectAssets::listProjectAudioAssets(bad.string(), bad.string()).empty(), "an unparseable file lists nothing");
    check(ProjectAssets::listProjectAudioAssets((dir.path() / "absent.aes").string(), "").empty(),
          "a missing file lists nothing");
    check(decodeProjectAssets({}).size() == 0, "nothing to decode is fine");
}

void testListingSkipsAVersionTheLoaderRefuses() {
    Fixture f;
    makeProject(f);
    std::ifstream in(f.project);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    const std::string from = "\"version\": 1,";
    for (const std::string to : {"\"version\": 999999,", "\"version\": 0,", "\"version\": \"1\","}) {
        std::string changed = text;
        changed.replace(changed.find(from), from.size(), to);
        std::ofstream(f.project, std::ios::trunc) << changed;
        check(ProjectAssets::listProjectAudioAssets(f.project.string(), f.project.string()).empty(),
              "a project the loader refuses lists no audio: " + to);
    }
}

void testDecodedAudioIsKeptAsReadWhenTheFileChangesLater() {
    // The loader settles on a buffer before it attaches it; a file changing in between must not turn into a
    // missing asset. find() hands back what was read, findFresh() only what still matches the file.
    Fixture f;
    makeProject(f);
    const DecodedProjectAssets decoded = decodeProjectAssets({f.files[0].string()});
    writeWav(f.files[0], 1, 16, 7000, 11);
    check(decoded.findFresh(f.files[0].string()) == nullptr, "a changed file is not fresh");
    check(decoded.find(f.files[0].string()) != nullptr, "what was read is still there to attach");
}
} // namespace

int main() {
    testLoadDecodesEverySourceExactly();
    testPredecodedAudioIsUsedAndStaleAudioIsNot();
    testWorkerCountDoesNotChangeResults();
    testCancelStopsBeforeTheNextFile();
    testListingSkipsWhatIsNotAProject();
    testListingSkipsAVersionTheLoaderRefuses();
    testDecodedAudioIsKeptAsReadWhenTheFileChangesLater();
    if (g_failures) {
        std::cerr << g_failures << " check(s) failed" << std::endl;
        return 1;
    }
    std::cout << "[PASS] ProjectParallelDecodeTest" << std::endl;
    return 0;
}
