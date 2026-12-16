// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// AlbumModelTest — the album file (slice 1 of "Album projects in Aestra", FD-109).
//
// What it holds the album file to: a save and a load give back the same album and the same bytes; fields a newer
// Aestra wrote survive at every level; a damaged file fails loudly, is never overwritten, and never replaces a good
// .bak; a newer format opens read-only; a save that died half way leaves the old album whole; names that are not
// ASCII survive; the text files a song gets are legal names on every desktop system.

#include "../../Source/Core/AlbumModel.h"

#include "../Support/TestTempDirectory.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>

namespace fs = std::filesystem;
using namespace Aestra::Albums;

namespace {

int g_failures = 0;

void check(bool cond, const std::string& msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_failures;
    }
}

std::string readAll(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void writeAll(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << text;
}

Album sampleAlbum() {
    Album a = makeAlbum("Night Shift", "ep");
    a.cover = "cover.png";
    Track& t1 = addTrack(a, "Intro");
    t1.status = "done";
    t1.project.rel = "../Projects/Intro.aes";
    t1.project.abs = "C:/Users/you/Music/Projects/Intro.aes";
    t1.project.name = "Intro.aes";
    t1.project.projectId = "0123456789abcdef0123456789abcdef";
    t1.project.versions = {"take_18c1_1", "take_18c1_2"};
    t1.mix.mode = "pinned";
    t1.mix.version = "take_18c1_2";
    t1.lyrics = trackTextPath(a, t1, "lyrics");
    t1.notes = trackTextPath(a, t1, "notes");
    FileLink f;
    f.rel = "files/Intro stems.zip";
    f.abs = "C:/Users/you/Music/Night Shift/files/Intro stems.zip";
    f.name = "Intro stems.zip";
    f.size = 1234567;
    f.print = "00ff00ff00ff00ff";
    f.hash = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    t1.files.push_back(f);
    addTrack(a, "Night Shift");
    return a;
}

void testRoundtrip(const fs::path& dir) {
    const fs::path folder = dir / "roundtrip";
    const Album a = sampleAlbum();
    check(createAlbum(folder.string(), a).ok, "createAlbum writes a new album");
    check(fs::is_directory(folder / "notes") && fs::is_directory(folder / "lyrics") &&
              fs::is_directory(folder / "files"),
          "createAlbum makes notes/, lyrics/ and files/");
    check(!createAlbum(folder.string(), a).ok, "createAlbum refuses a folder that already holds an album");

    const std::string file = albumFilePath(folder.string());
    const std::string first = readAll(file);
    LoadResult r = load(file);
    check(r.state == LoadState::Ok, "a saved album loads: " + r.error);
    const Album& b = r.album;
    check(b.id == a.id && b.name == "Night Shift" && b.kind == "ep" && b.cover == "cover.png", "album fields survive");
    check(b.tracks.size() == 2, "both songs survive");
    if (b.tracks.size() == 2) {
        const Track& t = b.tracks[0];
        check(t.id == a.tracks[0].id && t.title == "Intro" && t.status == "done", "song fields survive");
        check(t.project.rel == "../Projects/Intro.aes" && t.project.abs == "C:/Users/you/Music/Projects/Intro.aes" &&
                  t.project.name == "Intro.aes",
              "project link survives");
        check(t.project.projectId == "0123456789abcdef0123456789abcdef", "project id survives");
        check(t.project.versions.size() == 2 && t.project.versions[1] == "take_18c1_2", "project versions survive");
        check(t.mix.mode == "pinned" && t.mix.version == "take_18c1_2", "pinned mix survives");
        check(t.lyrics == "lyrics/01 Intro.md" && t.notes == "notes/01 Intro.md", "song text paths survive");
        check(t.files.size() == 1 && t.files[0].size == 1234567 && t.files[0].print == "00ff00ff00ff00ff" &&
                  t.files[0].name == "Intro stems.zip" &&
                  t.files[0].hash == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
              "file link survives");
        check(b.tracks[1].mix.mode == "newest" && b.tracks[1].project.empty(), "a song without a project loads");
    }
    check(save(file, b).ok, "a loaded album saves");
    check(readAll(file) == first, "load then save gives the same bytes");
    check(!fs::exists(file + ".tmp"), "no temp file is left after a save");
}

void testUnknownFieldsSurvive(const fs::path& dir) {
    const fs::path file = dir / "unknown" / kAlbumFileName;
    writeAll(file, R"({
  "format": 1,
  "id": "a1",
  "name": "Later Build",
  "kind": "album",
  "mood": "late night",
  "tracks": [
    {
      "id": "t1",
      "title": "One",
      "status": "mastering",
      "bpm": 92,
      "project": {"rel": "One.aes", "abs": "/x/One.aes", "name": "One.aes", "versions": [], "colour": "blue"},
      "mix": {"mode": "newest", "fade": 2},
      "files": [{"rel": "files/a.wav", "abs": "/x/a.wav", "name": "a.wav", "size": 10, "print": "ab", "tag": "vox"}]
    }
  ],
  "files": []
})");
    LoadResult r = load(file.string());
    check(r.state == LoadState::Ok, "an album with extra fields loads: " + r.error);
    check(!r.album.tracks.empty() && r.album.tracks[0].status == "mastering", "an unknown status is kept as written");
    r.album.name = "Renamed";
    check(save(file.string(), r.album).ok, "the album saves");
    LoadResult again = load(file.string());
    check(again.state == LoadState::Ok && again.album.name == "Renamed", "the edit is saved");
    const Aestra::JSON root = Aestra::JSON::parse(readAll(file));
    check(root["mood"].asString() == "late night", "an unknown album field survives a save");
    const Aestra::JSON track = root["tracks"].asArray().at(0);
    check(track["bpm"].asInt() == 92, "an unknown song field survives a save");
    check(track["project"]["colour"].asString() == "blue", "an unknown project field survives a save");
    check(track["mix"]["fade"].asInt() == 2, "an unknown mix field survives a save");
    Aestra::JSON fileLink = track["files"].asArray().at(0);
    check(fileLink["tag"].asString() == "vox", "an unknown file field survives a save");
}

