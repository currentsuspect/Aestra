// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AlbumLinks.h"
#include "AlbumShelf.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Aestra {
namespace Albums {

/**
 * @brief What an album's page shows and changes: its songs in order, each with its stage, its mix and what is attached
 * (owner approved the drawing 24 Dec 2026). It reads projects, their Versions and sound headers, and writes files, so
 * the page runs all of it on its own worker, never on the UI thread.
 */

/// A project or a sound as a person picks it: its newest mix and how long it runs.
struct Song {
    std::string file;
    std::string name;
    bool project = false;
    std::string badge;       ///< The mix that plays, "v7". Empty for a sound, or a project that was never bounced.
    std::string audio;       ///< What plays: the mix, or the sound itself. Empty when there is nothing to play yet.
    double seconds = 0.0;
    uint64_t modifiedMs = 0;
};
/// @p pinned is the version whose mix plays; empty takes the newest one.
Song describe(const std::string& file, uint64_t modifiedMs = 0, const std::string& pinned = {});

struct Row {
    std::string id;
    std::string title;
    std::string stage;   ///< As stored: one of statuses(), or the producer's own words.
    bool found = false;  ///< Its project or sound is where the album last saw it.
    bool linked = false; ///< It has a project or a sound at all.
    Song song;           ///< Filled in when found.
    bool lyrics = false;
    bool notes = false;
    size_t files = 0;    ///< Other files attached to it.
};
struct View {
    LoadState state = LoadState::Missing;
    std::string error;
    std::string folder;
    std::string name;
    std::string kind;
    std::string cover;
    bool readOnly = false;
    std::vector<Row> rows;
    std::string notes; ///< The text of notes/Album.md.
    double seconds = 0.0;
    size_t done = 0;
};
View readAlbum(const std::string& folder);

/// "Mixing" for "mixing"; the producer's own stage as typed.
std::string stageName(const std::string& stage);

/// Each loads the album, changes one thing and saves it. They refuse an album that is damaged or from a newer Aestra.
Outcome moveSong(const std::string& folder, const std::string& id, size_t to);
Outcome setStage(const std::string& folder, const std::string& id, const std::string& stage);
Outcome renameSong(const std::string& folder, const std::string& id, const std::string& title);
/// Takes the song off the album. Its project, lyrics and notes files stay where they are.
Outcome removeSong(const std::string& folder, const std::string& id);
Outcome setCover(const std::string& folder, const std::string& picture);
Outcome saveAlbumNotes(const std::string& folder, const std::string& text);

/// Looks for a song whose project or sound has moved, in the places AlbumLinks searches plus @p extraRoots.
Resolution findSong(const std::string& folder, const std::string& id, const std::vector<std::string>& extraRoots);
/// Points the song at @p file, chosen by the producer or proven by findSong.
Outcome relinkSong(const std::string& folder, const std::string& id, const std::string& file);

} // namespace Albums
} // namespace Aestra
