// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// AlbumModelTest — the album file (slice 1 of "Album projects in Aestra", FD-109).
//
// What it holds the album file to: a save and a load give back the same album and the same bytes; fields a newer
// Aestra wrote survive at every level; a damaged file fails loudly, is never overwritten, and never replaces a good
// .bak; a newer format opens read-only; a save that died half way leaves the old album whole; names that are not
// ASCII survive; the text files a song gets are legal names on every desktop system.

#include "../../Source/Core/AlbumModel.h"

#include "../Support/TestTempDirectory.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#if !defined(_WIN32)
#include <unistd.h>
#endif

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

/// Temp files a save left in @p folder.
int tempFiles(const fs::path& folder) {
    int n = 0;
    for (const auto& e : fs::directory_iterator(folder))
        if (e.path().extension() == ".tmp")
            ++n;
    return n;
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
    const std::string cut = readAll(file);
    check(r.album.readOnly, "a damaged album opens read-only");
    check(!save(file, r.album).ok && readAll(file) == cut, "so what little of it read cannot be saved over it");
    LoadResult b = loadBackup(file);
    check(b.state == LoadState::Ok && b.album.name == "Night Shift", "the .bak opens");
    check(b.album.readOnly, "the .bak opens read-only, so it cannot overwrite the damaged file by accident");
    check(!save(file, b.album).ok, "a read-only album does not save");

    // Saving over a damaged file must not copy the damage over the good .bak.
    const std::string bakBefore = readAll(backupPath(file));
    Album fresh = sampleAlbum();
    check(save(file, fresh).ok, "a save replaces a damaged file");
    check(readAll(backupPath(file)) == bakBefore, "a damaged file never replaces a good .bak");
    check(readAll(damagedPath(file)) == cut, "the damaged file it replaced is kept, as it was, as .damaged");

    // A second damaged file gets a name of its own: the one kept before is not written over.
    writeAll(file, "{\"format\": 1, \"id\"");
    const std::string cutAgain = readAll(file);
    check(load(file).state == LoadState::Damaged, "the album file is damaged again");
    check(save(file, fresh).ok, "a save replaces the second damaged file");
    check(readAll(damagedPath(file)) == cut, "the first damaged file is still kept, as it was");
    check(readAll(damagedPath(file, 2)) == cutAgain, "the second is kept beside it, as .damaged-2");
    check(load(file).state == LoadState::Ok, "and the album saved is whole");

    const fs::path folder2 = dir / "wrongtypes";
    const std::string file2 = albumFilePath(folder2.string());
    writeAll(file2, R"({"format": 1, "id": "x", "name": "X", "tracks": {"not": "a list"}})");
    check(load(file2).state == LoadState::Damaged, "tracks that are not a list are reported damaged");
    check(load(file2).album.readOnly, "an album with a field of the wrong kind opens read-only");
    writeAll(file2, R"({"id": "x", "name": "X", "tracks": []})");
    check(load(file2).state == LoadState::Damaged, "a file with no format is reported damaged");
    writeAll(file2, R"({"format": 1, "id": "x", "name": "X", "tracks": [{"title": "no id"}]})");
    check(load(file2).state == LoadState::Damaged, "a song with no id is reported damaged");
    writeAll(file2, R"({"format": 1, "id": "x", "name": "X", "tracks": []} trailing)");
    check(load(file2).state == LoadState::Damaged, "text after the album is reported damaged");

    // A file size is a whole number of bytes that fits in 64 bits; 1.5 or 2^64 would come back as another number.
    auto withSize = [](const std::string& size) {
        return R"({"format": 1, "id": "x", "name": "X", "tracks": [], "files": [{"rel": "files/a.wav", "name": "a.wav")" +
               (size.empty() ? std::string() : ", \"size\": " + size) + "}]}";
    };
    writeAll(file2, withSize("1.5"));
    check(load(file2).state == LoadState::Damaged, "a fractional file size is reported damaged");
    writeAll(file2, withSize("18446744073709551616"));
    check(load(file2).state == LoadState::Damaged, "a file size past 64 bits is reported damaged");
    writeAll(file2, withSize("0"));
    check(load(file2).state == LoadState::Ok, "a file size of 0 reads");
    writeAll(file2, withSize("18446744073709549568"));
    check(load(file2).state == LoadState::Ok, "a large whole file size reads");
    writeAll(file2, withSize(""));
    check(load(file2).state == LoadState::Ok, "a file with no size reads");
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
    check(save(file, r.album).ok, "the next save succeeds beside a stale temp file");
    check(load(file).album.name == "After", "the next save is the album");
    // Each save writes its own temp file, so a stale one is never written into, renamed or removed by another save
    // (it may be a live save from a second Aestra), and the save leaves none of its own behind.
    check(readAll(file + ".tmp") == "{\"format\": 1, \"id\": \"half", "a stale temp file is left as it was");
    check(tempFiles(folder) == 1, "a save leaves no temp file of its own");
}

