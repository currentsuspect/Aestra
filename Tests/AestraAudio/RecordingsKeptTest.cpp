// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// RecordingsKeptTest: Aestra never deletes a recorded take.
//
// Songs saved in one folder share its Recordings folder, and every song that was never saved records into
// Documents/Aestra/Recordings. New and Open used to delete each .wav there that the song being left or opened did not
// use, which took other songs' takes with it. The app layer has no linkable target (#666), so
// verify_recordings_kept.cmake pins the New and Open code itself.

#include "Core/MixerChannel.h"
#include "Models/TrackManager.h"
#include "../../Source/Core/ProjectSerializer.h"
#include "../Support/TestTempDirectory.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {

constexpr uint32_t kSampleRate = 48000;
constexpr double kBpm = 120.0;

int g_failures = 0;

void check(bool condition, const std::string& label) {
    if (!condition) {
        std::cerr << "  FAIL: " << label << "\n";
        ++g_failures;
    } else {
        std::cout << "  PASS: " << label << "\n";
    }
}

std::shared_ptr<TrackManager> makeRecorder(const std::string& projectPath) {
    auto tm = std::make_shared<TrackManager>();
    tm->setOutputSampleRate(static_cast<double>(kSampleRate));
    tm->getPlaylistModel().setBPM(kBpm);
    tm->setInputChannelCount(1);
    tm->setMaxRecordingSeconds(5.0);
    tm->setRecordingProjectPath(projectPath);
    return tm;
}

uint64_t armTrack(TrackManager& tm, const std::string& name) {
    const PlaylistLaneID laneId = tm.getPlaylistModel().createLane(name);
    MixerChannel* ch = tm.addChannel(name);
    if (!ch) {
        return 0;
    }
    ch->setInputChannelIndex(0);
    const uint64_t trackId = tm.createTrack(laneId, name, ch->getChannelId());
    if (trackId != 0) {
        tm.setTrackArmed(trackId, true);
    }
    return trackId;
}

void feedInput(TrackManager& tm, double seconds) {
    const uint32_t frames = static_cast<uint32_t>(seconds * static_cast<double>(kSampleRate));
    std::vector<float> input(frames);
    for (uint32_t i = 0; i < frames; ++i) {
        input[i] = 0.25f * std::sin(2.0 * 3.14159265 * 440.0 * static_cast<double>(i) / static_cast<double>(kSampleRate));
    }
    tm.processInput(input.data(), frames);
}

/** Record a take: transport on → capture → transport off → commit. */
void recordTake(TrackManager& tm, double seconds) {
    tm.onTransportStateApplied(true, 0, static_cast<double>(kSampleRate));
    feedInput(tm, seconds);
    tm.onTransportStateApplied(false, static_cast<uint64_t>(seconds * kSampleRate), static_cast<double>(kSampleRate));
}

std::string recordingsDir(const std::string& projectPath) {
    return (std::filesystem::path(projectPath).parent_path() / "Recordings").string();
}

size_t wavCount(const std::string& dir) {
    std::error_code ec;
    size_t n = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == ".wav") {
            ++n;
        }
    }
    return n;
}

/** Opens a song and counts the audio files it can no longer find. */
size_t missingFiles(const std::string& song) {
    auto tm = makeRecorder(song);
    const auto result = ProjectSerializer::load(song, tm, song);
    check(result.ok, std::filesystem::path(song).filename().string() + " opens");
    return result.missingAssets.size();
}

/** The steps of File > Open that touch the song and its recordings. */
void openSong(const std::shared_ptr<TrackManager>& tm, const std::string& path) {
    check(ProjectSerializer::load(path, tm, path).ok, "opened " + std::filesystem::path(path).filename().string());
    tm->setRecordingProjectPath(path);
}

void testOpenKeepsOtherSongsTakes() {
    std::cout << "[1/3] songs in one folder: opening them keeps every song's take\n";
    Aestra::Tests::ScopedTempDirectory dir{"RecordingsKeptOpen"};
    std::vector<std::string> songs;
    for (const char* name : {"a.aes", "b.aes", "c.aes"}) {
        songs.push_back((dir.path() / name).string());
        auto tm = makeRecorder(songs.back());
        armTrack(*tm, "Vocal");
        tm->record();
        recordTake(*tm, 0.5);
        check(ProjectSerializer::save(songs.back(), tm, kBpm, 0.0), "song saved with its take");
    }
    check(wavCount(recordingsDir(songs[0])) == 3, "the three songs share one Recordings folder");

    auto app = makeRecorder("");
    openSong(app, songs[0]);
    openSong(app, songs[1]);

    check(wavCount(recordingsDir(songs[0])) == 3, "all three takes are still on disk");
    for (const auto& song : songs) check(missingFiles(song) == 0, "no take is missing from it");
}

void testNewKeepsTakesRecordedBeforeTheFirstSave() {
    std::cout << "[2/3] a take recorded before the song's first save outlives the next new song\n";
    Aestra::Tests::ScopedTempDirectory home{"RecordingsKeptNew"};
#ifdef _WIN32
    _putenv_s("HOME", home.path().string().c_str());
#else
    setenv("HOME", home.path().string().c_str(), 1);
#endif
    const std::string shared = (home.path() / "Documents" / "Aestra" / "Recordings").string();
    const std::string song = (home.path() / "Music" / "song.aes").string();
    std::filesystem::create_directories(home.path() / "Music");
    {
        auto tm = makeRecorder("");
        armTrack(*tm, "Vocal");
        tm->record();
        recordTake(*tm, 0.5);
        check(ProjectSerializer::save(song, tm, kBpm, 0.0), "song saved somewhere else");
    }
    check(wavCount(shared) == 1, "its take is in the folder every unsaved song shares");
    {
        auto untitled = makeRecorder("");
        armTrack(*untitled, "Guitar");
        untitled->record();
        recordTake(*untitled, 0.5);
    }
    check(wavCount(shared) == 2, "the next unsaved song adds a take and removes none");
    check(missingFiles(song) == 0, "the saved song still finds its take");
}

void testUndoneTakeStaysForRedo() {
    std::cout << "[3/3] undoing a take keeps its file, and redo plays it again\n";
    Aestra::Tests::ScopedTempDirectory dir{"RecordingsKeptUndo"};
    const std::string song = (dir.path() / "undo.aes").string();
    auto tm = makeRecorder(song);
    armTrack(*tm, "Guitar");
    tm->record();
    recordTake(*tm, 0.5);
    tm->getCommandHistory().undo();
    check(wavCount(recordingsDir(song)) == 1, "the undone take is still on disk");
    tm->getCommandHistory().redo();
    check(ProjectSerializer::save(song, tm, kBpm, 0.0), "song saved after redo");
    check(missingFiles(song) == 0, "the take is back and its file is found");
}

} // namespace

int main() {
    testOpenKeepsOtherSongsTakes();
    testNewKeepsTakesRecordedBeforeTheFirstSave();
    testUndoneTakeStaysForRedo();
    std::cout << (g_failures ? "FAILED: " + std::to_string(g_failures) + " check(s)\n" : "All recordings kept.\n");
    return g_failures ? 1 : 0;
}
