// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// What Audition's album pages get from the app: where albums live, the projects Aestra knows, and the pickers.
#include "AestraApp.h"

#include "../Components/BrowserLibrary.h"
#include "../Core/Preferences.h"
#include "../Settings/InAppFilePicker.h"
#include "../Settings/ProjectBrowserModel.h"
#include "AestraFileDialog.h"

#include <chrono>
#include <filesystem>
#include <string>

using namespace Aestra;

namespace {
namespace fs = std::filesystem;

std::string placeCalled(const std::vector<AestraUI::BrowserLibrary::SystemPlace>& places, const std::string& label) {
    for (const auto& p : places) if (p.label == label) return p.path;
    return {};
}

uint64_t toMs(fs::file_time_type t) {
    using namespace std::chrono;
    const auto when = t - fs::file_time_type::clock::now() + system_clock::now();
    return static_cast<uint64_t>(std::max<int64_t>(0, duration_cast<milliseconds>(when.time_since_epoch()).count()));
}
} // namespace

AuditionAlbumsHooks AestraApp::albumsHooks() {
    AuditionAlbumsHooks hooks;
    const auto autosave = getAutosavePath();
    if (!autosave) return hooks; // nowhere to keep the list
    hooks.indexFile = (fs::path(*autosave).parent_path() / "albums.json").u8string();

    const auto places = AestraUI::BrowserLibrary::discoverSystemPlaces();
    const std::string home = placeCalled(places, "Home"), music = placeCalled(places, "Music"), documents = placeCalled(places, "Documents");
    const std::string projects = (fs::u8path(documents.empty() ? home : documents) / "Aestra").u8string(); // where the Open Project browser looks first
    hooks.albumsRoot = (fs::u8path(music.empty() ? home : music) / "Aestra Albums").u8string();
    hooks.searchRoots = {projects};
    if (!music.empty()) hooks.searchRoots.push_back(music);

    // The same list as the Open Project browser: recent projects, and the folders that hold projects.
    hooks.knownProjects = [projects, home]() {
        return [projects, home, recent = Preferences::instance().recentFiles]() {
            std::vector<Albums::KnownProject> out;
            const auto add = [&out](const ProjectBrowserRow& row) {
                if (!row.isFolder) out.push_back({row.location().u8string(), row.name, toMs(row.modified)});
            };
            for (const auto& row : recentRows(recent, fs::u8path(home))) add(row);
            for (const auto& place : discoverPlaces(fs::u8path(projects), fs::u8path(home), recent)) {
                if (place.recent) continue;
                std::string error; // a folder that cannot be read lists nothing, as in the browser
                for (const auto& row : listProjectFolder(place.folder, error, fs::u8path(home))) add(row);
            }
            return out;
        };
    };

    const auto answer = [](AuditionAlbumsHooks::Picked then) { return [then = std::move(then)](const std::string& picked) { if (!picked.empty()) then(picked); }; };
    hooks.pickPicture = [this, answer](AuditionAlbumsHooks::Picked then) {
        const std::string filter("Pictures\0*.png;*.jpg;*.jpeg;*.bmp\0", sizeof("Pictures\0*.png;*.jpg;*.jpeg;*.bmp\0") - 1);
        pickFileAsync([filter](IPlatformUtils& utils) { return utils.openFileDialog("Choose a cover", filter); }, answer(std::move(then)));
    };
    hooks.pickFolder = [this, answer](AuditionAlbumsHooks::Picked then) {
        const auto done = answer(std::move(then));
        FilePickerRequest request{"Where to keep it", FilePicking::Kind::Folder, "Keep it here", {}, done, {}, {}};
        request.onBrowse = [this, done]() { pickFileAsync([](IPlatformUtils& utils) { return utils.selectFolderDialog("Where to keep it"); }, done); };
        InAppFilePicker::openOrBrowse(std::move(request));
    };
    hooks.pickProject = [this, answer](AuditionAlbumsHooks::Picked then) {
        const auto done = answer(std::move(then));
        FilePickerRequest request{"Choose a project", FilePicking::Kind::Project, "Choose", {}, done, {}, {}};
        request.onBrowse = [this, done]() {
            const std::string filter("Aestra projects\0*.aes\0", sizeof("Aestra projects\0*.aes\0") - 1);
            pickFileAsync([filter](IPlatformUtils& utils) { return utils.openFileDialog("Choose a project", filter); }, done);
        };
        InAppFilePicker::openOrBrowse(std::move(request));
    };
    hooks.pickSound = [this, answer](AuditionAlbumsHooks::Picked then) {
        const auto done = answer(std::move(then));
        FilePickerRequest request{"Choose a sound", FilePicking::Kind::Audio, "Add it", {}, done, {}, {}};
        request.onBrowse = [this, done]() {
            const std::string filter("Audio\0*.wav;*.flac;*.mp3;*.ogg;*.aiff;*.aif;*.m4a\0", sizeof("Audio\0*.wav;*.flac;*.mp3;*.ogg;*.aiff;*.aif;*.m4a\0") - 1);
            pickFileAsync([filter](IPlatformUtils& utils) { return utils.openFileDialog("Choose a sound", filter); }, done);
        };
        InAppFilePicker::openOrBrowse(std::move(request));
    };
    hooks.openProject = [this](const std::string& path) { confirmLeaveProject("opening another project", [this, path]() { openProjectWithProgress(path); }); };
    return hooks;
}
