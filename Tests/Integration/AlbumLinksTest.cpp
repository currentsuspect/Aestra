// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// AlbumLinksTest — how an album finds its songs' files after they move (slice 1 of "Album projects in Aestra").
//
// The rule under test: never confidently find the wrong file. A file still where it was is Found; one proven match
// elsewhere is Moved and relinked without asking; two proven matches, or only clues (version ids, a fingerprint, a
// name), is Ambiguous and the producer is asked; nothing is Missing. A project is proven by the id in its own file,
// a file by a hash of all of it. A folder the search cannot read is skipped and named, and the search goes on.

#include "../../Source/Core/AlbumLinks.h"

#include "../../Source/Core/ProjectIdentity.h"
#include "../../Source/Core/ProjectSerializer.h"
#include "../../Source/Core/ProjectVersion.h"
#include "../../Source/Core/TakeManager.h"
#include "../Support/TestTempDirectory.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>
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
    std::string out = std::string(" (got ") + stateName(r.state);
    if (r.truncated)
        out += ", search not finished";
    for (const auto& u : r.unreadable)
        out += ", could not read " + u;
    return out + ")";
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
    check(r.truncated, "and says it did not look everywhere");

    // A match it proved, with a copy below the depth limit it did not reach: the match is only offered.
    writeBytes(dir / "Projects" / "Takes" / "vocal.wav", 70 * 1024, 20);
    r = resolveFile(album.string(), link, {(dir / "Projects").string()});
    check(r.state == LinkState::Ambiguous && r.candidates.size() == 1 && r.truncated,
          "a match found above a folder too deep to search is only offered" + got(r));
    fs::remove(dir / "Projects" / "Takes" / "vocal.wav");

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

/// The smallest project the loader opens: a version and its lanes, with the id when there is one.
std::string projectJson(const std::string& id) {
    return id.empty() ? std::string("{\"version\": 2, \"lanes\": []}")
                      : "{\"version\": 2, \"lanes\": [], \"projectId\": \"" + id + "\"}";
}

/// A project made the way the app makes one: its file, and a Versions manifest written by TakeManager. ASCII paths
/// only, since TakeManager takes narrow paths. Returns the newest version's id.
std::string makeProject(const fs::path& aes, int versions, const std::string& id) {
    const std::string contents = projectJson(id);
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

fs::path takesOf(const fs::path& aes) {
    return aes.parent_path() / fs::u8path(aes.stem().u8string() + ".takes");
}

/// A project at any path (non-ASCII included): its file, and a Versions manifest in TakeManager's format.
void makeProjectAt(const fs::path& aes, const std::string& id, const std::vector<std::string>& versions) {
    fs::create_directories(aes.parent_path());
    {
        std::ofstream out(aes, std::ios::binary | std::ios::trunc);
        out << projectJson(id);
    }
    if (versions.empty())
        return;
    fs::create_directories(takesOf(aes));
    std::ofstream out(takesOf(aes) / "manifest.json", std::ios::binary | std::ios::trunc);
    out << "{\"version\": 1, \"activeTakeId\": \"main\", \"takes\": [{\"id\": \"main\"}";
    for (const auto& v : versions)
        out << ", {\"id\": \"" << v << "\"}";
    out << "]}";
}

void removeProject(const fs::path& aes) {
    fs::remove(aes);
    fs::remove_all(takesOf(aes));
}

void copyProject(const fs::path& from, const fs::path& to, bool withTakes) {
    fs::create_directories(to.parent_path());
    fs::copy_file(from, to, fs::copy_options::overwrite_existing);
    if (withTakes && fs::exists(takesOf(from)))
        fs::copy(takesOf(from), takesOf(to), fs::copy_options::recursive | fs::copy_options::overwrite_existing);
}

void moveProject(const fs::path& from, const fs::path& to, bool withTakes) {
    move(from, to);
    if (withTakes)
        move(takesOf(from), takesOf(to));
}

void testProjectLinks(const fs::path& dir) {
    const fs::path music = dir / "P";
    const fs::path album = music / "Night Shift";
    fs::create_directories(album);
    const fs::path song = music / "Projects" / "Intro.aes";
    const std::string songId = Aestra::ProjectIdentity::generate();
    const std::string lastVersion = makeProject(song, 2, songId);
    makeProject(music / "Projects" / "Other.aes", 1, Aestra::ProjectIdentity::generate());

    ProjectLink link;
    check(linkProject(album.string(), song.string(), link), "link a project");
    check(link.rel == "../Projects/Intro.aes" && link.name == "Intro.aes", "project link paths");
    check(link.projectId == songId, "the project's own id is recorded");
    check(link.versions.size() == 2, "the project's versions are recorded, without the shared first one");
    bool hasLast = false;
    for (const auto& v : link.versions)
        hasLast = hasLast || v == lastVersion;
    check(hasLast, "the newest version id is recorded, read from TakeManager's own manifest");
    for (const auto& v : link.versions)
        check(v != "main", "the first version every project shares is left out");

    Resolution r = resolveProject(album.string(), link);
    check(r.state == LinkState::Found, "a project where it was is Found" + got(r));

    // Moved and renamed with its Versions folder: proven by its id.
    const fs::path final1 = music / "Projects" / "2026" / "Intro (final).aes";
    moveProject(song, final1, true);
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Moved && fs::path(r.path).filename() == "Intro (final).aes" && !r.mixesMissing,
          "a moved and renamed project is found by its id" + got(r));
    check(relinkProject(album.string(), link, r.path), "relink the project");
    check(link.rel == "../Projects/2026/Intro (final).aes", "relink updates the project path");

    // Copied outside Aestra: both files carry the same id, so ask.
    copyProject(final1, music / "Projects" / "Intro copy.aes", true);
    removeProject(final1);
    copyProject(music / "Projects" / "Intro copy.aes", music / "Projects" / "2026" / "Intro again.aes", true);
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Ambiguous && r.candidates.size() == 2 && !r.nameOnly && !r.unproven,
          "two copies of a project ask which" + got(r));
    removeProject(music / "Projects" / "Intro copy.aes");
    removeProject(music / "Projects" / "2026" / "Intro again.aes");

    // Moved without its Versions folder: its id still proves it, and the screen says its mixes stayed behind.
    makeProjectAt(music / "Projects" / "Moved" / "Intro (final).aes", songId, {});
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Moved && r.mixesMissing,
          "a project that lost its Versions folder is still found by its id, mixes missing" + got(r));
    removeProject(music / "Projects" / "Moved" / "Intro (final).aes");

    // Another project with the same name, or even the same version ids, is never offered: its id says who it is.
    const fs::path impostor = music / "Projects" / "Old" / "Intro (final).aes";
    makeProjectAt(impostor, Aestra::ProjectIdentity::generate(), link.versions);
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Missing && r.candidates.empty(),
          "a same-named project with another id is never offered, even sharing version ids" + got(r));
    removeProject(impostor);

    // An older project, without an id, with the same name: only offered, and its mixes are not there.
    makeProjectAt(impostor, "", {});
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Ambiguous && r.nameOnly && r.mixesMissing && r.candidates.size() == 1,
          "a same-named older project is only offered" + got(r));
    removeProject(impostor);

    // An older project, without an id, that shares version ids: a clue, never proof, so ask even when it is the
    // only one (a copy of a project shares its version ids).
    makeProjectAt(music / "Projects" / "Legacy" / "Intro old.aes", "", link.versions);
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Ambiguous && r.unproven && r.candidates.size() == 1,
          "one project sharing only version ids asks, never relinks" + got(r));
    removeProject(music / "Projects" / "Legacy" / "Intro old.aes");

    // A link made before projects had ids is never relinked on version ids alone either.
    ProjectLink legacy = link;
    legacy.projectId.clear();
    makeProjectAt(music / "Projects" / "Legacy" / "Intro old.aes", songId, link.versions);
    r = resolveProject(album.string(), legacy);
    check(r.state == LinkState::Ambiguous && r.unproven, "an id-less link asks about a version-id match" + got(r));
    removeProject(music / "Projects" / "Legacy" / "Intro old.aes");

    // Another project saved over its place (Save As onto that file): this one is looked for first...
    makeProjectAt(final1, Aestra::ProjectIdentity::generate(), {});
    makeProjectAt(music / "Projects" / "Archive" / "Intro (final).aes", songId, {});
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Moved && fs::path(r.path).parent_path().filename() == "Archive",
          "a project whose place now holds another project is found where it went" + got(r));
    // ...and when it is nowhere, the file at its place is reported as changed, not taken as it.
    removeProject(music / "Projects" / "Archive" / "Intro (final).aes");
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Found && r.changed, "another project at its place is Found but changed" + got(r));

    // A file without an id at its place (an older project, or one saved by an older Aestra) does not hide the real
    // one: its id is looked for first, and the file at the place is only offered when nothing proves it.
    removeProject(final1);
    makeProjectAt(final1, "", {});
    makeProjectAt(music / "Projects" / "Archive" / "Intro (final).aes", songId, {});
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Moved && fs::path(r.path).parent_path().filename() == "Archive",
          "a project is found by its id past a file without one at its place" + got(r));
    removeProject(music / "Projects" / "Archive" / "Intro (final).aes");
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Ambiguous && r.unproven && r.candidates.size() == 1 &&
              fs::path(r.candidates.front()).filename() == "Intro (final).aes",
          "a file without an id at its place is only offered" + got(r));
    ProjectLink legacyLink = link;
    legacyLink.projectId.clear();
    r = resolveProject(album.string(), legacyLink);
    check(r.state == LinkState::Found, "a link made before ids still finds the file at its place" + got(r));

    removeProject(final1);
    r = resolveProject(album.string(), link);
    check(r.state == LinkState::Missing, "a deleted project is Missing" + got(r));
}

