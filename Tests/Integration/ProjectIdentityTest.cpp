// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// ProjectIdentityTest — albums slice 1 (FD-109): every project carries a lasting id of its own in its file.
//   1. ids are 32 lower-case hex characters, random, and nothing else counts as one;
//   2. the id survives save and load, is read straight from a file, and a project without one writes none;
//   3. it never leaks into the next project loaded into the same model, and a malformed one is ignored;
//   4. Save keeps the id, Save As and a first save give a new one, Save a Copy gives the copy its own;
//   5. a version keeps the document's id, and a recovery copy without one takes the project file's.

#include "../../Source/Core/ProjectIdentity.h"

#include "../../Source/Core/ProjectSerializer.h"
#include "../Support/TestTempDirectory.h"
#include "Models/TrackManager.h"

#include <cstdio>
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

    // 5. Loads.
    {
        const std::string other = PI::generate();
        check(PI::afterLoad(PI::LoadKind::Open, other, id, "") == other, "opening takes the file's id");
        check(PI::afterLoad(PI::LoadKind::Open, "", id, "").empty(), "opening a file without one leaves none");
        check(PI::afterLoad(PI::LoadKind::Version, "", id, withPath) == id,
              "a version from before ids keeps the document's id");
        check(PI::afterLoad(PI::LoadKind::Version, other, id, withPath) == id, "a version never changes the id");
        check(PI::afterLoad(PI::LoadKind::Version, other, "", withPath) == other,
              "a version gives an older document its id");
        check(PI::afterLoad(PI::LoadKind::Recovery, other, "", withPath) == other, "a recovery copy keeps its id");
        check(PI::afterLoad(PI::LoadKind::Recovery, "", "", withPath) == id,
              "a recovery copy from before ids takes the project file's id");
        check(PI::afterLoad(PI::LoadKind::Recovery, "", "", withoutPath).empty(),
              "a recovery copy of a project without an id has none");
    }

    if (g_failures) {
        std::printf("%d ProjectIdentity check(s) FAILED\n", g_failures);
        return 1;
    }
    std::printf("All ProjectIdentity checks passed\n");
    return 0;
}
