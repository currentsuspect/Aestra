// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// AlbumLinksTest — how an album finds its songs' files after they move (slice 1 of "Album projects in Aestra").
//
// The rule under test: a file still where it was is Found; one clear match elsewhere is Moved and relinked without
// asking; two clear matches, or only a same-named file, is Ambiguous and the producer is asked; nothing is Missing.
// A project is recognised by its version ids, and one found only by name says its mixes did not move with it.

#include "../../Source/Core/AlbumLinks.h"

#include "../../Source/Core/ProjectSerializer.h"
#include "../../Source/Core/TakeManager.h"
#include "../Support/TestTempDirectory.h"

#include <filesystem>
#include <fstream>
#include <iostream>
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

void writeBytes(const fs::path& p, size_t size, unsigned seed) {
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    unsigned x = seed * 2654435761u + 1u;
    for (size_t i = 0; i < size; ++i) {
        x = x * 1664525u + 1013904223u;
        out.put(static_cast<char>(x >> 24));
    }
}

void move(const fs::path& from, const fs::path& to) {
    fs::create_directories(to.parent_path());
    fs::rename(from, to);
}

const char* stateName(LinkState s) {
    switch (s) {
    case LinkState::Found:
        return "Found";
    case LinkState::Moved:
        return "Moved";
    case LinkState::Ambiguous:
        return "Ambiguous";
    case LinkState::Missing:
        return "Missing";
    }
    return "?";
}

std::string got(const Resolution& r) {
    return std::string(" (got ") + stateName(r.state) + ")";
}

void testFingerprint(const fs::path& dir) {
    writeBytes(dir / "fp" / "a.bin", 300 * 1024, 1);
    fs::copy_file(dir / "fp" / "a.bin", dir / "fp" / "b.bin");
    writeBytes(dir / "fp" / "c.bin", 300 * 1024, 2);
    writeBytes(dir / "fp" / "small.bin", 10, 3);
    uint64_t sa = 0, sb = 0, sc = 0, ss = 0;
    std::string pa, pb, pc, ps;
    check(fingerprint((dir / "fp" / "a.bin").string(), sa, pa), "a file can be fingerprinted");
    check(fingerprint((dir / "fp" / "b.bin").string(), sb, pb) && pa == pb && sa == sb, "a copy has the same print");
    check(fingerprint((dir / "fp" / "c.bin").string(), sc, pc) && pc != pa, "other content has another print");
    check(fingerprint((dir / "fp" / "small.bin").string(), ss, ps) && ss == 10 && !ps.empty(), "a tiny file prints");
    check(!fingerprint((dir / "fp" / "none.bin").string(), ss, ps), "a missing file does not print");
    // Same size and same first 64 KB, different last 64 KB: still told apart.
    fs::copy_file(dir / "fp" / "a.bin", dir / "fp" / "d.bin");
    {
        std::fstream f(dir / "fp" / "d.bin", std::ios::binary | std::ios::in | std::ios::out);
        f.seekp(300 * 1024 - 5);
        f.put('Z');
    }
    uint64_t sd = 0;
    std::string pd;
    check(fingerprint((dir / "fp" / "d.bin").string(), sd, pd) && pd != pa, "a change near the end changes the print");
}

