// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// ProjectBrowserModelTest: pure listing/filtering/recent logic for the Open Project browser (#19).

#include "ProjectBrowserModel.h"
#include "../../Source/Core/ProjectDocumentState.h"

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
        // Folders are listed only when they hold projects (13 Dec 2026), so each of these holds one.
        touch(tmp / "Beats" / "loop.aes");
        touch(tmp / "apple" / "a.aes");
        touch(tmp / "Chorus" / "c.aes");
        std::filesystem::create_directories(tmp / "Empty", ec);
        touch(tmp / "my beat.aes");
        touch(tmp / "Other.AES");
        touch(tmp / "song.aestra");
        touch(tmp / "old.madproj");
        touch(tmp / "notes.txt");
        touch(tmp / "kick.wav");
        touch(tmp / ".secret.aes"); // hidden dot-entries are skipped, files and folders alike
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
    check(!namePresent("Empty", true), "a folder with no projects is not listed");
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

    std::cout << "[5] a project and what it keeps beside it: one row (owner, 13 Dec 2026)\n";
    {
        // The real layout: saved without an extension, with versions, history and backups beside it.
        const auto dir = tmp / "Real";
        std::filesystem::create_directories(dir / "Song.takes", ec);
        std::filesystem::create_directories(dir / "Song.history", ec);
        std::filesystem::create_directories(dir / "Empty", ec);
        std::filesystem::create_directories(dir / "Packs", ec);
        touch(dir / "Packs" / "kick.wav");
        const auto write = [](const std::filesystem::path& p, const std::string& text) { std::ofstream(p, std::ios::binary) << text; };
        const std::string project = "{\n  \"arsenal\": {\n    \"nextId\": 2\n  },\n  \"version\": 4\n}\n";
        write(dir / "Song", project);
        write(dir / "Song.bak", project);
        write(dir / "Song.before-866-repair.bak", project);
        write(dir / "Song.takes" / "manifest.json",
              "{\"takes\":[{\"id\":\"a\",\"snapshotPath\":\"a.aes\"},{\"id\":\"b\",\"snapshotPath\":\"b.aes\"},{\"id\":\"c\",\"snapshotPath\":\"c.aes\"}]}");
        write(dir / "settings.json", "{\"version\": 1, \"tempo\": 120}");   // JSON with an extension: never a project
        write(dir / "Readme", "Notes about the album.\n");                     // no extension, not a project
        write(dir / "Old song", "{\n  \"version\": 1,\n  \"tempo\": 133.5\n}"); // the v1 format, saved without one

        std::string err;
        const auto real = listProjectFolder(dir, err);
        std::vector<std::string> got;
        for (const auto& r : real) got.push_back(r.name);
        check(real.size() == 2, "only the two projects are rows (no .takes, .history, .bak, json, notes, empty or sample folders)");
        bool song = false, old = false;
        for (const auto& r : real) {
            if (r.name == "Song" && !r.isFolder) { song = true; check(r.versions == 3, "the project row counts its 3 versions"); }
            if (r.name == "Old song" && !r.isFolder) old = true;
        }
        check(song, "a project saved without an extension is recognised by its content");
        check(old, "the older project format is recognised too");
        check(isProjectSidecar("Song.takes", true) && isProjectSidecar("Song.history", true) &&
                  isProjectSidecar("Song.before-866-repair.bak", false) && !isProjectSidecar("Song", false),
              "sidecars are told apart from the project");

        const auto places = discoverPlaces(tmp, {}, {});
        bool foundReal = false;
        for (const auto& pl : places) if (pl.folder.filename() == "Real") { foundReal = true; check(pl.count == 2, "a place counts its projects"); }
        check(!places.empty() && places.front().recent, "Recent comes first");
        check(foundReal, "a folder that holds projects is found as a place");
        bool emptyPlace = false;
        for (const auto& pl : places) if (pl.folder.filename() == "Empty") emptyPlace = true;
        check(!emptyPlace, "a folder with no projects is not a place");
    }

    std::cout << "[6] a saved project always ends in a project extension\n";
    check(withProjectExtension("/x/Song") == "/x/Song.aes", "a name without one gets .aes");
    check(withProjectExtension("/x/Song.v2") == "/x/Song.v2.aes", "a dotted name still gets .aes");
    check(withProjectExtension("/x/Song.aes") == "/x/Song.aes" && withProjectExtension("/x/Song.AESTRA") == "/x/Song.AESTRA",
          "a project extension is kept");
    check(withProjectExtension("/x.dir/Song") == "/x.dir/Song.aes", "a dot in a folder name is not an extension");

    std::cout << "[7] where a project lives reads from home, and a folder outside home reads in full\n";
    {
        const std::filesystem::path home = tmp / "home";
        const std::string sep = " \xE2\x80\xBA ";
        // What a folder outside home should read: its own elements joined (not a "../.." walk up from home), minus
        // only the root directory, matched by its role so a folder really named "\\" on Linux stays. A bare root
        // has no elements left and reads as itself.
        auto expectedOutside = [&](const std::filesystem::path& folder) {
            std::string label;
            for (const auto& part : folder)
                if (!part.empty() && part != folder.root_directory() && part != ".")
                    label += (label.empty() ? "" : sep) + part.u8string();
            return label.empty() ? folder.u8string() : label;
        };
        check(locationLabel(home / "Music" / "beats", home) == "Music" + sep + "beats",
              "a folder under home drops home");
        check(locationLabel(home / "..hidden", home) == "..hidden", "a folder named ..hidden is still under home");
        check(locationLabel(home, home) == "Home", "home itself reads Home");
        const std::filesystem::path outsideFolder = tmp / "elsewhere" / "set";
        const std::string outside = locationLabel(outsideFolder, home);
        check(outside == expectedOutside(outsideFolder) && outside.size() > 3 &&
                  outside.compare(outside.size() - 3, 3, "set") == 0,
              "a folder outside home shows its own path, with no root separator");
        const std::filesystem::path root = tmp.root_path();
        check(locationLabel(root, home) == expectedOutside(root) && locationLabel(root, home) != "Home",
              "the filesystem root outside home reads as itself, not Home");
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

    std::cout << "[5] a folder and project named outside the Windows code page (#1625)\n";
    try {
        // "Проекты 音楽" / "音楽 demo.aes", written as UTF-8 bytes so the source file's encoding cannot matter.
        const std::string folderName = "\xD0\x9F\xD1\x80\xD0\xBE\xD0\xB5\xD0\xBA\xD1\x82\xD1\x8B \xE9\x9F\xB3\xE6\xA5\xBD";
        const std::string projectStem = "\xE9\x9F\xB3\xE6\xA5\xBD demo";
        const std::filesystem::path uniFolder = tmp / "uni" / std::filesystem::u8path(folderName);
        std::error_code uec;
        std::filesystem::create_directories(uniFolder, uec);
        const std::filesystem::path uniProject = uniFolder / std::filesystem::u8path(projectStem + ".aes");
        touch(uniProject);

        std::string uerr;
        const auto rows = listProjectFolder(uniFolder, uerr);
        check(uerr.empty() && rows.size() == 1, "the project in that folder is listed");
        if (rows.size() == 1) {
            check(rows[0].name == projectStem, "its display name is the UTF-8 name");
            std::error_code e1;
            check(!rows[0].fsPath.empty() && std::filesystem::exists(rows[0].fsPath, e1),
                  "the row keeps the path itself, and it opens");
        }
        const auto parentRows = listProjectFolder(tmp / "uni", uerr);
        check(parentRows.size() == 1 && parentRows[0].isFolder && parentRows[0].name == folderName,
              "the folder holding it is listed under its UTF-8 name");
        if (!parentRows.empty()) {
            std::error_code e2;
            check(std::filesystem::is_directory(parentRows[0].fsPath, e2), "and its row path is a folder you can enter");
        }
        check(locationLabel(uniFolder, tmp).find(folderName) != std::string::npos, "the location label shows it");
        const auto places = discoverPlaces(tmp / "uni", tmp, {});
        check(places.size() >= 2, "the places list finds the folder without throwing");
    } catch (...) {
        check(false, "listing a name outside the code page never throws");
    }

    std::filesystem::remove_all(tmp, ec);
    std::cout << (g_failures == 0 ? "ALL PASSED\n" : "FAILURES\n");
    return g_failures == 0 ? 0 : 1;
}
