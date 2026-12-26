// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AlbumShelf.h"

#include <functional>
#include <string>
#include <vector>

namespace Aestra {

/// What the album pages need from the app. Pickers answer on the UI thread, and not at all when they are cancelled.
struct AuditionAlbumsHooks {
    using Picked = std::function<void(const std::string&)>;
    std::string indexFile;  ///< albums.json in the app's data folder; empty = no albums here
    std::string albumsRoot; ///< where new albums go: "Music/Aestra Albums"
    /// Called on the UI thread; the function it returns lists the projects Aestra knows, on a worker.
    std::function<std::function<std::vector<Albums::KnownProject>()>()> knownProjects;
    std::vector<std::string> searchRoots; ///< more places to look for a song that moved
    std::function<void(Picked)> pickPicture, pickFolder, pickProject, pickSound;
    std::function<void(const std::string&)> openProject;
};

} // namespace Aestra
