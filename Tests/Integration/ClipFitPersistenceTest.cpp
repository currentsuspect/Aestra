// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

// Fit-to-bars persistence regression (#863): the fit transaction writes the
// canonical durationSeconds (serializer-preferred field). This test pins that
// a fitted pitch+rate clip round-trips with the #746 invariant intact —
// durationSeconds == beatToSeconds(durationBeats) / effectiveVarispeed —
// so the stale-varispeed defect can never silently land in a saved project.

#include "../../Source/Core/ProjectSerializer.h"
#include "../Support/TestTempDirectory.h"
#include "Commands/FollowTempoCommand.h"
#include "Commands/CommandTransaction.h"
#include "Commands/SetClipEditsCommand.h"
#include "Commands/TrimClipCommand.h"
#include "Models/ClipFit.h"
#include "Models/ClipSource.h"
#include "Models/PatternSource.h"
#include "Models/TrackManager.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace {

// Minimal PCM 16-bit mono WAV writer (enough to satisfy SourceManager file loading).
bool writeMinimalWavMono16(const std::filesystem::path& path, int sampleRate, int numSamples) {
    if (sampleRate <= 0 || numSamples <= 0)
        return false;

    const int numChannels = 1;
    const int bitsPerSample = 16;
    const int bytesPerSample = bitsPerSample / 8;
    const int blockAlign = numChannels * bytesPerSample;
    const int byteRate = sampleRate * blockAlign;
    const std::uint32_t dataSize = static_cast<std::uint32_t>(numSamples * blockAlign);

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;

    auto writeU32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
    auto writeU16 = [&](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };

    out.write("RIFF", 4);
    writeU32(36u + dataSize);
    out.write("WAVE", 4);
    out.write("fmt ", 4);
    writeU32(16);
    writeU16(1);
    writeU16(numChannels);
    writeU32(static_cast<std::uint32_t>(sampleRate));
    writeU32(static_cast<std::uint32_t>(byteRate));
    writeU16(static_cast<std::uint16_t>(blockAlign));
    writeU16(static_cast<std::uint16_t>(bitsPerSample));
    out.write("data", 4);
    writeU32(dataSize);
    for (int i = 0; i < numSamples; ++i) {
        std::int16_t s = static_cast<std::int16_t>((i % 200) * 100);
        out.write(reinterpret_cast<const char*>(&s), sizeof(s));
    }
    return true;
}

void require(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        std::exit(1);
    }
}

} // namespace

