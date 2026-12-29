// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Executable project-format policy: schema coverage, migration completeness,
// observable outcomes, historical fixtures, and non-destructive rejection.

#include "../../Source/Core/ProjectSerializer.h"
#include "../../Source/Core/ProjectUpgradeCopy.h"
#include "../Support/TestTempDirectory.h"
#include "Models/PatternSource.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

using namespace Aestra;
using namespace Aestra::Audio;

int g_failures = 0;

void require(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << "\n";
        ++g_failures;
    }
}

bool writeText(const std::filesystem::path& path, const std::string& contents) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << contents;
    return static_cast<bool>(out);
}

std::shared_ptr<TrackManager> makeTracks() {
    auto tracks = std::make_shared<TrackManager>();
    tracks->getPlaylistModel().setPatternManager(&tracks->getPatternManager());
    return tracks;
}

int readFixtureVersion(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    const std::string contents((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    bool consumedAll = false;
    const JSON root = JSON::parseStrict(contents, consumedAll);
    if (!consumedAll || !root.isObject() || !root.has("version") || !root["version"].isNumber()) {
        return 0;
    }
    return static_cast<int>(root["version"].asNumber());
}

std::vector<std::string> laneIds(const TrackManager& tracks) {
    std::vector<std::string> ids;
    for (const auto& id : tracks.getPlaylistModel().getLaneIDs()) {
        ids.push_back(id.toString());
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

std::vector<uint64_t> patternIds(TrackManager& tracks) {
    std::vector<uint64_t> ids;
    for (const auto& pattern : tracks.getPatternManager().getAllPatterns()) {
        if (pattern) {
            ids.push_back(pattern->id.value);
        }
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

std::vector<std::string> clipIds(TrackManager& tracks) {
    std::vector<std::string> ids;
    auto& playlist = tracks.getPlaylistModel();
    for (const auto& laneId : playlist.getLaneIDs()) {
        if (const auto* lane = playlist.getLane(laneId)) {
            for (const auto& clip : lane->clips) {
                ids.push_back(clip.id.toString());
            }
        }
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

std::vector<uint32_t> mixerChannelIds(const TrackManager& tracks) {
    std::vector<uint32_t> ids;
    for (size_t index = 0; index < tracks.getChannelCount(); ++index) {
        if (const auto* channel = tracks.getChannel(index)) {
            ids.push_back(channel->getChannelId());
        }
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

std::string bytesHex(const std::vector<uint8_t>& bytes) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (uint8_t byte : bytes) {
        out << std::setw(2) << static_cast<unsigned>(byte);
    }
    return out.str();
}

MigrationStepResult unchanged(JSON&) {
    return MigrationStepResult::Unchanged;
}

// Everything about a fixture file that loading it must leave alone. Bytes are
// the substantive claim; last-write time and size are metadata a rewrite would
// disturb even if the new contents happened to be identical.
struct FileSnapshot {
    bool exists{false};
    std::string bytes;
    std::uintmax_t size{0};
    std::filesystem::file_time_type lastWrite{};

    bool operator==(const FileSnapshot& other) const {
        return exists == other.exists && size == other.size && lastWrite == other.lastWrite && bytes == other.bytes;
    }
};

FileSnapshot snapshotFile(const std::filesystem::path& path) {
    FileSnapshot snapshot;
    std::error_code ec;
    snapshot.exists = std::filesystem::exists(path, ec);
    if (!snapshot.exists) {
        return snapshot;
    }
    snapshot.size = std::filesystem::file_size(path, ec);
    snapshot.lastWrite = std::filesystem::last_write_time(path, ec);
    std::ifstream in(path, std::ios::binary);
    snapshot.bytes.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return snapshot;
}

// Constitution rule 3: migration runs on an in-memory parse and never
// overwrites the original project. Asserted directly rather than inferred from
// "load does not call save" — a future asset-relink, integrity-repair or
// index-rebuild path could touch the file without going through save at all,
// and the user's only original copy is what is at stake.
void testLoadNeverModifiesTheOriginal() {
    const std::vector<const char*> fixtures = {
        "v1_minimal.aes",
        "v1_rich.aes",
        "v1_rich_assets/kick.wav",
        "v2/serializer-v2-identity.aes",
        "v2/serializer-v2-positional-mixer.aes",
        "v2/serializer-v2-legacy-audio-split.aes",
        "v2/legacy_audio_assets/shared.wav",
        "v3/serializer-v3-independent-mixer.aes",
        "v4/serializer-v4-automation-tension.aes",
    };

    for (const char* relative : fixtures) {
        const auto path = std::filesystem::path(AESTRA_PROJECT_FIXTURE_DIR) / relative;
        const FileSnapshot before = snapshotFile(path);
        require(before.exists, std::string("immutability probe: fixture missing: ") + relative);
        if (!before.exists) {
            continue;
        }

        // The referenced asset is not itself loadable as a project; snapshotting
        // it still proves a project load does not rewrite its dependencies.
        if (std::filesystem::path(relative).extension() == ".aes") {
            auto tracks = makeTracks();
            const auto result = ProjectSerializer::load(path.string(), tracks);
            require(result.ok, std::string("immutability probe: load failed: ") + relative + " " + result.errorMessage);
        }

        const FileSnapshot after = snapshotFile(path);
        require(after == before,
                std::string("loading modified the original fixture on disk: ") + relative +
                    " (bytes " + (after.bytes == before.bytes ? "same" : "CHANGED") + ", size " +
                    std::to_string(before.size) + " -> " + std::to_string(after.size) + ", mtime " +
                    (after.lastWrite == before.lastWrite ? "same" : "CHANGED") + ")");
    }
}

// Constitution rule 7: PROJECT_VERSION_MIN_SUPPORTED is a product promise, not
// a cleanup knob.
//
// Deliberately NOT a second copy of the constant — a mirrored value would be a
// competing version authority that drifts. This is a one-directional tripwire:
// it pins only the OLDEST schema Aestra ever released, so bumping
// PROJECT_VERSION_CURRENT needs no edit here, while narrowing compatibility
// fails and forces an explicit compatibility-policy decision in the same PR.
void testMinimumSupportedVersionIsAProductPromise() {
    constexpr int kOldestReleasedSchemaVersion = 1;
    require(ProjectSerializer::PROJECT_VERSION_MIN_SUPPORTED <= kOldestReleasedSchemaVersion,
            "PROJECT_VERSION_MIN_SUPPORTED was raised to " +
                std::to_string(ProjectSerializer::PROJECT_VERSION_MIN_SUPPORTED) +
                ", dropping support for schema v" + std::to_string(kOldestReleasedSchemaVersion) +
                ". That is a product decision requiring a release plan (compatibility constitution rule 7), "
                "not a convenience edit — update this test only alongside that decision.");
}

void testMigrationRegistry() {
    const auto& migrations = ProjectMigrations::getMigrations();
    std::string error;
    require(ProjectMigrations::validateRegistry(migrations, ProjectSerializer::PROJECT_VERSION_MIN_SUPPORTED,
                                                ProjectSerializer::PROJECT_VERSION_CURRENT, &error),
            "production migration registry incomplete: " + error);

    for (const auto& edge : migrations) {
        JSON root = JSON::object();
        root.set("version", JSON(static_cast<double>(edge.fromVersion)));
        const auto result =
            ProjectMigrations::runMigrationsWith(root, edge.fromVersion, edge.toVersion, std::vector<Migration>{edge});
        require(result.ok(), "registered migration edge failed");
        require(result.resultingVersion == edge.toVersion, "migration did not report its declared target");
        require(root["version"].asNumber() == static_cast<double>(edge.toVersion),
                "migration did not stamp its declared target");
    }

    std::vector<Migration> missing = {{1, 2, unchanged, "first edge only"}};
    JSON missingRoot = JSON::object();
    missingRoot.set("version", JSON(1.0));
    const auto missingResult = ProjectMigrations::runMigrationsWith(missingRoot, 1, 3, missing);
    require(!missingResult.ok() && missingResult.outcome == MigrationOutcome::Failed,
            "missing migration edge must fail loudly");

    std::vector<Migration> duplicate = {
        {1, 2, unchanged, "duplicate a"},
        {1, 2, unchanged, "duplicate b"},
        {2, 3, unchanged, "second edge"},
    };
    require(!ProjectMigrations::validateRegistry(duplicate, 1, 3, &error), "duplicate migration edge was accepted");

    std::vector<Migration> skipped = {{1, 3, unchanged, "skipped edge"}};
    require(!ProjectMigrations::validateRegistry(skipped, 1, 3, &error),
            "version-skipping migration edge was accepted");

    std::vector<Migration> transformed = {
        {1, 2,
         [](JSON& root) {
             root.set("renamedField", JSON("migrated"));
             return MigrationStepResult::Transformed;
         },
         "test-only real transformation"},
    };
    JSON transformedRoot = JSON::object();
    transformedRoot.set("version", JSON(1.0));
    const auto transformedResult = ProjectMigrations::runMigrationsWith(transformedRoot, 1, 2, transformed);
    require(transformedResult.ok() && transformedResult.outcome == MigrationOutcome::Transformed,
            "real transformation was not observable");

    ProjectSerializer::LoadResult lifecycleResult;
    lifecycleResult.migrationOutcome = transformedResult.outcome;
    require(lifecycleResult.requiresSaveAfterLoad(),
            "transformed load must require saving the upgraded representation");
    lifecycleResult.migrationOutcome = MigrationOutcome::None;
    require(!lifecycleResult.requiresSaveAfterLoad(), "plain/no-op load must not require an unsolicited save");

    std::vector<Migration> failed = {
        {1, 2, [](JSON&) { return MigrationStepResult::Failed; }, "test-only failure"},
    };
    JSON failedRoot = JSON::object();
    failedRoot.set("version", JSON(1.0));
    require(ProjectMigrations::runMigrationsWith(failedRoot, 1, 2, failed).outcome == MigrationOutcome::Failed,
            "failed migration outcome was not observable");
}

void testUnsupportedVersionsAreNonDestructive(const std::filesystem::path& tempDir) {
    auto tracks = makeTracks();
    tracks->getPlaylistModel().createLane("Existing Session");
    tracks->addChannel("Existing Session");
    const auto beforeLaneIds = laneIds(*tracks);
    const size_t beforeChannels = tracks->getChannelCount();

    for (int version : {0, ProjectSerializer::PROJECT_VERSION_CURRENT + 1}) {
        const auto path = tempDir / ("unsupported-" + std::to_string(version) + ".aes");
        require(writeText(path, "{\"version\":" + std::to_string(version) +
                                    ",\"tempo\":120,\"playhead\":0,\"sources\":[],\"patterns\":[],\"lanes\":[],"
                                    "\"arsenal\":{\"nextId\":1,\"units\":[]}}"),
                "could not write unsupported-version probe");
        const auto result = ProjectSerializer::load(path.string(), tracks);
        require(!result.ok, "unsupported version loaded");
        require(laneIds(*tracks) == beforeLaneIds && tracks->getChannelCount() == beforeChannels,
                "unsupported version mutated the existing in-memory session");
    }
}

void assertV2Semantics(TrackManager& tracks, const std::string& generation) {
    const auto ids = tracks.getPlaylistModel().getLaneIDs();
    require(ids.size() == 1, generation + ": v2 lane count");
    const auto* lane = ids.empty() ? nullptr : tracks.getPlaylistModel().getLane(ids.front());
    require(lane != nullptr && lane->name == "V2 Identity Lane", generation + ": v2 lane name");
    if (lane) {
        require(lane->clips.size() == 1, generation + ": v2 clip count");
        require(lane->automationCurves.size() == 1, generation + ": v2 automation count");
        if (!lane->automationCurves.empty()) {
            require(lane->automationCurves[0].effectSlot == 3 && lane->automationCurves[0].paramId == 17,
                    generation + ": v2 plugin automation address");
        }
    }
    require(tracks.getChannelCount() == 1, generation + ": v2 channel count");
}

// The v2 -> v3 change is topological: v2 pairs a lane with a mixer channel
// POSITIONALLY and writes the channel's state into the lane object; v3 persists
// lanes and channels as independent records with stable identities.
//
// serializer-v2-identity.aes has one lane and one channel, so it proves the
// traversal works but cannot distinguish a correct pairing from a wrong one.
// This fixture has three lanes, two of which SHARE A NAME, with every value
// distinct per position. A loader that pairs by name merges the first two; one
// that loses order swaps them; one that merges channels collapses the count.
// Each of those changes at least one assertion below.
void assertV2PositionalMixerSemantics(TrackManager& tracks, const std::string& generation) {
    auto& playlist = tracks.getPlaylistModel();
    const auto ids = playlist.getLaneIDs();

    require(ids.size() == 3, generation + ": v2 positional lane count (got " + std::to_string(ids.size()) + ")");
    require(tracks.getChannelCount() == 3,
            generation + ": v2 positional channel count (got " + std::to_string(tracks.getChannelCount()) +
                ") — a name-keyed pairing would merge the two same-named lanes");
    if (ids.size() != 3 || tracks.getChannelCount() != 3) {
        return;
    }

    struct Expected {
        const char* name;
        float volume;
        float pan;
        bool muted;
        bool solo;
        float width;
        int colorIndex;
        int inputIndex;
        bool soloSafe;
        bool armed;
    };
    // Ordered by position, matching generation order.
    const Expected expected[3] = {
        {"Shared Name",   0.40f, -0.75f, true,  false, 0.50f, 1, 2, true,  false},
        {"Shared Name",   0.90f,  0.50f, false, true,  1.50f, 2, 5, false, true},
        {"Distinct Lane", 0.65f,  0.25f, false, false, 1.00f, 3, 7, false, false},
    };

    for (size_t i = 0; i < 3; ++i) {
        const std::string at = generation + ": lane " + std::to_string(i);
        const auto* lane = playlist.getLane(ids[i]);
        require(lane != nullptr, at + " missing");
        if (lane) {
            require(lane->name == expected[i].name, at + " name (got '" + lane->name + "')");
            require(lane->volume == expected[i].volume, at + " volume");
            require(lane->pan == expected[i].pan, at + " pan");
            require(lane->muted == expected[i].muted, at + " mute");
            require(lane->solo == expected[i].solo, at + " solo");
        }

        const auto* channel = tracks.getChannel(i);
        require(channel != nullptr, at + " channel missing");
        if (channel) {
            require(channel->getWidth() == expected[i].width, at + " channel width");
            require(channel->getTrackColorIndex() == expected[i].colorIndex, at + " channel color index");
            require(channel->getInputChannelIndex() == expected[i].inputIndex, at + " channel input index");
            require(channel->isSoloSafe() == expected[i].soloSafe, at + " channel solo-safe");
            require(channel->isArmed() == expected[i].armed, at + " channel armed");
        }

        // FD-14 #6/#8: the legacy lane `armed` flag migrates onto the lane's
        // created Track, so pre-FD-14 recording-arm intent survives the
        // ownership migration instead of silently vanishing.
        const auto* track = tracks.getTrackForLane(ids[i]);
        require(track != nullptr, at + " track missing (FD-14 ownership)");
        if (track) {
            require(track->armed == expected[i].armed, at + " track armed must inherit legacy lane armed");
        }
    }

    require(tracks.hasArmedTracks(),
            generation + ": migrated armed track must satisfy hasArmedTracks()");

    // Routing is a separate concern from level state: it must survive the
    // topology change with its target still resolving to the intended channel.
    const auto* first = tracks.getChannel(0);
    const auto* second = tracks.getChannel(1);
    const auto* third = tracks.getChannel(2);
    if (first && second && third) {
        const auto sends = first->getSends();
        require(sends.size() == 1, generation + ": channel 0 send count (got " + std::to_string(sends.size()) + ")");
        if (sends.size() == 1) {
            require(sends[0].targetChannelId == third->getChannelId(),
                    generation + ": channel 0 send target must still resolve to channel 2");
            require(sends[0].gain == 0.625f, generation + ": channel 0 send gain");
            require(sends[0].pan == -0.25f, generation + ": channel 0 send pan");
            require(!sends[0].postFader, generation + ": channel 0 send pre-fader tap");
        }
        require(second->getMainOutputId() == third->getChannelId(),
                generation + ": channel 1 non-default main output");
        require(first->getChannelId() != second->getChannelId() &&
                    second->getChannelId() != third->getChannelId() &&
                    first->getChannelId() != third->getChannelId(),
                generation + ": v3 channel identities must be distinct");
    }
}

// The loader-side transformation this PR's contract exists to make observable.
//
// v2 never writes `mixerChannelId` on a pattern — the token appears zero times
// in the v2 serializer — so every v2 audio pattern is "legacy" to the v3
// loader. When ONE such pattern is placed on TWO lanes, v3 cannot represent it
// as a single pattern (a pattern now owns its destination channel), so the
// loader calls clonePattern and repoints the second clip.
//
// That MANUFACTURES a pattern the file does not contain. Before this was
// wired, the load still reported MigrationOutcome::None and AestraApp marked
// the project clean: the user was never told their project had changed shape,
// and closing without saving discarded the loader's work silently.
void assertV2LegacyAudioSplitSemantics(TrackManager& tracks, const ProjectSerializer::LoadResult& result,
                                       const std::string& generation) {
    auto& playlist = tracks.getPlaylistModel();
    const auto laneIdList = playlist.getLaneIDs();

    require(laneIdList.size() == 2, generation + ": legacy-audio lane count");
    require(tracks.getChannelCount() == 2, generation + ": legacy-audio channel count");
    if (laneIdList.size() != 2 || tracks.getChannelCount() != 2) {
        return;
    }

    // The split produced one pattern per destination channel.
    auto patterns = tracks.getPatternManager().getAllPatterns();
    size_t audioPatterns = 0;
    for (const auto& pattern : patterns) {
        if (pattern && pattern->isAudio()) ++audioPatterns;
    }
    require(audioPatterns == 2,
            generation + ": one legacy audio pattern must become two in memory (got " +
                std::to_string(audioPatterns) + ")");

    // Each lane's clip must address a DIFFERENT pattern, and each of those
    // patterns must be routed to that lane's own channel. A split that produced
    // two patterns but left both clips on one of them would be worse than none.
    std::vector<uint64_t> clipPatternIds;
    std::vector<uint32_t> laneChannelIds;
    for (size_t i = 0; i < laneIdList.size(); ++i) {
        const auto* lane = playlist.getLane(laneIdList[i]);
        const auto* channel = tracks.getChannel(i);
        require(lane && lane->clips.size() == 1,
                generation + ": lane " + std::to_string(i) + " must hold exactly one clip");
        if (!lane || lane->clips.size() != 1 || !channel) continue;
        clipPatternIds.push_back(lane->clips[0].patternId.value);
        laneChannelIds.push_back(channel->getChannelId());

        const auto* pattern = tracks.getPatternManager().getPattern(lane->clips[0].patternId);
        require(pattern != nullptr, generation + ": lane " + std::to_string(i) + " clip pattern missing");
        if (pattern) {
            require(pattern->getMixerChannelId() == channel->getChannelId(),
                    generation + ": lane " + std::to_string(i) + " pattern routed to channel " +
                        std::to_string(pattern->getMixerChannelId()) + ", expected " +
                        std::to_string(channel->getChannelId()));
        }
    }
    require(clipPatternIds.size() == 2 && clipPatternIds[0] != clipPatternIds[1],
            generation + ": the two lanes must address distinct patterns after the split");
    require(laneChannelIds.size() == 2 && laneChannelIds[0] != laneChannelIds[1],
            generation + ": the two lanes must own distinct mixer channels");

    // On the FIRST load the split is work the file does not contain, so it must
    // be reported. On the second (post-save) load the file already holds both
    // patterns, so nothing is split and the count is zero — asserted by the
    // caller, which knows which generation this is.
    if (result.legacyAudioPatternsSplit > 0) {
        require(result.migrationOutcome == MigrationOutcome::Transformed,
                generation + ": a legacy split must report Transformed");
        require(result.requiresSaveAfterLoad(),
                generation + ": a legacy split must require saving");
    }
}

// v4 (V8-A6): automation tension is audible and is NOT migrated away. The fixture's one
// Volume curve has segments of tension 0.6 (early) and -0.4 (late) between three points.
void assertV4TensionSemantics(TrackManager& tracks, const std::string& generation) {
    auto& playlist = tracks.getPlaylistModel();
    require(playlist.getLaneCount() == 1, generation + ": v4 lane count");
    if (playlist.getLaneCount() != 1) return;
    const auto* lane = playlist.getLane(playlist.getLaneId(0));
    require(lane && lane->automationCurves.size() == 1, generation + ": v4 automation curve count");
    if (!lane || lane->automationCurves.size() != 1) return;
    const auto& curve = lane->automationCurves[0];
    require(curve.points.size() == 3, generation + ": v4 point count");
    if (curve.points.size() != 3) return;
    require(curve.points[0].curve == 0.6f && curve.points[1].curve == -0.4f && curve.points[2].curve == 0.0f,
            generation + ": v4 tensions load exactly, unmigrated");
    require(curve.getValueAtBeat(2.0) > 0.2f + 0.5f * (0.9f - 0.2f),
            generation + ": the 0.6 segment is above linear at its midpoint (tension is audible)");
    require(curve.getValueAtBeat(6.0) > 0.9f + 0.5f * (0.3f - 0.9f),
            generation + ": the -0.4 segment falls late, so it is above linear at its midpoint too");
}

void assertV3Semantics(TrackManager& tracks, const ProjectSerializer::LoadResult& result,
                       const std::string& generation) {
    require(tracks.getChannelCount() == 2, generation + ": v3 independent channel count");
    require(tracks.getPlaylistModel().getLaneCount() == 1, generation + ": v3 lane/channel independence");
    require(mixerChannelIds(tracks) == std::vector<uint32_t>({41, 77}),
            generation + ": v3 stable mixer channel identities");
    require(result.missingPlugins.size() == 1, generation + ": missing plugin report");
    if (tracks.getChannelCount() >= 1) {
        const auto* slot = tracks.getChannel(0)->getEffectChain().getSlot(3);
        require(slot && slot->hasMissingPlugin() && slot->isOccupied(),
                generation + ": missing plugin placeholder occupancy");
        require(slot && slot->missingPluginId == "com.aestra.fixture.missing-effect",
                generation + ": missing plugin id");
        require(slot && slot->bypassed.load(), generation + ": missing plugin bypass");
        require(slot && slot->dryWetMix.load() == 0.375f, generation + ": missing plugin dry/wet");
        const std::vector<uint8_t> expectedState{0x10, 0x20, 0x30, 0x40, 0x00, 0xFF};
        require(slot && slot->missingPluginState == expectedState,
                generation + ": missing plugin opaque state (expected " + bytesHex(expectedState) + ", got " +
                    (slot ? bytesHex(slot->missingPluginState) : std::string("<no slot>")) + ")");
    }
}

void testFixtureCorpus(const std::filesystem::path& tempDir) {
    // `semantics` selects the per-fixture assertions: two fixtures can share a
    // schema version while pinning different things about it, so the version
    // number alone cannot dispatch.
    enum class Semantics { Structural, V2Identity, V2PositionalMixer, V2LegacyAudioSplit, V3IndependentMixer, V4Tension };
    struct Fixture {
        int version;
        const char* relativePath;
        Semantics semantics;
        // What the FIRST load must report. Most historical fixtures are read
        // without transformation, so version advancement alone leaves them
        // clean. A fixture whose shape forces the loader to manufacture data
        // must report Transformed instead — stated per fixture so neither
        // answer can be assumed.
        MigrationOutcome expectedFirstLoadOutcome;
    };
    const std::vector<Fixture> fixtures = {
        {1, "v1_minimal.aes", Semantics::Structural, MigrationOutcome::None},
        // v1_rich and v2-identity store non-zero automation tension, which v3->v4 resets to
        // linear (V8-A6): a transformation, so they load dirty, marked upgraded.
        {1, "v1_rich.aes", Semantics::Structural, MigrationOutcome::Transformed},
        {2, "v2/serializer-v2-identity.aes", Semantics::V2Identity, MigrationOutcome::Transformed},
        {2, "v2/serializer-v2-positional-mixer.aes", Semantics::V2PositionalMixer, MigrationOutcome::None},
        {2, "v2/serializer-v2-legacy-audio-split.aes", Semantics::V2LegacyAudioSplit, MigrationOutcome::Transformed},
        {3, "v3/serializer-v3-independent-mixer.aes", Semantics::V3IndependentMixer, MigrationOutcome::None},
        {4, "v4/serializer-v4-automation-tension.aes", Semantics::V4Tension, MigrationOutcome::None},
    };

    for (int version = ProjectSerializer::PROJECT_VERSION_MIN_SUPPORTED;
         version <= ProjectSerializer::PROJECT_VERSION_CURRENT; ++version) {
        require(std::any_of(fixtures.begin(), fixtures.end(),
                            [version](const Fixture& fixture) { return fixture.version == version; }),
                "supported schema v" + std::to_string(version) + " has no fixture");
    }

    for (const auto& fixture : fixtures) {
        const auto path = std::filesystem::path(AESTRA_PROJECT_FIXTURE_DIR) / fixture.relativePath;
        require(std::filesystem::exists(path), std::string("fixture missing: ") + fixture.relativePath);
        if (!std::filesystem::exists(path)) {
            continue;
        }
        require(readFixtureVersion(path) == fixture.version,
                std::string("fixture version mismatch: ") + fixture.relativePath);

        auto firstTracks = makeTracks();
        const auto first = ProjectSerializer::load(path.string(), firstTracks);
        require(first.ok, std::string("fixture load failed: ") + fixture.relativePath + " " + first.errorMessage);
        if (!first.ok) {
            continue;
        }
        require(first.sourceSchemaVersion == fixture.version, "source schema metadata mismatch");
        require(first.resultingSchemaVersion == ProjectSerializer::PROJECT_VERSION_CURRENT,
                "resulting schema metadata mismatch");
        require(first.migrationOutcome == fixture.expectedFirstLoadOutcome,
                std::string("unexpected migration outcome for ") + fixture.relativePath);
        const bool expectDirty = fixture.expectedFirstLoadOutcome == MigrationOutcome::Transformed;
        require(first.requiresSaveAfterLoad() == expectDirty,
                std::string("dirty-state decision wrong for ") + fixture.relativePath +
                    (expectDirty ? " (a transformed load must require saving)"
                                 : " (a no-op/current load must remain clean)"));
        // Version advancement alone must never be the reason a load is dirty.
        if (!expectDirty && first.schemaVersionAdvanced()) {
            require(!first.requiresSaveAfterLoad(),
                    std::string("schema advancement alone marked ") + fixture.relativePath + " dirty");
        }

        const auto firstLaneIds = laneIds(*firstTracks);
        const auto firstPatternIds = patternIds(*firstTracks);
        const auto firstClipIds = clipIds(*firstTracks);
        const auto firstMixerChannelIds = mixerChannelIds(*firstTracks);
        const std::string label = std::string(fixture.relativePath) + " first load";
        switch (fixture.semantics) {
            case Semantics::V2Identity: assertV2Semantics(*firstTracks, label); break;
            case Semantics::V2PositionalMixer: assertV2PositionalMixerSemantics(*firstTracks, label); break;
            case Semantics::V2LegacyAudioSplit: assertV2LegacyAudioSplitSemantics(*firstTracks, first, label); break;
            case Semantics::V3IndependentMixer: assertV3Semantics(*firstTracks, first, label); break;
            case Semantics::V4Tension: assertV4TensionSemantics(*firstTracks, label); break;
            case Semantics::Structural: break;
        }

        const auto serialized = ProjectSerializer::serialize(firstTracks, first.tempo, first.playhead, 2);
        require(serialized.ok, std::string("fixture re-serialize failed: ") + fixture.relativePath);
        if (!serialized.ok) {
            continue;
        }
        const auto resavedPath = tempDir / ("resaved-v" + std::to_string(fixture.version) + "-" +
                                            std::filesystem::path(fixture.relativePath).filename().string());
        require(writeText(resavedPath, serialized.contents), "could not write fixture re-save");
        require(readFixtureVersion(resavedPath) == ProjectSerializer::PROJECT_VERSION_CURRENT,
                "fixture re-save did not emit current schema");

        auto secondTracks = makeTracks();
        const auto second = ProjectSerializer::load(resavedPath.string(), secondTracks);
        require(second.ok, std::string("fixture re-save reload failed: ") + fixture.relativePath);
        if (!second.ok) {
            continue;
        }
        // Save -> load must reach a STABLE current representation: whatever the
        // loader had to manufacture is now in the file, so reloading it performs
        // no further transformation and the project comes back clean.
        require(second.migrationOutcome == MigrationOutcome::None,
                std::string("re-saved ") + fixture.relativePath + " must not transform again");
        require(!second.requiresSaveAfterLoad(),
                std::string("re-saved ") + fixture.relativePath + " must reload clean");
        require(second.legacyAudioPatternsSplit == 0,
                std::string("re-saved ") + fixture.relativePath + " must not need another legacy split");

        require(laneIds(*secondTracks) == firstLaneIds, "lane identities changed across fixture re-save");
        require(patternIds(*secondTracks) == firstPatternIds, "pattern identities changed across fixture re-save");
        require(clipIds(*secondTracks) == firstClipIds, "clip identities changed across fixture re-save");
        require(mixerChannelIds(*secondTracks) == firstMixerChannelIds,
                "mixer channel identities changed across fixture re-save");
        // Save -> load stability: the same assertions must hold after the
        // document has been re-emitted as v3 and read back.
        const std::string secondLabel = std::string(fixture.relativePath) + " second load";
        switch (fixture.semantics) {
            case Semantics::V2Identity: assertV2Semantics(*secondTracks, secondLabel); break;
            case Semantics::V2PositionalMixer: assertV2PositionalMixerSemantics(*secondTracks, secondLabel); break;
            case Semantics::V2LegacyAudioSplit: assertV2LegacyAudioSplitSemantics(*secondTracks, second, secondLabel); break;
            case Semantics::V3IndependentMixer: assertV3Semantics(*secondTracks, second, secondLabel); break;
            case Semantics::V4Tension: assertV4TensionSemantics(*secondTracks, secondLabel); break;
            case Semantics::Structural: break;
        }
    }
}

std::string readBytes(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// The first save over an older-schema file keeps that file, byte for byte, as
// Song.vN.aes beside it, and no later save touches it: .bak rotates and history
// is pruned, so this is what still opens in the older Aestra.
void testFirstSaveKeepsThePreUpgradeFile(const std::filesystem::path& tempDir) {
    namespace fs = std::filesystem;
    const fs::path project = tempDir / "upgrade-me.aes";
    fs::copy_file(fs::path(AESTRA_PROJECT_FIXTURE_DIR) / "v3/serializer-v3-independent-mixer.aes", project,
                  fs::copy_options::overwrite_existing);
    const std::string original = readBytes(project);

    auto tracks = makeTracks();
    const auto loaded = ProjectSerializer::load(project.string(), tracks);
    require(loaded.ok, "pre-upgrade: v3 fixture did not load");
    require(ProjectSerializer::save(project.string(), tracks, loaded.tempo, loaded.playhead),
            "pre-upgrade: first save failed");

    const fs::path copy = ProjectUpgradeCopy::pathFor(project.string(), 3);
    require(copy == tempDir / "upgrade-me.v3.aes", "pre-upgrade: the copy is named Song.v3.aes");
    require(fs::exists(copy) && readBytes(copy) == original, "pre-upgrade: the v3 file is kept byte for byte");
    require(readFixtureVersion(project) == ProjectSerializer::PROJECT_VERSION_CURRENT,
            "pre-upgrade: the project itself is saved at the current schema");

    require(ProjectSerializer::save(project.string(), tracks, loaded.tempo, loaded.playhead),
            "pre-upgrade: second save failed");
    require(readBytes(copy) == original, "pre-upgrade: a later save never touches the kept file");
    require(readFixtureVersion(project.string() + ".bak") == ProjectSerializer::PROJECT_VERSION_CURRENT,
            "pre-upgrade: (by then .bak already holds the upgraded file, which is why the copy exists)");

    // Upgrading again (say after rolling back to an older build) never replaces the
    // copy already kept: the first pre-upgrade file is the one guaranteed to survive.
    fs::copy_file(fs::path(AESTRA_PROJECT_FIXTURE_DIR) / "v3/serializer-v3-independent-mixer.aes", project,
                  fs::copy_options::overwrite_existing);
    require(writeText(copy, "kept from the first upgrade"), "pre-upgrade: seed an existing copy");
    require(ProjectSerializer::save(project.string(), tracks, loaded.tempo, loaded.playhead),
            "pre-upgrade: re-upgrade save failed");
    require(readBytes(copy) == "kept from the first upgrade", "pre-upgrade: an existing copy is never replaced");

    // A current-schema file is not an upgrade: no copy.
    const fs::path current = tempDir / "already-current.aes";
    require(ProjectSerializer::save(current.string(), tracks, loaded.tempo, loaded.playhead), "current: save");
    require(ProjectSerializer::save(current.string(), tracks, loaded.tempo, loaded.playhead), "current: resave");
    for (int v = 1; v <= ProjectSerializer::PROJECT_VERSION_CURRENT; ++v) {
        require(!fs::exists(ProjectUpgradeCopy::pathFor(current.string(), v)),
                "current: saving a current-schema file keeps no pre-upgrade copy");
    }

    // An unreadable file never blocks a save.
    const fs::path corrupt = tempDir / "corrupt.aes";
    require(writeText(corrupt, "{not json"), "corrupt: write");
    require(ProjectSerializer::save(corrupt.string(), tracks, loaded.tempo, loaded.playhead),
            "corrupt: an unreadable old file does not stop the save");
}

std::string withKey(const std::string& contents, const char* key, double value) {
    JSON root = JSON::parse(contents);
    root.set(key, JSON(value));
    return root.toString();
}

// Owner, 28 Dec 2026: a song from a newer Aestra opens in an older one when the newer one says it can, and nothing
// the older one does not know is lost: its file is never replaced without a copy beside it.
void testANewerSongOpensAndIsNeverLost(const std::filesystem::path& tempDir) {
    namespace fs = std::filesystem;
    auto source = makeTracks();
    source->getPlaylistModel().createLane("From the future");
    source->addChannel("From the future");
    const std::string now = ProjectSerializer::serialize(source, 120.0, 0.0, 0).contents;
    const double next = ProjectVersion::kCurrent + 1;
    const std::string nextVersion = withKey(withKey(now, "version", next), "hologram", 7);

    struct Case {
        const char* what;
        std::string contents;
        bool opens, newer;
    };
    const Case cases[] = {
        {"our own file", now, true, false},
        {"a newer version that this Aestra may open", nextVersion, true, true},
        {"a newer version that needs a newer Aestra", withKey(nextVersion, ProjectVersion::kOpensWithKey, next), false, true},
        {"a newer version that says nothing", withKey(nextVersion, ProjectVersion::kOpensWithKey, 0), false, true},
        {"our version, saved with more in it", withKey(now, ProjectVersion::kRevisionKey, ProjectVersion::kRevision + 1), true, true},
    };
    for (const Case& c : cases) {
        const fs::path path = tempDir / "from-newer.aes";
        require(writeText(path, c.contents), "newer: write");
        auto tracks = makeTracks();
        const auto loaded = ProjectSerializer::load(path.string(), tracks);
        require(loaded.ok == c.opens, std::string("newer: ") + c.what + (c.opens ? " opens" : " is refused"));
        require(loaded.savedByNewer == c.newer, std::string("newer: ") + c.what + " is told apart");
        require(loaded.needsNewer == !c.opens, std::string("newer: ") + c.what + " asks for an update only when it needs one");
        if (loaded.ok) require(tracks->getPlaylistModel().getLaneIDs().size() == 1, std::string("newer: ") + c.what + " has its track");
    }

    // Saved over all the same (a version switch, a recovered autosave): the newer file is kept, every time.
    const fs::path song = tempDir / "Song.aes";
    require(writeText(song, nextVersion) && ProjectSerializer::save(song.string(), source, 120.0, 0.0), "newer: first save");
    require(readBytes(tempDir / "Song.newer.aes") == nextVersion, "newer: its file is kept byte for byte");
    require(ProjectSerializer::save(song.string(), source, 120.0, 0.0) && !fs::exists(tempDir / "Song.newer-2.aes"),
            "newer: once saved here it is our own file, and no copy is made");
    const std::string again = withKey(nextVersion, "hologram", 8);
    require(writeText(song, again) && ProjectSerializer::save(song.string(), source, 120.0, 0.0), "newer: second time");
    require(readBytes(tempDir / "Song.newer.aes") == nextVersion && readBytes(tempDir / "Song.newer-2.aes") == again,
            "newer: later work from the newer Aestra gets a copy of its own");

    // Broken as well as newer: an update would not help, so it is not what the notice says.
    const fs::path broken = tempDir / "newer-broken.aes";
    require(writeText(broken, withKey(nextVersion, "lanes", 3)), "newer: write a broken one");
    const auto refused = ProjectSerializer::load(broken.string(), makeTracks());
    require(!refused.ok && refused.savedByNewer && !refused.needsNewer, "newer: a broken file is refused as broken");

#ifndef _WIN32
    // No copy, no save. The name leaves room for ".bak" and ".tmp" but not for ".newer".
    const fs::path crowded = tempDir / (std::string(246, 'n') + ".aes");
    require(writeText(crowded, now) && ProjectSerializer::save(crowded.string(), source, 120.0, 0.0), "newer: our own file saves under that name");
    fs::remove(crowded.string() + ".bak");
    require(writeText(crowded, nextVersion) && !ProjectSerializer::save(crowded.string(), source, 120.0, 0.0),
            "newer: when its copy cannot be made the save stops");
    require(readBytes(crowded) == nextVersion && !fs::exists(crowded.string() + ".bak"), "newer: and the file is as it was");
#endif

    // A recovered autosave: the copy goes beside the main file, not in the folder of backups, which is pruned.
    const fs::path autosaves = tempDir / "autosaves", backups = autosaves / "backups";
    fs::create_directories(backups);
    const std::string main = (autosaves / "autosave.aes").string(), backup = (backups / "1.aes").string();
    require(writeText(main, nextVersion) && writeText(backup, again), "newer: autosaves");
    require(ProjectUpgradeCopy::keepNewerAutosaves({main, backup}, backup, ProjectVersion::kCurrent), "newer: autosaves are kept");
    require(readBytes(autosaves / "autosave.newer.aes") == nextVersion && readBytes(autosaves / "autosave.newer-2.aes") == again &&
                std::distance(fs::directory_iterator(backups), fs::directory_iterator{}) == 1,
            "newer: the main one and the one that opened, both beside the main one");
    require(writeText(main, now) && ProjectUpgradeCopy::keepNewerAutosaves({main}, main, ProjectVersion::kCurrent) &&
                !fs::exists(autosaves / "autosave.newer-3.aes"),
            "newer: our own autosave needs no copy");
    require(ProjectUpgradeCopy::keepNewerAutosaves({(autosaves / "gone.aes").string()}, "", ProjectVersion::kCurrent), "newer: a file that is not there needs no copy");
    require(!ProjectUpgradeCopy::keepNewerAutosaves({backups.string()}, "", ProjectVersion::kCurrent), "newer: one that is there but cannot be read stops the recovery");
}

void testCurrentLoadMetadata(const std::filesystem::path& tempDir) {
    auto source = makeTracks();
    source->getPlaylistModel().createLane("Current");
    source->addChannel("Current");
    const auto serialized = ProjectSerializer::serialize(source, 120.0, 0.0, 0);
    const auto path = tempDir / "current.aes";
    require(serialized.ok && writeText(path, serialized.contents), "current metadata probe write failed");

    auto destination = makeTracks();
    const auto result = ProjectSerializer::load(path.string(), destination);
    require(result.ok, "current metadata probe load failed");
    require(result.sourceSchemaVersion == ProjectSerializer::PROJECT_VERSION_CURRENT,
            "current load source version metadata");
    require(result.resultingSchemaVersion == ProjectSerializer::PROJECT_VERSION_CURRENT,
            "current load resulting version metadata");
    require(result.migrationOutcome == MigrationOutcome::None && !result.requiresSaveAfterLoad(),
            "plain current load must remain clean");
}

} // namespace

int main() {
    const Aestra::Tests::ScopedTempDirectory tempDir{"ProjectCompatibilityPolicy"};
    testMigrationRegistry();
    testMinimumSupportedVersionIsAProductPromise();
    testUnsupportedVersionsAreNonDestructive(tempDir.path());
    testCurrentLoadMetadata(tempDir.path());
    testANewerSongOpensAndIsNeverLost(tempDir.path());
    testFixtureCorpus(tempDir.path());
    testLoadNeverModifiesTheOriginal();
    testFirstSaveKeepsThePreUpgradeFile(tempDir.path());

    if (g_failures != 0) {
        std::cerr << "[FAIL] ProjectCompatibilityPolicyTest: " << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "[PASS] ProjectCompatibilityPolicyTest\n";
    return 0;
}
