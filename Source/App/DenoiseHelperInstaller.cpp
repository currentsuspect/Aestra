// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "DenoiseHelperInstaller.h"

#include "AestraLog.h"
#include "UpdateInstall.h"

#include <filesystem>

#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace Aestra {

namespace fs = std::filesystem;

DenoiseHelperAsset denoiseHelperAssetForThisPlatform() {
    DenoiseHelperAsset asset;
#if defined(__linux__) && defined(__x86_64__)
    asset.name = "deep-filter-0.5.6-x86_64-unknown-linux-musl";
    asset.sha256 = "70775e251eee44c0f2451a1e833326cf8bcbbe304d3e7cd12851e6fce72ef7da";
    asset.size = 36417296;
#endif
    // Windows (-x86_64-pc-windows-msvc.exe) and macOS: pinned when the process launcher supports them.
    return asset;
}

std::string denoiseUnavailableReason() {
    if (denoiseHelperAssetForThisPlatform().name.empty())
        return "Denoise is not available on this system yet.";
    return {};
}

std::string denoiseHelperUrl(const DenoiseHelperAsset& asset, const std::string& baseUrl) {
    std::string base = baseUrl;
    while (!base.empty() && base.back() == '/')
        base.pop_back();
    return base + "/tools/deep-filter/0.5.6/" + asset.name;
}

uint64_t denoiseHelperDownloadBytes() {
    return denoiseHelperAssetForThisPlatform().size;
}

std::string verifiedStoredHelper(const DenoiseHelperAsset& expected, const std::string& storagePath) {
    std::error_code ec;
    if (storagePath.empty() || !fs::is_regular_file(storagePath, ec))
        return {};
    std::string why;
    if (fs::file_size(storagePath, ec) == expected.size &&
        License::sha256FileHex(storagePath, &why) == expected.sha256) {
#ifndef _WIN32
        ::chmod(storagePath.c_str(), 0755);
#endif
        return storagePath;
    }
    Log::warning("[Denoise] the stored helper is not the pinned build; removing it");
    fs::remove(storagePath, ec);
    return {};
}

DenoiseInstallResult installDenoiseHelper(License::IHttpTransport& transport, const std::string& baseUrl,
                                          const DenoiseHelperAsset& asset, const std::string& storagePath,
                                          const License::DownloadProgress& progress) {
    DenoiseInstallResult result;
    if (asset.name.empty() || asset.size == 0 || asset.sha256.size() != 64 || storagePath.empty()) {
        result.error = "Denoise is not available on this system yet.";
        return result;
    }
    const fs::path finalPath(storagePath);
    const fs::path downloadDir = finalPath.parent_path() / "download";

    License::UpdateConfig config; // the public channel: no founder key is ever attached
    config.baseUrl = baseUrl;
    config.channel = "stable";
    License::UpdateManifest manifest;
    manifest.url = denoiseHelperUrl(asset, baseUrl);
    manifest.sha256 = asset.sha256;
    manifest.size = asset.size;

    const License::DownloadOutcome got =
        License::downloadUpdatePackage(transport, config, manifest, downloadDir.string(), progress);
    switch (got.status) {
    case License::DownloadStatus::Ok:
        break;
    case License::DownloadStatus::Cancelled:
        result.error = "The Denoise download was cancelled.";
        return result;
    case License::DownloadStatus::NetworkError:
    case License::DownloadStatus::Unauthorized:
        Log::warning("[Denoise] download failed: " + got.detail);
        result.error = "Denoise could not download its helper. Check your connection and try again.";
        return result;
    case License::DownloadStatus::SizeMismatch:
    case License::DownloadStatus::HashMismatch:
        Log::warning("[Denoise] download refused (" + got.detail + ")");
        result.error = "The Denoise download was not the file it should be, so it was thrown away.";
        return result;
    case License::DownloadStatus::DiskError:
        result.error = "Denoise could not save its helper (is the disk full?).";
        return result;
    case License::DownloadStatus::BadConfig:
        Log::warning("[Denoise] download refused: " + got.detail);
        result.error = "Denoise could not download its helper.";
        return result;
    }

    std::error_code ec;
    fs::create_directories(finalPath.parent_path(), ec);
    fs::remove(finalPath, ec);
    fs::rename(got.path, finalPath, ec);
    if (ec) {
        result.error = "Denoise could not save its helper (is the disk full?).";
        return result;
    }
#ifndef _WIN32
    ::chmod(storagePath.c_str(), 0755); // after the hash matched, never before
#endif
    fs::remove(downloadDir, ec);
    result.ok = true;
    result.path = storagePath;
    return result;
}

} // namespace Aestra
