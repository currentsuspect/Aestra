// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// ProjectBrowserModelTest: pure listing/filtering/recent logic for the Open Project browser (#19).

#include "ProjectBrowserModel.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace Aestra;

namespace {
int g_failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << "  " << (ok ? "PASS " : "FAIL ") << what << "\n";
    if (!ok)
        ++g_failures;
}

std::filesystem::path makeTempDir() {
    std::error_code ec;
    auto base = std::filesystem::temp_directory_path(ec) / "aestra-project-browser-test";
    std::filesystem::remove_all(base, ec);
    std::filesystem::create_directories(base, ec);
    return base;
}

void touch(const std::filesystem::path& p) {
    std::ofstream out(p, std::ios::binary);
    out << "x";
}

std::vector<std::string> names(const std::vector<ProjectBrowserRow>& rows) {
    std::vector<std::string> out;
    for (const auto& r : rows)
        out.push_back(r.name);
    return out;
}

bool caseInsensitiveSorted(const std::vector<ProjectBrowserRow>& rows) {
    auto lower = [](std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    };
    for (std::size_t i = 1; i < rows.size(); ++i)
        if (lower(rows[i - 1].name) > lower(rows[i].name))
            return false;
    return true;
}
} // namespace

int main() {
    const auto tmp = makeTempDir();
    std::error_code ec;

    std::cout << "[1] listing: folders first, case-insensitive, projects only, dot-folders skipped\n";
    {
        std::filesystem::create_directories(tmp / "Beats", ec);
        std::filesystem::create_directories(tmp / "apple", ec);
        std::filesystem::create_directories(tmp / "Chorus", ec);
        std::filesystem::create_directories(tmp / ".hidden", ec);
        std::filesystem::create_directories(tmp / "kick.wav", ec); // a folder named like a sample is still a folder
        touch(tmp / "kick.wav");                                   // file named .wav excluded... can't share name
        std::filesystem::remove(tmp / "kick.wav");                 // remove the file; keep folder named kick.wav
    }
    // Rebuild cleanly.
    {
        std::filesystem::remove_all(tmp, ec);
        std::filesystem::create_directories(tmp / "Beats", ec);
        std::filesystem::create_directories(tmp / "apple", ec);
        std::filesystem::create_directories(tmp / "Chorus", ec);
        std::filesystem::create_directories(tmp / ".hidden", ec);
        touch(tmp / "my beat.aes");
        touch(tmp / "Other.AES");
        touch(tmp / "song.aestra");
        touch(tmp / "old.madproj");
        touch(tmp / "notes.txt");
        touch(tmp / "kick.wav");
        touch(tmp / ".secret.aes"); // hidden FILE with project extension: only dot-folders are skipped
    }
    std::string error;
    auto rows = listProjectFolder(tmp, error);
    check(error.empty(), "no error on a readable folder");
    // folders
    std::vector<ProjectBrowserRow> folders, projects;
    for (const auto& r : rows)
        (r.isFolder ? folders : projects).push_back(r);
    check(!folders.empty() && caseInsensitiveSorted(folders), "folders sorted case-insensitively");
    check(!projects.empty() && caseInsensitiveSorted(projects), "projects sorted case-insensitively");
    check(std::is_partitioned(rows.begin(), rows.end(), [](const ProjectBrowserRow& r) { return r.isFolder; }) &&
              !rows.empty() && rows.front().isFolder,
          "folders come before projects");
    auto namePresent = [&](const std::string& n, bool folder) {
        for (const auto& r : rows)
            if (r.name == n && r.isFolder == folder)
                return true;
        return false;
    };
    check(namePresent("Beats", true) && namePresent("apple", true) && namePresent("Chorus", true), "folders listed");
    check(!namePresent(".hidden", true), "hidden dot-folders skipped");
    check(namePresent("my beat", false), "includes .aes");
    check(namePresent("Other", false), "includes .AES (upper-case extension)");
    check(namePresent("song", false), "includes .aestra");
    check(namePresent("old", false), "includes .madproj");
    check(!namePresent("kick", false), "excludes .wav");
    check(!namePresent("notes", false), "excludes .txt");
    check(!namePresent("kick.wav", false), "no .wav project row");
    // project name shown without extension
    check(namePresent("my beat", false) && !namePresent("my beat.aes", false), "project name shown without extension");

    std::cout << "[2] search filters the current list, case-insensitive, name substring, empty query returns all\n";
    std::vector<ProjectBrowserRow> sample = {ProjectBrowserRow{"my beat.aes", "/x/my beat.aes", false, {}},
                                             ProjectBrowserRow{"Beats", "/x/Beats", true, {}},
                                             ProjectBrowserRow{"kick", "/x/kick.wav", false, {}}};
    // name without extension variant (as listProjectFolder produces):
    sample[0].name = "my beat";
    auto hits = filterRows(sample, "BEAT");
    check(hits.size() == 2, "\"BEAT\" matches \"my beat\" and folder \"Beats\"");
    bool hasBeatFile = false, hasBeatFolder = false;
    for (const auto& h : hits) {
        if (h.name == "my beat" && !h.isFolder)
            hasBeatFile = true;
        if (h.name == "Beats" && h.isFolder)
            hasBeatFolder = true;
    }
    check(hasBeatFile && hasBeatFolder, "\"BEAT\" matches my beat + Beats");
    check(filterRows(sample, "").size() == sample.size(), "empty query returns all");
    check(filterRows(sample, "zzz").empty(), "no match returns empty");

    std::cout << "[3] recent rows: drop paths that no longer exist, keep order\n";
    const auto recentProject = tmp / "recent one.aes";
    const auto recentProject2 = tmp / "recent two.aes";
    touch(recentProject);
    touch(recentProject2);
    std::vector<std::string> recents = {recentProject2.string(), (tmp / "gone.aes").string(), recentProject.string(),
                                        ""};
    auto recent = recentRows(recents);
    check(recent.size() == 2, "non-existent and empty entries dropped");
    check(recent.size() == 2 && recent[0].path == recentProject2.string() && recent[1].path == recentProject.string(),
          "order preserved (newest first as given)");
    check(recent.size() == 2 && recent[0].name == "recent two" && recent[1].name == "recent one", "name shown");

    std::cout << "[3b] result limit counts eligible rows after filtering\n";
    {
        const auto crowded = tmp / "crowded";
        std::filesystem::create_directories(crowded, ec);
        for (int i = 0; i < 5000; ++i) touch(crowded / ("noise" + std::to_string(i) + ".wav"));
        touch(crowded / "Song.aes");
        std::string crowdedError;
        auto crowdedRows = listProjectFolder(crowded, crowdedError);
        bool foundProject = false;
        for (const auto& r : crowdedRows)
            if (!r.isFolder && r.name == "Song") foundProject = true;
        check(foundProject, "ineligible files do not consume the project-listing cap");
        check(crowdedRows.size() == 1, "only eligible rows returned");
    }

    std::cout << "[4] unreadable or missing folder: empty + error, no throw\n";
    try {
        std::string err2;
        auto missing = listProjectFolder(tmp / "no-such-folder", err2);
        check(missing.empty() && !err2.empty(), "missing folder returns empty and sets error");
        std::string err3;
        auto fileAsFolder = listProjectFolder(recentProject, err3);
        check(fileAsFolder.empty() && !err3.empty(), "a file as folder returns empty and sets error");
    } catch (...) {
        check(false, "listProjectFolder never throws");
    }

    std::filesystem::remove_all(tmp, ec);
    std::cout << (g_failures == 0 ? "ALL PASSED\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}
