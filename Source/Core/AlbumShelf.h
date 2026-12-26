// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AlbumModel.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Aestra {
namespace Albums {

/**
 * @brief What the Albums page in Audition reads and does (owner approved the drawings 24 Dec 2026): the list of the
 * producer's albums, making one, putting a song on one, and the songs not on any album yet.
 *
 * The list of albums is only an index (albums.json in the app's data folder). The album folders are the truth: an
 * album the index names but that is not on disk (a drive that is unplugged) stays listed, as missing.
 */

/// The index: album folders, newest first. A missing file gives an empty list; @p damaged tells a file that is there
/// but cannot be read, which a save must not replace without keeping it.
std::vector<std::string> readIndex(const std::string& indexFile, bool* damaged = nullptr);
/// Puts @p albumFolder first in the index, once. False if it could not be saved.
bool addToIndex(const std::string& indexFile, const std::string& albumFolder);
/// Takes @p albumFolder out of the index. The album's folder is not touched.
bool removeFromIndex(const std::string& indexFile, const std::string& albumFolder);

/// One cover on the Albums page.
struct Card {
    std::string folder;
    std::string name;
    std::string kind;
    std::string cover; ///< Absolute path of the cover picture; empty when Aestra draws one.
    size_t songs = 0;
    size_t done = 0;
    LoadState state = LoadState::Missing; ///< Anything but Ok or Newer: the page says so on the card.
    std::string error;
};
std::vector<Card> cards(const std::vector<std::string>& folders);

/// The switch above the covers. "Tapes" holds mixtapes and beat tapes; a kind the producer typed is under All only.
enum class Filter { All, Albums, EPs, Singles, Tapes };
bool matches(Filter filter, const std::string& kind);
/// "Album", "EP", "Mixtape", "Beat tape", "Single", or the producer's own word as typed.
std::string kindName(const std::string& kind);

/// Where a new album called @p name goes inside @p albumsRoot: a folder that is not there yet ("Night Shift 2").
std::string newAlbumFolder(const std::string& albumsRoot, const std::string& name);

struct Outcome {
    bool ok = false;
    std::string error;
    std::string folder;
    std::vector<std::string> skipped; ///< Picked files that could not be read, by name; the rest are on the album.
};
/// Makes an album in @p folder from what the New album page holds. @p picks are project (.aes) or sound files in track
/// order; they are linked where they are. @p coverFile may be empty. The index gains the album only once it exists.
Outcome createFrom(const std::string& indexFile, const std::string& folder, const std::string& name,
                   const std::string& kind, const std::string& coverFile, const std::vector<std::string>& picks);

/// Puts a project or a sound at the end of the album in @p folder. A song already on it is refused, not doubled.
Outcome addSong(const std::string& folder, const std::string& file);

/// A project Aestra knows about (the Open Project browser's list).
struct KnownProject {
    std::string path;
    std::string name;
    uint64_t modifiedMs = 0;
};
/// The known projects no album links to, newest first, each once.
std::vector<KnownProject> looseSongs(const std::vector<KnownProject>& known, const std::vector<std::string>& albumFolders);

} // namespace Albums
} // namespace Aestra