int main() {
    using namespace Aestra::Audio;

    const Aestra::Tests::ScopedTempDirectory tempDirScope{"ClipFitPersistence"};
    const auto& tempDir = tempDirScope.path();
    const auto wavPath = tempDir / "fit-src.wav";
    const auto projectPath = tempDir / "fitted.aes";

    require(writeMinimalWavMono16(wavPath, 48000, 48000), "failed to write 1s test WAV");

    // --- Arrange: one 1s audio clip at default [0, 2 beats) @120 BPM.
    auto tm1 = std::make_shared<TrackManager>();
    tm1->getPlaylistModel().setPatternManager(&tm1->getPatternManager());

    auto& sm1 = tm1->getSourceManager();
    const ClipSourceID srcId = sm1.getOrCreateSource(wavPath.string());
    require(srcId.isValid(), "source failed to load");

    AudioSlicePayload payload;
    payload.audioSourceId = srcId;
    payload.slices.push_back({0.0, 48000.0});
    const PatternID patId = tm1->getPatternManager().createAudioPattern("FitSrc", 2.0, payload);
    require(patId.isValid(), "pattern failed to create");

    auto& playlist1 = tm1->getPlaylistModel();
    playlist1.setBPM(120.0);
    const PlaylistLaneID laneId = playlist1.createLane("Fit Lane");
    require(laneId.isValid(), "lane failed to create");

    const ClipInstanceID clipId = playlist1.addClipFromPattern(laneId, patId, 0.0, 2.0);
    require(clipId.isValid(), "clip failed to add");

    // --- Act: the panel's fit transaction — pitch +12, edits FIRST, trim second
    // (1 s content, 1 bar @120 BPM = 2 s span -> effective 0.5x, base 0.25x).
    auto* clip = playlist1.getClip(clipId);
    const auto fit = computeFitToBars(1.0, playlist1.getBPM(), 1, 12.0f);
    require(fit.has_value(), "fit math failed");
    require(fit && !fit->rateClamped, "expected an unclamped fit for this scenario");

    ClipEdits edits = clip->edits;
    edits.pitchSemitones = 12.0f;
    edits.playbackRate = fit->playbackRate;
    auto& history = tm1->getCommandHistory();
    history.beginTransaction(std::make_shared<CommandTransaction>("Fit clip to bars"));
    history.pushAndExecute(std::make_shared<SetClipEditsCommand>(playlist1, clipId, edits));
    history.pushAndExecute(std::make_shared<TrimClipCommand>(playlist1, clipId, -1.0,
                                                             clip->startBeat + fit->durationBeats));
    history.commitTransaction();

    clip = playlist1.getClip(clipId);
    require(clip != nullptr, "clip missing after fit");
    require(std::abs(clip->durationBeats - 4.0) < 1e-9, "pre-save beat span wrong");
    require(std::abs(clip->edits.playbackRate - 0.25f) < 1e-6f, "pre-save base rate wrong");
    const double preSaveExpectedSeconds =
        playlist1.beatToSeconds(clip->durationBeats) / static_cast<double>(clip->edits.effectiveVarispeed());
    require(std::abs(clip->durationSeconds - preSaveExpectedSeconds) < 1e-9,
            "pre-save canonical durationSeconds violates the #746 invariant");

    // --- Save canonical project, load into a fresh TrackManager.
    require(ProjectSerializer::save(projectPath.string(), tm1, 120.0, 0.0), "save failed");

    auto tm2 = std::make_shared<TrackManager>();
    tm2->getPlaylistModel().setPatternManager(&tm2->getPatternManager());
    const ProjectSerializer::LoadResult loadResult = ProjectSerializer::load(projectPath.string(), tm2);
    require(loadResult.ok, "load failed");

    // --- Assert: the fitted state survives with the canonical invariant intact.
    require(std::abs(loadResult.tempo - 120.0) < 1e-9, "tempo did not roundtrip");
    auto& playlist2 = tm2->getPlaylistModel();
    require(playlist2.getLaneCount() == 1, "lane count mismatch after load");
    const auto* loadedLane = playlist2.getLane(playlist2.getLaneId(0));
    require(loadedLane != nullptr && loadedLane->clips.size() == 1, "fitted clip missing after load");
    if (!loadedLane || loadedLane->clips.empty()) {
        return 1;
    }
    const auto& loaded = loadedLane->clips[0];
    require(std::abs(loaded.durationBeats - 4.0) < 1e-9, "fitted beat span did not roundtrip");
    require(std::abs(loaded.edits.playbackRate - 0.25f) < 1e-6f, "fitted base rate did not roundtrip");
    require(std::abs(loaded.edits.pitchSemitones - 12.0f) < 1e-6f, "fitted pitch did not roundtrip");
    const double loadedExpectedSeconds =
        playlist2.beatToSeconds(loaded.durationBeats) / static_cast<double>(loaded.edits.effectiveVarispeed());
    require(std::abs(loaded.durationSeconds - loadedExpectedSeconds) < 1e-9,
            "canonical durationSeconds did not roundtrip with the #746 invariant");
    require(std::abs(loaded.edits.effectiveVarispeed() - 0.5f) < 1e-6f,
            "effective varispeed did not roundtrip");

    // --- Root-fix leg: a plain rate+pitch edit (the clip-editor slider path)
    // must re-derive the canonical at edit time and round-trip the span.
    // Before the fix, setClipEdits left durationSeconds at the pre-edit
    // varispeed and the loader flat-converted it — the loaded span shrank or
    // doubled on every save cycle.
    const auto* loadedLane2 = playlist2.getLane(playlist2.getLaneId(0));
    require(loadedLane2 != nullptr && !loadedLane2->clips.empty(), "loaded lane missing for edit leg");
    if (!loadedLane2 || loadedLane2->clips.empty()) {
        return 1;
    }
    const ClipInstanceID loadedClipId = loadedLane2->clips[0].id;
    auto* loadedClip = playlist2.getClip(loadedClipId);
    require(loadedClip != nullptr, "loaded clip missing for edit leg");
    ClipEdits edited = loadedClip->edits;
    edited.playbackRate = 1.5f;
    require(playlist2.setClipEdits(loadedClipId, edited), "setClipEdits failed");
    loadedClip = playlist2.getClip(loadedClipId);
    {
        const double invariantSeconds =
            playlist2.beatToSeconds(loadedClip->durationBeats) /
            static_cast<double>(loadedClip->edits.effectiveVarispeed());
        require(std::abs(loadedClip->durationSeconds - invariantSeconds) < 1e-9,
                "rate edit did not re-derive the canonical durationSeconds");
    }

    const auto projectPath2 = tempDir / "rated.aes";
    require(ProjectSerializer::save(projectPath2.string(), tm2, 120.0, 0.0), "second save failed");
    auto tm3 = std::make_shared<TrackManager>();
    tm3->getPlaylistModel().setPatternManager(&tm3->getPatternManager());
    const ProjectSerializer::LoadResult load2 = ProjectSerializer::load(projectPath2.string(), tm3);
    require(load2.ok, "second load failed");
    auto& playlist3 = tm3->getPlaylistModel();
    require(playlist3.getLaneCount() == 1, "lane count mismatch after edit roundtrip");
    const auto* lane3 = playlist3.getLane(playlist3.getLaneId(0));
    require(lane3 != nullptr && lane3->clips.size() == 1, "edited clip missing after roundtrip");
    if (!lane3 || lane3->clips.empty()) {
        return 1;
    }
    const auto& reloaded = lane3->clips[0];
    require(std::abs(reloaded.durationBeats - 4.0) < 1e-9, "edited clip span shifted on roundtrip");
    require(std::abs(reloaded.edits.playbackRate - 1.5f) < 1e-6f, "edited clip rate did not roundtrip");
    require(std::abs(reloaded.edits.pitchSemitones - 12.0f) < 1e-6f, "edited clip pitch did not roundtrip");
    const double reloadedInvariant =
        playlist3.beatToSeconds(reloaded.durationBeats) /
        static_cast<double>(reloaded.edits.effectiveVarispeed());
    require(std::abs(reloaded.durationSeconds - reloadedInvariant) < 1e-9,
            "edited clip canonical invariant did not survive roundtrip");

    // --- Follow tempo: the switch, the tempo the clip was made at and its beats come back, and it goes on following.
    {
        auto& clip = *playlist3.getClip(reloaded.id);
        ClipEdits plain;
        plain.tempoBpm = 100.0f;
        require(playlist3.setClipEdits(clip.id, plain), "could not reset the clip");
        clip.durationBeats = 4.0;
        clip.durationSeconds = 2.0;
        require(setClipFollowsTempo(*tm3, clip.id, true), "the clip did not start following");
        require(std::abs(clip.durationBeats - 4.0 * 100.0 / 120.0) < 1e-5, "following must keep the audio it plays");
        tm3->getCommandHistory().undo();
        require(!clip.edits.followTempo && std::abs(clip.durationBeats - 4.0) < 1e-5, "one undo must take it back");
        tm3->getCommandHistory().redo();
        const double beats = clip.durationBeats;

        const auto followPath = tempDir / "following.aes";
        require(ProjectSerializer::save(followPath.string(), tm3, 120.0, 0.0), "save of a following clip failed");
        auto tm4 = std::make_shared<TrackManager>();
        tm4->getPlaylistModel().setPatternManager(&tm4->getPatternManager());
        require(ProjectSerializer::load(followPath.string(), tm4).ok, "load of a following clip failed");
        auto& playlist4 = tm4->getPlaylistModel();
        const auto* lane4 = playlist4.getLane(playlist4.getLaneId(0));
        require(lane4 != nullptr && lane4->clips.size() == 1, "following clip missing after load");
        const auto& back = lane4->clips[0];
        require(back.edits.followTempo && std::abs(back.edits.tempoBpm - 100.0f) < 1e-4f, "follow tempo was not saved");
        require(std::abs(back.edits.tempoStretch - 1.2f) < 1e-5f, "its stretch was not worked out on load");
        playlist4.setBPM(90.0);
        require(std::abs(back.durationBeats - beats) < 1e-9 && std::abs(back.edits.tempoStretch - 0.9f) < 1e-5f,
                "it stopped following after a reload");
    }

    // --- Legacy-file legs: files saved BEFORE the canonical invariant.
    // v3-era writer stored canonical seconds only (stale for rate-edited
    // clips); v2-era stored beats only. Neither may shift on reload.
    {
        auto tmLegacy = std::make_shared<TrackManager>();
        tmLegacy->getPlaylistModel().setPatternManager(&tmLegacy->getPatternManager());
        const ClipSourceID srcId = tmLegacy->getSourceManager().getOrCreateSource(wavPath.string());
        require(srcId.isValid(), "legacy source failed to load");
        AudioSlicePayload legacyPayload;
        legacyPayload.audioSourceId = srcId;
        legacyPayload.slices.push_back({0.0, 48000.0});
        const PatternID legacyPat =
            tmLegacy->getPatternManager().createAudioPattern("LegacySrc", 4.0, legacyPayload);
        auto& playlistL = tmLegacy->getPlaylistModel();
        playlistL.setBPM(120.0);
        const auto legacyLane = playlistL.createLane("Legacy");
        const auto legacyClipId = playlistL.addClipFromPattern(legacyLane, legacyPat, 0.0, 4.0);

        // The pre-invariant stale state: rate changed WITHOUT re-deriving the
        // canonical (direct field write, as the old slider path did).
        auto* legacyClip = playlistL.getClip(legacyClipId);
        legacyClip->edits.playbackRate = 1.5f;
        legacyClip->durationSeconds = playlistL.beatToSeconds(4.0); // stale: rate-1 value
        const auto legacyPath = tempDir / "legacy-stale.aes";
        require(ProjectSerializer::save(legacyPath.string(), tmLegacy, 120.0, 0.0), "legacy save failed");

        // Simulate the v3-era file: strip the beats field (it did not exist)
        // and the integrity block (a genuine v3-era file has its own valid
        // checksum; the mismatch was an artifact of editing post-save).
        // Key surgery is safe: `"duration":` (quote-colon) cannot match
        // `"durationSeconds":` in the emitted JSON.
        {
            std::ifstream in(legacyPath);
            std::string contents((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            std::string stripped = contents;
            for (;;) {
                const size_t keyAt = stripped.find("\"duration\":");
                if (keyAt == std::string::npos) {
                    break;
                }
                size_t begin = keyAt;
                if (begin > 0 && stripped[begin - 1] == ',') {
                    --begin;
                }
                size_t valueEnd = stripped.find(',', keyAt);
                if (valueEnd == std::string::npos) {
                    require(false, "legacy strip failed: malformed duration token");
                }
                stripped.erase(begin, valueEnd - begin + 1);
            }
            const size_t integrityAt = stripped.find("\"integrity\":");
            if (integrityAt == std::string::npos) {
                require(false, "legacy strip failed: integrity block missing");
            }
            size_t braceAt = stripped.find('{', integrityAt);
            require(braceAt != std::string::npos, "legacy strip failed: integrity brace missing");
            int depth = 0;
            size_t cursor = braceAt;
            for (; cursor < stripped.size(); ++cursor) {
                if (stripped[cursor] == '{') {
                    ++depth;
                } else if (stripped[cursor] == '}') {
                    --depth;
                    if (depth == 0) {
                        ++cursor;
                        break;
                    }
                }
            }
            size_t integrityBegin = integrityAt;
            while (integrityBegin > 0 &&
                   (stripped[integrityBegin - 1] == ' ' || stripped[integrityBegin - 1] == '\n' ||
                    stripped[integrityBegin - 1] == '\r' || stripped[integrityBegin - 1] == '\t')) {
                --integrityBegin;
            }
            if (integrityBegin > 0 && stripped[integrityBegin - 1] == ',') {
                --integrityBegin;
            }
            stripped.erase(integrityBegin, cursor - integrityBegin);
            // Integrity is the last root key; dropping it leaves a trailing
            // comma before the closing brace.
            const size_t lastBrace = stripped.rfind('}');
            if (lastBrace != std::string::npos) {
                size_t before = lastBrace;
                while (before > 0 && (stripped[before - 1] == ' ' || stripped[before - 1] == '\n' ||
                                      stripped[before - 1] == '\r' || stripped[before - 1] == '\t')) {
                    --before;
                }
                if (before > 0 && stripped[before - 1] == ',') {
                    stripped.erase(before - 1, 1);
                }
            }
            if (stripped.find("\"duration\":") != std::string::npos) {
                require(false, "legacy strip failed: beats field still present");
            }
            if (stripped.find("\"integrity\":") != std::string::npos) {
                require(false, "legacy strip failed: integrity block still present");
            }
            std::ofstream out(legacyPath, std::ios::binary | std::ios::trunc);
            out << stripped;
            require(stripped.find("\"durationSeconds\":") != std::string::npos,
                    "legacy strip failed: canonical field lost");
        }

        auto tmLoad = std::make_shared<TrackManager>();
        tmLoad->getPlaylistModel().setPatternManager(&tmLoad->getPatternManager());
        const ProjectSerializer::LoadResult legacyLoad = ProjectSerializer::load(legacyPath.string(), tmLoad);
        require(legacyLoad.ok, "legacy load failed");
        require(legacyLoad.integrity != ProjectSerializer::LoadIntegrity::Mismatch,
                "a true legacy file (no integrity block) must not load as a mismatch");
        const auto* legacyLaneLoaded = tmLoad->getPlaylistModel().getLane(
            tmLoad->getPlaylistModel().getLaneId(0));
        require(legacyLaneLoaded != nullptr && legacyLaneLoaded->clips.size() == 1,
                "legacy clip missing after load");
        if (!legacyLaneLoaded || legacyLaneLoaded->clips.empty()) {
            return 1;
        }
        const auto& legacyLoaded = legacyLaneLoaded->clips[0];
        require(std::abs(legacyLoaded.durationBeats - 4.0) < 1e-9,
                "legacy stale-canonical clip must reload at its historical span");
        require(std::abs(legacyLoaded.durationSeconds - playlistL.beatToSeconds(4.0)) < 1e-9,
                "legacy canonical preserved");
        require(std::abs(legacyLoaded.edits.playbackRate - 1.5f) < 1e-6f,
                "legacy rate preserved");
    }

    // --- Explicit-duration edge cases (#864 round 2): an explicitly present
    // "duration": 0 must survive reload as 0 (the timeline truth), never be
    // replaced by a derived positive span; and a constructed non-unit-rate
    // clip with an unset canonical must get beatToSeconds(span)/varispeed
    // from the writer fallback, not raw beat seconds.
    {
        auto tmEdge = std::make_shared<TrackManager>();
        tmEdge->getPlaylistModel().setPatternManager(&tmEdge->getPatternManager());
        const ClipSourceID srcId = tmEdge->getSourceManager().getOrCreateSource(wavPath.string());
        require(srcId.isValid(), "edge source failed to load");
        AudioSlicePayload edgePayload;
        edgePayload.audioSourceId = srcId;
        edgePayload.slices.push_back({0.0, 48000.0});
        const PatternID edgePat =
            tmEdge->getPatternManager().createAudioPattern("EdgeSrc", 4.0, edgePayload);
        auto& playlistE = tmEdge->getPlaylistModel();
        playlistE.setBPM(120.0);
        const auto edgeLane = playlistE.createLane("Edge");

        // Zero-span clip: durationBeats == 0 with a positive canonical.
        const auto zeroClipId = playlistE.addClipFromPattern(edgeLane, edgePat, 0.0, 2.0);
        auto* zeroClip = playlistE.getClip(zeroClipId);
        zeroClip->durationBeats = 0.0;
        zeroClip->durationSeconds = 2.0;
        require(ProjectSerializer::save((tempDir / "edge-zero.aes").string(), tmEdge, 120.0, 0.0),
                "edge-zero save failed");
        auto tmZeroLoad = std::make_shared<TrackManager>();
        tmZeroLoad->getPlaylistModel().setPatternManager(&tmZeroLoad->getPatternManager());
        const ProjectSerializer::LoadResult zeroLoad =
            ProjectSerializer::load((tempDir / "edge-zero.aes").string(), tmZeroLoad);
        require(zeroLoad.ok, "edge-zero load failed");
        const auto* zeroLane = tmZeroLoad->getPlaylistModel().getLane(
            tmZeroLoad->getPlaylistModel().getLaneId(0));
        require(zeroLane != nullptr && zeroLane->clips.size() == 1, "edge-zero clip missing");
        if (!zeroLane || zeroLane->clips.empty()) {
            return 1;
        }
        require(zeroLane->clips[0].durationBeats == 0.0,
                "explicit \"duration\": 0 must reload as zero, not a derived span");
        require(std::abs(zeroLane->clips[0].durationSeconds - 2.0) < 1e-9,
                "explicit-zero clip canonical must survive reload");

        // Constructed rate-edited clip: canonical unset -> writer fallback
        // must fold the varispeed into durationSeconds.
        const auto rateClipId = playlistE.addClipFromPattern(edgeLane, edgePat, 0.0, 4.0);
        auto* rateClip = playlistE.getClip(rateClipId);
        rateClip->edits.playbackRate = 1.5f;
        rateClip->durationSeconds = 0.0; // unset canonical, as a constructed clip has
        const auto fallbackPath = tempDir / "edge-fallback.aes";
        require(ProjectSerializer::save(fallbackPath.string(), tmEdge, 120.0, 0.0),
                "edge-fallback save failed");
        auto tmFallbackLoad = std::make_shared<TrackManager>();
        tmFallbackLoad->getPlaylistModel().setPatternManager(&tmFallbackLoad->getPatternManager());
        const ProjectSerializer::LoadResult fallbackLoad =
            ProjectSerializer::load(fallbackPath.string(), tmFallbackLoad);
        require(fallbackLoad.ok, "edge-fallback load failed");
        const auto* fallbackLane = tmFallbackLoad->getPlaylistModel().getLane(
            tmFallbackLoad->getPlaylistModel().getLaneId(0));
        require(fallbackLane != nullptr && fallbackLane->clips.size() == 2,
                "edge-fallback clips missing");
        if (!fallbackLane || fallbackLane->clips.size() < 2) {
            return 1;
        }
        const ClipInstance* fallbackLoaded = nullptr;
        for (const auto& laneClip : fallbackLane->clips) {
            if (std::abs(laneClip.edits.playbackRate - 1.5f) < 1e-6f) {
                fallbackLoaded = &laneClip;
                break;
            }
        }
        require(fallbackLoaded != nullptr, "fallback clip missing after load");
        if (!fallbackLoaded) {
            return 1;
        }
        require(std::abs(fallbackLoaded->durationBeats - 4.0) < 1e-9,
                "fallback clip span did not roundtrip");
        const double fallbackInvariant =
            playlistE.beatToSeconds(4.0) / static_cast<double>(fallbackLoaded->edits.effectiveVarispeed());
        require(std::abs(fallbackLoaded->durationSeconds - fallbackInvariant) < 1e-9,
                "writer fallback must emit canonical = beatToSeconds(span)/varispeed");
    }

    std::cout << "[PASS] ClipFitPersistenceTest\n";
    return 0;
}