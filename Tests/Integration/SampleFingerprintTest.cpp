// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// SampleFingerprintTest (#264): a project notices when the sample behind a clip was replaced since it was saved.
//
//   1. The version 1 fingerprint is exactly what SampleFingerprint.h says (golden hashes computed outside Aestra):
//      SHA-256 over a tag, the version, the size and the first and last 64 KiB with their offsets and lengths, and the
//      whole file when it is 128 KiB or less.
//   2. It catches a change at the start, at the end, or in the size, and anywhere in a small file. It does NOT catch a
//      same-size edit in the middle of a large file: that limitation is the chosen trade-off, pinned so it stays known.
//   3. A file that cannot be read is never "the same".
//   4. Through a real save and load: an unchanged sample loads clean; a replaced one is reported in changedAssets and
//      not in missingAssets; a save after that keeps the fingerprint the project was saved with (the changed file is
//      not quietly accepted); a missing file keeps its fingerprint too; a project saved before fingerprints reports
//      nothing and its next save carries one; a fingerprint from a newer Aestra is kept as it was and not judged.

#include "../../Source/Core/VersionBringOver.h"
#include "../../Source/Core/ProjectSerializer.h"
#include "../../Source/Core/SampleFingerprint.h"
#include "../AestraCore/include/AestraJSON.h"
#include "../Support/TestTempDirectory.h"
#include "Models/ClipSource.h"
#include "Models/PatternSource.h"
#include "Models/TrackManager.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace Aestra;
using namespace Aestra::Audio;
namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void check(bool condition, const std::string& message) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << message << "\n";
    if (!condition)
        ++g_failures;
}

std::vector<char> pattern(size_t n, int kind) {
    std::vector<char> v(n);
    for (size_t i = 0; i < n; ++i)
        v[i] = static_cast<char>(kind == 0 ? ((i * 7 + 3) & 0xff) : (((i * 31) ^ (i >> 8)) & 0xff));
    return v;
}

void writeBytes(const fs::path& p, const std::vector<char>& bytes) {
    std::ofstream(p, std::ios::binary | std::ios::trunc).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

std::string fp(const fs::path& p) {
    const auto r = SampleFingerprint::ofFile(p);
    return r.ok ? r.fingerprint.sha256 : std::string("(unreadable)");
}

// 16-bit mono WAV, 48 kHz, one second of a sine at @p hz.
bool writeToneWav(const fs::path& path, double hz) {
    constexpr int kRate = 48000;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;
    auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t dataSize = kRate * 2u;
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
    for (int i = 0; i < kRate; ++i) {
        const auto s = static_cast<int16_t>(std::lround(0.5 * std::sin(2.0 * 3.14159265358979323846 * hz * i / kRate) * 32767.0));
        out.write(reinterpret_cast<const char*>(&s), sizeof(s));
    }
    return static_cast<bool>(out);
}

/// A song with one clip of @p wav, as a session that has just added the sample: nothing loaded, nothing recorded.
std::shared_ptr<TrackManager> buildProject(const fs::path& wav) {
    auto tm = std::make_shared<TrackManager>();
    tm->getPlaylistModel().setPatternManager(&tm->getPatternManager());
    const ClipSourceID src = tm->getSourceManager().getOrCreateSource(wav.string());
    if (src.value == 0)
        return nullptr;
    AudioSlicePayload payload;
    payload.audioSourceId = src;
    payload.slices.push_back({0.0, 48000.0});
    const PatternID pat = tm->getPatternManager().createAudioPattern("Tone", 2.0, payload);
    auto& playlist = tm->getPlaylistModel();
    playlist.setBPM(120.0);
    const PlaylistLaneID lane = playlist.createLane("Tone");
    if (pat.value == 0 || !lane.isValid() || tm->addChannel("Tone") == nullptr)
        return nullptr;
    if (!playlist.addClipFromPattern(lane, pat, 0.0, 2.0).isValid())
        return nullptr;
    return tm;
}

bool writeProject(const fs::path& wav, const fs::path& project) {
    const auto tm = buildProject(wav);
    return tm && ProjectSerializer::save(project.string(), tm, 120.0, 0.0);
}

JSON readJson(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return JSON::parse(ss.str());
}

void writeJson(const fs::path& p, const JSON& j) { std::ofstream(p, std::ios::binary | std::ios::trunc) << j.toString(2); }

JSON firstSourceFingerprint(const fs::path& project) {
    const JSON root = readJson(project);
    if (!root.has("sources") || root["sources"].size() == 0 || !root["sources"][0].has("fingerprint"))
        return JSON();
    return root["sources"][0]["fingerprint"];
}

ProjectSerializer::LoadResult loadInto(const fs::path& project, std::shared_ptr<TrackManager>& tm) {
    tm = std::make_shared<TrackManager>();
    return ProjectSerializer::load(project.string(), tm);
}

} // namespace

