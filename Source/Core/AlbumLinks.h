// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AlbumModel.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Aestra {
namespace Albums {

/**
 * @brief How an album finds its songs' files after they move (slice 1 of "Album projects in Aestra").
 *
 * The rule above all others: never confidently find the wrong file. A missing file costs the producer a question;
 * a wrong one silently linked costs them a song. So a match is only taken without asking when it is proven:
 *   - a project is proven by its lasting id, kept inside its .aes file (ProjectIdentity.h). Its version ids are only
 *     a clue: a copy of a project carries the same ones, and they are lost with its .takes folder;
 *   - any other file is proven by a SHA-256 of the whole file. Its size and fingerprint (the first and last 64 KB)
 *     only find the candidates cheaply.
 *
 * A link remembers where the file was, relative to the album folder and absolute. Opening an album tries the
 * relative path, then the absolute one. When both are gone it searches a bounded set of folders (the album folder,
 * the file's old folder and the one above it, and the folders the caller adds, e.g. the Open Project browser's),
 * off the UI thread. A folder it cannot read is skipped and named; the rest are still searched.
 *
 * The rule the screen follows, and the tests hold it to:
 *   - one proven match, in a search that looked everywhere: relink without asking (the screen says "Found N moved
 *     files" with an undo);
 *   - two or more proven matches, only clues (version ids, a fingerprint, a name), or a search cut short by its
 *     limits: ask, never guess;
 *   - a project found without its .takes folder: say its mixes did not move with it;
 *   - a project whose id says it is another project: never offered, whatever its name;
 *   - a file without an id where a project with one was: only offered, after its own id is looked for elsewhere;
 *   - a version snapshot (inside a .takes or .history folder): never a project candidate, even when a search root
 *     or a folder link leads into one;
 *   - nothing: mark the link missing.
 */

/// Bytes read from each end of a file for its fingerprint.
constexpr uint64_t kPrintBytes = 64 * 1024;
/// Search limits, so a link search can never walk a whole disk.
constexpr int kSearchDepth = 6;
constexpr size_t kSearchEntries = 20000;
/// Bytes a search may read to prove its matches (fingerprints, whole-file hashes, project files and their Versions
/// manifests), so a folder of large lookalikes cannot hold the search for minutes.
constexpr uint64_t kProofBytes = 2ull * 1024 * 1024 * 1024;

/// Size and fingerprint of a file. False if it cannot be read, is larger than @p maxBytes (a search passes the size it
/// counted, so a file that grew since is not read past it), or changes size while it is read.
bool fingerprint(const std::string& path, uint64_t& size, std::string& print, uintmax_t maxBytes = UINTMAX_MAX);

/// SHA-256 of @p bytes, as 64 lower-case hex characters.
std::string sha256Hex(const std::string& bytes);
/// SHA-256 of the whole file, as 64 lower-case hex characters. False if it cannot be read, is larger than
/// @p maxBytes (a search passes the size it counted), or changes size while it is read.
bool fileHash(const std::string& path, std::string& hash, uintmax_t maxBytes = UINTMAX_MAX);

/// Version ids of the project at @p aesPath (UTF-8), from its Versions manifest. Empty if it has none. The first
/// version of every project is called "main", so it is left out: it would match any project.
std::vector<std::string> projectVersionIds(const std::string& aesPath);
/// As above, reading the manifest only as far as @p counted (a search passes the size it counted, or nothing when there
/// was no manifest it would read). A manifest that grew past that, or changed while it was read, gives no ids and sets
/// @p changed; one that was refused when counted and still is does not.
std::vector<std::string> projectVersionIds(const std::string& aesPath, std::optional<uintmax_t> counted,
                                           bool& changed);

/// A link to @p filePath as seen from the album folder, with its size, fingerprint and hash. False if the file
/// cannot be read. Everything else about @p link (unknown fields) is kept.
bool linkFile(const std::string& albumFolder, const std::string& filePath, FileLink& link);
/**
 * @brief Points @p link at the project at @p aesPath. Linking and relinking are the same operation.
 *
 * The link takes the identity of the project it now points at: its id and its version ids, nothing kept from
 * before. The one exception: when the project's id proves it is the project the link already had, and its .takes
 * folder did not come with it, the link keeps the version ids it had, since they are still that project's.
 * Everything else about @p link (unknown fields) is kept.
 */
bool linkProject(const std::string& albumFolder, const std::string& aesPath, ProjectLink& link);

enum class LinkState {
    Found, ///< At its relative or absolute path.
    Moved, ///< Not where it was, and exactly one proven match in a search that looked everywhere and read every
           ///< folder it met: path is that match.
    Ambiguous, ///< Several proven matches, only clues, or one proven match in a search that could not read or reach
               ///< everything: ask which, candidates lists them.
    Missing,   ///< Nowhere in the places searched.
};

struct Resolution {
    LinkState state = LinkState::Missing;
    std::string path;                    ///< Found or Moved: where it is now.
    std::vector<std::string> candidates; ///< Ambiguous: the files to choose from, in a stable order.
    bool nameOnly = false;               ///< Ambiguous: the candidates only share the name; nothing else matched.
    bool unproven =
        false;            ///< Ambiguous: the candidates share clues (version ids, a fingerprint) but nothing proves it.
    bool changed = false; ///< Found: the file at the stored place is not the one linked (re-exported, replaced).
    /// Found and not changed: it matched on size and fingerprint, but it was too large for what was left to read, so
    /// its hash was not checked. A re-export that changed only the middle of the file would not show.
    bool unverified = false;
    /// Project, Found or Moved: the project at path has no Versions folder, so its mixes did not move. Ambiguous:
    /// at least one candidate has none; ask versionsMissing() about the one chosen.
    bool mixesMissing = false;
    /// Folders the search could not read (or not wholly): a match may be there, so a match it did prove is only
    /// offered.
    std::vector<std::string> unreadable;
    /// The search stopped at a limit (entries walked, folders deeper than kSearchDepth, or bytes read to prove
    /// matches) before it had looked everywhere. A match it did prove is then only offered, since another may be in
    /// what it did not reach.
    bool truncated = false;
};

/// The folders searched for a moved file, in order, existing ones only, each once.
std::vector<std::string> searchRoots(const std::string& albumFolder, const PathLink& link,
                                     const std::vector<std::string>& extraRoots);

/// @p proofBytes caps what the search reads to prove its matches; tests pass a small one to reach the limit.
Resolution resolveFile(const std::string& albumFolder, const FileLink& link,
                       const std::vector<std::string>& extraRoots = {}, uint64_t proofBytes = kProofBytes);
Resolution resolveProject(const std::string& albumFolder, const ProjectLink& link,
                          const std::vector<std::string>& extraRoots = {}, uint64_t proofBytes = kProofBytes);

/// True when @p link had versions and the project file at @p aesPath has no Versions folder beside it: its mixes
/// did not come with it. For the candidate chosen from an Ambiguous result.
bool versionsMissing(const ProjectLink& link, const std::string& aesPath);

/// Points a link at its new place: the same as linkFile / linkProject, so a relink keeps identity the same way.
bool relinkFile(const std::string& albumFolder, FileLink& link, const std::string& newPath);
bool relinkProject(const std::string& albumFolder, ProjectLink& link, const std::string& newPath);

/// Absolute path of a relative album path ("lyrics/03 Night Shift.md").
std::string inAlbum(const std::string& albumFolder, const std::string& rel);

} // namespace Albums
} // namespace Aestra
