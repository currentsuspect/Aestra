// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// CollectAndSaveTest — a collected song opens with every sound after its folder is moved and the original files are
// gone (FD-114). Two different files with one name both survive; what was already on disk is never written over.
#include "../../Source/Core/CollectAndSave.h"
#include "../../Source/Core/ProjectSerializer.h"
#include "../Support/TestTempDirectory.h"
#include "Models/ClipSource.h"
#include "Models/TrackManager.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>

using namespace Aestra;
using namespace Aestra::Audio;
namespace fs = std::filesystem;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "  PASS " : "  FAIL ") << what << "\n";
    if (!ok) ++g_failures;
}

/// A mono 16-bit WAV of 2400 frames, every sample `level`, so a sound can be told by its value.
std::string writeWav(const fs::path& path, int16_t level) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    const auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    const auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    constexpr uint32_t kFrames = 2400;
    out.write("RIFF", 4), u32(36 + kFrames * 2), out.write("WAVEfmt ", 8), u32(16), u16(1), u16(1), u32(48000), u32(96000), u16(2), u16(16);
    out.write("data", 4), u32(kFrames * 2);
    for (uint32_t i = 0; i < kFrames; ++i) out.write(reinterpret_cast<const char*>(&level), 2);
    return path.string();
}
/// The level of the source named by @p id in an opened song; 0 when it has no audio.
int levelOf(TrackManager& tm, ClipSourceID id) {
    const auto* source = tm.getSourceManager().getSource(id);
    if (!source || !source->isReady() || !source->getBuffer()) return 0;
    const auto samples = source->getBuffer()->toFloat(); // 16-bit files are kept as 16-bit
    return samples.size() < 200 ? 0 : static_cast<int>(std::lround(samples[100] * 32768.0f));
}
std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
size_t filesIn(const fs::path& folder) {
    std::error_code ec;
    size_t n = 0;
    for (const auto& e : fs::directory_iterator(folder, ec)) n += e.is_regular_file();
    return n;
}
} // namespace