/// Two saves that draw the same temp name never share the file: the name is created exclusively, so the second
/// save moves on to another name and the first save's file (or a stale one) is never opened or truncated. Album and
/// backup writes both make their temp file this way.
void testTempNamesCollide(const fs::path& dir) {
    const fs::path folder = dir / "collide";
    fs::create_directories(folder);
    const std::string target = albumFilePath(folder.string());
    const std::string taken = target + ".taken.tmp";
    writeAll(taken, "another save's bytes");

    std::vector<std::string> names = {"taken", "taken", "fresh"};
    size_t drawn = 0;
    auto next = [&] { return names[std::min(drawn++, names.size() - 1)]; };
    std::string tmp, error;
    check(detail::writeNewTemp(target, "ours", next, tmp, error), "a taken name is skipped: " + error);
    check(drawn == 3 && tmp == target + ".fresh.tmp", "the write moves on to the first free name");
    check(readAll(tmp) == "ours", "the temp file holds this save's bytes");
    check(readAll(taken) == "another save's bytes", "the taken temp file is never opened or truncated");

    // Every name taken: the write gives up and leaves the other file alone.
    drawn = 0;
    names = {"taken"};
    tmp.clear();
    error.clear();
    check(!detail::writeNewTemp(target, "ours", next, tmp, error) && !error.empty() && tmp.empty(),
          "with every name taken, the write is refused");
    check(readAll(taken) == "another save's bytes", "a refused write leaves the taken file as it was");
}

/// A save that cannot be loaded back, or that cannot keep the last good save, is refused before any file changes.
void testRefusedSaves(const fs::path& dir) {
    const fs::path folder = dir / "refused";
    const std::string file = albumFilePath(folder.string());
    check(createAlbum(folder.string(), sampleAlbum()).ok, "album created");
    const std::string before = readAll(file);

    // A field this build keeps but cannot write: a number past a double's range reads as infinity.
    std::string text = before;
    text.insert(text.find('{') + 1, "\n  \"x\": 1e400,\n  \"y\": true,");
    writeAll(file, text);
    LoadResult r = load(file);
    check(r.state == LoadState::Ok, "an album with an out-of-range unknown number opens: " + r.error);
    r.album.name = "Renamed";
    check(!save(file, r.album).ok, "a field that cannot be written back stops the save");
    check(readAll(file) == text, "the album is left whole, its other unknown fields with it");
    writeAll(file, before);

    // A song without an id would not load again.
    r = load(file);
    r.album.tracks.push_back(Track{});
    const SaveResult noId = save(file, r.album);
    check(!noId.ok && !noId.error.empty(), "an album that would not load back is not saved");
    check(readAll(file) == before, "the album file is untouched");

    // The last good save cannot be kept: the save stops before it replaces the album.
    r = load(file);
    r.album.name = "Changed";
    fs::create_directories(backupPath(file)); // a folder where the .bak goes
    const SaveResult noBak = save(file, r.album);
    check(!noBak.ok && noBak.error.find("backup") != std::string::npos,
          "a save that cannot keep the previous album as .bak is refused");
    check(readAll(file) == before, "the album is not replaced when its backup failed");
    fs::remove_all(backupPath(file));
    check(save(file, r.album).ok && load(file).album.name == "Changed", "with the backup place free, it saves");
    check(tempFiles(folder) == 0, "refused saves leave no temp files");
}

