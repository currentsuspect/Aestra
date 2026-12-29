// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// ProjectIdentityTest — albums slice 1 (FD-109): every project carries a lasting id of its own in its file.
//   1. ids are 32 lower-case hex characters, random, and nothing else counts as one;
//   2. the id survives save and load, is read straight from a file, and a project without one writes none;
//   3. it never leaks into the next project loaded into the same model, and a malformed one is ignored;
//   4. Save keeps the id, Save As and a first save give a new one, Save a Copy gives the copy its own, and a copy
//      onto the document's own file, however the path is spelled, is a Save;
//   5. a version keeps the document's id, and a recovery copy keeps its own and never takes another file's.

#include "../../Source/Core/ProjectIdentity.h"

#include "../../Source/Core/ProjectSerializer.h"
#include "../Support/TestTempDirectory.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <sstream>
#include <string>

using namespace Aestra;
using namespace Aestra::Audio;
namespace PI = Aestra::ProjectIdentity;

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}

std::shared_ptr<TrackManager> makeProject() {
    auto tm = std::make_shared<TrackManager>();
    tm->getPlaylistModel().setPatternManager(&tm->getPatternManager());
    tm->getPlaylistModel().setBPM(120.0);
    tm->addChannel("Lead Vox");
    return tm;
}

std::string readAll(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool save(const std::shared_ptr<TrackManager>& tm, const std::string& path) {
    auto ser = ProjectSerializer::serialize(tm, 120.0, 0.0, 2);
    return ser.ok && ProjectSerializer::writeAtomically(path, ser.contents);
}

/// A saved project with its id replaced by @p id, written without an integrity stamp (as older files are).
bool saveWithRawId(const std::shared_ptr<TrackManager>& tm, const std::string& path, const JSON& id) {
    auto ser = ProjectSerializer::serialize(tm, 120.0, 0.0, 2);
    if (!ser.ok)
        return false;
    const JSON root = JSON::parse(ser.contents);
    JSON out = JSON::object();
    for (const auto& kv : root.asObject())
        if (kv.first != "integrity")
            out.set(kv.first, kv.second);
    out.set(PI::kKey, id);
    return ProjectSerializer::writeAtomically(path, out.toString(2));
}

} // namespace