/// A project's Versions folder holds snapshots that carry its id. They are never taken for the project, even when the
/// caller searches that folder itself, or a folder link leads into it.
void testSnapshotsAreNotProjects(const fs::path& dir) {
    const fs::path music = dir / "S";
    const fs::path album = music / "Album";
    fs::create_directories(album);
    const fs::path song = music / "Projects" / "Song.aes";
    const std::string id = Aestra::ProjectIdentity::generate();
    makeProject(song, 2, id);
    ProjectLink link;
    check(linkProject(album.string(), song.string(), link), "link a project with versions");
    int snapshots = 0;
    for (const auto& e : fs::recursive_directory_iterator(takesOf(song)))
        if (e.path().extension() == ".aes" && Aestra::ProjectIdentity::read(e.path().u8string()) == id)
            ++snapshots;
    check(snapshots >= 1, "the Versions folder holds snapshots with the project's id");
    fs::path snapshot;
    for (const auto& e : fs::recursive_directory_iterator(takesOf(song)))
        if (snapshot.empty() && e.path().extension() == ".aes")
            snapshot = e.path();
    ProjectLink toSnapshot;
    check(!linkProject(album.string(), snapshot.string(), toSnapshot), "a snapshot cannot be linked as a project");
    ProjectLink storedAtSnapshot = link; // a link whose stored place is a snapshot, however it got there
    storedAtSnapshot.rel.clear();
    storedAtSnapshot.abs = snapshot.u8string();
    Resolution atSnapshot = resolveProject(album.string(), storedAtSnapshot, {music.u8string()});
    check(atSnapshot.state == LinkState::Moved && atSnapshot.path == song.u8string(),
          "a stored place in the Versions folder is passed over, and the project is found" + got(atSnapshot));

    fs::remove(song); // the project is gone; only its Versions folder is left
    Resolution r = resolveProject(album.string(), link, {takesOf(song).u8string()});
    check(r.state == LinkState::Missing && r.candidates.empty(),
          "a snapshot is never taken for the project, even with its folder searched directly" + got(r));
    std::error_code ec;
    const fs::path alias = music / "Shortcut";
    fs::create_directory_symlink(takesOf(song), alias, ec);
    if (!ec) {
        r = resolveProject(album.string(), link, {alias.u8string()});
        check(r.state == LinkState::Missing && r.candidates.empty(),
              "nor through a folder link into the Versions folder" + got(r));
    }
}

/// A search cut short by its entry limit never relinks on its own: another match may be in what it did not reach.
void testTruncatedSearch(const fs::path& dir) {
    const fs::path music = dir / "T";
    const fs::path album = music / "Album";
    fs::create_directories(album);
    const fs::path mix = music / "Mixes" / "song.wav";
    writeBytes(mix, 90 * 1024, 70);
    FileLink fileLink;
    check(linkFile(album.u8string(), mix.u8string(), fileLink), "link a mix");
    const fs::path project = music / "Mixes" / "Song.aes";
    makeProjectAt(project, Aestra::ProjectIdentity::generate(), {});
    ProjectLink projectLink;
    check(linkProject(album.u8string(), project.u8string(), projectLink), "link a project");

    // Both move into the album folder, searched first; the old folder, searched next, is too big to finish.
    move(mix, album / "found" / "song.wav");
    move(project, album / "found" / "Song.aes");
    fs::create_directories(music / "Mixes" / "junk");
    for (size_t i = 0; i <= kSearchEntries; ++i)
        std::ofstream(music / "Mixes" / "junk" / ("f" + std::to_string(i)));

    Resolution r = resolveFile(album.u8string(), fileLink);
    check(r.truncated && r.state == LinkState::Ambiguous && r.candidates.size() == 1,
          "a file proven in a search that did not finish is only offered" + got(r));
    r = resolveProject(album.u8string(), projectLink);
    check(r.truncated && r.state == LinkState::Ambiguous && r.candidates.size() == 1,
          "a project proven in a search that did not finish is only offered" + got(r));

    fs::remove_all(music / "Mixes" / "junk");
    r = resolveFile(album.u8string(), fileLink);
    check(!r.truncated && r.state == LinkState::Moved, "with the search finished, the file is relinked" + got(r));
    r = resolveProject(album.u8string(), projectLink);
    check(!r.truncated && r.state == LinkState::Moved, "with the search finished, the project is relinked" + got(r));
}

