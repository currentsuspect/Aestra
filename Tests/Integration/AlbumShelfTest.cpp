// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The Albums page in Audition, below the screen: the list of albums, making one, and putting songs on it.
#include "AlbumLinks.h"
#include "AlbumShelf.h"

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
std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}
std::string project(const fs::path& p, char id) {
    write(p, "{\"version\": 2, \"lanes\": [], \"projectId\": \"" + std::string(32, id) + "\"}");
    return p.u8string();
}
} // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / ("aestra-album-shelf-" + newId());
    const std::string index = (root / "data" / "albums.json").u8string(), albums = (root / fs::u8path("Música")).u8string();
    const std::string night = project(root / "songs" / "Night Shift.aes", 'a');
    const std::string bus = project(root / "songs" / fs::u8path("Café 夜.aes"), 'b');
    const std::string loose = project(root / "songs" / "Loose.aes", 'c');
    const std::string memo = (root / "songs" / "memo.wav").u8string(), art = (root / "art" / "Front.PNG").u8string();
    write(fs::u8path(memo), "not really audio");
    write(fs::u8path(art), "picture");

    check(readIndex(index).empty(), "no list yet: no albums, and no error");

    const std::string folder = newAlbumFolder(albums, "Night: Shift?");
    const Outcome made = createFrom(index, folder, "Night: Shift?", "ep", art, {bus, night, memo, bus, (root / "gone.aes").u8string()});
    check(made.ok && made.error.empty(), "an album is made from the page");
    check(made.skipped == std::vector<std::string>{"gone.aes"}, "a file that is not there is named, and the rest go on");
    const LoadResult album = load(albumFilePath(folder));
    check(album.state == LoadState::Ok && album.album.tracks.size() == 3, "a file picked twice is one song");
    check(album.album.tracks.size() == 3 && album.album.tracks[0].title == u8"Café 夜" && album.album.tracks[1].title == "Night Shift" &&
              album.album.tracks[2].title == "memo", "songs are in the order they were picked");
    check(album.album.tracks.size() == 3 && album.album.tracks[1].project.projectId == std::string(32, 'a') &&
              album.album.tracks[2].project.empty() && album.album.tracks[2].files.size() == 1, "a project is linked as one, a sound as a file");
    check(read(fs::u8path(night)).find("projectId") != std::string::npos && fs::exists(fs::u8path(memo)), "nothing picked was moved");
    check(read(fs::u8path(folder) / "cover.png") == "picture", "the cover is copied into the album");
    check(newAlbumFolder(albums, "Night: Shift?") != folder, "a second album of the same name gets its own folder");
    const Outcome clash = createFrom(index, folder, "Other", "album", "", {});
    check(!clash.ok && load(albumFilePath(folder)).album.name == "Night: Shift?", "an album is never written over by a new one");

    const std::string single = newAlbumFolder(albums, "Kesho");
    check(createFrom(index, single, "Kesho", "single", "", {}).ok, "a name is enough to make an album");
    check(readIndex(index) == std::vector<std::string>({single, folder}), "the newest album is first");
    check(addToIndex(index, folder + "/") && readIndex(index).size() == 2, "the same folder is listed once, however it is written");

    check(addSong(single, night).ok, "a song can be on two albums");
    const Outcome again = addSong(single, night);
    check(!again.ok && again.error == "Already on Kesho" && load(albumFilePath(single)).album.tracks.size() == 1, "but only once on each");
    check(!addSong(single, (root / "gone.wav").u8string()).ok, "a file that cannot be read is refused");

    auto done = load(albumFilePath(folder)).album;
    if (!done.tracks.empty()) done.tracks[0].status = "done";
    save(albumFilePath(folder), done);
    const std::string unplugged = (root / "unplugged" / "Old Tape").u8string();
    addToIndex(index, unplugged);
    const auto shown = cards(readIndex(index));
    check(shown.size() == 3 && shown[0].state == LoadState::Missing && shown[0].name == "Old Tape", "an album whose drive is gone stays listed, as missing");
    check(shown.size() == 3 && shown[1].name == "Night: Shift?" && shown[1].songs == 3 && shown[1].done == 1 && !shown[1].cover.empty(), "a card counts its songs and what is done");
    check(removeFromIndex(index, single) && readIndex(index).size() == 2 && fs::exists(fs::u8path(albumFilePath(single))), "taking an album off the list leaves its folder alone");
    addToIndex(index, single);

    const std::vector<KnownProject> known{{night, "Night Shift", 5}, {loose, "Loose", 1}, {bus, "Cafe", 9}, {loose, "Loose", 1}, {(root / "New.aes").u8string(), "New", 7}};
    const auto left = looseSongs(known, readIndex(index));
    check(left.size() == 2 && left[0].name == "New" && left[1].name == "Loose", "songs on no album, newest first, each once");
    const fs::path moved = root / "Elsewhere";
    fs::rename(fs::u8path(folder), moved);
    check(looseSongs(known, {moved.u8string()}).size() == 2, "a moved album folder still knows its songs");

    check(matches(Filter::Tapes, "beat tape") && matches(Filter::Tapes, "Mixtape") && !matches(Filter::Albums, "ep") && matches(Filter::All, "Soundtrack"), "the switch above the covers");
    check(kindName("beat tape") == "Beat tape" && kindName("Soundtrack") == "Soundtrack", "a kind of the producer's own is shown as typed");

    write(fs::u8path(index), "{ half a li");
    bool damaged = false;
    check(readIndex(index, &damaged).empty() && damaged, "a damaged list says so");
    check(addToIndex(index, single) && readIndex(index).size() == 1, "and can be started again");
    bool kept = false;
    for (const auto& f : fs::directory_iterator(root / "data")) kept = kept || read(f.path()) == "{ half a li";
    check(kept, "with the damaged one kept beside it");

    std::error_code ec;
    fs::remove_all(root, ec);
    std::cout << (g_failures ? "FAILED\n" : "ALL PASSED\n");
    return g_failures ? 1 : 0;
}
