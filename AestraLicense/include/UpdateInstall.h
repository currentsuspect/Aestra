// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Getting an update onto the disk, safely, before anything is replaced:
//
//   download   resumable, to a ".part" file beside the final name; accepted only when its size AND SHA-256 match the signed
//              feed (the feed's signature covers both, so a package that matches them is the one we published)
//   extract    into a staging folder: no symlinks, nothing outside the folder, the main program present
//
// Nothing here touches the installed copy. The swap is the updater program's job (tools/updater).

#include "HttpTransport.h"
#include "UpdateClient.h"

#include <string>
#include <vector>

namespace Aestra {
namespace License {

enum class DownloadStatus {
    Ok,
    Cancelled,     ///< stopped by the user; the part file stays so the next try resumes
    Unauthorized,  ///< the host refused the founder key
    NetworkError,  ///< could not finish; the part file stays so the next try resumes
    SizeMismatch,  ///< finished, but not the size the feed promised: deleted
    HashMismatch,  ///< finished, but not the file the feed promised: deleted
    DiskError,     ///< no room, or cannot write
    BadConfig,     ///< not https / not the update host / no founder key / an unsafe file name: nothing was requested
};

struct DownloadOutcome {
    DownloadStatus status = DownloadStatus::NetworkError;
    std::string path;    ///< the finished package when status == Ok
    std::string detail;  ///< short, for the log and the page
};

/// Lower-case hex SHA-256 of a file; empty (and @p error set) if it cannot be read.
std::string sha256FileHex(const std::string& path, std::string* error = nullptr);

/// The package's file name: the last part of its URL, only if it is a plain safe name; empty otherwise.
std::string updatePackageFileName(const UpdateManifest& manifest);

/// Download (or finish downloading) the package into @p directory and verify it.
DownloadOutcome downloadUpdatePackage(IHttpTransport& transport, const UpdateConfig& config, const UpdateManifest& manifest,
                                      const std::string& directory, const DownloadProgress& progress = nullptr);

/// Unpack a .zip or .tar.gz into @p stagingDir (replaced if it exists) and check it. A single wrapping folder is
/// stripped. @p executableName must be there afterwards. False, with @p error set, leaves nothing half-staged.
bool extractUpdatePackage(const std::string& packagePath, const std::string& stagingDir, const std::string& executableName,
                          std::string* error);

// ---- Where things live, and handing over to the updater -------------------------------------------------------------

/// This process's id: what the updater waits on.
long currentProcessId();

/// The folder the update replaces, and the sibling folders the swap uses (same disk, so a rename is possible).
struct UpdateLayout {
    std::string downloadDir;      ///< where packages are downloaded (any folder the user can write)
    std::string appDir;           ///< the installed copy: the folder holding the running program
    std::string executableName;   ///< "Aestra" or "Aestra.exe"
    std::string updaterName;      ///< "AestraUpdater" or "AestraUpdater.exe", next to the program
    std::string stagedDir() const { return appDir + ".new"; }
    std::string backupDir() const { return appDir + ".old"; }
};

/// Absolute path of the running program (empty if the system will not say).
std::string currentExecutablePath();

/// Whether the updater's note about the last update (its "appDir", @p noteAppDir) is for the copy of Aestra running from
/// @p appDir. A copy anywhere else, such as the AppImage beside an installed Aestra, must leave the note alone: it is
/// the updated copy's to report and to act on. A note with no folder comes from an older updater and is read as before.
bool updateResultIsForApp(const std::string& noteAppDir, const std::string& appDir);

/// The file name of the updater's note for the install in @p appDir: "last-update-<16 hex>.json", one per install
/// folder, so two copies of Aestra on one account (an installed one and the AppImage) never share a note. An empty
/// folder gives the older shared name, "last-update.json".
std::string updateResultFileName(const std::string& appDir);

/// Whether this install can replace itself: the folder and the one above it can be written. False sets @p why in words
/// a person can act on. (No elevation is ever attempted.)
bool installLocationWritable(const std::string& appDir, std::string* why);

/// Start a program that outlives this one: its own session, no console, no inherited descriptors. On Windows it works in
/// the folder it is in, never in ours: Windows won't rename a folder that any program is working in, and Aestra works in
/// the folder an update replaces.
bool launchDetached(const std::string& program, const std::vector<std::string>& args, std::string* error);

/// Copy the updater to a temporary folder (it must not be one of the files being replaced) and start it. It waits for
/// process @p pid to exit, swaps the staged copy in, starts the new version and writes @p resultFile.
bool launchUpdater(const UpdateLayout& layout, const std::string& resultFile, const std::string& fromVersion,
                   const std::string& toVersion, long pid, std::string* error);

} // namespace License
} // namespace Aestra
