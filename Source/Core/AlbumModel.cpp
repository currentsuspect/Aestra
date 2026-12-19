// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AlbumModel.h"

#include "AestraFile.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <sstream>
#include <vector>

#ifndef _WIN32
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#endif
#if defined(__linux__)
#include <sys/syscall.h>
#ifndef RENAME_NOREPLACE
#define RENAME_NOREPLACE 1
#endif
#endif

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
/// Copied value by value, never through text: a value the writer cannot spell (a number too large for a double reads
/// as infinity) must reach the save's check and stop it, not quietly drop the fields after it.
JSON cloneOf(const JSON& value) {
    if (value.isObject()) {
        JSON out = JSON::object();
        for (const auto& [key, field] : value.asObject())
            out.set(key, cloneOf(field));
        return out;
    }
    if (value.isArray()) {
        JSON out = JSON::array();
        for (const auto& item : value.asArray())
            out.push(cloneOf(item));
        return out;
    }
    return value;
}

JSON baseObject(const JSON& raw) {
    return raw.isObject() ? cloneOf(raw) : JSON::object();
}

/// What reading a file gave: its text, a file too large to read as an album (not read), or nothing at all.
enum class Read { Ok, TooLarge, Failed };

Read readFile(const fs::path& path, std::string& out, std::string& error) {
    std::error_code ec;
    const uintmax_t size = fs::file_size(path, ec);
    if (ec) {
        error = "The album file could not be read.";
        return Read::Failed;
    }
    if (size > kMaxAlbumBytes) {
        error = "The album file is too large to be an album.";
        return Read::TooLarge;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "The album file could not be opened.";
        return Read::Failed;
    }
    // The size above is only where reading starts: the file can grow while it is read, so the limit is kept by the
    // read itself, which takes at most one byte past it. A read error fails the read, whether the stream reports it
    // or throws it.
    std::string text;
    try {
        std::vector<char> buffer(1 << 16);
        while (text.size() <= kMaxAlbumBytes) {
            const size_t room = static_cast<size_t>(kMaxAlbumBytes + 1 - text.size());
            in.read(buffer.data(), static_cast<std::streamsize>((std::min)(buffer.size(), room)));
            const std::streamsize got = in.gcount();
            if (got > 0)
                text.append(buffer.data(), static_cast<size_t>(got));
            if (!in || got == 0)
                break;
        }
    } catch (const std::exception&) {
        error = "The album file could not be read.";
        return Read::Failed;
    }
    if (in.bad() || (!in.eof() && text.size() <= kMaxAlbumBytes)) {
        error = "The album file could not be read.";
        return Read::Failed;
    }
    if (text.size() > kMaxAlbumBytes) {
        error = "The album file is too large to be an album.";
        return Read::TooLarge;
    }
    out = std::move(text);
    return Read::Ok;
}

/// What a write that must not replace says when its target is already there.
constexpr const char* kAlreadyThere = "This folder already holds an album.";
/// The most damaged album files kept beside one album: a save beyond them stops rather than lose one.
constexpr int kMaxDamagedCopies = 100;

/// How a write may treat a file already at its target.
enum class Publish {
    Replace,  ///< Rename over it: an ordinary save.
    NoReplace ///< Refuse if one is there, decided in the same step that publishes: a new album.
};