/// The proof budget counts every byte a search reads to prove a match, and a search that runs out of it relinks
/// nothing. A small budget reaches the limit without gigabytes of fixtures.
void testProofBudget(const fs::path& dir) {
    const fs::path music = dir / "B";
    const fs::path album = music / "Album";
    fs::create_directories(album);

    // A file between one and two fingerprint spans long: fingerprint() reads a span from each end, overlapping.
    const fs::path mix = music / "Mixes" / "song.wav";
    const uint64_t size = 100 * 1024;
    writeBytes(mix, static_cast<size_t>(size), 71);
    FileLink fileLink;
    check(linkFile(album.u8string(), mix.u8string(), fileLink), "link a mix");
    move(mix, album / "found" / "song.wav");
    const uint64_t fileNeed = 2 * kPrintBytes + size; // both fingerprint spans, then the whole-file hash
    Resolution r = resolveFile(album.u8string(), fileLink, {}, fileNeed);
    check(!r.truncated && r.state == LinkState::Moved, "with budget for the fingerprint and the hash, it relinks" + got(r));
    r = resolveFile(album.u8string(), fileLink, {}, fileNeed - 1);
    check(r.truncated && r.state != LinkState::Moved, "one byte short of the fingerprint and hash, nothing relinks" + got(r));

    // A project with no id is found only by its versions, read from its manifest: that read is counted too.
    const fs::path project = music / "Projects" / "Song.aes";
    makeProjectAt(project, "", {"take_1", "take_2"});
    ProjectLink projectLink;
    check(linkProject(album.u8string(), project.u8string(), projectLink) && !projectLink.versions.empty(),
          "link a project that has versions and no id");
    const fs::path moved = album / "found" / "Song.aes";
    moveProject(project, moved, true);
    // The link has no id to compare, so the project file itself is not read: only its manifest is.
    const uint64_t projectNeed = fs::file_size(takesOf(moved) / "manifest.json");
    r = resolveProject(album.u8string(), projectLink, {}, projectNeed);
    check(!r.truncated && r.state == LinkState::Ambiguous && r.unproven && r.candidates.size() == 1,
          "with budget for the project and its manifest, it is offered" + got(r));
    r = resolveProject(album.u8string(), projectLink, {}, projectNeed - 1);
    check(r.truncated && r.candidates.empty(), "one byte short of the manifest, nothing is offered" + got(r));

    // A project file too large for the id reader is not read, so it costs nothing, wherever the search meets it.
    const std::string id = Aestra::ProjectIdentity::generate();
    const fs::path genuine = music / "Big" / "Song.aes";
    makeProjectAt(genuine, id, {});
    ProjectLink idLink;
    check(linkProject(album.u8string(), genuine.u8string(), idLink), "link a project with an id");
    const fs::path movedGenuine = music / "Big" / "Moved" / "Song.aes";
    move(genuine, movedGenuine);
    {
        std::ofstream(music / "Big" / "A huge.aes", std::ios::binary) << "{}";
    }
    fs::resize_file(music / "Big" / "A huge.aes", Aestra::ProjectIdentity::kMaxReadBytes + 1); // sparse
    // Budget for exactly the two small project files the search reads: this one and the one moved in above.
    const uint64_t smallNeed = fs::file_size(movedGenuine) + fs::file_size(moved);
    r = resolveProject(album.u8string(), idLink, {(music / "Big").u8string()}, smallNeed);
    check(!r.truncated && r.state == LinkState::Moved && r.path == movedGenuine.u8string(),
          "a project file the id reader skips does not use up the budget" + got(r));
    fs::remove(music / "Big" / "A huge.aes");
}

void testRelinkIdentity(const fs::path& dir) {
    const fs::path album = dir / "R" / "Album";
    fs::create_directories(album);
    const std::string idA = Aestra::ProjectIdentity::generate();
    const std::string idB = Aestra::ProjectIdentity::generate();
    const fs::path a = dir / "R" / "A.aes";
    const fs::path b = dir / "R" / "B.aes";
    const fs::path old = dir / "R" / "Old.aes";
    makeProjectAt(a, idA, {"take_a_1", "take_a_2"});
    makeProjectAt(b, idB, {"take_b_1"});
    makeProjectAt(old, "", {});

    // Linking and relinking are one rule: the same project gives the same link either way.
    ProjectLink linked, relinked;
    linked.raw = Aestra::JSON::parse("{\"colour\": \"blue\"}");
    relinked.raw = linked.raw;
    check(linkProject(album.u8string(), a.u8string(), linked), "link A");
    check(linkProject(album.u8string(), b.u8string(), relinked) &&
              relinkProject(album.u8string(), relinked, a.u8string()),
          "link B, then relink it to A");
    check(linked.projectId == idA && relinked.projectId == idA && linked.versions == relinked.versions &&
              linked.abs == relinked.abs,
          "a relink to A carries exactly what a link to A does");
    check(relinked.raw.has("colour"), "a relink keeps the link's unknown fields");

    // A relink to another project takes that project's identity and nothing from before.
    ProjectLink toB = linked;
    check(relinkProject(album.u8string(), toB, b.u8string()), "relink A to B");
    check(toB.projectId == idB && toB.versions == std::vector<std::string>{"take_b_1"}, "B's identity, only B's");
    ProjectLink linkB;
    linkProject(album.u8string(), b.u8string(), linkB);
    check(toB.projectId == linkB.projectId && toB.versions == linkB.versions, "same as linking B fresh");

    // A relink to an older project with no id or versions keeps none of the last one's: it could not prove it.
    ProjectLink toOld = linked;
    check(relinkProject(album.u8string(), toOld, old.u8string()), "relink A to an older project");
    check(toOld.projectId.empty() && toOld.versions.empty(), "an unproven project inherits no identity");
    ProjectLink fresh = linked;
    check(linkProject(album.u8string(), old.u8string(), fresh) && fresh.projectId.empty() && fresh.versions.empty(),
          "linking does the same");

    // The same project, proven by its id, whose Versions folder stayed behind keeps the version ids it had.
    const fs::path moved = dir / "R" / "Moved" / "A.aes";
    makeProjectAt(moved, idA, {});
    ProjectLink same = linked, sameByLink = linked;
    check(relinkProject(album.u8string(), same, moved.u8string()), "relink A to A without its Versions folder");
    check(same.projectId == idA && same.versions == linked.versions, "A keeps its own version ids");
    check(linkProject(album.u8string(), moved.u8string(), sameByLink) && sameByLink.versions == linked.versions,
          "linking does the same");
    const Resolution r = resolveProject(album.u8string(), same);
    check(r.state == LinkState::Found && r.mixesMissing,
          "once relinked, its Versions folder is still reported missing" + got(r));

    // The same project whose Versions folder is there but holds only the main version: its manifest is the truth.
    const fs::path mainOnly = dir / "R" / "MainOnly" / "A.aes";
    makeProjectAt(mainOnly, idA, {});
    fs::create_directories(takesOf(mainOnly));
    std::ofstream(takesOf(mainOnly) / "manifest.json", std::ios::binary)
        << "{\"version\": 1, \"activeTakeId\": \"main\", \"takes\": [{\"id\": \"main\"}]}";
    ProjectLink toMainOnly = linked;
    check(relinkProject(album.u8string(), toMainOnly, mainOnly.u8string()) && toMainOnly.projectId == idA &&
              toMainOnly.versions.empty(),
          "a Versions folder with only the main version gives no version ids, not the old ones");
}

