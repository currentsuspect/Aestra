// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AlbumModel.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Aestra {
namespace Albums {

/**
 * @brief How an album finds its songs' files after they move (slice 1 of "Album projects in Aestra").
 *
 * A link remembers where the file was, relative to the album folder and absolute, and enough to recognise it
 * elsewhere: an audio or other file by its size and a fingerprint of its first and last 64 KB; a project by the ids
 * of its versions. Opening an album tries the relative path, then the absolute one. When both are gone it searches a
 * bounded set of folders (the album folder, the file's old folder and the one above it, and the folders the caller
 * adds, e.g. the Open Project browser's), off the UI thread.
 *
 * The rule the screen follows, and the tests hold it to:
 *   - one clear match: relink without asking (the screen says "Found N moved files" with an undo);
 *   - two or more clear matches, or only a same-named file: ask, never guess;
 *   - a project found by name whose .takes folder did not move with it: ask, and say its mixes are missing;
 *   - nothing: mark the link missing.
 */

/// Bytes read from each end of a file for its fingerprint.
constexpr uint64_t kPrintBytes = 64 * 1024;
/// Search limits, so a link search can never walk a whole disk.
constexpr int kSearchDepth = 6;
constexpr size_t kSearchEntries = 20000;

/// Size and fingerprint of a file. False if it cannot be read.
bool fingerprint(const std::string& path, uint64_t& size, std::string& print);

/// Version ids of the project at @p aesPath, from its Versions manifest. Empty if it has none. The first version of
/// every project is called "main", so it is left out: it would match any project.
std::vector<std::string> projectVersionIds(const std::string& aesPath);

/// A link to @p filePath as seen from the album folder. False if the file cannot be read.
bool linkFile(const std::string& albumFolder, const std::string& filePath, FileLink& link);
/// A link to the project at @p aesPath as seen from the album folder.
bool linkProject(const std::string& albumFolder, const std::string& aesPath, ProjectLink& link);

enum class LinkState {
    Found,     ///< At its relative or absolute path.
    Moved,     ///< Not where it was, and exactly one clear match elsewhere: path is that match.
    Ambiguous, ///< Several clear matches, or only same-named files: ask which, candidates lists them.
    Missing,   ///< Nowhere in the places searched.
};

struct Resolution {
    LinkState state = LinkState::Missing;
    std::string path;                    ///< Found or Moved: where it is now.
    std::vector<std::string> candidates; ///< Ambiguous: the files to choose from, in a stable order.
    bool nameOnly = false;               ///< Ambiguous: the candidates only share the name; nothing else matched.
    bool changed = false;                ///< Found: the file at the stored place is not the one linked (re-exported).
    bool mixesMissing = false;           ///< Project: the candidate has no Versions folder, so its mixes did not move.
};

/// The folders searched for a moved file, in order, existing ones only, each once.
std::vector<std::string> searchRoots(const std::string& albumFolder, const PathLink& link,
                                     const std::vector<std::string>& extraRoots);

Resolution resolveFile(const std::string& albumFolder, const FileLink& link,
                       const std::vector<std::string>& extraRoots = {});
Resolution resolveProject(const std::string& albumFolder, const ProjectLink& link,
                          const std::vector<std::string>& extraRoots = {});

/// Points a link at its new place, keeping everything else about it (unknown fields included).
bool relinkFile(const std::string& albumFolder, FileLink& link, const std::string& newPath);
bool relinkProject(const std::string& albumFolder, ProjectLink& link, const std::string& newPath);

/// Absolute path of a relative album path ("lyrics/03 Night Shift.md").
std::string inAlbum(const std::string& albumFolder, const std::string& rel);

} // namespace Albums
} // namespace Aestra