void testDamagedFile(const fs::path& dir) {
    const fs::path folder = dir / "damaged";
    const std::string file = albumFilePath(folder.string());
    Album a = sampleAlbum();
    check(createAlbum(folder.string(), a).ok, "album created");
    a.name = "Second save";
    check(save(file, a).ok, "second save");
    check(fs::exists(backupPath(file)), "the previous save is kept as .bak");
    check(load(backupPath(file)).album.name == "Night Shift", ".bak holds the previous save");

    const std::string good = readAll(file);
    writeAll(file, good.substr(0, good.size() / 2)); // a cut-off file
    LoadResult r = load(file);
    check(r.state == LoadState::Damaged, "a cut-off album file is reported damaged");
    check(!r.error.empty(), "a damaged album says what is wrong");
    check(r.backupAvailable, "a damaged album says its .bak can be opened");
    LoadResult b = loadBackup(file);
    check(b.state == LoadState::Ok && b.album.name == "Night Shift", "the .bak opens");
    check(b.album.readOnly, "the .bak opens read-only, so it cannot overwrite the damaged file by accident");
    check(!save(file, b.album).ok, "a read-only album does not save");

    // Saving over a damaged file must not copy the damage over the good .bak.
    const std::string bakBefore = readAll(backupPath(file));
    Album fresh = sampleAlbum();
    check(save(file, fresh).ok, "a save replaces a damaged file");
    check(readAll(backupPath(file)) == bakBefore, "a damaged file never replaces a good .bak");

    const fs::path folder2 = dir / "wrongtypes";
    const std::string file2 = albumFilePath(folder2.string());
    writeAll(file2, R"({"format": 1, "id": "x", "name": "X", "tracks": {"not": "a list"}})");
    check(load(file2).state == LoadState::Damaged, "tracks that are not a list are reported damaged");
    writeAll(file2, R"({"id": "x", "name": "X", "tracks": []})");
    check(load(file2).state == LoadState::Damaged, "a file with no format is reported damaged");
    writeAll(file2, R"({"format": 1, "id": "x", "name": "X", "tracks": [{"title": "no id"}]})");
    check(load(file2).state == LoadState::Damaged, "a song with no id is reported damaged");
    writeAll(file2, R"({"format": 1, "id": "x", "name": "X", "tracks": []} trailing)");
    check(load(file2).state == LoadState::Damaged, "text after the album is reported damaged");
    check(!load(file2).backupAvailable, "no .bak is offered when there is none");
    check(load((dir / "nothing" / kAlbumFileName).string()).state == LoadState::Missing, "no file is Missing");
}

