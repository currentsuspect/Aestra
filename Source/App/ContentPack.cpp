// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "ContentPack.h"

#include "AestraLog.h"
#include "UpdateInstall.h"

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>
#include <vector>

namespace Aestra {

namespace fs = std::filesystem;

namespace {
constexpr const char* kPackPath = "aestra-pack:/";
constexpr const char* kProjectFile = "project.aes";

fs::path packFolder(const ContentPack& pack, const fs::path& aestraFolder) { return aestraFolder / "Packs" / pack.title; }

std::string readText(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

/// The files a pack's project names, as written after kPackPath.
std::vector<std::string> packFiles(const std::string& project) {
    const std::string prefix = kPackPath;
    std::vector<std::string> files;
    for (size_t at = project.find(prefix); at != std::string::npos; at = project.find(prefix, at)) {
        at += prefix.size();
        files.push_back(project.substr(at, project.find('"', at) - at));
    }
    return files;
}

std::string jsonEscaped(const std::string& text) {
    std::string out;
    for (const char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out;
}
} // namespace

const ContentPack& demoSongPack() {
    static const ContentPack pack{"red-sunflower", "1.0.0", "Red Sunflower", "8e85076d8ceca98d20a4e9f17e8f0d9f7a8553387367b4128995bfa5fae69704", 12677060};
    return pack;
}

std::string contentPackUrl(const ContentPack& pack, const std::string& baseUrl) {
    std::string base = baseUrl;
    while (!base.empty() && base.back() == '/') base.pop_back();
    return base + "/packs/" + pack.id + "/" + pack.version + "/" + pack.id + "-" + pack.version + ".tar.gz";
}

fs::path aestraDocumentsFolder() {
#ifdef _WIN32
    const char* home = std::getenv("USERPROFILE");
#else
    const char* home = std::getenv("HOME");
#endif
    return home && *home ? fs::path(home) / "Documents" / "Aestra" : fs::path();
}

fs::path installedPackProject(const ContentPack& pack, const fs::path& aestraFolder) {
    const fs::path folder = packFolder(pack, aestraFolder), project = folder / kProjectFile;
    std::error_code ec;
    if (aestraFolder.empty() || !fs::is_regular_file(project, ec)) return {};
    for (const auto& file : packFiles(readText(project)))
        if (!fs::is_regular_file(folder / file, ec)) return {};
    return project;
}

ContentPackResult installContentPack(License::IHttpTransport& transport, const std::string& baseUrl, const ContentPack& pack,
                                     const fs::path& aestraFolder, const License::DownloadProgress& progress) {
    using Status = ContentPackResult::Status;
    const auto failed = [](std::string why) { return ContentPackResult{Status::Failed, std::move(why)}; };
    if (aestraFolder.empty() || pack.size == 0 || pack.sha256.size() != 64) return failed(pack.title + " is not available yet.");

    const fs::path folder = packFolder(pack, aestraFolder);
    const fs::path work = folder.parent_path() / ("." + pack.id + "-download"); // same disk, so the last step is a rename
    License::UpdateConfig config; // the public channel: no founder key is ever attached
    config.baseUrl = baseUrl;
    config.channel = "stable";
    License::UpdateManifest manifest;
    manifest.url = contentPackUrl(pack, baseUrl);
    manifest.sha256 = pack.sha256;
    manifest.size = pack.size;
    const auto got = License::downloadUpdatePackage(transport, config, manifest, work.string(), progress);
    if (got.status != License::DownloadStatus::Ok) Log::warning("[Packs] " + pack.id + ": " + got.detail);
    switch (got.status) {
    case License::DownloadStatus::Ok: break;
    case License::DownloadStatus::Cancelled: return {Status::Cancelled, {}};
    case License::DownloadStatus::NetworkError: return {Status::Offline, {}};
    case License::DownloadStatus::DiskError: return failed(pack.title + " could not be saved. Check that the disk has room.");
    default: return failed(pack.title + " did not arrive as it should, so it was thrown away. Try again later.");
    }

    std::string why;
    const fs::path staged = work / "unpacked";
    if (!License::extractUpdatePackage(got.path, staged.string(), kProjectFile, &why)) {
        Log::warning("[Packs] " + pack.id + " could not be unpacked: " + why);
        return failed(pack.title + " could not be unpacked. Check that the disk has room.");
    }
    std::error_code ec;
    if (fs::exists(folder, ec)) { // an incomplete copy, or a folder of theirs with this name: kept, never deleted
        fs::path aside;
        for (int n = 1; aside.empty() || fs::exists(aside, ec); ++n)
            aside = folder.parent_path() / (pack.title + " (old " + std::to_string(n) + ")");
        fs::rename(folder, aside, ec);
    }
    if (!ec) fs::rename(staged, folder, ec);
    if (ec) return failed(pack.title + " could not be saved. Check that the disk has room.");
    fs::remove_all(work, ec); // ours: the download and the empty staging folder
    return {Status::Ok, {}};
}

fs::path packProjectCopy(const ContentPack& pack, const fs::path& aestraFolder, std::string& error) {
    const fs::path copy = aestraFolder / "Projects" / (pack.title + ".aes");
    std::error_code ec;
    if (fs::is_regular_file(copy, ec)) return copy; // theirs, with whatever they changed

    std::string text = readText(installedPackProject(pack, aestraFolder));
    const std::string from = kPackPath, to = jsonEscaped(packFolder(pack, aestraFolder).generic_string()) + "/";
    for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) text.replace(at, from.size(), to);

    fs::create_directories(copy.parent_path(), ec);
    const fs::path part = copy.string() + ".part";
    std::ofstream out(part, std::ios::binary | std::ios::trunc);
    out << text;
    out.close();
    if (!text.empty() && out) fs::rename(part, copy, ec);
    if (text.empty() || !out || ec) {
        fs::remove(part, ec);
        error = pack.title + " could not be saved. Check that the disk has room.";
        return {};
    }
    return copy;
}

} // namespace Aestra