void testFileLinks(const fs::path& dir) {
    const fs::path music = dir / "Music";
    const fs::path album = music / "Night Shift";
    writeBytes(album / "files" / "Intro stems.zip", 200 * 1024, 10);
    writeBytes(music / "Bounces" / "Intro v3.wav", 150 * 1024, 11);

    FileLink inside, outside;
    check(linkFile(album.string(), (album / "files" / "Intro stems.zip").string(), inside), "link a file in the album");
    check(inside.rel == "files/Intro stems.zip" && inside.name == "Intro stems.zip", "inside: relative to the album");
    check(inside.size == 200 * 1024 && !inside.print.empty(), "inside: size and print recorded");
    check(linkFile(album.string(), (music / "Bounces" / "Intro v3.wav").string(), outside), "link a file outside");
    check(outside.rel == "../Bounces/Intro v3.wav", "outside: relative path climbs out of the album");
    check(!outside.abs.empty() && outside.abs.find('\\') == std::string::npos, "outside: absolute path uses '/'");

    Resolution r = resolveFile(album.string(), inside);
    check(r.state == LinkState::Found && !r.changed, "a file where it was is Found" + got(r));

    // The whole album folder moves (to another drive, a backup): links inside it still resolve.
    const fs::path movedAlbum = dir / "Backup" / "Night Shift";
    move(album, movedAlbum);
    r = resolveFile(movedAlbum.string(), inside);
    check(r.state == LinkState::Found && fs::equivalent(r.path, movedAlbum / "files" / "Intro stems.zip"),
          "a moved album folder finds files inside it" + got(r));
    // The outside file is still at its absolute path, though the relative one now points nowhere.
    r = resolveFile(movedAlbum.string(), outside);
    check(r.state == LinkState::Found, "a moved album folder finds outside files by their absolute path" + got(r));
    move(movedAlbum, album);

    // One file moves into a subfolder of its old folder: one clear match.
    move(music / "Bounces" / "Intro v3.wav", music / "Bounces" / "Old" / "Intro v3.wav");
    r = resolveFile(album.string(), outside);
    check(r.state == LinkState::Moved && fs::equivalent(r.path, music / "Bounces" / "Old" / "Intro v3.wav"),
          "a file moved into a subfolder is found" + got(r));
    check(relinkFile(album.string(), outside, r.path), "relink to the new place");
    check(outside.rel == "../Bounces/Old/Intro v3.wav", "relink updates the relative path");
    check(resolveFile(album.string(), outside).state == LinkState::Found, "a relinked file is Found");

    // Renamed in place: found by its print.
    move(music / "Bounces" / "Old" / "Intro v3.wav", music / "Bounces" / "Old" / "Intro FINAL.wav");
    r = resolveFile(album.string(), outside);
    check(r.state == LinkState::Moved && fs::path(r.path).filename() == "Intro FINAL.wav",
          "a renamed file is found" + got(r));
    relinkFile(album.string(), outside, r.path);

    // Two identical copies: ask.
    fs::copy_file(music / "Bounces" / "Old" / "Intro FINAL.wav", music / "Bounces" / "Intro FINAL copy.wav");
    fs::remove(music / "Bounces" / "Old" / "Intro FINAL.wav");
    fs::copy_file(music / "Bounces" / "Intro FINAL copy.wav", music / "Bounces" / "Old" / "Intro FINAL (2).wav");
    r = resolveFile(album.string(), outside);
    check(r.state == LinkState::Ambiguous && r.candidates.size() == 2 && !r.nameOnly,
          "two identical copies ask which" + got(r));

    // Only a same-named file with other content: ask, and say only the name matched.
    fs::remove(music / "Bounces" / "Intro FINAL copy.wav");
    fs::remove(music / "Bounces" / "Old" / "Intro FINAL (2).wav");
    writeBytes(music / "Bounces" / "Old" / "Intro FINAL.wav", 99 * 1024, 12);
    fs::rename(music / "Bounces" / "Old" / "Intro FINAL.wav", music / "Bounces" / "Intro FINAL.wav");
    r = resolveFile(album.string(), outside);
    check(r.state == LinkState::Ambiguous && r.nameOnly && r.candidates.size() == 1,
          "a same-named file with other content asks, name only" + got(r));

    // The file at the stored place was re-exported: Found, and changed.
    writeBytes(album / "files" / "Intro stems.zip", 210 * 1024, 13);
    r = resolveFile(album.string(), inside);
    check(r.state == LinkState::Found && r.changed, "a re-exported file is Found and marked changed" + got(r));

    // Gone everywhere: Missing.
    fs::remove(album / "files" / "Intro stems.zip");
    r = resolveFile(album.string(), inside);
    check(r.state == LinkState::Missing, "a deleted file is Missing" + got(r));
}

