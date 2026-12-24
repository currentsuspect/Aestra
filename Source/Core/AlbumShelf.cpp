// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AlbumShelf.h"

#include "AlbumLinks.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace Aestra {
namespace Albums {
namespace {

namespace fs = std::filesystem;

/// One spelling per place, so a folder reached two ways is the same folder.
std::string place(const std::string& utf8) {
    std::error_code ec;
    const fs::path p = fs::u8path(utf8), whole = fs::weakly_canonical(p, ec);
    std::string s = (ec ? p.lexically_normal() : whole).generic_u8string();
    while (s.size() > 1 && s.back() == '/') s.pop_back();
#if defined(_WIN32)
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
#endif
    return s;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool isProject(const std::string& file) { return lower(fs::u8path(file).extension().u8string()) == ".aes"; }

bool writeIndex(const std::string& indexFile, const std::vector<std::string>& folders) {
    JSON list = JSON::array();
    for (const auto& f : folders) list.push(JSON(f));
    JSON root = JSON::object();
    root.set("format", JSON(1.0));
    root.set("albums", list);
    std::error_code ec;
    fs::create_directories(fs::u8path(indexFile).parent_path(), ec);
    std::string tmp, error;
    if (!detail::writeNewTemp(indexFile, root.toString(2), newId, tmp, error)) return false;
    fs::rename(fs::u8path(tmp), fs::u8path(indexFile), ec);
    if (!ec) return true;
    std::error_code gone;
    fs::remove(fs::u8path(tmp), gone);
    return false;
}

/// Reads the index for a change. A damaged one is kept beside the new one, so the list can be put back by hand.
std::vector<std::string> indexForChange(const std::string& indexFile, bool& safe) {
    bool damaged = false;
    auto folders = readIndex(indexFile, &damaged);
    safe = true;
    if (damaged) {
        std::error_code ec;
        fs::rename(fs::u8path(indexFile), fs::u8path(indexFile + "." + newId() + ".damaged"), ec);
        safe = !ec;
    }
    return folders;
}

/// Where the song's own file is linked: its project, or the sound it was added as.
std::string songFile(const std::string& folder, const PathLink& link) {
    std::error_code ec;
    if (!link.rel.empty()) {
        const std::string here = inAlbum(folder, link.rel);
        if (fs::exists(fs::u8path(here), ec)) return here;
    }
    return link.abs;
}

/// Adds the file as a song. False when it cannot be read; the album is then unchanged.
bool addFile(const std::string& folder, const std::string& file, Album& album) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::u8path(file), ec)) return false;
    const std::string title = fs::u8path(file).stem().u8string();
    if (isProject(file)) {
        ProjectLink link;
        if (!linkProject(folder, file, link)) return false;
        addTrack(album, title).project = link;
        return true;
    }
    FileLink link;
    if (!linkFile(folder, file, link)) return false;
    addTrack(album, title).files.push_back(link);
    return true;
}

bool holds(const std::string& folder, const Album& album, const std::string& file) {
    const std::string wanted = place(file);
    return std::any_of(album.tracks.begin(), album.tracks.end(), [&](const Track& t) {
        if (!t.project.empty()) return place(songFile(folder, t.project)) == wanted;
        return !t.files.empty() && place(songFile(folder, t.files.front())) == wanted;
    });
}

} // namespace

