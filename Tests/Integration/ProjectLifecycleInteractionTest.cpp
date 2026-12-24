// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "Core/AutosaveManager.h"
#include "Models/TrackManager.h"
#include "ProjectDocumentState.h"
#include "ProjectSerializer.h"
#include "Support/TestTempDirectory.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << "\n";
        std::exit(1);
    }
}

std::shared_ptr<Aestra::Audio::TrackManager> makeProject(const std::string& name) {
    auto tracks = std::make_shared<Aestra::Audio::TrackManager>();
    tracks->getPlaylistModel().setPatternManager(&tracks->getPatternManager());
    tracks->getPlaylistModel().createLane(name);
    tracks->addChannel(name);
    return tracks;
}

} // namespace

int main() {
    using Aestra::Audio::AutosaveManager;

    const Aestra::Tests::ScopedTempDirectory tempDir{"ProjectLifecycleInteraction"};
    const auto canonicalPath = tempDir.path() / "song.aes";
    const auto reviewedPath = tempDir.path() / "song-reviewed.aes";
    const auto autosavePath = tempDir.path() / "autosave.aes";
    const auto backupDir = tempDir.path() / "autosave.autosave";
    const auto backupPath = backupDir / "20260718_120000.aes";

    auto source = makeProject("Lifecycle Lane");
    const auto serialized = ProjectSerializer::serialize(source, 126.0, 2.5, 0);
    require(serialized.ok, "production serializer failed to create the fixture project");
    require(ProjectSerializer::writeAtomically(canonicalPath.string(), serialized.contents),
            "canonical project write failed");

    Aestra::ProjectDocumentState document;
    document.startUntitled(autosavePath.string());
    require(document.requiresSaveAs(), "untitled Save must route through Save As");
    require(document.windowTitle() == "Untitled - Aestra", "untitled title is not user-visible");

    document.adoptCanonical(canonicalPath.string());
    require(!document.requiresSaveAs(), "successful Save As did not establish direct Save routing");
    require(document.windowTitle() == canonicalPath.string() + " - Aestra", "canonical title lost its path");

    std::filesystem::create_directories(backupDir);
    std::filesystem::copy_file(canonicalPath, backupPath, std::filesystem::copy_options::overwrite_existing);
    {
        std::ofstream primary(autosavePath, std::ios::binary | std::ios::trunc);
        primary << "{\"version\":";
    }

    std::vector<std::string> candidates{autosavePath.string()};
    const auto backups = AutosaveManager::listBackupsForAutosavePath(autosavePath.string());
    candidates.insert(candidates.end(), backups.begin(), backups.end());

    auto recoveredTracks = makeProject("State That Must Be Replaced");
    auto selected = ProjectSerializer::loadFirstValid(candidates, recoveredTracks, canonicalPath.string());
    require(selected.result.ok, "recovery rejected every candidate");
    require(selected.loadedPath == backupPath.string(), "recovery did not fall back from corrupt primary");
    require(recoveredTracks->getChannelCount() == 1, "recovery did not replace the active project model");
    require(recoveredTracks->getChannel(0) && recoveredTracks->getChannel(0)->getName() == "Lifecycle Lane",
            "recovery left the pre-existing session model in place");

    document.recoverFrom(selected.loadedPath, canonicalPath.string());
    require(!document.requiresSaveAs(), "named recovery did not retain direct Save routing");
    require(document.windowTitle() == "Recovered - " + canonicalPath.string() + " - Aestra",
            "recovery state is not visible in the title");

    // Notes are placed by the timeline clock, the song's length by the playlist. A song opened with only the
    // playlist's tempo set plays its notes at the clock's old tempo, so an offline render drifts and is cut short.
    auto tempoTracks = std::make_shared<Aestra::Audio::TrackManager>();
    require(std::abs(tempoTracks->getTimelineClock().getCurrentTempo() - 126.0) > 1.0,
            "fixture tempo must differ from a new project's");
    const auto tempoLoad = ProjectSerializer::load(canonicalPath.string(), tempoTracks);
    require(tempoLoad.ok, "tempo fixture did not load");
    require(std::abs(tempoTracks->getPlaylistModel().getBPM() - 126.0) < 1e-6, "playlist did not take the song's tempo");
    require(std::abs(tempoTracks->getTimelineClock().getCurrentTempo() - 126.0) < 1e-6,
            "the clock that places notes did not take the song's tempo");

    // A song that fails halfway through opening puts the old one back, at the old one's tempo.
    const auto brokenPath = tempDir.path() / "broken.aes";
    Aestra::JSON broken = Aestra::JSON::parse(serialized.contents);
    Aestra::JSON brokenSource = Aestra::JSON::object();
    brokenSource.set("id", Aestra::JSON(1.0));
    brokenSource.set("path", Aestra::JSON(std::string("gone.wav")));
    Aestra::JSON brokenSources = Aestra::JSON::array();
    brokenSources.push(brokenSource);
    Aestra::JSON brokenPattern = Aestra::JSON::object();
    brokenPattern.set("id", Aestra::JSON(1.0));
    brokenPattern.set("type", Aestra::JSON(std::string("audio")));
    brokenPattern.set("sourceId", Aestra::JSON(1.0));
    brokenPattern.set("length", Aestra::JSON(4.0));
    brokenPattern.set("pieces", Aestra::JSON(false));
    Aestra::JSON brokenPatterns = Aestra::JSON::array();
    brokenPatterns.push(brokenPattern);
    broken.set("sources", brokenSources);
    broken.set("patterns", brokenPatterns);
    require(ProjectSerializer::writeAtomically(brokenPath.string(), broken.toString()), "broken fixture write failed");
    auto keptTracks = makeProject("Still Here");
    keptTracks->getPlaylistModel().setBPM(90.0);
    keptTracks->getTimelineClock().setTempo(90.0);
    const auto brokenLoad = ProjectSerializer::load(brokenPath.string(), keptTracks);
    require(!brokenLoad.ok && brokenLoad.errorMessage.find("piece data") != std::string::npos,
            "the broken song must fail partway, at its clip data: " + brokenLoad.errorMessage);
    require(keptTracks->getChannelCount() == 1, "the old song was not put back");
    require(std::abs(keptTracks->getPlaylistModel().getBPM() - 90.0) < 1e-6, "the old song came back at the broken one's tempo");
    require(std::abs(keptTracks->getTimelineClock().getCurrentTempo() - 90.0) < 1e-6,
            "the old song's notes came back at the broken one's tempo");

    std::string mismatchedContents = serialized.contents;
    const auto namePos = mismatchedContents.find("Lifecycle Lane");
    require(namePos != std::string::npos, "fixture project did not contain its channel name");
    mismatchedContents.replace(namePos, std::string("Lifecycle Lane").size(), "Lifecycle Lame");
    require(ProjectSerializer::writeAtomically(canonicalPath.string(), mismatchedContents),
            "integrity-mismatch fixture write failed");

    auto integrityTracks = makeProject("State That Must Be Replaced");
    const auto mismatch = ProjectSerializer::load(canonicalPath.string(), integrityTracks);
    require(mismatch.ok, "recoverable integrity mismatch should remain loadable");
    require(mismatch.integrity == ProjectSerializer::LoadIntegrity::Mismatch,
            "production serializer did not expose the integrity mismatch");

    document.openCanonical(canonicalPath.string());
    document.protectCanonicalFromOverwrite();
    require(document.requiresSaveAs(), "integrity mismatch did not block ordinary overwrite");
    require(document.windowTitle() == "Integrity Warning - " + canonicalPath.string() + " - Aestra",
            "integrity warning is not visible in the application title");

    document.adoptCanonical(reviewedPath.string());
    require(!document.requiresSaveAs(), "reviewed Save As target did not restore direct Save routing");
    require(!document.isOverwriteProtected(), "reviewed Save As did not clear overwrite protection");

    std::cout << "[PASS] ProjectLifecycleInteractionTest\n";
    return 0;
}