void testExtraRootsAndBounds(const fs::path& dir) {
    const fs::path album = dir / "Albums" / "Tape";
    fs::create_directories(album);
    writeBytes(dir / "Elsewhere" / "Deep" / "a" / "b" / "vocal.wav", 70 * 1024, 20);
    FileLink link;
    check(linkFile(album.string(), (dir / "Elsewhere" / "Deep" / "a" / "b" / "vocal.wav").string(), link), "link");
    move(dir / "Elsewhere" / "Deep" / "a" / "b" / "vocal.wav", dir / "Projects" / "Takes" / "vocal.wav");
    Resolution r = resolveFile(album.string(), link);
    check(r.state == LinkState::Missing, "a file moved far away is not found without the browser folders" + got(r));
    r = resolveFile(album.string(), link, {(dir / "Projects").string()});
    check(r.state == LinkState::Moved, "the Open Project browser folders are searched too" + got(r));

    // Too deep to search: the bound holds.
    fs::path deep = dir / "Projects";
    for (int i = 0; i < kSearchDepth + 2; ++i)
        deep /= "d" + std::to_string(i);
    move(dir / "Projects" / "Takes" / "vocal.wav", deep / "vocal.wav");
    r = resolveFile(album.string(), link, {(dir / "Projects").string()});
    check(r.state == LinkState::Missing, "the search stops at its depth limit" + got(r));

    const auto roots = searchRoots(album.string(), link, {album.string(), (dir / "nope").string()});
    check(!roots.empty() && fs::equivalent(roots.front(), album), "the album folder is searched first");
    size_t albumCount = 0;
    for (const auto& root : roots)
        if (fs::equivalent(root, album))
            ++albumCount;
    check(albumCount == 1, "each folder is searched once");
    for (const auto& root : roots)
        check(fs::exists(root), "only folders that exist are searched: " + root);
}

std::string makeProject(const fs::path& aes, int versions) {
    const std::string contents = "{\"version\": 2}";
    ProjectSerializer::writeAtomically(aes.string(), contents);
    auto init = TakeManager::ensureManifest(aes.string(), contents, "Main");
    check(init.ok, "project manifest: " + init.errorMessage);
    std::string last;
    for (int i = 0; i < versions; ++i) {
        auto v = TakeManager::createTake(aes.string(), contents, "Mix " + std::to_string(i + 1));
        check(v.ok, "project version: " + v.errorMessage);
        last = v.take.id;
    }
    return last;
}

void moveProject(const fs::path& from, const fs::path& to, bool withTakes) {
    move(from, to);
    const fs::path takesFrom = TakeManager::getTakesDirectory(from.string());
    const fs::path takesTo = TakeManager::getTakesDirectory(to.string());
    if (withTakes)
        move(takesFrom, takesTo);
}