void testNewerFormat(const fs::path& dir) {
    const fs::path file = dir / "newer" / kAlbumFileName;
    writeAll(file, R"({"format": 2, "id": "x", "name": "From the future", "tracks": [], "newThing": true})");
    LoadResult r = load(file.string());
    check(r.state == LoadState::Newer, "a newer format is reported as newer");
    check(r.album.readOnly && r.album.name == "From the future", "a newer album opens read-only");
    const std::string before = readAll(file);
    check(!save(file.string(), r.album).ok, "a newer album is never saved over");
    check(readAll(file) == before, "the newer file is untouched");
}

void testDeadSave(const fs::path& dir) {
    const fs::path folder = dir / "deadsave";
    const std::string file = albumFilePath(folder.string());
    check(createAlbum(folder.string(), sampleAlbum()).ok, "album created");
    // A save that died before its rename leaves a half-written temp file beside the album.
    writeAll(file + ".tmp", "{\"format\": 1, \"id\": \"half");
    LoadResult r = load(file);
    check(r.state == LoadState::Ok && r.album.name == "Night Shift", "a dead save leaves the old album whole");
    r.album.name = "After";
    check(save(file, r.album).ok, "the next save succeeds over a stale temp file");
    check(load(file).album.name == "After", "the next save is the album");
    check(!fs::exists(file + ".tmp"), "the stale temp file is gone after the next save");
}

void testNonAscii(const fs::path& dir) {
    const fs::path folder = dir / fs::u8path(u8"Café Ñoche 夜");
    Album a = makeAlbum(u8"Café Ñoche 夜", "album");
    Track& t = addTrack(a, u8"Señal — 夜の歌");
    t.lyrics = trackTextPath(a, t, "lyrics");
    check(createAlbum(folder.u8string(), a).ok, "an album in a non-ASCII folder saves");
    check(fs::exists(folder / kAlbumFileName), "the album file is in the non-ASCII folder");
    LoadResult r = load(albumFilePath(folder.u8string()));
    check(r.state == LoadState::Ok, "an album in a non-ASCII folder loads: " + r.error);
    check(r.album.name == u8"Café Ñoche 夜", "a non-ASCII album name survives");
    check(!r.album.tracks.empty() && r.album.tracks[0].title == u8"Señal — 夜の歌", "a non-ASCII song title survives");
    check(!r.album.tracks.empty() && r.album.tracks[0].lyrics == u8"lyrics/01 Señal — 夜の歌.md",
          "a non-ASCII text path survives");
}

void testNamesAndIds() {
    Album a = makeAlbum("X");
    std::set<std::string> ids{a.id};
    for (int i = 0; i < 50; ++i)
        ids.insert(addTrack(a, "T").id);
    check(ids.size() == 51, "every album and song gets its own id");
    check(a.id.size() == 16, "ids are 16 characters");

    Album b = makeAlbum("Names");
    for (int i = 0; i < 11; ++i)
        addTrack(b, "Song");
    Track& odd = addTrack(b, "a/b:c?*\"<>|");
    check(trackTextPath(b, odd, "lyrics") == "lyrics/12 a b c.md", "reserved characters leave a legal name");
    Track& dots = addTrack(b, "Ends with dots... ");
    check(trackTextPath(b, dots, "notes") == "notes/13 Ends with dots.md", "trailing dots and spaces are dropped");
    check(safeFileName("CON") == "CON_" && safeFileName("lpt1") == "lpt1_", "Windows device names are avoided");
    check(safeFileName("") == "Untitled" && safeFileName("???") == "Untitled", "a name is never empty");
    check(safeFileName("tab\there") == "tab here", "control characters become spaces");
    check(trackTextPath(b, b.tracks[0], "lyrics") == "lyrics/01 Song.md", "songs are numbered in album order");
    check(statuses().size() == 5 && statuses().front() == "idea" && statuses().back() == "done", "the status list");
}

} // namespace

int main() {
    const Aestra::Tests::ScopedTempDirectory temp{"AlbumModel"};
    testRoundtrip(temp.path());
    testUnknownFieldsSurvive(temp.path());
    testDamagedFile(temp.path());
    testNewerFormat(temp.path());
    testDeadSave(temp.path());
    testNonAscii(temp.path());
    testNamesAndIds();
    if (g_failures != 0) {
        std::cerr << g_failures << " album model check(s) failed\n";
        return 1;
    }
    std::cout << "[PASS] AlbumModelTest\n";
    return 0;
}