void testFileProof(const fs::path& dir) {
    check(sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 of abc");
    check(sha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA-256 of nothing");
    check(sha256Hex(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
          "SHA-256 of a million a's");

    const fs::path album = dir / "H" / "Album";
    fs::create_directories(album);
    const fs::path original = dir / "H" / "Bounces" / "Vocal take.wav";
    writeBytes(original, 400 * 1024, 40);
    FileLink link;
    check(linkFile(album.u8string(), original.u8string(), link), "link a bounce");
    std::string hash;
    check(fileHash(original.u8string(), hash) && link.hash == hash && hash.size() == 64, "the link holds its hash");

    // Same size, same first and last 64 KB, other middle: the fingerprint cannot tell them apart, the hash can.
    const fs::path pristine = dir / "H-pristine.wav"; // outside every folder searched
    fs::copy_file(original, pristine);
    auto lookalike = [&](const fs::path& p) {
        fs::create_directories(p.parent_path());
        fs::copy_file(pristine, p, fs::copy_options::overwrite_existing);
        std::fstream f(p, std::ios::binary | std::ios::in | std::ios::out);
        f.seekp(200 * 1024);
        f.put('X');
        f.put('Y');
    };
    const fs::path fake = dir / "H" / "Bounces" / "Old" / "Vocal take v2.wav";
    lookalike(fake);
    uint64_t s1 = 0, s2 = 0;
    std::string p1, p2;
    check(fingerprint(original.u8string(), s1, p1) && fingerprint(fake.u8string(), s2, p2) && p1 == p2 && s1 == s2,
          "the lookalike has the same fingerprint");

    fs::remove(original);
    Resolution r = resolveFile(album.u8string(), link);
    check(r.state == LinkState::Missing, "a lookalike with another middle is never taken for the file" + got(r));

    lookalike(dir / "H" / "Bounces" / "Old" / "Vocal take.wav");
    r = resolveFile(album.u8string(), link);
    check(r.state == LinkState::Ambiguous && r.nameOnly, "a same-named lookalike is only offered by name" + got(r));
    fs::remove(dir / "H" / "Bounces" / "Old" / "Vocal take.wav");

    // The real file and a lookalike: the hash picks the real one.
    writeBytes(dir / "H" / "Elsewhere" / "Vocal take (moved).wav", 400 * 1024, 40);
    r = resolveFile(album.u8string(), link, {(dir / "H" / "Elsewhere").u8string()});
    check(r.state == LinkState::Moved && fs::path(r.path).filename() == "Vocal take (moved).wav",
          "among a lookalike and the real file, only the real one is taken" + got(r));

    // A link with no hash (from before hashes) can only offer what its fingerprint finds, even one file.
    FileLink oldLink = link;
    oldLink.hash.clear();
    r = resolveFile(album.u8string(), oldLink, {(dir / "H" / "Elsewhere").u8string()});
    check(r.state == LinkState::Ambiguous && r.unproven && r.candidates.size() == 2,
          "fingerprint matches without a hash are only offered" + got(r));
}

void testUnreadableFolder(const fs::path& dir) {
#if defined(_WIN32)
    (void)dir;
    std::cout << "[SKIP] unreadable folder: needs POSIX permissions\n";
#else
    if (geteuid() == 0) {
        std::cout << "[SKIP] unreadable folder: running as root, which reads every folder\n";
        return;
    }
    const fs::path album = dir / "U" / "Album";
    fs::create_directories(album);
    const fs::path file = dir / "U" / "Mixes" / "song.wav";
    writeBytes(file, 90 * 1024, 50);
    FileLink link;
    check(linkFile(album.u8string(), file.u8string(), link), "link a mix");
    // The folder searched first cannot be read; the file moved into the one after it.
    const fs::path locked = dir / "U" / "Mixes" / "A locked";
    fs::create_directories(locked / "inside");
    move(file, dir / "U" / "Mixes" / "B" / "song.wav");
    fs::permissions(locked, fs::perms::none);
    const Resolution r = resolveFile(album.u8string(), link);
    fs::permissions(locked, fs::perms::owner_all);
    // The search goes on past it and finds the file, but another copy may be in the folder it could not read, so
    // the one it proved is only offered.
    check(r.state == LinkState::Ambiguous && r.candidates.size() == 1 &&
              fs::path(r.candidates.front()).parent_path().filename() == "B" && !r.unproven,
          "a folder it cannot read does not end the search, and the match is only offered" + got(r));
    check(r.unreadable.size() == 1 && fs::path(r.unreadable.front()).filename() == "A locked",
          "the folder it could not read is named");

    // The same for a project.
    const fs::path project = dir / "U" / "Mixes" / "Song.aes";
    makeProjectAt(project, Aestra::ProjectIdentity::generate(), {"take_1"});
    ProjectLink projectLink;
    check(linkProject(album.u8string(), project.u8string(), projectLink), "link a project");
    moveProject(project, dir / "U" / "Mixes" / "B" / "Song.aes", false);
    fs::permissions(locked, fs::perms::none);
    const Resolution p = resolveProject(album.u8string(), projectLink);
    fs::permissions(locked, fs::perms::owner_all);
    check(p.state == LinkState::Ambiguous && p.candidates.size() == 1 && !p.unreadable.empty(),
          "a project proven past a folder it cannot read is only offered" + got(p));
    check(p.mixesMissing && versionsMissing(projectLink, p.candidates.front()),
          "its Versions folder stayed behind, and the chosen candidate says so");
    check(!versionsMissing(projectLink, project.u8string()), "the old place still has the Versions folder");
#endif
}

void testNonAsciiLinks(const fs::path& root) {
    // A folder of its own: the search walks the parent of the file's folder, and the deep folders other parts leave
    // in the shared one would make it say it did not finish.
    const fs::path dir = root / "NonAscii";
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

/// Projects and files in folders named in Swahili, with accents, in Japanese and with spaces: found by id, by hash,
/// and with their version ids read, on every platform (a narrow path would mangle these on Windows).
void testUnicodeProjects(const fs::path& dir) {
    struct Case {
        const char* label;
        std::string folder;
        std::string project;
        std::string bounce;
    };
    // Spaces lead and repeat, never trail: Windows drops a trailing space from a folder name, so no producer has one.
    const std::vector<Case> cases = {
        {"Swahili", u8"Muziki wa Bibi", u8"Ngoma ya Mwisho – Safari ya Kanzu.aes", u8"Sauti ya Asubuhi.wav"},
        {"accented", u8"Évora São Tomé", u8"Canção Ñandú Œuvre.aes", u8"Mélodie café.wav"},
        {"Japanese", u8"夜の歌 アルバム", u8"夜の歌.aes", u8"ボーカル 最終.wav"},
        {"spaces", u8" My Album  (2026)", u8"Track 01   final mix.aes", u8"lead vocal  take 3.wav"},
    };
    for (const auto& c : cases) {
        const std::string label = c.label;
        const fs::path root = dir / "Unicode" / fs::u8path(c.folder);
        const fs::path album = root / fs::u8path(u8"Álbum");
        fs::create_directories(album);
        const fs::path project = root / "Projects" / fs::u8path(c.project);
        const std::string id = Aestra::ProjectIdentity::generate();
        makeProjectAt(project, id, {"take_1", "take_2"});

        check(Aestra::ProjectIdentity::read(project.u8string()) == id, label + ": the project's id reads");
        check(projectVersionIds(project.u8string()) == std::vector<std::string>{"take_1", "take_2"},
              label + ": its version ids read");
        ProjectLink link;
        check(linkProject(album.u8string(), project.u8string(), link) && link.projectId == id &&
                  link.versions.size() == 2 && link.name == c.project,
              label + ": link a project");
        Resolution r = resolveProject(album.u8string(), link);
        check(r.state == LinkState::Found, label + ": a project where it was is Found" + got(r));
        const fs::path movedProject = root / "Projects" / fs::u8path(u8"Viejo 古い") / fs::u8path(c.project);
        moveProject(project, movedProject, true);
        r = resolveProject(album.u8string(), link);
        check(r.state == LinkState::Moved && !r.mixesMissing && fs::u8path(r.path) == movedProject,
              label + ": a moved project is found by its id" + got(r));

        const fs::path bounce = root / "Bounces" / fs::u8path(c.bounce);
        writeBytes(bounce, 100 * 1024, 60);
        FileLink fileLink;
        check(linkFile(album.u8string(), bounce.u8string(), fileLink) && fileLink.name == c.bounce,
              label + ": link a bounce");
        const fs::path movedBounce = root / "Bounces" / fs::u8path(u8"Kale 旧") / fs::u8path(c.bounce);
        move(bounce, movedBounce);
        r = resolveFile(album.u8string(), fileLink);
        check(r.state == LinkState::Moved && fs::u8path(r.path) == movedBounce,
              label + ": a moved bounce is found by its hash" + got(r));
    }
}

/// An external drive or network share often reaches the album through another path to the same folder (a mount
/// point, a drive alias). A link made through one finds its files through the other.
void testAliasedFolder(const fs::path& dir) {
    const fs::path real = dir / "Drives" / fs::u8path(u8"Disco Externo 外付け");
    const fs::path album = real / "Album";
    fs::create_directories(album);
    const fs::path mount = dir / "Volumes" / fs::u8path(u8"External Drive");
    fs::create_directories(mount.parent_path());
    std::error_code ec;
    fs::create_directory_symlink(real, mount, ec);
    if (ec) {
        std::cout << "[SKIP] aliased folder: cannot make a folder link here (" << ec.message() << ")\n";
        return;
    }
    const fs::path project = mount / "Projects" / fs::u8path(u8"Kibao — 夜.aes");
    const std::string id = Aestra::ProjectIdentity::generate();
    makeProjectAt(project, id, {"take_9"});
    ProjectLink link;
    check(linkProject((mount / "Album").u8string(), project.u8string(), link), "link through the mount point");
    Resolution r = resolveProject(album.u8string(), link);
    check(r.state == LinkState::Found, "found from the drive's own path" + got(r));
    moveProject(real / "Projects" / fs::u8path(u8"Kibao — 夜.aes"),
                real / "Projects" / "Old" / fs::u8path(u8"Kibao — 夜.aes"), true);
    r = resolveProject((mount / "Album").u8string(), link);
    check(r.state == LinkState::Moved, "a moved project is found through the mount point" + got(r));

    // The search names what it found by the drive's own path, and the album is open through the mount point. The way
    // from one to the other must still be the short one, so both can move together. (macOS reaches its temporary folder
    // through such a link, which is how the nightly found this.)
    check(relinkProject((mount / "Album").u8string(), link, r.path), "relink it through the mount point");
    check(link.rel == u8"../Projects/Old/Kibao — 夜.aes", "the relative path leads from the album (" + link.rel + ")");
    const fs::path elsewhere = dir / "Drives" / "Backup";
    fs::rename(real, elsewhere, ec);
    check(!ec, "move the whole drive");
    r = resolveProject((elsewhere / "Album").u8string(), link);
    check(r.state == LinkState::Found, "album and project moved together are still linked" + got(r));
}

} // namespace

/// A file re-exported in place with only its middle changed, and a stored place spelled with `..` after a folder link.
void testStoredPlaces(const fs::path& root) {
    const fs::path dir = root / "R";
    const fs::path album = dir / "Album";
    fs::create_directories(album);

    // Same size and the same first and last 64 KB: only the hash tells the re-export from the file linked.
    const fs::path bounce = dir / "Bounces" / "Mix.wav";
    writeBytes(bounce, 400 * 1024, 41);
    FileLink link;
    check(linkFile(album.u8string(), bounce.u8string(), link), "link a bounce");
    Resolution r = resolveFile(album.u8string(), link);
    check(r.state == LinkState::Found && !r.changed && !r.unverified, "the bounce is where it was" + got(r));
    {
        std::fstream f(bounce, std::ios::binary | std::ios::in | std::ios::out);
        f.seekp(200 * 1024);
        f.put('X');
        f.put('Y');
    }
    r = resolveFile(album.u8string(), link);
    check(r.state == LinkState::Found && r.changed && fs::equivalent(r.path, bounce),
          "a re-export that changed only the middle is reported as changed" + got(r));
    // Too large to hash in what is left to read: it can only go by the fingerprint, and the result says so.
    r = resolveFile(album.u8string(), link, {}, 1024);
    check(r.state == LinkState::Found && !r.changed && r.unverified && fs::equivalent(r.path, bounce),
          "a file too large to hash is found on its fingerprint and marked unverified" + got(r));
    FileLink oldLink = link;
    oldLink.hash.clear();
    r = resolveFile(album.u8string(), oldLink);
    check(r.state == LinkState::Found && !r.changed, "a link without a hash can only go by the fingerprint" + got(r));

    // "Top/alias/../Mix.wav", where alias links to Other/Sub, is Other/Mix.wav on a POSIX disk, not Top/Mix.wav.
    // Windows collapses `..` by its spelling before it reaches the disk, so there the same path opens Top/Mix.wav.
    // Either way, the place stored is the file the system opens through that path.
    writeBytes(dir / "Top" / "Mix.wav", 70 * 1024, 43);
    writeBytes(dir / "Other" / "Mix.wav", 70 * 1024, 42);
    fs::create_directories(dir / "Other" / "Sub");
    std::error_code ec;
    fs::create_directory_symlink(dir / "Other" / "Sub", dir / "Top" / "alias", ec);
    if (ec) { // a link needs a permission Windows may not give
        std::cout << "[SKIP] stored places through a folder link: no folder links here\n";
        return;
    }
#ifdef _WIN32
    const fs::path reached = dir / "Top" / "Mix.wav", beside = dir / "Other" / "Mix.wav";
#else
    const fs::path reached = dir / "Other" / "Mix.wav", beside = dir / "Top" / "Mix.wav";
#endif
    const fs::path viaLink = dir / "Top" / "alias" / ".." / "Mix.wav";
    check(fs::equivalent(viaLink, reached, ec), "the system opens the `..` path where this test expects");
    FileLink linked;
    check(linkFile(album.u8string(), viaLink.u8string(), linked), "link a file through a folder link and ..");
    check(fs::equivalent(linked.abs, reached), "the place stored is the file that was read");
    r = resolveFile(album.u8string(), linked);
    check(r.state == LinkState::Found && !r.changed && fs::equivalent(r.path, reached),
          "and it resolves to that file, unchanged" + got(r));
    FileLink spelled = linked; // a link stored with the `..` spelling, however it got that way
    spelled.rel.clear();
    spelled.abs = viaLink.u8string();
    r = resolveFile(album.u8string(), spelled);
    check(r.state == LinkState::Found && !r.changed && fs::equivalent(r.path, reached),
          "a stored `..` after a folder link is followed as the system follows it" + got(r));

    // Once the folder link is gone, the stored `..` path names nothing on a POSIX disk: it is not Top/Mix.wav,
    // which only its spelling, read without the disk, would lead to. (On Windows the spelling is what it always meant.)
    fs::remove(dir / "Top" / "alias");
#ifndef _WIN32
    r = resolveFile(album.u8string(), spelled);
    check(!(r.state == LinkState::Found && fs::equivalent(r.path, dir / "Top" / "Mix.wav", ec)),
          "a stored `..` after a folder link that has gone does not find the file beside the link" + got(r));
#endif

    // The other file made a hard link to the one reached: the same file today, but two entries. The one stored is
    // the one the link was made through, so a later re-export over it is followed, not the old file left beside it.
    fs::create_directory_symlink(dir / "Other" / "Sub", dir / "Top" / "alias", ec);
    fs::remove(beside);
    fs::create_hard_link(reached, beside, ec);
    if (ec) {
        std::cout << "[SKIP] stored places through hard links: no hard links here\n";
        return;
    }
    FileLink hard;
    check(linkFile(album.u8string(), viaLink.u8string(), hard), "link a hard-linked file through a folder link and ..");
    const auto canon = [](const fs::path& p) { return fs::weakly_canonical(p).generic_u8string(); };
    check(canon(fs::u8path(hard.abs)) == canon(reached),
          "the place stored is the entry reached, not another hard link to the same file: " + hard.abs);
    const fs::path fresh = reached.parent_path() / "Mix.new";
    writeBytes(fresh, 70 * 1024, 44);
    fs::rename(fresh, reached);
    r = resolveFile(album.u8string(), hard);
    check(r.state == LinkState::Found && r.changed && canon(fs::u8path(r.path)) == canon(reached),
          "a re-export over the entry linked is followed, not the old file at its other hard link" + got(r));
}

/// What the project search takes as proof: only a whole project, outside any Versions folder however it is spelled,
/// and version ids only from a manifest the Versions screen can open.
void testProjectProof(const fs::path& root) {
    const fs::path dir = root / "Q";
    const fs::path album = dir / "Album";
    fs::create_directories(album);

    // A Versions folder spelled in capitals is still one.
    const std::string id = Aestra::ProjectIdentity::generate();
    const fs::path song = dir / "Projects" / "Song.aes";
    makeProjectAt(song, id, {});
    ProjectLink link;
    check(linkProject(album.u8string(), song.u8string(), link), "link a project");
    const fs::path upper = dir / "Projects" / "Song.TAKES" / "take_1.aes";
    fs::create_directories(upper.parent_path());
    fs::copy_file(song, upper);
    ProjectLink toSnapshot;
    check(!linkProject(album.u8string(), upper.u8string(), toSnapshot), "a snapshot in Song.TAKES cannot be linked");
    fs::remove(song);
    Resolution r = resolveProject(album.u8string(), link, {(dir / "Projects").u8string()});
    check(r.state == LinkState::Missing && r.candidates.empty(),
          "a snapshot in a Versions folder spelled in capitals is not the project" + got(r));
    fs::remove_all(upper.parent_path());
    const fs::path hidden = dir / "Projects" / ".history" / "Song.aes"; // an untitled document's history
    fs::create_directories(hidden.parent_path());
    makeProjectAt(hidden, id, {});
    check(!linkProject(album.u8string(), hidden.u8string(), toSnapshot), "a snapshot in .history cannot be linked");
    r = resolveProject(album.u8string(), link, {(dir / "Projects").u8string()});
    check(r.state == LinkState::Missing && r.candidates.empty(), "nor is it found as the project" + got(r));
    fs::remove_all(hidden.parent_path());

    // A link by another name to the moved project, met first in the album folder, does not hide the project.
    {
        const fs::path moved = dir / "Elsewhere" / "Song.aes";
        makeProjectAt(moved, id, {});
        std::error_code ec;
        fs::create_symlink(moved, album / "alias.bin", ec);
        if (!ec) {
            r = resolveProject(album.u8string(), link, {(dir / "Elsewhere").u8string()});
            check(r.state == LinkState::Moved && fs::path(r.path).filename() == "Song.aes",
                  "a link to the project by another name does not hide the project" + got(r));
            fs::remove(album / "alias.bin");
        }
        fs::remove(moved);
    }

    // A project cut off part way, with its id still in it, is a clue at most: the loader would refuse it.
    {
        const std::string whole = projectJson(id);
        fs::create_directories(dir / "Moved");
        std::ofstream out(dir / "Moved" / "Song.aes", std::ios::binary | std::ios::trunc);
        out << whole.substr(0, whole.size() - 1);
    }
    r = resolveProject(album.u8string(), link, {(dir / "Moved").u8string()});
    check(r.state == LinkState::Ambiguous && r.nameOnly && r.candidates.size() == 1,
          "a cut-off project with the id is only offered by its name" + got(r));
    fs::remove(dir / "Moved" / "Song.aes");

    // Version ids come only from a manifest TakeManager opens: version 1, at most 4 MB.
    const fs::path versioned = dir / "Versioned" / "Song.aes";
    makeProjectAt(versioned, id, {"take_1"});
    check(projectVersionIds(versioned.u8string()) == std::vector<std::string>{"take_1"}, "a version 1 manifest reads");
    const fs::path manifest = takesOf(versioned) / "manifest.json";
    auto rewrite = [&](const std::string& text) {
        std::ofstream out(manifest, std::ios::binary | std::ios::trunc);
        out << text;
    };
    rewrite("{\"version\": 2, \"takes\": [{\"id\": \"main\"}, {\"id\": \"take_1\"}]}");
    check(projectVersionIds(versioned.u8string()).empty(), "a manifest from a newer Aestra gives no version ids");
    rewrite("{\"version\": 1, \"takes\": [{\"id\": \"main\"}, {\"id\": \"take_1\"}]}" + std::string(5u << 20, ' '));
    check(projectVersionIds(versioned.u8string()).empty(), "a manifest over 4 MB gives no version ids");
    auto manyTakes = [](size_t count) {
        std::string text = "{\"version\": 1, \"takes\": [";
        for (size_t i = 0; i < count; ++i)
            text += (i ? ", " : "") + std::string("{\"id\": \"take_") + std::to_string(i) + "\"}";
        return text + "]}";
    };
    rewrite(manyTakes(256));
    check(projectVersionIds(versioned.u8string()).size() == 256, "a manifest of 256 versions reads");
    rewrite(manyTakes(257));
    check(projectVersionIds(versioned.u8string()).empty(),
          "a manifest of 257 versions, which Versions refuses, gives no version ids");
    rewrite("{\"version\": 1, \"takes\": [{\"id\": \"take 2\"}]}");
    check(projectVersionIds(versioned.u8string()) == std::vector<std::string>{"take_2"},
          "a version id reads as Versions spells it");

    // A search reads a manifest only as far as the size it counted. One that grew since, even past what Versions
    // opens, gives no ids and is reported as not looked at; one that was too large when counted is simply refused.
    const std::string small = "{\"version\": 1, \"takes\": [{\"id\": \"take_1\"}]}";
    rewrite(small);
    bool changed = false;
    check(projectVersionIds(versioned.u8string(), small.size(), changed) == std::vector<std::string>{"take_1"} &&
              !changed,
          "a manifest read at the size counted gives its ids");
    changed = false;
    check(projectVersionIds(versioned.u8string(), small.size() - 1, changed).empty() && changed,
          "a manifest that grew since it was counted is not looked at");
    rewrite(small + std::string(5u << 20, ' '));
    changed = false;
    check(projectVersionIds(versioned.u8string(), small.size(), changed).empty() && changed,
          "a manifest that grew past what Versions opens since it was counted is not looked at");
    changed = false;
    check(projectVersionIds(versioned.u8string(), 0, changed).empty() && changed,
          "an empty manifest that grew past what Versions opens since it was counted is not looked at");
    changed = false;
    check(projectVersionIds(versioned.u8string(), std::nullopt, changed).empty() && !changed,
          "a manifest too large when counted is refused, not reported");
    rewrite("");
    changed = false;
    check(projectVersionIds(versioned.u8string(), 0, changed).empty() && !changed,
          "an empty manifest read at the size counted gives no ids and is not reported");
}

/// A search root, or a possible match, that cannot be read: the match the search did prove is only offered.
void testUnreadableCandidates(const fs::path& root) {
#if defined(_WIN32)
    (void)root;
    std::cout << "[SKIP] unreadable candidates: needs POSIX permissions\n";
#else
    if (geteuid() == 0) {
        std::cout << "[SKIP] unreadable candidates: running as root, which reads every file\n";
        return;
    }
    const fs::path dir = root / "V";
    const fs::path album = dir / "Album";
    fs::create_directories(album);
    const fs::path bounce = dir / "Bounces" / "Mix.wav";
    writeBytes(bounce, 70 * 1024, 44);
    FileLink link;
    check(linkFile(album.u8string(), bounce.u8string(), link), "link a bounce");
    move(bounce, album / "Found" / "Mix.wav");

    // A folder the browser lists, below one that cannot be entered: its status cannot be read.
    const fs::path locked = dir / "Locked";
    fs::create_directories(locked / "Inner");
    fs::permissions(locked, fs::perms::none);
    Resolution r = resolveFile(album.u8string(), link, {(locked / "Inner").u8string()});
    fs::permissions(locked, fs::perms::owner_all);
    check(r.state == LinkState::Ambiguous && r.candidates.size() == 1,
          "a search root that cannot be checked leaves the match only offered" + got(r));
    bool named = false;
    for (const auto& u : r.unreadable)
        named = named || fs::path(u).filename() == "Inner";
    check(named, "and the root is named");

    // A same-size file that cannot be read may be a second copy.
    writeBytes(album / "Copy" / "Other.wav", 70 * 1024, 45);
    fs::permissions(album / "Copy" / "Other.wav", fs::perms::none);
    r = resolveFile(album.u8string(), link);
    fs::permissions(album / "Copy" / "Other.wav", fs::perms::owner_all);
    check(r.state == LinkState::Ambiguous && r.candidates.size() == 1 && r.unreadable.size() == 1,
          "a same-size file that cannot be read leaves the match only offered" + got(r));

    // Several at once, from the walk, the roots and the files: each is named once, in order, however they were met.
    writeBytes(album / "Copy" / "Another.wav", 70 * 1024, 46);
    fs::permissions(locked, fs::perms::none);
    fs::permissions(album / "Copy" / "Other.wav", fs::perms::none);
    fs::permissions(album / "Copy" / "Another.wav", fs::perms::none);
    r = resolveFile(album.u8string(), link, {(locked / "Inner").u8string(), (locked / "Inner").u8string()});
    fs::permissions(album / "Copy" / "Another.wav", fs::perms::owner_all);
    fs::permissions(album / "Copy" / "Other.wav", fs::perms::owner_all);
    fs::permissions(locked, fs::perms::owner_all);
    check(r.unreadable.size() >= 3 && std::is_sorted(r.unreadable.begin(), r.unreadable.end()) &&
              std::adjacent_find(r.unreadable.begin(), r.unreadable.end()) == r.unreadable.end(),
          "what could not be read is listed once each, sorted" + got(r));
    fs::remove(album / "Copy" / "Another.wav");

    // The same for a project.
    const std::string id = Aestra::ProjectIdentity::generate();
    const fs::path song = dir / "Projects" / "Song.aes";
    makeProjectAt(song, id, {});
    ProjectLink projectLink;
    check(linkProject(album.u8string(), song.u8string(), projectLink), "link a project");
    move(song, album / "Moved" / "Song.aes");
    makeProjectAt(album / "Other" / "Song copy.aes", Aestra::ProjectIdentity::generate(), {});
    fs::permissions(album / "Other" / "Song copy.aes", fs::perms::none);
    Resolution p = resolveProject(album.u8string(), projectLink);
    fs::permissions(album / "Other" / "Song copy.aes", fs::perms::owner_all);
    check(p.state == LinkState::Ambiguous && p.candidates.size() == 1 && !p.unreadable.empty(),
          "a project file that cannot be read leaves the match only offered" + got(p));
#endif
}

/// Each place a path or a proof could be taken from the wrong file.
void testPlacesAndProofs(const fs::path& root) {
    const fs::path dir = root / "P";
    const fs::path album = dir / "Album";
    fs::create_directories(album);

    // A proof reads no further than the size counted: a file larger than that gives no fingerprint and no hash.
    const fs::path mix = album / "Mix.wav";
    writeBytes(mix, 200 * 1024, 5);
    const uint64_t size = fs::file_size(mix);
    uint64_t s = 0;
    std::string print, hash;
    check(fingerprint(mix.u8string(), s, print, size) && fileHash(mix.u8string(), hash, size),
          "a file of the size counted is read");
    check(!fingerprint(mix.u8string(), s, print, size - 1), "one larger than counted gives no fingerprint");
    check(!fileHash(mix.u8string(), hash, size - 1), "nor a hash");

    // A link with a hash and no fingerprint is still told by its hash where it was.
    FileLink hashOnly;
    check(linkFile(album.u8string(), mix.u8string(), hashOnly), "link a mix");
    hashOnly.print.clear();
    Resolution r = resolveFile(album.u8string(), hashOnly);
    check(r.state == LinkState::Found && !r.changed && !r.unverified, "the same file is found as it is" + got(r));
    writeBytes(mix, 200 * 1024, 6);
    r = resolveFile(album.u8string(), hashOnly);
    check(r.state == LinkState::Found && r.changed, "another file there is found as changed" + got(r));
    r = resolveFile(album.u8string(), hashOnly, {}, 1);
    check(r.state == LinkState::Found && (r.changed || r.unverified),
          "or, with nothing left to read, unverified" + got(r));

    // A project the loader would refuse (a newer version that does not say this Aestra opens it) is not proven by the id inside it: it is only offered.
    const std::string id = Aestra::ProjectIdentity::generate();
    const fs::path song = dir / "Projects" / "Song.aes";
    makeProjectAt(song, id, {});
    ProjectLink link;
    check(linkProject(album.u8string(), song.u8string(), link) && link.projectId == id, "link a project");
    const fs::path movedSong = dir / "Projects" / "Moved" / "Song.aes";
    fs::create_directories(movedSong.parent_path());
    {
        std::ofstream out(movedSong, std::ios::binary | std::ios::trunc);
        out << "{\"version\": " << Aestra::ProjectVersion::kCurrent + 1 << ", \"lanes\": [], \"projectId\": \"" << id
            << "\"}";
    }
    fs::remove(song);
    r = resolveProject(album.u8string(), link);
    check(r.state != LinkState::Moved, "a project of a newer version is not taken as the one linked" + got(r));
    check(r.state == LinkState::Ambiguous && r.candidates.size() == 1, "it is offered by its name" + got(r));

    // Nor is one of a shape the loader refuses, though its version is one it opens: moved, or at its stored place.
    {
        std::ofstream out(movedSong, std::ios::binary | std::ios::trunc);
        out << "{\"version\": 2, \"lanes\": \"invalid\", \"projectId\": \"" << id << "\"}";
    }
    r = resolveProject(album.u8string(), link);
    check(r.state == LinkState::Ambiguous && r.candidates.size() == 1,
          "a moved project the loader refuses is only offered by its name" + got(r));
    fs::create_directories(song.parent_path());
    fs::copy_file(movedSong, song);
    fs::remove(movedSong);
    r = resolveProject(album.u8string(), link);
    check(r.state != LinkState::Found || r.changed || r.unproven,
          "a project the loader refuses at its stored place is not taken as the one linked" + got(r));
    fs::remove(song);
    fs::remove(movedSong);

    // "Foo.takes/../Song.aes" is Song.aes, beside the Versions folder, not in it.
    makeProjectAt(song, id, {"take_1"});
    fs::create_directories(dir / "Projects" / "Foo.takes");
    ProjectLink beside;
    check(linkProject(album.u8string(), (dir / "Projects" / "Foo.takes" / ".." / "Song.aes").u8string(), beside),
          "a project spelled through a Versions folder and `..` can be linked");

#ifndef _WIN32
    std::error_code ec;
    // An album opened through a folder link keeps a file inside it relative, so a copied album finds its own copy.
    const fs::path mount = dir / "Mount";
    fs::create_directory_symlink(album, mount, ec);
    if (ec) {
        std::cout << "[SKIP] places and proofs: cannot make a folder link here (" << ec.message() << ")\n";
        return;
    }
    FileLink inside;
    check(linkFile(mount.u8string(), mix.u8string(), inside) && inside.rel == "Mix.wav",
          "a file in an album opened through a link is kept relative (" + inside.rel + ")");

    // A link to the project wins nothing over the project itself: it is found beside its Versions folder.
    fs::create_symlink(song, album / "alias.aes", ec);
    check(!ec, "make a link to the project");
    ProjectLink stale = link;
    stale.rel = "nowhere/Song.aes";
    stale.abs = (dir / "nowhere" / "Song.aes").u8string();
    r = resolveProject(album.u8string(), stale, {(dir / "Projects").u8string()});
    check(r.state == LinkState::Moved && fs::path(r.path).filename() == "Song.aes" && !r.mixesMissing,
          "the project itself is found, not the link to it" + got(r));
    fs::remove(album / "alias.aes");

    // A stored place through a folder link and `..` keeps the entry it reaches: a link there is not swapped for the
    // file it points at, so a re-export over that entry is followed.
    const fs::path other = dir / "Other";
    fs::create_directories(other / "Sub");
    fs::create_directory_symlink(other / "Sub", dir / "Top", ec);
    check(!ec, "make a folder link");
    const fs::path target = dir / "Exports" / "Mix.wav";
    writeBytes(target, 1000, 9);
    fs::create_symlink(target, other / "Mix.wav", ec);
    check(!ec, "make a file link");
    FileLink through;
    check(linkFile(album.u8string(), (dir / "Top" / ".." / "Mix.wav").u8string(), through), "link through `..`");
    check(fs::path(through.abs) == (other / "Mix.wav").lexically_normal(),
          "the entry reached is kept, not the file it points at (" + through.abs + ")");

    // When the folder link becomes a file, the `..` path names nothing: it is not read as a neighbour that happens to
    // share its spelling.
    writeBytes(dir / "Mix.wav", 1000, 9);
    FileLink spelled;
    spelled.abs = (dir / "Top" / ".." / "Mix.wav").generic_u8string();
    spelled.name = "Mix.wav";
    fs::remove(dir / "Top");
    writeBytes(dir / "Top", 10, 1);
    r = resolveFile(album.u8string(), spelled);
    check(!(r.state == LinkState::Found && fs::equivalent(r.path, dir / "Mix.wav")),
          "a path through a folder that is a file now is not found next door" + got(r));
#endif
}

int main() {
    const Aestra::Tests::ScopedTempDirectory temp{"AlbumLinks"};
    // By its own path: paths are compared as text below, and macOS reaches this folder through a link. What a link does
    // is tested on purpose in testAliasedFolder.
    const fs::path root = fs::canonical(temp.path());
    const std::vector<std::pair<const char*, void (*)(const fs::path&)>> tests = {
        {"fingerprint", testFingerprint},
        {"file links", testFileLinks},
        {"extra roots and bounds", testExtraRootsAndBounds},
        {"project links", testProjectLinks},
        {"relink identity", testRelinkIdentity},
        {"snapshots are not projects", testSnapshotsAreNotProjects},
        {"truncated search", testTruncatedSearch},
        {"proof budget", testProofBudget},
        {"file proof", testFileProof},
        {"unreadable folder", testUnreadableFolder},
        {"non-ASCII links", testNonAsciiLinks},
        {"Unicode projects", testUnicodeProjects},
        {"aliased folder", testAliasedFolder},
        {"stored places", testStoredPlaces},
        {"project proof", testProjectProof},
        {"unreadable candidates", testUnreadableCandidates},
        {"places and proofs", testPlacesAndProofs},
    };
    // A filesystem error in one part is reported with its part's name, and the other parts still run.
    for (const auto& [name, test] : tests) {
        try {
            test(root);
        } catch (const std::exception& e) {
            check(false, std::string(name) + " threw: " + e.what());
        }
    }
    if (g_failures != 0) {
        std::cerr << g_failures << " album link check(s) failed\n";
        return 1;
    }
    std::cout << "[PASS] AlbumLinksTest\n";
    return 0;
}