/// A file the save could not look at may be a newer album: it is never replaced blind.
void testUnreadableAlbum(const fs::path& dir) {
#if defined(_WIN32)
    (void)dir;
    std::cout << "[SKIP] unreadable album: needs POSIX permissions\n";
#else
    if (geteuid() == 0) {
        std::cout << "[SKIP] unreadable album: running as root, which reads every file\n";
        return;
    }
    const fs::path folder = dir / "unreadable";
    const std::string file = albumFilePath(folder.string());
    check(createAlbum(folder.string(), sampleAlbum()).ok, "album created");
    const std::string before = readAll(file);
    fs::permissions(file, fs::perms::none);
    Album a = sampleAlbum();
    a.name = "Blind";
    const SaveResult s = save(file, a);
    fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write);
    check(!s.ok && !s.error.empty(), "an album file that cannot be read is not saved over");
    check(readAll(file) == before, "the unreadable album is left as it was");

    // A folder that can be written to but not listed: the save is published, but the folder cannot be synced, so the
    // disk never confirmed the change is kept. The save says so.
    const fs::path blind = dir / "unlisted";
    const std::string blindFile = albumFilePath(blind.string());
    check(createAlbum(blind.string(), sampleAlbum()).ok, "album created");
    fs::permissions(blind, fs::perms::owner_write | fs::perms::owner_exec);
    Album b = sampleAlbum();
    b.name = "Unlisted";
    const SaveResult u = save(blindFile, b);
    fs::permissions(blind, fs::perms::owner_all);
    check(u.ok && load(blindFile).album.name == "Unlisted", "a save into a folder that cannot be listed is published");
    check(u.unconfirmed, "and says the disk did not confirm it is kept");
    const SaveResult listed = save(blindFile, b);
    check(listed.ok && !listed.unconfirmed, "a save the disk confirmed says nothing of the kind");

    // An album file in a folder that cannot be passed through cannot be checked: it is not missing (a new album
    // would be made over it), only unchecked, and it opens read-only.
    const fs::path shut = dir / "shut";
    const std::string shutFile = albumFilePath(shut.string());
    check(createAlbum(shut.string(), sampleAlbum()).ok, "album created");
    fs::permissions(shut, fs::perms::owner_read | fs::perms::owner_write);
    const LoadResult unchecked = load(shutFile);
    fs::permissions(shut, fs::perms::owner_all);
    check(unchecked.state == LoadState::Damaged, "an album file that cannot be checked is not reported missing");
    check(unchecked.album.readOnly && !unchecked.error.empty(), "it opens read-only and says why");
    check(load(shutFile).state == LoadState::Ok, "once it can be checked, it opens");
#endif
}

/// A file at the album's place too large to read as an album is not looked at, so it is not saved over either: it may
/// be a newer album that grew past this build's limit.
void testOversizedAlbum(const fs::path& dir) {
    const fs::path folder = dir / "oversized";
    const std::string file = albumFilePath(folder.string());
    check(createAlbum(folder.string(), sampleAlbum()).ok, "album created");
    const std::string head = readAll(file);
    fs::resize_file(file, 16ull * 1024 * 1024 + 1); // past the 16 MiB limit; the album's own bytes come first
    const uintmax_t size = fs::file_size(file);
    check(load(file).state == LoadState::Damaged, "an oversized album file loads as damaged");
    Album a = sampleAlbum();
    a.name = "Over";
    const SaveResult s = save(file, a);
    check(!s.ok && !s.error.empty(), "an oversized album file is not saved over");
    check(fs::file_size(file) == size && readAll(file).compare(0, head.size(), head) == 0,
          "the oversized file is left as it was");
    check(!fs::exists(backupPath(file)), "nothing from it is copied to the backup");
}