int main() {
    const Tests::ScopedTempDirectory dir{"SampleFingerprint"};

    // --- 1. Golden fingerprints, computed with Python's hashlib from the description in SampleFingerprint.h ---
    const fs::path small = dir.path() / "small.bin";
    const fs::path big = dir.path() / "big.bin";
    writeBytes(small, pattern(1000, 0));
    writeBytes(big, pattern(300000, 1));
    check(fp(small) == "6333539a1b8f8c9dc6382776b989aaf87172412c82d90f7580b78e6dd9c17bd0",
          "a small file is fingerprinted whole, exactly as documented");
    check(fp(big) == "5e9531dd5eb66fce6470059c05585cb638a6d2e4ade56bc607c4c7adadf8bcc2",
          "a large file is fingerprinted by its size and its first and last 64 KiB, exactly as documented");
    check(SampleFingerprint::ofFile(big).fingerprint.sizeBytes == 300000 &&
              SampleFingerprint::ofFile(big).fingerprint.version == SampleFingerprint::kVersion,
          "the fingerprint carries the size and version 1");

    // --- 2. What it catches, and what it does not ---
    const std::string bigFp = fp(big);
    auto edit = [&](size_t at) {
        auto bytes = pattern(300000, 1);
        bytes[at] = static_cast<char>(bytes[at] ^ 0x5a);
        writeBytes(big, bytes);
        const std::string now = fp(big);
        writeBytes(big, pattern(300000, 1));
        return now;
    };
    check(edit(10) != bigFp, "a change at the start of a large file is caught");
    check(edit(300000 - 10) != bigFp, "a change at the end of a large file is caught");
    check(edit(150000) == bigFp,
          "LIMITATION (by design): a same-size change in the middle of a large file is not caught");
    {
        auto longer = pattern(300000, 1);
        longer.push_back(0);
        const fs::path other = dir.path() / "longer.bin";
        writeBytes(other, longer);
        check(fp(other) != bigFp, "a file of another size is caught");
        auto smallBytes = pattern(1000, 0);
        smallBytes[500] = static_cast<char>(smallBytes[500] ^ 1);
        writeBytes(other, smallBytes);
        check(fp(other) != fp(small), "in a small file a change anywhere is caught");
    }

    // --- 3. Unreadable is never the same ---
    {
        const auto recorded = SampleFingerprint::ofFile(small).fingerprint;
        check(!SampleFingerprint::ofFile(dir.path() / "nope.bin").ok, "a missing file has no fingerprint");
        check(SampleFingerprint::check(recorded, dir.path() / "nope.bin") == SampleFingerprint::Check::Unreadable,
              "a file that cannot be read is not the same");
        check(SampleFingerprint::isDifferent(SampleFingerprint::Check::Unreadable) &&
                  SampleFingerprint::isDifferent(SampleFingerprint::Check::Changed) &&
                  !SampleFingerprint::isDifferent(SampleFingerprint::Check::Same) &&
                  !SampleFingerprint::isDifferent(SampleFingerprint::Check::Unchecked),
              "the loader reports a changed or unreadable file, nothing else");
        JSON bad = JSON::object();
        bad.set("version", JSON(1.0));
        bad.set("size", JSON(10.0));
        bad.set("sha256", JSON("not-a-hash"));
        check(SampleFingerprint::fromJson(bad).empty(), "a malformed fingerprint reads as nothing recorded");
    }

    // --- Relinking: a file that matches goes ahead; one that does not waits for the user (#264) ---
    {
        const auto recorded = SampleFingerprint::ofFile(small).fingerprint;
        const fs::path same = dir.path() / "same.bin";
        writeBytes(same, pattern(1000, 0));
        check(SampleFingerprint::relinkMatches(recorded, SampleFingerprint::ofFile(same)),
              "relinking to the file the project was saved with goes ahead");
        check(!SampleFingerprint::relinkMatches(recorded, SampleFingerprint::ofFile(big)),
              "relinking to another file waits for Use anyway");
        check(!SampleFingerprint::relinkMatches(recorded, SampleFingerprint::ofFile(dir.path() / "nope.bin")),
              "a file that cannot be read never counts as the one saved");
        check(SampleFingerprint::relinkMatches({}, SampleFingerprint::ofFile(big)),
              "with nothing recorded there is nothing to compare, so a relink goes ahead");
        Audio::ClipContentFingerprint newer;
        newer.unknownJson = "{\"version\":2}";
        check(SampleFingerprint::relinkMatches(newer, SampleFingerprint::ofFile(big)),
              "a newer kind of fingerprint cannot be compared here, so it does not block");
        const auto taken = SampleFingerprint::afterRelink(recorded, SampleFingerprint::ofFile(big));
        check(taken.sha256 == fp(big) && taken.sizeBytes == 300000,
              "after a relink the project remembers the file it now plays");
        check(SampleFingerprint::afterRelink(recorded, SampleFingerprint::ofFile(dir.path() / "nope.bin")).sha256 ==
                  recorded.sha256,
              "and keeps what it had when the new file could not be read");
    }

    // --- 4. Through a real save and load ---
    const fs::path wav = dir.path() / "kick.wav";
    const fs::path project = dir.path() / "song.aes";
    check(writeToneWav(wav, 440.0), "write the sample");
    check(writeProject(wav, project), "build and save the project");
    const JSON saved = firstSourceFingerprint(project);
    check(saved.isObject() && saved["version"].asNumber() == 1.0 &&
              saved["size"].asNumber() == static_cast<double>(fs::file_size(wav)) &&
              saved["sha256"].asString() == fp(wav),
          "the save records the sample's version 1 fingerprint and size");

    std::shared_ptr<TrackManager> tm;
    {
        const auto load = loadInto(project, tm);
        check(load.ok && load.changedAssets.empty() && load.missingAssets.empty(), "the unchanged sample loads clean");
    }

    check(writeToneWav(wav, 660.0), "replace the sample with another sound under the same name");
    {
        const auto load = loadInto(project, tm);
        check(load.ok && load.changedAssets.size() == 1 && load.missingAssets.empty(),
              "the replaced sample is reported as changed, not as missing");
        const fs::path resaved = dir.path() / "resaved.aes";
        check(ProjectSerializer::save(resaved.string(), tm, 120.0, 0.0), "save the project again after that load");
        check(firstSourceFingerprint(resaved).toString() == saved.toString(),
              "that save keeps the fingerprint the project was saved with: the changed file is not accepted");
        const auto again = loadInto(resaved, tm);
        check(again.changedAssets.size() == 1, "so it is still reported on the next open");
    }

    {
        const fs::path missing = dir.path() / "missing.aes";
        JSON root = readJson(project);
        root["sources"][0].set("path", JSON((dir.path() / "gone.wav").generic_string()));
        writeJson(missing, root);
        const auto load = loadInto(missing, tm);
        check(load.missingAssets.size() == 1 && load.changedAssets.empty(),
              "a missing sample is reported missing, and not changed as well");
        const fs::path resaved = dir.path() / "missing-resaved.aes";
        check(ProjectSerializer::save(resaved.string(), tm, 120.0, 0.0) &&
                  firstSourceFingerprint(resaved).toString() == saved.toString(),
              "a missing sample keeps its fingerprint through a save");
    }

    {
        const fs::path older = dir.path() / "older.aes";
        JSON root = readJson(project);
        JSON sources = JSON::array();
        JSON s = root["sources"][0];
        JSON stripped = JSON::object();
        for (const char* key : {"id", "path", "name"})
            if (s.has(key))
                stripped.set(key, s[key]);
        sources.push(stripped);
        root.set("sources", sources);
        writeJson(older, root);
        const auto load = loadInto(older, tm);
        check(load.ok && load.changedAssets.empty(), "a project saved before fingerprints reports nothing");
        const fs::path resaved = dir.path() / "older-resaved.aes";
        check(ProjectSerializer::save(resaved.string(), tm, 120.0, 0.0) &&
                  firstSourceFingerprint(resaved)["sha256"].asString() == fp(wav),
              "and its next save carries a fingerprint of the file as it is");
    }

    {
        const fs::path newer = dir.path() / "newer.aes";
        JSON root = readJson(project);
        JSON v2 = JSON::object();
        v2.set("version", JSON(2.0));
        v2.set("algorithm", JSON("something-later"));
        root["sources"][0].set("fingerprint", v2);
        writeJson(newer, root);
        const auto load = loadInto(newer, tm);
        check(load.ok && load.changedAssets.empty(), "a fingerprint from a newer Aestra is not judged");
        const fs::path resaved = dir.path() / "newer-resaved.aes";
        check(ProjectSerializer::save(resaved.string(), tm, 120.0, 0.0) &&
                  firstSourceFingerprint(resaved).toString() == v2.toString(),
              "and a save writes it back as it was");
    }

    {
        // A project file listing the same sample twice, the second time without a fingerprint, as a hand edit or a
        // merge can: the second entry must not replace what the first recorded, or the change would vanish on a save.
        const fs::path twice = dir.path() / "twice.aes";
        JSON root = readJson(project);
        JSON second = JSON::object();
        second.set("id", JSON(root["sources"][0]["id"].asNumber() + 1000.0));
        second.set("path", root["sources"][0]["path"]);
        second.set("name", root["sources"][0]["name"]);
        root["sources"].push(second);
        writeJson(twice, root);
        const auto load = loadInto(twice, tm);
        check(load.ok && load.changedAssets.size() == 1, "a sample listed twice is still reported as changed once");
        const fs::path resaved = dir.path() / "twice-resaved.aes";
        check(ProjectSerializer::save(resaved.string(), tm, 120.0, 0.0) &&
                  firstSourceFingerprint(resaved).toString() == saved.toString(),
              "and a save keeps the first entry's fingerprint, not the file as it is now");

        // The other order: the entry without a fingerprint first. The saved one still judges the file.
        const fs::path reversed = dir.path() / "twice-reversed.aes";
        JSON flipped = readJson(twice);
        JSON sources = JSON::array();
        sources.push(flipped["sources"][1]);
        sources.push(flipped["sources"][0]);
        flipped.set("sources", sources);
        writeJson(reversed, flipped);
        const auto reload = loadInto(reversed, tm);
        check(reload.ok && reload.changedAssets.size() == 1,
              "listed twice with the saved fingerprint second, the sample is still reported as changed once");
        const fs::path reresaved = dir.path() / "twice-reversed-resaved.aes";
        check(ProjectSerializer::save(reresaved.string(), tm, 120.0, 0.0) &&
                  firstSourceFingerprint(reresaved).toString() == saved.toString(),
              "and a save keeps the saved fingerprint, not one taken from the file during the load");
    }

    {
        // Bringing a pattern over from a saved version: a sample new to the open project keeps the fingerprint that
        // version was saved with, so a file replaced since then is still reported once the project is saved and opened.
        std::shared_ptr<TrackManager> version;
        check(loadInto(project, version).changedAssets.size() == 1, "load the saved version, whose sample has changed");
        auto current = std::make_shared<TrackManager>();
        current->getPlaylistModel().setPatternManager(&current->getPatternManager());
        const auto plan = BringOver::plan(*version, *current, "Saved");
        std::vector<uint64_t> patternIds;
        for (const auto& item : plan.patterns)
            patternIds.push_back(item.id);
        check(!patternIds.empty(), "the version offers its audio pattern");
        BringOver::Command bring(*current, *version, {}, patternIds);
        bring.execute();
        const fs::path broughtOver = dir.path() / "brought-over.aes";
        check(ProjectSerializer::save(broughtOver.string(), current, 120.0, 0.0) &&
                  firstSourceFingerprint(broughtOver).toString() == saved.toString(),
              "a sample brought over from a version keeps that version's fingerprint");
        check(loadInto(broughtOver, tm).changedAssets.size() == 1, "so its replacement is reported when the song opens");
    }

    {
        // A sample added in this session, saved twice with no reload between: the second save keeps what the first
        // one wrote, so a file replaced while the song is open is not quietly accepted either.
        const fs::path snare = dir.path() / "snare.wav";
        check(writeToneWav(snare, 220.0), "write a sample for a new song");
        const auto live = buildProject(snare);
        const fs::path first = dir.path() / "live-first.aes";
        const fs::path second = dir.path() / "live-second.aes";
        check(live && ProjectSerializer::save(first.string(), live, 120.0, 0.0), "save a song that was never loaded");
        const JSON firstFp = firstSourceFingerprint(first);
        check(firstFp.isObject() && firstFp["sha256"].asString() == fp(snare), "its first save records the sample");
        check(writeToneWav(snare, 330.0), "replace that sample while the song is still open");
        check(live && ProjectSerializer::save(second.string(), live, 120.0, 0.0) &&
                  firstSourceFingerprint(second).toString() == firstFp.toString(),
              "the next save keeps the first save's fingerprint, not the replacement's");
        const auto reopened = loadInto(second, tm);
        check(reopened.changedAssets.size() == 1, "so the replacement is reported when the song is opened");

        // Relinking is the user choosing a file: the next save records that file, not the one the old path had.
        const fs::path hat = dir.path() / "hat.wav";
        check(writeToneWav(hat, 880.0), "write the file a relink picks");
        auto& sources = live->getSourceManager();
        const ClipSourceID id = sources.findSourceByPath(snare.string());
        check(id.isValid() && sources.relinkSource(id, hat.string()), "relink the sample to another file");
        const fs::path third = dir.path() / "live-relinked.aes";
        check(ProjectSerializer::save(third.string(), live, 120.0, 0.0) &&
                  firstSourceFingerprint(third)["sha256"].asString() == fp(hat),
              "the save after a relink records the file that was picked");
        check(loadInto(third, tm).changedAssets.empty(), "so the relinked song opens clean");
    }

#ifndef _WIN32
    {
        writeToneWav(wav, 440.0); // the saved sound again, then made unreadable
        fs::permissions(wav, fs::perms::none);
        const bool stillReadable = static_cast<bool>(std::ifstream(wav, std::ios::binary));
        if (stillReadable) {
            std::cout << "SKIP: unreadable-file check (this user can read a file with no permissions)\n";
        } else {
            const auto load = loadInto(project, tm);
            check(load.changedAssets.size() + load.missingAssets.size() == 1,
                  "a sample that is there but cannot be read is reported, never taken as unchanged");
        }
        fs::permissions(wav, fs::perms::owner_read | fs::perms::owner_write);
    }
#endif

    if (g_failures == 0) {
        std::cout << "SampleFingerprintTest: all checks passed\n";
        return 0;
    }
    std::cout << "SampleFingerprintTest: " << g_failures << " check(s) failed\n";
    return 1;
}
