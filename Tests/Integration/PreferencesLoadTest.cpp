// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "../Support/TestTempDirectory.h"
#include "AestraPlatform.h"
#include "Preferences.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

class CurrentPathScope {
public:
    explicit CurrentPathScope(const std::filesystem::path& path) : m_previous(std::filesystem::current_path()) {
        std::filesystem::current_path(path);
    }

    ~CurrentPathScope() {
        std::error_code ec;
        std::filesystem::current_path(m_previous, ec);
    }

    CurrentPathScope(const CurrentPathScope&) = delete;
    CurrentPathScope& operator=(const CurrentPathScope&) = delete;

private:
    std::filesystem::path m_previous;
};

void writePreferences(const std::string& contents) {
    std::ofstream out("preferences.json", std::ios::binary | std::ios::trunc);
    require(static_cast<bool>(out), "preferences fixture opened");
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    out.close();
    require(static_cast<bool>(out), "preferences fixture written");
}

void expectDefaults(Aestra::Preferences& preferences, const std::string& fixtureName) {
    preferences.load();
    require(preferences.autoSaveIntervalSeconds == 30, fixtureName + ": auto-save interval defaults");
    require(preferences.sampleRate == 48000, fixtureName + ": sample rate defaults");
    require(preferences.bufferSize == 512, fixtureName + ": buffer size defaults");
}

} // namespace

int main() {
    try {
        using namespace Aestra;
        const Tests::ScopedTempDirectory tempDirScope{"PreferencesLoad"};
        const CurrentPathScope currentPathScope{tempDirScope.path()};
        require(Platform::getUtils() == nullptr, "test uses the current-directory preferences path");

        Preferences& preferences = Preferences::instance();

        preferences.load();
        require(preferences.skin == "tactile", "a new copy starts in Neo-tactile");
        preferences.skin = "flat";
        preferences.load();
        require(preferences.skin == "tactile", "and has it saved, so the next start is the same");
        preferences.skin = "classic";

        writePreferences(R"({"autoSave":{"intervalSeconds":120}})");
        preferences.load();
        require(preferences.autoSaveIntervalSeconds == 120, "a valid preferences document loads");
        require(preferences.skin == "classic", "a copy updated from before the looks keeps Classic");

        preferences.autoSaveIntervalSeconds = 456;
        writePreferences(R"({"autoSave":{"intervalSeconds":120}} trailing-corruption)");
        expectDefaults(preferences, "valid prefix with trailing corruption");

        preferences.autoSaveIntervalSeconds = 456;
        writePreferences("");
        expectDefaults(preferences, "empty document");

        preferences.autoSaveIntervalSeconds = 456;
        writePreferences("{");
        expectDefaults(preferences, "incomplete object");
        require(preferences.skin == "classic", "a damaged file is an updated copy too: it keeps Classic");

        preferences.autoSaveIntervalSeconds = 456;
        writePreferences(R"({"autoSave":{"intervalSeconds":1e100}})");
        expectDefaults(preferences, "out-of-range auto-save interval");

        preferences.autoSaveIntervalSeconds = 456;
        writePreferences(R"({"autoSave":{"intervalSeconds":-1e100}})");
        expectDefaults(preferences, "below-range auto-save interval");

        preferences.sampleRate = 44100;
        writePreferences(R"({"audio":{"sampleRate":1e100}})");
        expectDefaults(preferences, "out-of-range sample rate");

        preferences.bufferSize = 256;
        writePreferences(R"({"audio":{"bufferSize":1e100}})");
        expectDefaults(preferences, "out-of-range buffer size");

        // A new copy starts in Monolith; someone who had the old default keeps Ink (owner, 29 Dec 2026).
        writePreferences("");
        preferences.load();
        require(preferences.theme == "monolith-dark", "a new copy starts in Monolith dark");
        writePreferences(R"({"ui":{"theme":"Aestra-dark"}})");
        preferences.load();
        require(preferences.theme == "Aestra-dark", "a saved old default is kept");

        // Muse's greeting is asked once: the answers must come back, and a file without them means not asked yet.
        writePreferences(R"({"autoSave":{"intervalSeconds":120}})");
        preferences.firstRun = {};
        preferences.load();
        require(!preferences.firstRun.asked(), "a file from before the greeting: not asked yet");
        preferences.firstRun.version = FirstRunAnswers::kVersion;
        preferences.firstRun.experience = "little";
        preferences.firstRun.completedAt = "2026-12-22T17:00:00Z";
        preferences.museTaste = "1 3 1";
        require(preferences.timelineTool == "select", "a file that does not say starts the timeline on Select");
        preferences.timelineTool = "draw";
        preferences.save();
        preferences.museTaste.clear();
        preferences.firstRun = {};
        preferences.timelineTool = "select";
        preferences.load();
        require(preferences.museTaste == "1 3 1", "what Muse learned comes back");
        require(preferences.timelineTool == "draw", "the tool chosen in Settings comes back");
        require(preferences.firstRun.asked() && preferences.firstRun.experience == "little" &&
                    preferences.firstRun.makeFirst == "none" && preferences.firstRun.snapsToScale() &&
                    preferences.firstRun.completedAt == "2026-12-22T17:00:00Z",
                "the answers come back, a skipped one as none");

        std::cout << "All Preferences load checks passed.\n";
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << "[FAIL] " << exception.what() << '\n';
        return 1;
    }
}