/// An album file exactly at the size limit is still read whole; one byte more is not.
void testAlbumAtTheLimit(const fs::path& dir) {
    const fs::path folder = dir / "at-limit";
    const std::string file = albumFilePath(folder.string());
    check(createAlbum(folder.string(), sampleAlbum()).ok, "album created");
    std::string text = readAll(file);
    while (!text.empty() && (text.back() == '\n' || text.back() == ' '))
        text.pop_back();
    const size_t limit = 16u * 1024 * 1024;
    {
        // Spaces first and the closing brace as the very last byte, so a read that drops it cannot parse.
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << std::string(limit - text.size(), ' ') << text;
    }
    check(readAll(file).back() == '}', "the album's last byte is its closing brace");
    check(fs::file_size(file) == limit, "the album is exactly at the limit");
    const LoadResult r = load(file);
    check(r.state == LoadState::Ok, "an album exactly at the limit loads: " + r.error);
}

/// An album that cannot be saved as it is leaves nothing behind when it is created.
void testCreateRefusedLeavesNothing(const fs::path& dir) {
    const fs::path folder = dir / "refused-create";
    Album a = sampleAlbum();
    a.tracks.front().id.clear(); // a track with no id is refused
    const SaveResult s = createAlbum(folder.string(), a);
    check(!s.ok && !s.error.empty(), "an album with a track without an id is not created");
    check(!fs::exists(folder), "and no album folder is made for it");
}

/// Two Aestras making an album in one folder: whichever writes first keeps it, and the other is told.
void testCreateNeverReplaces(const fs::path& dir) {
    const fs::path folder = dir / "race";
    fs::create_directories(folder);
    // The name is taken at the moment of writing, after createAlbum's first look found nothing: a link to nowhere
    // reads as absent to that look, and is still a file the write must not replace.
    std::error_code ec;
    fs::create_symlink(folder / "elsewhere.aesalbum", fs::path(albumFilePath(folder.string())), ec);
    if (ec) {
        std::cout << "[SKIP] create race: cannot make a link here (" << ec.message() << ")\n";
        return;
    }
    const SaveResult s = createAlbum(folder.string(), sampleAlbum());
    check(!s.ok && s.error == "This folder already holds an album.", "a new album never replaces one made meanwhile");
    check(fs::is_symlink(fs::symlink_status(fs::path(albumFilePath(folder.string())))),
          "what was there is left in place");
    check(!fs::exists(folder / "elsewhere.aesalbum"), "nothing is written through it");
    check(tempFiles(folder) == 0, "the refused album leaves no temp file");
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
    check(safeFileName("NUL.txt") == "NUL_.txt" && safeFileName("aux.mix.md") == "aux_.mix.md",
          "a device name before an extension is avoided too");
    check(safeFileName("nul .txt") == "nul_ .txt", "and one followed by spaces before the extension");
    check(safeFileName(u8"COM\u00b9") == u8"COM\u00b9_" && safeFileName(u8"lpt\u00b3.wav") == u8"lpt\u00b3_.wav",
          "the superscript-digit port names are avoided");
    check(safeFileName("Console.txt") == "Console.txt" && safeFileName("COM10") == "COM10" &&
              safeFileName(u8"COM\u00b4") == u8"COM\u00b4",
          "names that only start like a device are kept");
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
    testTempNamesCollide(temp.path());
    testRefusedSaves(temp.path());
    testUnreadableAlbum(temp.path());
    testOversizedAlbum(temp.path());
    testAlbumAtTheLimit(temp.path());
    testCreateRefusedLeavesNothing(temp.path());
    testCreateNeverReplaces(temp.path());
    testNonAscii(temp.path());
    testNamesAndIds();
    if (g_failures != 0) {
        std::cerr << g_failures << " album model check(s) failed\n";
        return 1;
    }
    std::cout << "[PASS] AlbumModelTest\n";
    return 0;
}