void testProjectLinks(const fs::path& dir) {
    const fs::path music = dir / "P";
    const fs::path album = music / "Night Shift";
    fs::create_directories(album);
    const fs::path song = music / "Projects" / "Intro.aes";
    const std::string lastVersion = makeProject(song, 2);
    makeProject(music / "Projects" / "Other.aes", 1);

    ProjectLink link;
    check(linkProject(album.string(), song.string(), link), "link a project");
    check(link.rel == "../Projects/Intro.aes" && link.name == "Intro.aes", "project link paths");
    check(link.versions.size() == 2, "the project's versions are recorded, without the shared first one");
    bool hasLast = false;
    for (const auto& v : link.versions)
        hasLast = hasLast || v == lastVersion;
    check(hasLast, "the newest version id is recorded");
    for (const auto& v : link.versions)
        check(v != "main", "the first version every project shares is left out");

    Resolution r = resolveProject(album.string(), link);
    check(r.state == LinkState::Found, "a project where it was is Found" + got(r));

    // Moved and renamed with its Versions folder: recognised by its versions.
    moveProject(song, music / "Projects" / "2026" / "Intro (final).aes", true);
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Moved && fs::path(r.path).filename() == "Intro (final).aes",
          "a moved and renamed project is found by its versions" + got(r));
    check(relinkProject(album.string(), link, r.path), "relink the project");
    check(link.rel == "../Projects/2026/Intro (final).aes", "relink updates the project path");

    // Copied project: both carry the same versions, so ask.
    fs::copy_file(music / "Projects" / "2026" / "Intro (final).aes", music / "Projects" / "Intro copy.aes");
    fs::copy(TakeManager::getTakesDirectory((music / "Projects" / "2026" / "Intro (final).aes").string()),
             TakeManager::getTakesDirectory((music / "Projects" / "Intro copy.aes").string()),
             fs::copy_options::recursive);
    fs::remove(music / "Projects" / "2026" / "Intro (final).aes");
    fs::remove_all(TakeManager::getTakesDirectory((music / "Projects" / "2026" / "Intro (final).aes").string()));
    fs::copy_file(music / "Projects" / "Intro copy.aes", music / "Projects" / "2026" / "Intro again.aes");
    fs::copy(TakeManager::getTakesDirectory((music / "Projects" / "Intro copy.aes").string()),
             TakeManager::getTakesDirectory((music / "Projects" / "2026" / "Intro again.aes").string()),
             fs::copy_options::recursive);
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Ambiguous && r.candidates.size() == 2 && !r.nameOnly,
          "two copies of a project ask which" + got(r));

    // Moved without its Versions folder: found only by name, so ask, and say the mixes are missing.
    fs::remove(music / "Projects" / "Intro copy.aes");
    fs::remove_all(TakeManager::getTakesDirectory((music / "Projects" / "Intro copy.aes").string()));
    fs::remove(music / "Projects" / "2026" / "Intro again.aes");
    fs::remove_all(TakeManager::getTakesDirectory((music / "Projects" / "2026" / "Intro again.aes").string()));
    fs::create_directories(music / "Projects" / "Moved");
    {
        std::ofstream out(music / "Projects" / "Moved" / "Intro (final).aes");
        out << "{\"version\": 2}";
    }
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Ambiguous && r.nameOnly && r.mixesMissing,
          "a project without its Versions folder asks and says its mixes are missing" + got(r));

    // Another project with the same name and other versions is never taken for this one.
    fs::remove(music / "Projects" / "Moved" / "Intro (final).aes");
    const fs::path impostor = music / "Projects" / "Old" / "Intro (final).aes";
    makeProject(impostor, 1);
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Ambiguous && r.nameOnly && !r.mixesMissing,
          "a same-named project with other versions is only offered, never taken" + got(r));

    fs::remove(impostor);
    fs::remove_all(TakeManager::getTakesDirectory(impostor.string()));
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Missing, "a deleted project is Missing" + got(r));
}

void testNonAsciiLinks(const fs::path& dir) {
    const fs::path album = dir / fs::u8path(u8"Álbum 夜");
    const fs::path file = dir / fs::u8path(u8"Señales") / fs::u8path(u8"voz — 夜.wav");
    fs::create_directories(album);
    writeBytes(file, 80 * 1024, 30);
    FileLink link;
    check(linkFile(album.u8string(), file.u8string(), link), "link a non-ASCII file");
    check(link.name == u8"voz — 夜.wav" && link.rel == u8"../Señales/voz — 夜.wav", "non-ASCII link paths");
    Resolution r = resolveFile(album.u8string(), link);
    check(r.state == LinkState::Found, "a non-ASCII link resolves" + got(r));
    move(file, dir / fs::u8path(u8"Señales") / fs::u8path(u8"viejo") / fs::u8path(u8"voz — 夜.wav"));
    r = resolveFile(album.u8string(), link);
    check(r.state == LinkState::Moved, "a moved non-ASCII file is found" + got(r));
    check(fs::u8path(inAlbum(album.u8string(), "lyrics/01 X.md")) == (album / "lyrics" / "01 X.md").lexically_normal(),
          "album-relative paths resolve inside the album folder");
}

} // namespace

int main() {
    const Aestra::Tests::ScopedTempDirectory temp{"AlbumLinks"};
    testFingerprint(temp.path());
    testFileLinks(temp.path());
    testExtraRootsAndBounds(temp.path());
    testProjectLinks(temp.path());
    testNonAsciiLinks(temp.path());
    if (g_failures != 0) {
        std::cerr << g_failures << " album link check(s) failed\n";
        return 1;
    }
    std::cout << "[PASS] AlbumLinksTest\n";
    return 0;
}
