// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Collect and save (FD-114): a folder of its own for a song, holding the project and a copy of every audio file it
// uses, so it can be moved, backed up or sent. The files that were there stay where they are. The loader looks in the
// same Samples folder for a file that is not where it was (ProjectAssets::locateAssets). Header-only, no UI; the
// copying belongs on a background thread.

#include "ProjectAssetPaths.h"
#include "ProjectIdentity.h"
#include "ProjectSerializer.h"

#include <atomic>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <vector>

namespace Aestra {
namespace CollectAndSave {

struct Result {
    bool ok{false};
    std::string error;                ///< for the producer, when !ok
    std::string projectFile;          ///< the collected project
    size_t files{0};                  ///< audio files copied
    uintmax_t bytes{0};
    std::vector<std::string> missing; ///< files the song names that are not on disk (nothing to copy)
};

/// `folder`, or "folder 2", "folder 3" … when that is taken: what is there is never written into.
inline std::filesystem::path freeName(const std::filesystem::path& folder) {
    std::error_code ec;
    if (!std::filesystem::exists(folder, ec)) return folder;
    for (int n = 2;; ++n) {
        auto next = folder;
        next += " " + std::to_string(n);
        if (!std::filesystem::exists(next, ec)) return next;
    }
}

/// Collect the project in @p contents (what a save would write) into <where>/<name>/. @p projectPath is what the
/// song's relative paths are relative to; empty for one never saved. The folder appears only once it is complete.
inline Result collect(const std::string& contents, const std::string& projectPath, const std::filesystem::path& where,
                      const std::string& name, const std::atomic<bool>* cancelled = nullptr) {
    namespace fs = std::filesystem;
    Result result;
    std::error_code ec;
    bool consumedAll = false;
    JSON root = JSON::parseStrict(contents, consumedAll);
    if (!root.isObject() || !consumedAll) {
        result.error = "the project could not be read";
        return result;
    }

    const auto isCancelled = [cancelled]() { return cancelled && cancelled->load(std::memory_order_relaxed); };
    if (isCancelled()) {
        result.error = "it was cancelled";
        return result;
    }
    fs::create_directories(where, ec);
    const fs::path target = freeName(where / name);
    // Made here or not used: create_directory says so in one step, where another Aestra could pick the same name.
    fs::path building;
    for (int tries = 0; tries < 20; ++tries) {
        building = target;
        building += ".collecting";
        building = freeName(building);
        if (fs::create_directory(building, ec) || ec) break;
        building.clear();
    }
    if (ec || building.empty()) {
        result.error = "a folder could not be made in " + where.string();
        return result;
    }
    const auto fail = [&](const std::string& why) {
        std::error_code ignored;
        fs::remove_all(building, ignored); // made by this call, under a name nothing else had
        result.error = why;
        return result;
    };
    if (!fs::create_directory(building / ProjectAssets::kSamplesFolder, ec) || ec)
        return fail("a folder could not be made in " + where.string());

    std::map<std::string, std::string> collected; // resolved file -> its new stored path
    std::set<std::string> taken;                  // names used, in lower case: Windows and macOS see one file
    std::set<std::string> missing;
    std::set<std::string> sourcePaths;            // as stored in the new project: the loader keeps one source per path
    std::string problem;
    const auto soundFor = [&](const std::string& stored) {
        const fs::path file = ProjectAssets::locateAsset(projectPath, stored);
        std::error_code e;
        // Only sounds are taken along: a song from someone else could name any file here, and this folder is made to be sent.
        const bool sound = !file.empty() && ProjectAssets::hasDecodableAudioExtension(file) && fs::is_regular_file(file, e);
        return sound ? file : fs::path{};
    };
    // A missing file is looked for by name in the new Samples folder, so no other sound may take that name.
    ProjectAssets::forEachAudioPath(root, [&](const std::string& stored, bool) {
        if (soundFor(stored).empty()) {
            missing.insert(stored);
            taken.insert(ProjectAssets::lowerCase(ProjectAssets::fileNameOf(stored)));
        }
        return stored;
    });
    const auto storedAs = [&](std::string path, bool source) {
        while (source && !sourcePaths.insert(path).second) path = ProjectAssets::sameFileOtherwise(path);
        return path;
    };
    ProjectAssets::forEachAudioPath(root, [&](const std::string& stored, bool source) -> std::string {
        if (!problem.empty()) return stored;
        const fs::path file = soundFor(stored);
        if (file.empty()) return stored;
        std::error_code e;
        const std::string key = file.string();
        if (const auto done = collected.find(key); done != collected.end()) return storedAs(done->second, source);
        if (isCancelled()) {
            problem = "it was cancelled";
            return stored;
        }
        std::string fileName = file.filename().string();
        for (int n = 2; !taken.insert(ProjectAssets::lowerCase(fileName)).second; ++n)
            fileName = file.stem().string() + " " + std::to_string(n) + file.extension().string();
        const fs::path copy = building / ProjectAssets::kSamplesFolder / fileName;
        const auto size = fs::file_size(file, e);
        if (e || !fs::copy_file(file, copy, e) || e || fs::file_size(copy, e) != size) {
            problem = file.filename().string() + " could not be copied" + (e ? " (" + e.message() + ")" : "");
            return stored;
        }
        ++result.files;
        result.bytes += size;
        collected[key] = std::string(ProjectAssets::kSamplesFolder) + "/" + fileName;
        return storedAs(collected[key], source);
    });
    if (!problem.empty()) return fail(problem);
    result.missing.assign(missing.begin(), missing.end());

    root.set(ProjectIdentity::kKey, JSON(ProjectIdentity::generate())); // a copy is a project of its own, as in Save a copy
    ProjectSerializer::stampIntegrity(root);
    {
        std::ofstream out(building / (name + ".aes"), std::ios::binary | std::ios::trunc);
        out << root.toString(2);
        out.close();
        if (!out) return fail("the project could not be written");
    }
    if (isCancelled()) return fail("it was cancelled");
    fs::rename(building, target, ec);
    if (ec) return fail("the folder could not be finished (" + ec.message() + ")");
    result.projectFile = (target / (name + ".aes")).string();
    result.ok = true;
    return result;
}

/// What to tell the producer.
inline std::string message(const Result& r) {
    if (!r.ok) return "Collect and save stopped: " + r.error + ".";
    const auto count = [](size_t n) { return std::to_string(n) + (n == 1 ? " file" : " files"); };
    std::string text = "Collected into " + std::filesystem::path(r.projectFile).parent_path().filename().string() + ": " +
                       (r.files ? count(r.files) + ", " + std::to_string((r.bytes + 999'999) / 1'000'000) + " MB." : "no audio files.");
    if (!r.missing.empty()) text += " " + count(r.missing.size()) + " could not be found.";
    return text;
}

} // namespace CollectAndSave
} // namespace Aestra
