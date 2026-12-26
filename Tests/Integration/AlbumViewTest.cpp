// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// An album's page in Audition, below the screen: its rows, the changes made on it, and songs whose files moved.
#include "AlbumView.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace Aestra::Albums;
namespace fs = std::filesystem;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "PASS: " : "FAIL: ") << what << '\n';
    if (!ok) ++g_failures;
}
void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}
std::string project(const fs::path& p, char id) {
    write(p, "{\"version\": 2, \"lanes\": [], \"projectId\": \"" + std::string(32, id) + "\"}");
    return p.u8string();
}
/// Two seconds of silence at 8 kHz, mono, 16 bit.
void wav(const fs::path& p) {
    std::string s = "RIFF";
    const auto put = [&](uint32_t v, int bytes) { for (int i = 0; i < bytes; ++i) s.push_back(static_cast<char>((v >> (8 * i)) & 0xff)); };
    const uint32_t data = 32000;
    put(36 + data, 4); s += "WAVEfmt "; put(16, 4); put(1, 2); put(1, 2); put(8000, 4); put(16000, 4); put(2, 2); put(16, 2);
    s += "data"; put(data, 4); s.append(data, '\0');
    write(p, s);
}
std::string titles(const View& v) {
    std::string s;
    for (const auto& r : v.rows) s += (s.empty() ? "" : ",") + r.title;
    return s;
}
} // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / ("aestra-album-view-" + newId());
    const std::string index = (root / "data" / "albums.json").u8string(), folder = (root / "albums" / "Night Shift").u8string();
    const std::string one = project(root / "songs" / "One.aes", 'a'), two = project(root / "songs" / "Two.aes", 'b');
    const std::string memo = (root / "songs" / "memo.wav").u8string();
    wav(fs::u8path(memo));
    check(createFrom(index, folder, "Night Shift", "ep", "", {one, two, memo}).ok, "an album to look at");

    View v = readAlbum(folder);
    check(v.state == LoadState::Ok && v.name == "Night Shift" && titles(v) == "One,Two,memo", "its songs are listed in order");
    if (v.rows.size() != 3) return 1;
    check(v.rows[0].found && v.rows[0].song.project && v.rows[0].song.audio.empty(), "a project with no bounce is there, with nothing to play yet");
    check(!v.rows[2].song.project && v.rows[2].song.audio == memo && v.rows[2].files == 0, "a sound plays as it is, and is not listed as an attachment");
    check(v.rows[2].song.seconds > 1.9 && v.rows[2].song.seconds < 2.1, "a sound's length is read from its header");

    const std::string id = v.rows[0].id;
    check(moveSong(folder, id, 2).ok && titles(readAlbum(folder)) == "Two,memo,One", "a song moves to the end");
    check(moveSong(folder, id, 0).ok && titles(readAlbum(folder)) == "One,Two,memo", "and back to the top");
    check(moveSong(folder, id, 99).ok && titles(readAlbum(folder)) == "Two,memo,One", "past the end is the end");
    check(!moveSong(folder, "nobody", 0).ok, "a song that is not on the album is not moved");

    check(setStage(folder, id, " Done ").ok, "a stage is set");
    v = readAlbum(folder);
    check(v.done == 1 && v.rows[2].stage == "done" && stageName("done") == "Done", "Done typed by hand counts as done");
    check(setStage(folder, id, "Needs Wanjiru").ok && readAlbum(folder).rows[2].stage == "Needs Wanjiru" && stageName("Needs Wanjiru") == "Needs Wanjiru",
          "a stage of the producer's own is kept as typed");
    check(!setStage(folder, id, "  ").ok && readAlbum(folder).rows[2].stage == "Needs Wanjiru", "an empty one changes nothing");
    check(renameSong(folder, id, "Uno").ok && !renameSong(folder, id, " ").ok && readAlbum(folder).rows[2].title == "Uno", "a song is renamed, never to nothing");

    check(saveAlbumNotes(folder, "Keep it under 20 minutes.\n").ok && readAlbum(folder).notes == "Keep it under 20 minutes.\n", "album notes are kept");
    check(fs::exists(fs::u8path(folder) / "notes" / "Album.md"), "as a file anyone can open");
    write(root / "art.PNG", "picture");
    write(fs::u8path(folder) / "cover.png", "mine");
    check(setCover(folder, (root / "art.PNG").u8string()).ok && !readAlbum(folder).cover.empty(), "a cover is put on it");
    std::ifstream mine(fs::u8path(folder) / "cover.png");
    std::string kept;
    mine >> kept;
    check(kept == "mine", "and a picture already in the folder is left alone");

    // Project One moves: the row says so, the search proves it by its id, and the link follows.
    fs::create_directories(root / "songs" / "moved");
    fs::rename(fs::u8path(one), root / "songs" / "moved" / "Renamed.aes");
    v = readAlbum(folder);
    check(v.rows[2].linked && !v.rows[2].found && v.rows[1].found, "a project that moved is shown as moved, and only that one");
    const Resolution found = findSong(folder, id, {});
    check(found.state == LinkState::Moved, "it is found by its id, whatever it is called now");
    check(!relinkSong(folder, id, memo).ok, "a sound cannot take a project's place");
    check(relinkSong(folder, id, found.path).ok && readAlbum(folder).rows[2].found && readAlbum(folder).rows[2].title == "Uno", "and the song keeps its own name");

    check(removeSong(folder, id).ok && titles(readAlbum(folder)) == "Two,memo" && fs::exists(fs::u8path(found.path)), "a song taken off keeps its project");

    write(fs::u8path(albumFilePath(folder)), "{ broken");
    v = readAlbum(folder);
    check(v.state == LoadState::Damaged && v.readOnly && !v.error.empty(), "a damaged album says so");
    check(!setStage(folder, id, "done").ok && !saveAlbumNotes(folder, "x").ok, "and is not written to");

    std::error_code ec;
    fs::remove_all(root, ec);
    std::cout << (g_failures ? "AlbumViewTest FAILED\n" : "AlbumViewTest passed\n");
    return g_failures ? 1 : 0;
}
