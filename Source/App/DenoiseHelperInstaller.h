// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// DenoiseHelperInstaller — SPEC-030: getting DeepFilterNet's `deep-filter` program onto the disk, once, safely.
//
// It is not bundled (FD-77: Aestra stays small). The first Denoise downloads one pinned build from the update host's
// public tools path (no founder key), through the update client's download + SHA-256 check (AestraLicense
// UpdateInstall.h: resumable, size and hash must match, a mismatch deletes the file). The hash is pinned here, not
// read from the server, so a bad host cannot hand us a different program.
//
//   $XDG_DATA_HOME/Aestra/tools/deep-filter-0.5.6[.exe]      the stored copy (denoiseHelperStoragePath())
//
// Blocking: call from a worker thread. POSIX file modes only (Windows and macOS assets are pinned when the process
// launcher supports them).

#include "HttpTransport.h"

#include <cstdint>
#include <functional>
#include <string>

namespace Aestra {

struct DenoiseHelperAsset {
    std::string name;   ///< the file name on the host, e.g. deep-filter-0.5.6-x86_64-unknown-linux-musl
    std::string sha256; ///< lower-case hex, pinned
    uint64_t size = 0;
};

/// The pinned asset for this machine, or an empty name when Denoise's helper is not available here yet.
DenoiseHelperAsset denoiseHelperAssetForThisPlatform();

/// Why Denoise is off on this machine, in one plain sentence; empty when it is available.
std::string denoiseUnavailableReason();

/// https://update.aestra.studio/tools/deep-filter/0.5.6/<asset name>
std::string denoiseHelperUrl(const DenoiseHelperAsset& asset, const std::string& baseUrl);

/// Bytes the download will be (for the one-time question).
uint64_t denoiseHelperDownloadBytes();

struct DenoiseInstallResult {
    bool ok = false;
    std::string path;  ///< the executable, when ok
    std::string error; ///< one plain sentence, when not
};

/// The stored copy if it is there and is the pinned build; a stored copy that is not (damaged, or swapped) is deleted.
/// Empty when there is none. @p expected is the pin; @p storagePath where the copy lives.
std::string verifiedStoredHelper(const DenoiseHelperAsset& expected, const std::string& storagePath);

/// Download, verify and place the helper at @p storagePath (made executable). @p progress gets (bytes done, total) and
/// returns false to cancel. A hash mismatch deletes the download and refuses; no network leaves everything as it was.
DenoiseInstallResult installDenoiseHelper(License::IHttpTransport& transport, const std::string& baseUrl,
                                          const DenoiseHelperAsset& asset, const std::string& storagePath,
                                          const License::DownloadProgress& progress = nullptr);

} // namespace Aestra