int main() {
    // 1. What an id is.
    {
        std::set<std::string> seen;
        bool allValid = true;
        for (int i = 0; i < 200; ++i) {
            const std::string id = PI::generate();
            allValid = allValid && PI::isValid(id);
            seen.insert(id);
        }
        check(allValid, "generated ids are valid");
        check(seen.size() == 200, "generated ids differ");
        check(PI::isValid("0123456789abcdef0123456789abcdef"), "32 lower-case hex is an id");
        check(!PI::isValid(""), "empty is not an id");
        check(!PI::isValid("0123456789ABCDEF0123456789ABCDEF"), "upper case is not the stored form");
        check(!PI::isValid("0123456789abcdef0123456789abcde"), "31 characters is not an id");
        check(!PI::isValid("0123456789abcdef0123456789abcdefa"), "33 characters is not an id");
        check(!PI::isValid("0123456789abcdef0123456789abcdeg"), "non-hex is not an id");
        check(!PI::isValid("00000000000000000000000000000000"), "all zero is not an id");
    }

    const Tests::ScopedTempDirectory dir{"ProjectIdentity"};
    const auto withPath = (dir.path() / "with.aes").string();
    const auto withoutPath = (dir.path() / "without.aes").string();
    const auto badPath = (dir.path() / "bad.aes").string();

    // 2. Round trip.
    const std::string id = PI::generate();
    auto tm1 = makeProject();
    tm1->projectId() = id;
    check(save(tm1, withPath), "project with an id saves");
    check(readAll(withPath).find("\"projectId\": \"" + id + "\"") != std::string::npos, "the id is in the file");
    check(PI::read(withPath) == id, "the id reads straight from the file");

    auto tm2 = makeProject();
    check(ProjectSerializer::load(withPath, tm2).ok, "it loads");
    check(tm2->projectId() == id, "the id comes back");

    auto tm3 = makeProject();
    check(save(tm3, withoutPath), "project without an id saves");
    check(readAll(withoutPath).find("\"projectId\"") == std::string::npos, "no id written when there is none");
    check(PI::read(withoutPath).empty(), "a file without an id reads as none");

    // 3. Never leaks; malformed ids are ignored.
    check(ProjectSerializer::load(withoutPath, tm2).ok && tm2->projectId().empty(),
          "the id never leaks into the next project");
    tm2->projectId() = id;
    tm2->clearAllTracks();
    check(tm2->projectId().empty(), "a new project starts without the last one's id");

    auto tm4 = makeProject();
    check(saveWithRawId(tm4, badPath, JSON(std::string("not-an-id"))), "file with a malformed id written");
    auto tm5 = makeProject();
    tm5->projectId() = id;
    check(ProjectSerializer::load(badPath, tm5).ok, "a file with a malformed id still loads");
    check(tm5->projectId().empty(), "a malformed id is ignored");
    check(PI::read(badPath).empty(), "a malformed id reads as none");
    check(saveWithRawId(tm4, badPath, JSON(42.0)) && PI::read(badPath).empty(), "a number is not an id");
    check(PI::read((dir.path() / "nowhere.aes").string()).empty(), "a missing file reads as none");
    {
        // A file cut off part way, even after its id, is not a whole project, so its id is not read.
        const std::string whole = readAll(withPath);
        const size_t at = whole.find("\"projectId\"");
        const auto cutPath = (dir.path() / "cut.aes").string();
        {
            std::ofstream out(cutPath, std::ios::binary);
            out << whole.substr(0, std::min(whole.size(), at + 60));
        }
        check(at != std::string::npos && whole.size() > at + 60, "the id sits before the end of the file");
        check(PI::read(cutPath).empty(), "a cut-off file reads as none, even with its id in it");
        {
            std::ofstream out(cutPath, std::ios::binary);
            out << whole << "{}";
        }
        check(PI::read(cutPath).empty(), "a file with more after the project reads as none");

        // A caller that counted the file's size passes it as the most to read: a file that has grown past it since
        // gives no id, and one that is still that size reads whole.
        const uintmax_t size = std::filesystem::file_size(withPath);
        std::string got;
        check(PI::readId(withPath, got, size) == PI::ReadResult::Whole && got == id,
              "a file no larger than the size counted reads whole");
        check(PI::readId(withPath, got, size - 1) == PI::ReadResult::Unreadable && got.empty(),
              "a file larger than the size counted gives no id, and is not looked at");

        // The id and the loader agree on which versions open: a newer song that says this Aestra is new enough does, and
        // one that says it is not, or that says nothing, gives no id.
        const auto newerPath = (dir.path() / "newer.aes").string();
        const auto withNumber = [](std::string text, const std::string& key, int value) {
            const size_t at = text.find("\"" + key + "\"");
            check(at != std::string::npos, ("the file keeps its " + key).c_str());
            const size_t number = text.find_first_of("0123456789", at + key.size() + 2);
            return text.substr(0, number) + std::to_string(value) + text.substr(text.find_first_not_of("0123456789", number));
        };
        const auto writeNewer = [&](const std::string& text) { std::ofstream(newerPath, std::ios::binary) << text; };
        const int next = ProjectVersion::kCurrent + 1;
        const std::string newer = withNumber(whole, "version", next);
        const auto opens = [&] {
            std::shared_ptr<TrackManager> into = std::make_shared<TrackManager>();
            return ProjectSerializer::load(newerPath, into).ok;
        };
        writeNewer(newer);
        check(PI::readId(newerPath, got) == PI::ReadResult::Whole && got == id, "a newer song this Aestra opens gives its id");
        check(opens(), "and the loader opens it");
        std::string silent = newer;
        silent.replace(silent.find(ProjectVersion::kOpensWithKey), std::string(ProjectVersion::kOpensWithKey).size(), "opensWitx");
        for (const std::string& text : {withNumber(newer, ProjectVersion::kOpensWithKey, next), silent, withNumber(whole, "version", 0)}) {
            writeNewer(text);
            check(PI::readId(newerPath, got) == PI::ReadResult::NotWhole && got.empty(), "a version the loader does not open gives no id");
            check(!opens(), "and the loader refuses it");
        }
        {
            std::ofstream out(newerPath, std::ios::binary);
            out << withNumber(whole, "version", ProjectVersion::kMinSupported);
        }
        check(PI::readId(newerPath, got) == PI::ReadResult::Whole && got == id, "the oldest version it opens reads");
    }

    // 4. Saves.
    const std::string a = "/music/Night Shift.aes";
    const std::string b = "/music/Night Shift (radio).aes";
    {
        const auto keep = PI::planSave(id, a, a, false);
        check(keep.write == id && keep.after == id, "Save keeps the id");
        const auto keepAs = PI::planSave(id, a, a, true);
        check(keepAs.write == id && keepAs.after == id, "Save As onto its own file keeps the id");
        const auto first = PI::planSave("", a, a, false);
        check(PI::isValid(first.write) && first.after == first.write, "Save gives an older project an id");
        const auto newProject = PI::planSave("", a, "", true);
        check(PI::isValid(newProject.write) && newProject.after == newProject.write, "a first save gives an id");
        const auto saveAs = PI::planSave(id, b, a, true);
        check(PI::isValid(saveAs.write) && saveAs.write != id && saveAs.after == saveAs.write,
              "Save As makes a new project with its own id");
        const auto copy = PI::planSave(id, b, a, false);
        check(PI::isValid(copy.write) && copy.write != id && copy.after == id,
              "Save a Copy gives the copy its own id and the document keeps its");
        const auto copyOfNew = PI::planSave("", b, "", false);
        check(PI::isValid(copyOfNew.write) && copyOfNew.after.empty(), "a copy of an unsaved project");
    }
    {
        // Save a Copy to the document's own file, spelled another way, is a Save: the file keeps the id.
        namespace fs = std::filesystem;
        const fs::path sub = dir.path() / "sub";
        fs::create_directories(sub);
        const std::string own = withPath;
        const std::string dotted = (dir.path() / "sub" / ".." / "." / "with.aes").string();
        const auto viaDots = PI::planSave(id, dotted, own, false);
        check(viaDots.write == id && viaDots.after == id, "Save a Copy onto its own file by another spelling keeps the id");
        std::error_code ec;
        fs::create_symlink(fs::path(own), sub / "alias.aes", ec);
        if (!ec) { // a link needs a permission Windows may not give; the dots above cover the rest
            // A save renames a new file over the link itself, so the document's file is left as it was and the link
            // becomes a file of its own: that is a copy, and it must not take the document's id.
            const std::string alias = (sub / "alias.aes").string();
            const auto viaLink = PI::planSave(id, alias, own, false);
            check(viaLink.write != id && viaLink.after == id, "Save a Copy through a link to its own file is a copy");
            auto linked = makeProject();
            linked->projectId() = viaLink.write;
            check(save(linked, alias), "a copy saves through the link");
            check(!fs::is_symlink(fs::symlink_status(alias, ec)), "the save replaced the link with a file");
            check(PI::read(own) == id, "the document's file keeps its id");
            check(PI::read(alias) == viaLink.write, "the copy has an id of its own");
        }
        ec.clear();
        fs::create_hard_link(fs::path(own), sub / "hard.aes", ec);
        if (!ec) { // a second hard link is another name for the file; a save there breaks it off
            const auto viaHard = PI::planSave(id, (sub / "hard.aes").string(), own, false);
            check(viaHard.write != id && viaHard.after == id, "Save a Copy onto a hard link to its own file is a copy");
        }
        ec.clear();
        const fs::path upper = fs::path(own).parent_path() / "WITH.aes";
        fs::create_hard_link(fs::path(own), upper, ec);
        if (!ec) { // only on a disk that keeps case: elsewhere WITH.aes is with.aes and the link cannot be made
            check(!PI::samePlace(upper.string(), own), "a hard link named only in other case is another entry");
            const auto viaCase = PI::planSave(id, upper.string(), own, false);
            check(viaCase.write != id && viaCase.after == id,
                  "Save a Copy onto a hard link that differs only in case is a copy");
            fs::remove(upper, ec);
        }
        const auto elsewhere = PI::planSave(id, (sub / "with.aes").string(), own, false);
        check(elsewhere.write != id && elsewhere.after == id, "a copy in another folder with the same name is a copy");
        check(!PI::samePlace("", own) && !PI::samePlace(own, ""), "no path is no place");
    }

    // 5. Loads.
    {
        const std::string other = PI::generate();
        check(PI::afterLoad(PI::LoadKind::Open, other, id) == other, "opening takes the file's id");
        check(PI::afterLoad(PI::LoadKind::Open, "", id).empty(), "opening a file without one leaves none");
        check(PI::afterLoad(PI::LoadKind::Version, "", id) == id, "a version from before ids keeps the document's id");
        check(PI::afterLoad(PI::LoadKind::Version, other, id) == id, "a version never changes the id");
        check(PI::afterLoad(PI::LoadKind::Version, other, "") == other, "a version gives an older document its id");
        check(PI::afterLoad(PI::LoadKind::Recovery, other, "") == other, "a recovery copy keeps its id");
        check(PI::afterLoad(PI::LoadKind::Recovery, other, id) == other, "a recovery copy keeps its id over another");
        // The file at the old place may be another project by now, so its id is never taken.
        check(PI::afterLoad(PI::LoadKind::Recovery, "", id).empty(),
              "a recovery copy from before ids takes no id, not even the project file's");
    }

    if (g_failures) {
        std::printf("%d ProjectIdentity check(s) FAILED\n", g_failures);
        return 1;
    }
    std::printf("All ProjectIdentity checks passed\n");
    return 0;
}
