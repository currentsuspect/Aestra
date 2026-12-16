// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AlbumModel.h"

#include "AestraFile.h"

#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <sstream>

namespace Aestra {
namespace Albums {

namespace fs = std::filesystem;

namespace {

/// An album file is a list of songs and links; anything this large is not one.
constexpr uintmax_t kMaxAlbumBytes = 16ull * 1024 * 1024;

/// Paths in this module are UTF-8 strings. On Windows a narrow std::string path is read in the ANSI code page, so a
/// folder named "Café 夜" would not open; u8path keeps it exact on every system.
fs::path pathOf(const std::string& utf8) {
    return fs::u8path(utf8);
}

/// A deep copy. JSON copies share their object and array storage, and the raw fields must not be edited in place.
JSON cloneOf(const JSON& value) {
    return JSON::parse(value.toString());
}

JSON baseObject(const JSON& raw) {
    return raw.isObject() ? cloneOf(raw) : JSON::object();
}

bool readFile(const fs::path& path, std::string& out, std::string& error) {
    std::error_code ec;
    const uintmax_t size = fs::file_size(path, ec);
    if (ec) {
        error = "The album file could not be read.";
        return false;
    }
    if (size > kMaxAlbumBytes) {
        error = "The album file is too large to be an album.";
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "The album file could not be opened.";
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

/// Flushes a written file to the disk, so the rename that follows never publishes a file the disk has not got.
bool syncFile(const fs::path& path) {
#ifdef _WIN32
    HANDLE h =
        CreateFileW(path.wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    const bool ok = FlushFileBuffers(h) != 0;
    CloseHandle(h);
    return ok;
#else
    return fsyncPath(path.string());
#endif
}

/// Temp file, flush, rename over the target: a crash at any point leaves either the old file or the new one, whole.
/// ProjectSerializer::writeAtomically does the same for projects but takes a narrow path (see pathOf).
bool writeAtomically(const fs::path& target, const std::string& contents, std::string& error) {
    std::error_code ec;
    if (target.has_parent_path())
        fs::create_directories(target.parent_path(), ec);
    fs::path tmp = target;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            error = "The album could not be written: the folder may be read-only.";
            return false;
        }
        out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        out.flush();
        if (!out) {
            error = "The album could not be written: the disk may be full.";
            out.close();
            fs::remove(tmp, ec);
            return false;
        }
    }
    if (!syncFile(tmp)) {
        error = "The album could not be written to the disk.";
        fs::remove(tmp, ec);
        return false;
    }
#ifdef _WIN32
    if (!MoveFileExW(tmp.wstring().c_str(), target.wstring().c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        error = "The album could not replace its old file (Windows error " + std::to_string(GetLastError()) + ").";
        fs::remove(tmp, ec);
        return false;
    }
#else
    fs::rename(tmp, target, ec);
    if (ec) {
        error = "The album could not replace its old file: " + ec.message();
        fs::remove(tmp, ec);
        return false;
    }
    fsyncParentDirectory(target.string()); // best effort: the rename itself already happened
#endif
    return true;
}

// --- reading -------------------------------------------------------------------------------------------------------

/// Reads fields of one object, recording the first field of the wrong type.
struct Reader {
    const JSON& obj;
    std::string where;
    std::string& error;

    bool str(const char* key, std::string& out) const {
        if (!obj.has(key))
            return true;
        const JSON& v = obj[key];
        if (!v.isString()) {
            fail(key, "text");
            return false;
        }
        out = v.asString();
        return true;
    }
    bool requiredStr(const char* key, std::string& out) const {
        if (!obj.has(key)) {
            error = where + " has no " + key + ".";
            return false;
        }
        return str(key, out);
    }
    bool num(const char* key, uint64_t& out) const {
        if (!obj.has(key))
            return true;
        const JSON& v = obj[key];
        if (!v.isNumber() || !std::isfinite(v.asNumber()) || v.asNumber() < 0.0) {
            fail(key, "a number");
            return false;
        }
        out = v.asUint64();
        return true;
    }
    bool list(const char* key, std::vector<JSON>& out) const {
        if (!obj.has(key))
            return true;
        JSON v = obj[key];
        if (!v.isArray()) {
            fail(key, "a list");
            return false;
        }
        out = v.asArray();
        return true;
    }
    bool object(const char* key, JSON& out) const {
        if (!obj.has(key))
            return true;
        const JSON& v = obj[key];
        if (!v.isObject()) {
            fail(key, "a group of fields");
            return false;
        }
        out = v;
        return true;
    }
    void fail(const char* key, const char* what) const {
        if (error.empty())
            error = where + ": " + key + " should be " + what + ".";
    }
};

bool readPathLink(const Reader& r, PathLink& link) {
    return r.str("rel", link.rel) && r.str("abs", link.abs) && r.str("name", link.name);
}

bool readFileLink(const JSON& obj, const std::string& where, FileLink& link, std::string& error) {
    if (!obj.isObject()) {
        error = where + " should be a group of fields.";
        return false;
    }
    Reader r{obj, where, error};
    link.raw = obj;
    return readPathLink(r, link) && r.num("size", link.size) && r.str("print", link.print) && r.str("hash", link.hash);
}

bool readFileList(const Reader& r, std::vector<FileLink>& files, const std::string& where) {
    std::vector<JSON> items;
    if (!r.list("files", items))
        return false;
    for (size_t i = 0; i < items.size(); ++i) {
        FileLink link;
        if (!readFileLink(items[i], where + ", file " + std::to_string(i + 1), link, r.error))
            return false;
        files.push_back(link);
    }
    return true;
}

bool readTrack(const JSON& obj, size_t index, Track& track, std::string& error) {
    const std::string where = "Song " + std::to_string(index + 1);
    if (!obj.isObject()) {
        error = where + " should be a group of fields.";
        return false;
    }
    Reader r{obj, where, error};
    track.raw = obj;
    if (!r.requiredStr("id", track.id) || !r.str("title", track.title) || !r.str("status", track.status) ||
        !r.str("lyrics", track.lyrics) || !r.str("notes", track.notes))
        return false;
    if (track.id.empty()) {
        error = where + " has an empty id.";
        return false;
    }

    JSON project;
    if (!r.object("project", project))
        return false;
    if (project.isObject()) {
        Reader pr{project, where + ", project", error};
        track.project.raw = project;
        std::vector<JSON> versions;
        if (!readPathLink(pr, track.project) || !pr.str("projectId", track.project.projectId) ||
            !pr.list("versions", versions))
            return false;
        for (auto& v : versions) {
            if (!v.isString()) {
                error = where + ", project: versions should be text.";
                return false;
            }
            track.project.versions.push_back(v.asString());
        }
    }

    JSON mix;
    if (!r.object("mix", mix))
        return false;
    if (mix.isObject()) {
        Reader mr{mix, where + ", mix", error};
        track.mix.raw = mix;
        if (!mr.str("mode", track.mix.mode) || !mr.str("version", track.mix.version))
            return false;
    }
    return readFileList(r, track.files, where);
}

// --- writing -------------------------------------------------------------------------------------------------------

void writePathLink(JSON& obj, const PathLink& link) {
    obj.set("rel", JSON(link.rel));
    obj.set("abs", JSON(link.abs));
    obj.set("name", JSON(link.name));
}

JSON fileLinkJson(const FileLink& link) {
    JSON obj = baseObject(link.raw);
    writePathLink(obj, link);
    obj.set("size", JSON(static_cast<double>(link.size)));
    obj.set("print", JSON(link.print));
    obj.set("hash", JSON(link.hash));
    return obj;
}

JSON fileListJson(const std::vector<FileLink>& files) {
    JSON list = JSON::array();
    for (const auto& f : files)
        list.push(fileLinkJson(f));
    return list;
}

JSON trackJson(const Track& t) {
    JSON obj = baseObject(t.raw);
    obj.set("id", JSON(t.id));
    obj.set("title", JSON(t.title));
    obj.set("status", JSON(t.status));
    obj.set("lyrics", JSON(t.lyrics));
    obj.set("notes", JSON(t.notes));

    JSON project = baseObject(t.project.raw);
    writePathLink(project, t.project);
    project.set("projectId", JSON(t.project.projectId));
    JSON versions = JSON::array();
    for (const auto& v : t.project.versions)
        versions.push(JSON(v));
    project.set("versions", versions);
    obj.set("project", project);

    JSON mix = baseObject(t.mix.raw);
    mix.set("mode", JSON(t.mix.mode));
    mix.set("version", JSON(t.mix.version));
    obj.set("mix", mix);

    obj.set("files", fileListJson(t.files));
    return obj;
}

bool isReservedDeviceName(const std::string& name) {
    std::string upper;
    for (char c : name)
        upper += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    static const char* const kNames[] = {"CON", "PRN", "AUX", "NUL"};
    for (const char* n : kNames)
        if (upper == n)
            return true;
    if (upper.size() == 4 && (upper.compare(0, 3, "COM") == 0 || upper.compare(0, 3, "LPT") == 0) && upper[3] >= '1' &&
        upper[3] <= '9')
        return true;
    return false;
}

} // namespace

const std::vector<std::string>& statuses() {
    static const std::vector<std::string> kStatuses = {"idea", "writing", "recording", "mixing", "done"};
    return kStatuses;
}

std::string newId() {
    static thread_local std::mt19937_64 rng{[] {
        std::random_device rd;
        return (static_cast<uint64_t>(rd()) << 32) ^ rd();
    }()};
    static const char* const kHex = "0123456789abcdef";
    uint64_t v = rng();
    std::string id(16, '0');
    for (int i = 15; i >= 0; --i) {
        id[static_cast<size_t>(i)] = kHex[v & 0xF];
        v >>= 4;
    }
    return id;
}

std::string albumFilePath(const std::string& albumFolder) {
    return (pathOf(albumFolder) / kAlbumFileName).u8string();
}

std::string backupPath(const std::string& albumFile) {
    return albumFile + ".bak";
}

Album makeAlbum(const std::string& name, const std::string& kind) {
    Album album;
    album.id = newId();
    album.name = name;
    album.kind = kind;
    return album;
}

Track& addTrack(Album& album, const std::string& title) {
    Track track;
    track.id = newId();
    track.title = title;
    album.tracks.push_back(track);
    return album.tracks.back();
}

SaveResult createAlbum(const std::string& albumFolder, const Album& album) {
    SaveResult result;
    const fs::path folder = pathOf(albumFolder);
    std::error_code ec;
    if (fs::exists(folder / kAlbumFileName, ec)) {
        result.error = "This folder already holds an album.";
        return result;
    }
    for (const char* sub : {"notes", "lyrics", "files"}) {
        fs::create_directories(folder / sub, ec);
        if (ec) {
            result.error = "The album folder could not be made: " + ec.message();
            return result;
        }
    }
    return save(albumFilePath(albumFolder), album);
}

std::string serialize(const Album& album) {
    JSON root = baseObject(album.raw);
    root.set("format", JSON(static_cast<double>(album.format)));
    root.set("id", JSON(album.id));
    root.set("name", JSON(album.name));
    root.set("kind", JSON(album.kind));
    root.set("cover", JSON(album.cover));
    root.set("notes", JSON(album.notes));
    JSON tracks = JSON::array();
    for (const auto& t : album.tracks)
        tracks.push(trackJson(t));
    root.set("tracks", tracks);
    root.set("files", fileListJson(album.files));
    return root.toString(2) + "\n";
}

LoadResult parse(const std::string& text) {
    LoadResult result;
    result.state = LoadState::Damaged;
    bool consumedAll = false;
    const JSON root = JSON::parseStrict(text, consumedAll);
    if (!consumedAll || !root.isObject()) {
        result.error = "The album file is not readable: it may have been cut off or edited by hand.";
        return result;
    }
    const JSON& format = root["format"];
    if (!format.isNumber() || !std::isfinite(format.asNumber()) || format.asNumber() < 1.0 ||
        format.asNumber() != std::floor(format.asNumber())) {
        result.error = "The album file does not say which format it is.";
        return result;
    }
    Album& album = result.album;
    album.format = format.asInt();
    album.raw = root;
    const bool newer = format.asNumber() > static_cast<double>(kFormat);

    Reader r{root, "The album", result.error};
    std::vector<JSON> tracks;
    bool ok = r.requiredStr("id", album.id) && r.requiredStr("name", album.name) && r.str("kind", album.kind) &&
              r.str("cover", album.cover) && r.str("notes", album.notes);
    if (ok && !root.has("tracks")) {
        result.error = "The album has no song list.";
        ok = false;
    }
    ok = ok && r.list("tracks", tracks);
    for (size_t i = 0; ok && i < tracks.size(); ++i) {
        Track track;
        ok = readTrack(tracks[i], i, track, result.error);
        if (ok)
            album.tracks.push_back(track);
    }
    ok = ok && readFileList(r, album.files, "The album");

    if (newer) {
        // A newer Aestra may have changed what fields mean; show what reads, and never save over it.
        result.state = LoadState::Newer;
        album.readOnly = true;
        result.error = "This album was saved by a newer Aestra. It opens read-only here.";
        return result;
    }
    if (!ok) {
        result.album = Album{};
        return result;
    }
    result.state = LoadState::Ok;
    result.error.clear();
    return result;
}

LoadResult load(const std::string& albumFile) {
    LoadResult result;
    const fs::path path = pathOf(albumFile);
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        result.state = LoadState::Missing;
        result.error = "The album file is not there.";
        return result;
    }
    std::string text;
    if (!readFile(path, text, result.error)) {
        result.state = LoadState::Damaged;
    } else {
        result = parse(text);
    }
    if (result.state == LoadState::Damaged) {
        const fs::path bak = pathOf(backupPath(albumFile));
        std::string bakText, bakError;
        if (fs::exists(bak, ec) && readFile(bak, bakText, bakError)) {
            const LoadState s = parse(bakText).state;
            result.backupAvailable = s == LoadState::Ok || s == LoadState::Newer;
        }
    }
    return result;
}

LoadResult loadBackup(const std::string& albumFile) {
    LoadResult result = load(backupPath(albumFile));
    result.backupAvailable = false;
    result.album.readOnly = true;
    return result;
}

SaveResult save(const std::string& albumFile, const Album& album) {
    SaveResult result;
    if (album.readOnly) {
        result.error = "This album is open read-only, so it is not saved.";
        return result;
    }
    if (album.format > kFormat) {
        result.error = "This album was saved by a newer Aestra, so it is not saved over.";
        return result;
    }
    const fs::path path = pathOf(albumFile);
    std::error_code ec;
    if (fs::exists(path, ec)) {
        std::string existing, readError;
        if (readFile(path, existing, readError)) {
            const LoadState state = parse(existing).state;
            if (state == LoadState::Newer) {
                result.error = "A newer Aestra saved this album since it was opened, so it is not saved over.";
                return result;
            }
            // Keep the previous good save. A damaged file is never copied over a good .bak.
            if (state == LoadState::Ok) {
                std::string bakError;
                writeAtomically(pathOf(backupPath(albumFile)), existing, bakError); // best effort
            }
        }
    }
    result.ok = writeAtomically(path, serialize(album), result.error);
    return result;
}

std::string safeFileName(const std::string& name) {
    std::string out;
    for (char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        const bool reserved = u < 0x20 || c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' ||
                              c == '|' || c == '?' || c == '*';
        const char next = reserved ? ' ' : c;
        if (next == ' ' && (out.empty() || out.back() == ' '))
            continue; // no leading or doubled spaces
        out += next;
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.'))
        out.pop_back();
    if (out.empty())
        return "Untitled";
    if (isReservedDeviceName(out))
        out += "_";
    return out;
}

std::string trackTextPath(const Album& album, const Track& track, const std::string& kind) {
    size_t number = album.tracks.size() + 1;
    for (size_t i = 0; i < album.tracks.size(); ++i) {
        if (album.tracks[i].id == track.id) {
            number = i + 1;
            break;
        }
    }
    std::ostringstream name;
    if (number < 10)
        name << '0';
    name << number << ' ' << safeFileName(track.title) << ".md";
    return kind + "/" + name.str();
}

} // namespace Albums
} // namespace Aestra
