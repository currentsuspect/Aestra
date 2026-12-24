// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AlbumView.h"

#include "AuditionLibrary.h"
#include "IO/MetadataParser.h"
#include "TakeManager.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>

namespace Aestra {
namespace Albums {
namespace {

namespace fs = std::filesystem;

bool isProject(const std::string& file) {
    std::string ext = fs::u8path(file).extension().u8string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".aes";
}

bool isFile(const std::string& file) {
    std::error_code ec;
    return !file.empty() && fs::is_regular_file(fs::u8path(file), ec);
}

std::string readText(const std::string& file) {
    std::ifstream in(fs::u8path(file), std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

bool hasText(const std::string& folder, const std::string& rel) {
    std::error_code ec;
    return !rel.empty() && fs::file_size(fs::u8path(inAlbum(folder, rel)), ec) > 0 && !ec;
}

/// Where the link's file is now, looking only where it was last seen; empty when it is at neither place.
std::string where(const std::string& folder, const PathLink& link) {
    if (!link.rel.empty() && isFile(inAlbum(folder, link.rel))) return inAlbum(folder, link.rel);
    return isFile(link.abs) ? link.abs : std::string();
}

Outcome change(const std::string& folder, const std::function<bool(Album&, std::string&)>& edit) {
    Outcome out;
    out.folder = folder;
    const std::string file = albumFilePath(folder);
    LoadResult read = load(file);
    if (read.state != LoadState::Ok || read.album.readOnly) {
        out.error = read.error.empty() ? "This album cannot be changed." : read.error;
        return out;
    }
    if (!edit(read.album, out.error)) return out;
    const SaveResult saved = save(file, read.album);
    out.ok = saved.ok;
    out.error = saved.error;
    return out;
}

Outcome changeSong(const std::string& folder, const std::string& id, const std::function<bool(Album&, size_t, std::string&)>& edit) {
    return change(folder, [&](Album& album, std::string& error) {
        for (size_t i = 0; i < album.tracks.size(); ++i)
            if (album.tracks[i].id == id) return edit(album, i, error);
        error = "That song is no longer on this album.";
        return false;
    });
}

std::string trimmed(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

} // namespace

Song describe(const std::string& file, uint64_t modifiedMs, const std::string& pinned) {
    Song s;
    s.file = file;
    s.modifiedMs = modifiedMs;
    s.project = isProject(file);
    s.name = fs::u8path(file).stem().u8string();
    if (!s.project) {
        s.audio = file;
        s.seconds = Audio::MetadataParser::parse(file).durationSeconds;
        return s;
    }
    const auto mixes = AuditionLibrary::versionItems(s.name, file, TakeManager::loadManifest(file), 0);
    for (const auto& mix : mixes) { // newest first
        if (!pinned.empty() && mix.id != "v:" + pinned) continue;
        s.badge = mix.badge;
        s.audio = mix.path;
        s.seconds = mix.seconds;
        break;
    }
    return s;
}

View readAlbum(const std::string& folder) {
    View v;
    v.folder = folder;
    const LoadResult read = load(albumFilePath(folder));
    const Album& album = read.album;
    v.state = read.state;
    v.error = read.error;
    v.name = album.name.empty() ? fs::u8path(folder).filename().u8string() : album.name;
    v.kind = album.kind;
    v.readOnly = album.readOnly || read.state != LoadState::Ok;
    if (!album.cover.empty() && isFile(inAlbum(folder, album.cover))) v.cover = inAlbum(folder, album.cover);
    if (!album.notes.empty()) v.notes = readText(inAlbum(folder, album.notes));
    for (const auto& t : album.tracks) {
        Row r;
        r.id = t.id;
        r.title = t.title;
        r.stage = t.status;
        r.lyrics = hasText(folder, t.lyrics);
        r.notes = hasText(folder, t.notes);
        const bool project = !t.project.empty();
        r.linked = project || !t.files.empty();
        r.files = project ? t.files.size() : t.files.empty() ? 0 : t.files.size() - 1; // a sound added as a song is the song
        const std::string at = project ? where(folder, t.project) : t.files.empty() ? std::string() : where(folder, t.files.front());
        r.found = !at.empty();
        if (r.found) r.song = describe(at, 0, t.mix.mode == "pinned" ? t.mix.version : std::string());
        v.seconds += r.song.seconds;
        if (t.status == "done") ++v.done;
        v.rows.push_back(std::move(r));
    }
    return v;
}

std::string stageName(const std::string& stage) {
    const auto& known = statuses();
    if (std::find(known.begin(), known.end(), stage) == known.end()) return stage;
    std::string s = stage;
    s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

Outcome moveSong(const std::string& folder, const std::string& id, size_t to) {
    return changeSong(folder, id, [&](Album& album, size_t from, std::string&) {
        const Track t = album.tracks[from];
        album.tracks.erase(album.tracks.begin() + static_cast<std::ptrdiff_t>(from));
        album.tracks.insert(album.tracks.begin() + static_cast<std::ptrdiff_t>(std::min(to, album.tracks.size())), t);
        return true;
    });
}

Outcome setStage(const std::string& folder, const std::string& id, const std::string& stage) {
    std::string name = trimmed(stage), plain = name;
    for (char& c : plain) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const auto& known = statuses();
    if (std::find(known.begin(), known.end(), plain) != known.end()) name = plain; // "Done" typed by hand is done
    return changeSong(folder, id, [&](Album& album, size_t i, std::string& error) {
        if (name.empty()) error = "A stage needs a name.";
        else album.tracks[i].status = name;
        return !name.empty();
    });
}

Outcome renameSong(const std::string& folder, const std::string& id, const std::string& title) {
    const std::string name = trimmed(title);
    return changeSong(folder, id, [&](Album& album, size_t i, std::string& error) {
        if (name.empty()) error = "A song needs a name.";
        else album.tracks[i].title = name;
        return !name.empty();
    });
}

Outcome removeSong(const std::string& folder, const std::string& id) {
    return changeSong(folder, id, [](Album& album, size_t i, std::string&) {
        album.tracks.erase(album.tracks.begin() + static_cast<std::ptrdiff_t>(i));
        return true;
    });
}

Outcome setCover(const std::string& folder, const std::string& picture) {
    return change(folder, [&](Album& album, std::string& error) {
        std::string ext = fs::u8path(picture).extension().u8string();
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        // A name of its own each time: the old picture may be one the producer put in the folder themselves.
        const std::string name = "cover-" + newId() + ext;
        std::error_code ec;
        fs::copy_file(fs::u8path(picture), fs::u8path(inAlbum(folder, name)), ec);
        if (ec) error = "The picture could not be copied into the album.";
        else album.cover = name;
        return !ec;
    });
}

Outcome saveAlbumNotes(const std::string& folder, const std::string& text) {
    Outcome out;
    out.folder = folder;
    const LoadResult read = load(albumFilePath(folder));
    if (read.state != LoadState::Ok || read.album.readOnly || read.album.notes.empty()) {
        out.error = read.error.empty() ? "This album cannot be changed." : read.error;
        return out;
    }
    const std::string file = inAlbum(folder, read.album.notes);
    std::error_code ec;
    fs::create_directories(fs::u8path(file).parent_path(), ec);
    std::string tmp;
    if (!detail::writeNewTemp(file, text, newId, tmp, out.error)) return out;
    fs::rename(fs::u8path(tmp), fs::u8path(file), ec);
    out.ok = !ec;
    if (ec) {
        out.error = "The notes could not be saved.";
        std::error_code gone;
        fs::remove(fs::u8path(tmp), gone);
    }
    return out;
}

Resolution findSong(const std::string& folder, const std::string& id, const std::vector<std::string>& extraRoots) {
    const LoadResult read = load(albumFilePath(folder));
    for (const auto& t : read.album.tracks) {
        if (t.id != id) continue;
        if (!t.project.empty()) return resolveProject(folder, t.project, extraRoots);
        if (!t.files.empty()) return resolveFile(folder, t.files.front(), extraRoots);
    }
    return {};
}

Outcome relinkSong(const std::string& folder, const std::string& id, const std::string& file) {
    return changeSong(folder, id, [&](Album& album, size_t i, std::string& error) {
        Track& t = album.tracks[i];
        const bool wantsProject = !t.project.empty();
        const bool ok = isProject(file) == wantsProject &&
                        (wantsProject ? relinkProject(folder, t.project, file) : !t.files.empty() && relinkFile(folder, t.files.front(), file));
        if (!ok) error = fs::u8path(file).filename().u8string() + (wantsProject ? " is not a project Aestra can read." : " could not be read.");
        return ok;
    });
}

} // namespace Albums
} // namespace Aestra
