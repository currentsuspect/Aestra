// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// ProjectSubfolderTest — renders and recordings go beside the project file, whatever the file is called.
//
// Reported by the founder: Bounce in Place failed with "Could not create render directory: .../Projects/EROS/Renders". Aestra saves
// projects without an extension, so Projects/EROS is a FILE; the folder rule asked only "does it have an extension?" and so took an
// extensionless file for a project folder, and tried to make a directory inside a file. The same helper decides where recordings go
// (recordingRootDirectory is private, so this tests it through renderRootDirectory).

#include "../Support/TestTempDirectory.h"
#include "Models/TrackManager.h"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {
int g_failures = 0;

void check(bool condition, const std::string& label) {
    std::cout << (condition ? "PASS: " : "FAIL: ") << label << std::endl;
    if (!condition) {
        ++g_failures;
    }
}

#ifdef _WIN32
/// A tenth of a second of a take, as the recorder leaves it when Aestra goes away: 32-bit float, one channel.
void writeCutOffTake(const fs::path& path) {
    constexpr uint32_t rate = 48000, bytes = rate / 10 * sizeof(float);
    const std::vector<float> samples(rate / 10, 0.5f);
    std::ofstream out(path, std::ios::binary);
    const auto u32 = [&out](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    const auto u16 = [&out](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
    out.write("RIFF", 4); u32(36 + bytes); out.write("WAVEfmt ", 8); u32(16); u16(3); u16(1); u32(rate);
    u32(rate * 4); u16(4); u16(32); out.write("data", 4); u32(bytes);
    out.write(reinterpret_cast<const char*>(samples.data()), bytes);
}
#endif
} // namespace

int main() {
    using namespace Aestra::Audio;
    const Aestra::Tests::ScopedTempDirectory scope{"ProjectSubfolder"};
    const fs::path dir = scope.path();

    {
        // The founder's case: a project saved with no extension is a file.
        const fs::path project = dir / "EROS";
        std::ofstream(project) << "{}";
        auto tm = std::make_shared<TrackManager>();
        tm->setRecordingProjectPath(project.string());
        check(fs::path(tm->renderRootDirectory()) == dir / "Renders", "an extensionless project FILE puts renders beside it");
        std::error_code ec;
        fs::create_directories(tm->renderRootDirectory(), ec);
        check(!ec, "and that folder can be created (it was a directory inside a file before)");
    }
    {
        // Unchanged: a project with an extension is a file beside which things go.
        auto tm = std::make_shared<TrackManager>();
        tm->setRecordingProjectPath((dir / "session.aes").string());
        check(fs::path(tm->renderRootDirectory()) == dir / "Renders", "a .aes project still puts renders beside it");
    }
    {
        // Unchanged: a project that is a folder holds them inside.
        const fs::path folder = dir / "FolderProject";
        fs::create_directories(folder);
        auto tm = std::make_shared<TrackManager>();
        tm->setRecordingProjectPath(folder.string());
        check(fs::path(tm->renderRootDirectory()) == folder / "Renders", "a project folder still holds its own renders");
    }
    {
        // Unchanged: an unsaved project, before it has a path, falls back under Documents/Aestra.
        auto tm = std::make_shared<TrackManager>();
        check(fs::path(tm->renderRootDirectory()).filename() == "Renders", "an unsaved project still gets a Renders folder");
    }

#ifdef _WIN32
    {
        // Windows sets no HOME. An unsaved song's sounds went to the folder Aestra was started from, its own program folder,
        // which an update or an uninstall deletes.
        _putenv_s("HOME", "");
        _putenv_s("USERPROFILE", dir.string().c_str());
        auto tm = std::make_shared<TrackManager>();
        check(fs::path(tm->renderRootDirectory()) == dir / "Documents" / "Aestra" / "Renders", "on Windows an unsaved song's sounds go to Documents");
    }
    {
        // A take that a crash cut off in the program folder is still offered, and is finished in Documents.
        const fs::path program = dir / "Program", startedFrom = fs::current_path();
        const fs::path cutOff = program / "Recordings" / "take.wav.partial";
        fs::create_directories(cutOff.parent_path());
        writeCutOffTake(cutOff);
        fs::current_path(program);
        auto tm = std::make_shared<TrackManager>();
        const auto listed = tm->listUnfinishedRecordings();
        check(listed.size() == 1, "a take cut off in the program folder is offered");
        check(listed.size() == 1 && tm->recoverUnfinishedRecording(listed.front().partialPath), "and recovers");
        check(fs::exists(dir / "Documents" / "Aestra" / "Recordings" / "take.wav") && !fs::exists(cutOff), "into Documents");
        writeCutOffTake(cutOff);
        tm->setRecordingProjectPath((dir / "session.aes").string());
        check(tm->listUnfinishedRecordings().empty(), "a saved song isn't offered it");
        fs::current_path(startedFrom); // a folder in use can't be cleaned up
    }
#endif

    if (g_failures > 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "project subfolder passed\n";
    return 0;
}