/// Writes @p contents to a temp file beside @p target, created under a name no one else holds: each name from
/// @p nextName is created exclusively, and a name that is taken is skipped, never opened. The file is flushed to the
/// disk through the same handle, so the rename that follows never publishes a file the disk has not got.
bool createTemp(const fs::path& target, const std::string& contents, const std::function<std::string()>& nextName,
                fs::path& tmp, std::string& error) {
    for (int attempt = 0; attempt < 16; ++attempt) {
        fs::path candidate = target;
        candidate += "." + nextName() + ".tmp";
        bool written = true;
#ifdef _WIN32
        HANDLE h = CreateFileW(candidate.wstring().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            const DWORD code = GetLastError();
            if (code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS)
                continue;
            break;
        }
        size_t done = 0;
        while (written && done < contents.size()) {
            const DWORD chunk = static_cast<DWORD>((std::min<size_t>)(contents.size() - done, size_t(1) << 30));
            DWORD wrote = 0;
            written = WriteFile(h, contents.data() + done, chunk, &wrote, nullptr) != 0 && wrote > 0;
            done += wrote;
        }
        written = written && FlushFileBuffers(h) != 0;
        CloseHandle(h);
#else
        const int fd = ::open(candidate.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
        if (fd < 0) {
            if (errno == EEXIST)
                continue;
            break;
        }
        const char* data = contents.data();
        size_t left = contents.size();
        while (written && left > 0) {
            const ssize_t n = ::write(fd, data, left);
            if (n < 0 && errno == EINTR)
                continue;
            written = n > 0;
            if (written) {
                data += n;
                left -= static_cast<size_t>(n);
            }
        }
        written = written && ::fsync(fd) == 0;
        ::close(fd);
#endif
        if (!written) {
            std::error_code ec;
            fs::remove(candidate, ec); // ours: created a moment ago
            error = "The album could not be written: the disk may be full.";
            return false;
        }
        tmp = candidate;
        return true;
    }
    error = "The album could not be written: the folder may be read-only.";
    return false;
}

#ifndef _WIN32
enum class NoReplace { Published, Exists, Unsupported, Failed };

/// Renames @p tmp to @p target in one step that refuses if @p target exists. Linux has renameat2 with
/// RENAME_NOREPLACE, macOS has renamex_np with RENAME_EXCL. Unsupported means this system or volume has no such
/// rename, and the caller tries another way.
NoReplace renameNoReplace(const fs::path& tmp, const fs::path& target) {
#if defined(__linux__) && defined(SYS_renameat2)
    if (::syscall(SYS_renameat2, AT_FDCWD, tmp.c_str(), AT_FDCWD, target.c_str(), RENAME_NOREPLACE) == 0)
        return NoReplace::Published;
#elif defined(__APPLE__)
    if (::renamex_np(tmp.c_str(), target.c_str(), RENAME_EXCL) == 0)
        return NoReplace::Published;
#else
    errno = ENOSYS;
#endif
    if (errno == EEXIST)
        return NoReplace::Exists;
    if (errno == EINVAL || errno == ENOSYS || errno == ENOTSUP || errno == EOPNOTSUPP)
        return NoReplace::Unsupported;
    return NoReplace::Failed;
}

/// Publishes @p tmp at @p target only if nothing is there yet, and never leaves a half-written album at @p target.
/// First a rename that refuses to replace; then a hard link; on a volume with neither (FAT, exFAT on some systems),
/// the name is claimed with an empty exclusive create and the whole file is renamed over that claim. A crash in that
/// last path can leave an empty file, which loads as damaged; it never leaves part of an album.
bool publishNoReplace(const fs::path& tmp, const fs::path& target, std::string& error, bool& unconfirmed) {
    const char* exists = kAlreadyThere;
    std::error_code ec;
    switch (renameNoReplace(tmp, target)) {
    case NoReplace::Published:
        unconfirmed = !fsyncParentDirectory(target.string());
        return true;
    case NoReplace::Exists:
        fs::remove(tmp, ec);
        error = exists;
        return false;
    case NoReplace::Unsupported:
    case NoReplace::Failed:
        break;
    }
    if (::link(tmp.c_str(), target.c_str()) == 0) {
        fs::remove(tmp, ec);
        unconfirmed = !fsyncParentDirectory(target.string());
        return true;
    }
    if (errno == EEXIST) {
        fs::remove(tmp, ec);
        error = exists;
        return false;
    }
    const int fd = ::open(target.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) {
        const bool taken = errno == EEXIST;
        fs::remove(tmp, ec);
        error = taken ? exists : "The album could not be written: the folder may be read-only.";
        return false;
    }
    ::close(fd);
    // The name is ours now, and empty: replacing it puts the whole album there in one step.
    if (::rename(tmp.c_str(), target.c_str()) != 0) {
        fs::remove(tmp, ec);
        fs::remove(target, ec); // our empty claim
        error = "The album could not be written to the disk.";
        return false;
    }
    unconfirmed = !fsyncParentDirectory(target.string());
    return true;
}
#endif

/// Temp file, flush, rename over the target: a crash at any point leaves either the old file or the new one, whole.
/// ProjectSerializer::writeAtomically does the same for projects but takes a narrow path (see pathOf).
/// @p unconfirmed is set when the file was published but the disk did not confirm the folder change is kept (the
/// folder could not be synced): it is there now, and a power cut before the disk writes it may still lose it.
bool writeAtomically(const fs::path& target, const std::string& contents, std::string& error,
                     Publish publish = Publish::Replace, bool* unconfirmed = nullptr) {
    bool unsynced = false;
    bool& notKept = unconfirmed ? *unconfirmed : unsynced;
    notKept = false;
    std::error_code ec;
    if (target.has_parent_path())
        fs::create_directories(target.parent_path(), ec);
    fs::path tmp;
    if (!createTemp(target, contents, [] { return newId(); }, tmp, error))
        return false;
#ifdef _WIN32
    const DWORD flags =
        static_cast<DWORD>(MOVEFILE_WRITE_THROUGH | (publish == Publish::Replace ? MOVEFILE_REPLACE_EXISTING : 0));
    if (!MoveFileExW(tmp.wstring().c_str(), target.wstring().c_str(), flags)) {
        const DWORD code = GetLastError();
        error = (code == ERROR_ALREADY_EXISTS || code == ERROR_FILE_EXISTS)
                    ? std::string(kAlreadyThere)
                    : "The album could not replace its old file (Windows error " + std::to_string(code) + ").";
        fs::remove(tmp, ec);
        return false;
    }
#else
    if (publish == Publish::NoReplace)
        return publishNoReplace(tmp, target, error, notKept);
    fs::rename(tmp, target, ec);
    if (ec) {
        error = "The album could not replace its old file: " + ec.message();
        fs::remove(tmp, ec);
        return false;
    }
    notKept = !fsyncParentDirectory(target.string()); // the rename already happened: only reported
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
        // A byte count: a whole number that fits in 64 bits. 1.5 or 2^64 would read back as another number.
        if (!v.isNumber() || !std::isfinite(v.asNumber()) || v.asNumber() < 0.0 ||
            v.asNumber() != std::floor(v.asNumber()) || v.asNumber() >= 18446744073709551616.0) {
            fail(key, "a whole number");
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
    const bool port = upper.compare(0, 3, "COM") == 0 || upper.compare(0, 3, "LPT") == 0;
    if (port && upper.size() == 4 && upper[3] >= '1' && upper[3] <= '9')
        return true;
    // COM¹, COM², COM³ and the same for LPT are reserved too (the superscript digits, in UTF-8).
    if (port && upper.size() == 5 && upper[3] == '\xC2' &&
        (upper[4] == '\xB9' || upper[4] == '\xB2' || upper[4] == '\xB3'))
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

std::string damagedPath(const std::string& albumFile, int copy) {
    return copy <= 1 ? albumFile + ".damaged" : albumFile + ".damaged-" + std::to_string(copy);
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

namespace {

/// The album's text, if this build can save it and load it back: a read-only or newer album is refused, and so is
/// text that would not load (over the size limit, a song without an id, a value JSON cannot spell). Checked before
/// any file is touched, so a refused save leaves the album and its backup as they were.
bool checkedText(const Album& album, std::string& text, std::string& error) {
    if (album.readOnly) {
        error = "This album is open read-only, so it is not saved.";
        return false;
    }
    if (album.format > kFormat) {
        error = "This album was saved by a newer Aestra, so it is not saved over.";
        return false;
    }
    text = serialize(album);
    if (text.size() > kMaxAlbumBytes) {
        error = "The album is too large to save.";
        return false;
    }
    const LoadResult back = parse(text);
    if (back.state != LoadState::Ok) {
        error = "The album could not be saved as it is: " + back.error;
        return false;
    }
    return true;
}

} // namespace

SaveResult createAlbum(const std::string& albumFolder, const Album& album) {
    SaveResult result;
    const fs::path folder = pathOf(albumFolder);
    // Checked before anything is made, so an album that cannot be saved leaves no folders behind.
    std::string text;
    if (!checkedText(album, text, result.error))
        return result;
    std::error_code ec;
    if (fs::exists(folder / kAlbumFileName, ec)) {
        result.error = kAlreadyThere;
        return result;
    }
    for (const char* sub : {"notes", "lyrics", "files"}) {
        fs::create_directories(folder / sub, ec);
        if (ec) {
            result.error = "The album folder could not be made: " + ec.message();
            return result;
        }
    }
    // The check above is only a quick answer: another Aestra may create an album here a moment later. The write
    // itself refuses to replace one, so the first album made here is the one kept.
    result.ok = writeAtomically(folder / kAlbumFileName, text, result.error, Publish::NoReplace, &result.unconfirmed);
    return result;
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
    // A damaged album opens read-only, whatever part of it read: saving it would replace the file with what little
    // was understood. Replacing a damaged file is done by saving a new album, made on purpose.
    result.album.readOnly = true;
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
        result.album.readOnly = true;
        return result;
    }
    result.album.readOnly = false;
    result.state = LoadState::Ok;
    result.error.clear();
    return result;
}

LoadResult load(const std::string& albumFile) {
    LoadResult result;
    const fs::path path = pathOf(albumFile);
    std::error_code ec;
    const bool there = fs::exists(path, ec);
    if (ec) {
        // Not looked at is not the same as gone: a file that cannot be checked (no permission on its folder, a drive
        // that fails) may be a whole album, so it is not offered as missing, to be made again over it.
        result.state = LoadState::Damaged;
        result.album.readOnly = true;
        result.error = "The album file could not be checked: " + ec.message();
        return result;
    }
    if (!there) {
        result.state = LoadState::Missing;
        result.error = "The album file is not there.";
        return result;
    }
    std::string text;
    if (readFile(path, text, result.error) != Read::Ok) {
        result.state = LoadState::Damaged;
        result.album.readOnly = true;
    } else {
        result = parse(text);
    }
    if (result.state == LoadState::Damaged) {
        const fs::path bak = pathOf(backupPath(albumFile));
        std::string bakText, bakError;
        if (fs::exists(bak, ec) && readFile(bak, bakText, bakError) == Read::Ok) {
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
    std::string text;
    if (!checkedText(album, text, result.error))
        return result;
    const fs::path path = pathOf(albumFile);
    std::error_code ec;
    const fs::file_status status = fs::status(path, ec);
    if (ec && status.type() != fs::file_type::not_found) {
        result.error = "The album file could not be checked, so it is not saved over: " + ec.message();
        return result;
    }
    bool backupUnconfirmed = false;
    if (fs::exists(status)) {
        std::string existing, readError;
        const Read read = readFile(path, existing, readError);
        if (read != Read::Ok) {
            // Not looked at is not the same as damaged: an unreadable or oversized file may be a newer album this
            // build must not replace. It is saved over only once it has been moved aside.
            result.error = readError + " It is not saved over.";
            return result;
        }
        if (read == Read::Ok) {
            const LoadState state = parse(existing).state;
            if (state == LoadState::Newer) {
                result.error = "A newer Aestra saved this album since it was opened, so it is not saved over.";
                return result;
            }
            // A damaged file may still hold work that can be read by hand: it is kept as .damaged, never over the
            // good .bak, and if it cannot be kept the save stops before touching it.
            // Each damaged file gets a name of its own (.damaged, then .damaged-2, ...), so one kept earlier is
            // never written over by the next.
            if (state == LoadState::Damaged) {
                bool kept = false;
                for (int copy = 1; copy <= kMaxDamagedCopies && !kept; ++copy) {
                    std::string keepError;
                    bool keptUnconfirmed = false;
                    kept = writeAtomically(pathOf(damagedPath(albumFile, copy)), existing, keepError,
                                           Publish::NoReplace, &keptUnconfirmed);
                    if (kept) {
                        backupUnconfirmed = backupUnconfirmed || keptUnconfirmed;
                    } else if (keepError != kAlreadyThere) {
                        result.error =
                            "The damaged album file could not be kept, so it is not saved over: " + keepError;
                        return result;
                    }
                }
                if (!kept) {
                    result.error = "The damaged album file could not be kept, so it is not saved over: the folder "
                                   "already holds " +
                                   std::to_string(kMaxDamagedCopies) + " damaged copies.";
                    return result;
                }
            }
            // Keep the previous good save; if it cannot be kept, the save stops before touching the album.
            if (state == LoadState::Ok) {
                std::string bakError;
                if (!writeAtomically(pathOf(backupPath(albumFile)), existing, bakError, Publish::Replace,
                                     &backupUnconfirmed)) {
                    result.error =
                        "The previous save could not be kept as a backup, so the album is not saved: " + bakError;
                    return result;
                }
            }
        }
    }
    result.ok = writeAtomically(path, text, result.error, Publish::Replace, &result.unconfirmed);
    result.unconfirmed = result.ok && (result.unconfirmed || backupUnconfirmed);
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
    // Windows reads "NUL.txt" (and "NUL .txt") as the device NUL: the part before the first dot is what counts.
    const size_t dot = out.find('.');
    size_t stemEnd = dot == std::string::npos ? out.size() : dot;
    while (stemEnd > 0 && out[stemEnd - 1] == ' ')
        --stemEnd;
    if (isReservedDeviceName(out.substr(0, stemEnd)))
        out.insert(stemEnd, "_");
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

namespace detail {
bool writeNewTemp(const std::string& target, const std::string& contents, const std::function<std::string()>& nextName,
                  std::string& tmpPath, std::string& error) {
    fs::path tmp;
    if (!createTemp(pathOf(target), contents, nextName, tmp, error))
        return false;
    tmpPath = tmp.u8string();
    return true;
}
} // namespace detail

} // namespace Albums
} // namespace Aestra
