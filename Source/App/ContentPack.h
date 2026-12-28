// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// ContentPack — sounds and projects Aestra offers but does not ship (owner, 22 Dec 2026; FD-77: Aestra stays small).
// The first one is the demo song. A pack is one .tar.gz on update.aestra.studio/packs/<id>/<version>/<file>, fetched
// once when someone asks for it, through the update client's download + SHA-256 check (resumable). Its size and hash are
// pinned here, so the host cannot hand us something else.
//
//   <Documents>/Aestra/Packs/<title>/           the pack: its sounds, and its project if it has one
//   <Documents>/Aestra/Projects/<title>.aes     the person's own copy of that project; the pack's stays as it came
//
// A pack's project names its sounds as "aestra-pack:/Sounds/x.wav" (tools/content/make_pack.py writes it); the copy
// gets their real place on this computer. installContentPack blocks: call it from a worker thread.

#include "HttpTransport.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace Aestra {

struct ContentPack {
    std::string id;      ///< "red-sunflower"
    std::string version; ///< "1.0.0"
    std::string title;   ///< the folder and project name people see
    std::string sha256;  ///< lower-case hex, pinned
    uint64_t size = 0;   ///< bytes, pinned
};

struct ContentPackResult {
    enum class Status { Ok, Cancelled, Offline, Failed } status = Status::Failed;
    std::string error; ///< one plain sentence when Failed
};

/// The demo song this build offers.
const ContentPack& demoSongPack();

/// https://update.aestra.studio/packs/<id>/<version>/<id>-<version>.tar.gz
std::string contentPackUrl(const ContentPack& pack, const std::string& baseUrl);

/// <Documents>/Aestra for this person; empty when the system does not say where home is.
std::filesystem::path aestraDocumentsFolder();

/// The pack's project if the pack is on disk with every sound it names; empty when any of it is missing.
std::filesystem::path installedPackProject(const ContentPack& pack, const std::filesystem::path& aestraFolder);

/// Download, check and unpack. An interrupted download continues next time; nothing half-installed is ever left.
ContentPackResult installContentPack(License::IHttpTransport& transport, const std::string& baseUrl,
                                     const ContentPack& pack, const std::filesystem::path& aestraFolder,
                                     const License::DownloadProgress& progress = nullptr);

/// The person's own copy of the pack's project, made the first time and theirs from then on. Empty, with @p error set,
/// when it cannot be written.
std::filesystem::path packProjectCopy(const ContentPack& pack, const std::filesystem::path& aestraFolder, std::string& error);

} // namespace Aestra