int main() {
    Tests::ScopedTempDirectory temp("collect-and-save");
    const fs::path home = temp.path();
    const std::string vocal = writeWav(home / "Recordings" / "vocal.wav", 1000);
    const std::string kick = writeWav(home / "Kit A" / "Kick.wav", 2000);
    const std::string otherKick = writeWav(home / "Kit B" / "kick.wav", 3000); // same name but for its case

    auto song = std::make_shared<TrackManager>();
    auto& sources = song->getSourceManager();
    const auto vocalId = sources.getOrCreateSource(vocal);
    const auto kickId = sources.getOrCreateSource(kick);
    const auto otherId = sources.getOrCreateSource(otherKick);
    const auto goneId = sources.getOrCreateSource((home / "Deleted" / "gone.wav").string());
    const UnitID pad = song->getUnitManager().createUnit("Kick", UnitGroup::Drums);
    song->getUnitManager().getUnit(pad)->audioClipPath = otherKick; // an Arsenal sound shares a file with the timeline
    const auto written = ProjectSerializer::serialize(song, 120.0, 0.0);
    check(written.ok && vocalId.isValid() && goneId.isValid(), "a song with three files, and one that is missing");

    std::cout << "[1] collecting\n";
    const fs::path desk = home / "Desk";
    fs::create_directories(desk / "My song"); // the name is taken
    std::ofstream(desk / "My song" / "notes.txt") << "mine";
    const auto done = CollectAndSave::collect(written.contents, "", desk, "My song");
    const fs::path folder = fs::path(done.projectFile).parent_path();
    check(done.ok, "it works " + done.error);
    check(folder == desk / "My song 2" && read(desk / "My song" / "notes.txt") == "mine" && filesIn(desk / "My song") == 1,
          "a folder that was already there is left alone");
    check(done.files == 3 && filesIn(folder / "Samples") == 3, "each file is copied once, same names and all (" + std::to_string(done.files) + ")");
    check(done.missing.size() == 1 && done.missing[0].find("gone.wav") != std::string::npos, "the missing one is reported");
    check(fs::exists(vocal) && fs::exists(kick) && fs::exists(otherKick), "the originals are still where they were");
    std::cout << "    \"" << CollectAndSave::message(done) << "\"\n";

    std::cout << "[2] the folder is moved, and the originals are gone\n";
    fs::rename(folder, home / "USB stick");
    for (const char* original : {"Recordings", "Kit A", "Kit B"}) fs::remove_all(home / original);
    const std::string moved = (home / "USB stick" / "My song.aes").string();
    auto opened = std::make_shared<TrackManager>();
    const auto loaded = ProjectSerializer::load(moved, opened);
    check(loaded.ok && loaded.integrity == ProjectSerializer::LoadIntegrity::Verified, "it opens, and its checksum is right " + loaded.errorMessage);
    check(levelOf(*opened, vocalId) == 1000 && levelOf(*opened, kickId) == 2000 && levelOf(*opened, otherId) == 3000,
          "every sound is there, and the two kicks are not mixed up (" + std::to_string(levelOf(*opened, vocalId)) + ", " +
              std::to_string(levelOf(*opened, kickId)) + ", " + std::to_string(levelOf(*opened, otherId)) + ")");
    check(loaded.missingAssets.size() == 1, "only the file that was missing before is missing");
    const auto* openedPad = opened->getUnitManager().getUnit(pad);
    check(openedPad && fs::is_regular_file(openedPad->audioClipPath) && fs::path(openedPad->audioClipPath).is_absolute(),
          "the Arsenal sound has its file");
    check(ProjectAssets::listProjectAudioAssets(moved, moved).size() == 3, "and the opener can decode them ahead");

    std::cout << "[3] saved again after opening, then moved again\n";
    check(ProjectSerializer::save(moved, opened, 120.0, 0.0), "saves");
    fs::rename(home / "USB stick", home / "Another computer");
    auto again = std::make_shared<TrackManager>();
    const auto reloaded = ProjectSerializer::load((home / "Another computer" / "My song.aes").string(), again);
    check(reloaded.ok && levelOf(*again, vocalId) == 1000 && levelOf(*again, kickId) == 2000 && levelOf(*again, otherId) == 3000,
          "every sound is still there");

    std::cout << "[4] a path stored on Windows\n";
    check(ProjectAssets::locateAsset(home / "Another computer" / "My song.aes", "C:\\Users\\me\\Music\\vocal.wav").filename() == "vocal.wav",
          "is found by its name");
    check(ProjectAssets::locateAsset(home / "Another computer" / "My song.aes", "C:\\nowhere\\..").empty(), "and never by a folder's");

    std::cout << "[4b] a song that lists one file twice, in short and in full\n";
    {
        const fs::path dir = home / "Twice";
        const std::string file = writeWav(dir / "loop.wav", 4000);
        const std::string twice = R"({"version": 1, "tempo": 120.0, "playhead": 0.0, "sources": [{"id": 1, "path": "loop.wav", "name": "a"},
            {"id": 2, "path": )" + JSON::quoted(fs::path(file).generic_string()) + R"(, "name": "b"}],
            "patterns": [{"id": 1, "name": "A", "type": "audio", "length": 4.0, "sourceId": 1, "slices": []},
                         {"id": 2, "name": "B", "type": "audio", "length": 4.0, "sourceId": 2, "slices": []}],
            "lanes": [], "arsenal": {"nextId": 1, "units": []}})";
        std::ofstream(dir / "twice.aes") << twice;
        const auto collected = CollectAndSave::collect(twice, (dir / "twice.aes").string(), home, "Twice collected");
        check(collected.ok && collected.files == 1, "the file is copied once");
        fs::remove_all(dir);
        auto tm = std::make_shared<TrackManager>();
        check(ProjectSerializer::load(collected.projectFile, tm).ok, "it opens");
        size_t heard = 0;
        for (const auto& pattern : tm->getPatternManager().getAllPatterns())
            if (pattern && pattern->isAudio())
                heard += levelOf(*tm, std::get<AudioSlicePayload>(pattern->payload).audioSourceId) == 4000;
        check(heard == 2, "both clips have their sound (" + std::to_string(heard) + ")");
        const auto both = [](TrackManager& t) {
            return levelOf(t, ClipSourceID{1}) == 4000 && levelOf(t, ClipSourceID{2}) == 4000;
        };
        check(both(*tm), "and they are still two sources");
        check(ProjectSerializer::save(collected.projectFile, tm, 120.0, 0.0), "saved again");
        const auto once = read(collected.projectFile);
        auto next = std::make_shared<TrackManager>();
        check(ProjectSerializer::load(collected.projectFile, next).ok && both(*next), "still two after that");
        check(ProjectSerializer::save(collected.projectFile, next, 120.0, 0.0) && read(collected.projectFile).size() == once.size(),
              "and the paths do not grow each time it is opened");
    }

    std::cout << "[4c] a song from someone else that names a file which is no sound\n";
    {
        const fs::path dir = home / "Stranger";
        fs::create_directories(dir);
        std::ofstream(dir / "private.txt") << "mine";
        const std::string song = R"({"version": 1, "tempo": 120.0, "playhead": 0.0, "sources": [{"id": 1, "path": "private.txt", "name": "a"}],
            "patterns": [], "lanes": [], "arsenal": {"nextId": 1, "units": []}})";
        const auto collected = CollectAndSave::collect(song, (dir / "song.aes").string(), home, "Stranger collected");
        check(collected.ok && collected.files == 0 && fs::is_empty(home / "Stranger collected" / "Samples") &&
              collected.missing.size() == 1, "it stays out of the folder, and is reported");
    }

    std::cout << "[4d] a missing sound with the name of one that is there\n";
    {
        const fs::path dir = home / "Same name";
        writeWav(dir / "Kit" / "kick.wav", 5000);
        const std::string song = R"({"version": 1, "tempo": 120.0, "playhead": 0.0, "sources": [{"id": 1, "path": "Kit/kick.wav", "name": "a"},
            {"id": 2, "path": "Deleted/Kick.wav", "name": "b"}, {"id": 3, "path": "Deleted/kick.wav", "name": "c"}],
            "patterns": [], "lanes": [], "arsenal": {"nextId": 1, "units": []}})";
        const auto collected = CollectAndSave::collect(song, (dir / "song.aes").string(), home, "Same name collected");
        auto tm = std::make_shared<TrackManager>();
        const auto opened2 = ProjectSerializer::load(collected.projectFile, tm);
        check(collected.ok && opened2.ok && levelOf(*tm, ClipSourceID{1}) == 5000, "the one that is there plays");
        check(opened2.missingAssets.size() == 2 && levelOf(*tm, ClipSourceID{3}) == 0, "the missing one stays missing, and is not the other sound");
    }

    std::cout << "[4e] a project named without its folder\n";
    {
        const auto before = fs::current_path();
        fs::current_path(home / "Another computer");
        check(!ProjectAssets::locateAsset("My song.aes", "/gone/vocal.wav").empty(), "finds the Samples folder beside it");
        fs::current_path(before);
        check(ProjectAssets::locateAsset("", "/gone/vocal.wav").empty(), "a song never saved has none");
    }

    std::cout << "[5] when it cannot be done\n";
    const std::atomic<bool> stop{true};
    const auto again3 = read(home / "Another computer" / "My song.aes");
    const fs::path away = home / "Away";
    fs::create_directories(away);
    const auto stopped = CollectAndSave::collect(again3, (home / "Another computer" / "My song.aes").string(), away, "Stopped", &stop);
    check(!stopped.ok && fs::is_empty(away), "stopping part way leaves nothing behind");
    const auto nothing = CollectAndSave::collect(R"({"version": 1, "sources": []})", "", away, "Nothing to copy", &stop);
    check(!nothing.ok && fs::is_empty(away), "also with nothing to copy");
    const auto broken = CollectAndSave::collect("not a project", "", away, "Broken");
    check(!broken.ok && fs::is_empty(away), "nor does a project that cannot be read");

    std::cout << (g_failures ? "[FAIL] CollectAndSaveTest\n" : "[PASS] CollectAndSaveTest\n");
    return g_failures ? 1 : 0;
}