std::vector<std::string> readIndex(const std::string& indexFile, bool* damaged) {
    if (damaged) *damaged = false;
    std::vector<std::string> out;
    std::error_code ec;
    if (!fs::exists(fs::u8path(indexFile), ec)) return out;
    std::ifstream in(fs::u8path(indexFile), std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    bool whole = false;
    const JSON root = JSON::parseStrict(text.str(), whole);
    if (!in || !whole || !root.isObject() || !root["albums"].isArray()) {
        if (damaged) *damaged = true;
        return out;
    }
    for (const auto& f : root["albums"].asArray())
        if (f.isString() && !f.asString().empty()) out.push_back(f.asString());
    return out;
}

bool addToIndex(const std::string& indexFile, const std::string& albumFolder) {
    bool safe = false;
    auto folders = indexForChange(indexFile, safe);
    if (!safe) return false;
    const std::string at = place(albumFolder);
    folders.erase(std::remove_if(folders.begin(), folders.end(), [&](const std::string& f) { return place(f) == at; }), folders.end());
    folders.insert(folders.begin(), albumFolder);
    return writeIndex(indexFile, folders);
}

bool removeFromIndex(const std::string& indexFile, const std::string& albumFolder) {
    bool safe = false;
    auto folders = indexForChange(indexFile, safe);
    if (!safe) return false;
    const std::string at = place(albumFolder);
    folders.erase(std::remove_if(folders.begin(), folders.end(), [&](const std::string& f) { return place(f) == at; }), folders.end());
    return writeIndex(indexFile, folders);
}

std::vector<Card> cards(const std::vector<std::string>& folders) {
    std::vector<Card> out;
    for (const auto& folder : folders) {
        const LoadResult read = load(albumFilePath(folder));
        Card c;
        c.folder = folder;
        c.state = read.state;
        c.error = read.error;
        c.name = read.album.name.empty() ? fs::u8path(folder).filename().u8string() : read.album.name;
        c.kind = read.album.kind;
        c.songs = read.album.tracks.size();
        c.done = static_cast<size_t>(std::count_if(read.album.tracks.begin(), read.album.tracks.end(), [](const Track& t) { return t.status == "done"; }));
        std::error_code ec;
        if (!read.album.cover.empty() && fs::is_regular_file(fs::u8path(inAlbum(folder, read.album.cover)), ec)) c.cover = inAlbum(folder, read.album.cover);
        out.push_back(std::move(c));
    }
    return out;
}

bool matches(Filter filter, const std::string& kind) {
    const std::string k = lower(kind);
    switch (filter) {
    case Filter::All: return true;
    case Filter::Albums: return k == "album";
    case Filter::EPs: return k == "ep";
    case Filter::Singles: return k == "single";
    case Filter::Tapes: return k == "mixtape" || k == "beat tape";
    }
    return true;
}

std::string kindName(const std::string& kind) {
    const std::string k = lower(kind);
    if (k == "album") return "Album";
    if (k == "ep") return "EP";
    if (k == "mixtape") return "Mixtape";
    if (k == "beat tape") return "Beat tape";
    if (k == "single") return "Single";
    return kind;
}

std::string newAlbumFolder(const std::string& albumsRoot, const std::string& name) {
    const fs::path root = fs::u8path(albumsRoot);
    const std::string base = safeFileName(name);
    std::error_code ec;
    for (int n = 1; n < 1000; ++n) {
        const fs::path folder = root / fs::u8path(n == 1 ? base : base + " " + std::to_string(n));
        if (!fs::exists(folder, ec)) return folder.u8string();
    }
    return (root / fs::u8path(base + " " + newId())).u8string();
}

Outcome createFrom(const std::string& indexFile, const std::string& folder, const std::string& name,
                   const std::string& kind, const std::string& coverFile, const std::vector<std::string>& picks) {
    Outcome out;
    out.folder = folder;
    Album album = makeAlbum(name, kind);
    for (const auto& file : picks) {
        if (holds(folder, album, file)) continue;
        if (!addFile(folder, file, album)) out.skipped.push_back(fs::u8path(file).filename().u8string());
    }
    const SaveResult made = createAlbum(folder, album);
    if (!made.ok) {
        out.error = made.error;
        return out;
    }
    out.ok = true;
    if (!coverFile.empty()) {
        // After the album exists, so a cover never lands in a folder that turned out to be another album's.
        const std::string cover = "cover" + lower(fs::u8path(coverFile).extension().u8string());
        std::error_code ec;
        fs::copy_file(fs::u8path(coverFile), fs::u8path(inAlbum(folder, cover)), fs::copy_options::overwrite_existing, ec);
        album.cover = cover;
        if (ec || !save(albumFilePath(folder), album).ok) out.skipped.push_back(fs::u8path(coverFile).filename().u8string());
    }
    if (!addToIndex(indexFile, folder)) out.error = "The album was made, but the list of albums could not be saved.";
    return out;
}

Outcome addSong(const std::string& folder, const std::string& file) {
    Outcome out;
    out.folder = folder;
    const std::string albumFile = albumFilePath(folder);
    LoadResult read = load(albumFile);
    if (read.state != LoadState::Ok || read.album.readOnly) {
        out.error = read.error.empty() ? "This album cannot be changed." : read.error;
        return out;
    }
    if (holds(folder, read.album, file)) {
        out.error = "Already on " + read.album.name;
        return out;
    }
    if (!addFile(folder, file, read.album)) {
        out.error = fs::u8path(file).filename().u8string() + " could not be read.";
        return out;
    }
    const SaveResult saved = save(albumFile, read.album);
    out.ok = saved.ok;
    out.error = saved.error;
    return out;
}

std::vector<KnownProject> looseSongs(const std::vector<KnownProject>& known, const std::vector<std::string>& albumFolders) {
    std::set<std::string> taken;
    for (const auto& folder : albumFolders)
        for (const auto& t : load(albumFilePath(folder)).album.tracks)
            if (!t.project.empty()) taken.insert(place(songFile(folder, t.project)));
    std::vector<KnownProject> out;
    for (const auto& p : known)
        if (taken.insert(place(p.path)).second) out.push_back(p);
    std::stable_sort(out.begin(), out.end(), [](const KnownProject& a, const KnownProject& b) { return a.modifiedMs > b.modifiedMs; });
    return out;
}

} // namespace Albums
} // namespace Aestra
