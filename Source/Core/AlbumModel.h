// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AestraJSON.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Aestra {

/**
 * @brief An album the producer keeps in Audition (FD-109, Audition for managing tracks): its songs, each song's
 * project, mix, lyrics, notes and other files. Slice 1 of the "Album projects in Aestra" design: the file and its
 * rules, with no screen yet.
 *
 * An album lives in its own folder:
 *   album.aesalbum        this file (JSON, "format": 1)
 *   album.aesalbum.bak    the previous good save
 *   album.aesalbum.damaged  a damaged file a save replaced, kept as it was (a later one: .damaged-2, ...)
 *   notes/Album.md, notes/NN Title.md, lyrics/NN Title.md, files/
 *
 * Durability rules, each with a test in AlbumModelTest:
 *   - saves go to a temp file and are renamed into place, so a crash leaves the old album whole;
 *   - the previous good file is kept as .bak, and a damaged file never replaces a good .bak;
 *   - fields this build does not know (from a newer Aestra) are kept on save, at every level;
 *   - a damaged file fails loudly and opens read-only; a save that replaces it (a new album, saved on purpose) first
 *     keeps it under a .damaged name no earlier one holds, so what it held is never lost; a newer format, and a file
 *     that cannot be checked, open read-only.
 *
 * Pure filesystem and JSON, so it is tested against temporary folders.
 */
namespace Albums {

/// The current album file format. A file with a higher number opens read-only.
constexpr int kFormat = 1;
constexpr const char* kAlbumFileName = "album.aesalbum";

/// The statuses a song moves through. A status this build does not know is kept as written.
const std::vector<std::string>& statuses();

/// Where a linked file was when it was linked: relative to the album folder, absolute, and its name.
struct PathLink {
    std::string rel;  ///< Relative to the album folder, with '/' separators. Empty if none.
    std::string abs;  ///< Absolute path when linked, with '/' separators.
    std::string name; ///< File name, used to ask about a candidate that only shares the name.
};

/// A song's project: the .aes file, its lasting id, and the ids of its versions.
struct ProjectLink : PathLink {
    std::string projectId;             ///< The project's own id (ProjectIdentity.h) when linked. "" for an older one.
    std::vector<std::string> versions; ///< Version ids from the project's Versions manifest when linked (a clue only).
    JSON raw;                          ///< The object as read, so unknown fields survive a save.
    bool empty() const { return rel.empty() && abs.empty(); }
};

/// Any other file linked to a song or the album: a mix export, a stem, a PDF.
struct FileLink : PathLink {
    uint64_t size = 0; ///< Size in bytes when linked.
    std::string print; ///< Fingerprint of the first and last 64 KB and the size (AlbumLinks::fingerprint).
    std::string hash;  ///< SHA-256 of the whole file when linked (AlbumLinks::fileHash): proves a fingerprint match.
    JSON raw;
};

/// Which mix of the song plays: the newest version's bounce, or one pinned version.
struct Mix {
    std::string mode = "newest"; ///< "newest" or "pinned".
    std::string version;         ///< The pinned version's id when mode is "pinned".
    JSON raw;
};

struct Track {
    std::string id;
    std::string title;
    std::string status = "idea";
    ProjectLink project;
    Mix mix;
    std::string lyrics; ///< Relative to the album folder, e.g. "lyrics/03 Night Shift.md". Empty if none yet.
    std::string notes;  ///< Relative to the album folder, e.g. "notes/03 Night Shift.md". Empty if none yet.
    std::vector<FileLink> files;
    JSON raw;
};

struct Album {
    int format = kFormat;
    std::string id;
    std::string name;
    std::string kind = "album"; ///< "album", "ep", "mixtape", "single" or anything the producer types.
    std::string cover;          ///< Relative to the album folder. Empty if none.
    std::string notes = "notes/Album.md";
    std::vector<Track> tracks;
    std::vector<FileLink> files; ///< Files that belong to the album as a whole (artwork sources, a contract).
    JSON raw;
    bool readOnly = false; ///< Set when the file is from a newer format; save() refuses it.
};

enum class LoadState { Ok, Missing, Damaged, Newer };

struct LoadResult {
    LoadState state = LoadState::Missing;
    Album album;
    std::string error;            ///< What was wrong, for the screen. Empty when Ok.
    bool backupAvailable = false; ///< A readable .bak exists beside a damaged file.
};

struct SaveResult {
    bool ok = false;
    std::string error;
    /// Saved, but the disk did not confirm the change is kept (the folder could not be synced): the album is there
    /// now, and a power cut before the disk writes it out may still lose this save (or its backup).
    bool unconfirmed = false;
};

/// A new id for an album or a song: 16 hex characters.
std::string newId();

/// The album file inside an album folder.
std::string albumFilePath(const std::string& albumFolder);
std::string backupPath(const std::string& albumFile);
/// Where a save keeps a damaged album file it replaces: the first under .damaged, each later one under a name of its
/// own (.damaged-2, .damaged-3, ...), so no damaged file kept earlier is written over.
std::string damagedPath(const std::string& albumFile, int copy = 1);

/// A new album, not yet saved: its id, name and kind set.
Album makeAlbum(const std::string& name, const std::string& kind = "album");
/// A new song at the end of the album, with its own id.
Track& addTrack(Album& album, const std::string& title);

/// Makes the album folder (notes/, lyrics/, files/) and saves the album there. Refuses a folder that already holds
/// an album file, so an album is never overwritten by a new one.
SaveResult createAlbum(const std::string& albumFolder, const Album& album);

/// Text of the album file: the known fields over the fields as read, so nothing unknown is lost.
std::string serialize(const Album& album);
/// Reads album text. Never throws; a damaged text gives LoadState::Damaged and says why.
LoadResult parse(const std::string& text);

LoadResult load(const std::string& albumFile);
/// Reads the .bak beside the album file. The result is read-only so it cannot overwrite the damaged file by
/// accident; the screen offers "Restore" which saves it as a copy the producer chose.
LoadResult loadBackup(const std::string& albumFile);
/// Writes through a temp file and a rename, keeping the previous good file as .bak.
SaveResult save(const std::string& albumFile, const Album& album);

/// "lyrics/03 Night Shift.md" or "notes/03 Night Shift.md": the place for a song's text, named so the folder reads in
/// album order and every name is legal on Windows, macOS and Linux. @p kind is "lyrics" or "notes".
std::string trackTextPath(const Album& album, const Track& track, const std::string& kind);

/// A file name safe on every desktop system: no reserved characters, no trailing dots or spaces, no reserved
/// Windows device names, never empty.
std::string safeFileName(const std::string& name);

namespace detail {
/// Writes @p contents to a new temp file beside @p target, flushed to the disk, and gives its path in @p tmpPath.
/// Each name comes from @p nextName and is created exclusively (O_EXCL, CREATE_NEW), so a name already taken, by a
/// stale temp file or by another save, is never opened or truncated: the next name is tried. Every album and backup
/// write goes through this; it is here so a test can hand it names that collide.
bool writeNewTemp(const std::string& target, const std::string& contents, const std::function<std::string()>& nextName,
                  std::string& tmpPath, std::string& error);
} // namespace detail

} // namespace Albums
} // namespace Aestra
