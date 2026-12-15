// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Offline render actions: render_song and render_pattern.
//

//
// Part of the split that took MuseService.cpp from one 2200-line dispatch
// chain to one file per family. See Commands/MuseServiceInternal.h for why, and
// for the contract these handlers share.
//
// The body below is the text it was before the move, dedented by four spaces
// and otherwise untouched. If you change a verb's behaviour, change it here.

#include "Core/ManualRenderLease.h"
#include "Commands/MuseService.h"
#include "Commands/MuseServiceInternal.h"
#include "Commands/MuseFileDigest.h"
#include "Core/AudioEngine.h"
#include "Core/PlaybackGraphController.h"
#include "IO/AudioExporter.h"
#include "IO/BounceInPlace.h"
#include "Models/TrackManager.h"

#include "AestraJSON.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Aestra {
namespace Audio {

// Inside Aestra::Audio, as it was in MuseService.cpp: JSON is Aestra::JSON, so
// these helpers cannot sit at global scope and still name it unqualified.

namespace {

// A staging name no other render can predict or claim: a destination literally called
// "mix.wav.part" must never be clobbered by (or publish as) another render's staging file.
std::string g_helperStagingFile;

struct StagingPaths {
    std::string stagedPath;
    std::string publishPath;
};

// A short random staging name in the destination's own directory: same filesystem for the rename,
// no extension of what may already be a 255-byte basename, and no predictable name another valid
// destination could claim. A symlink destination resolves to its target so publication updates
// the file the caller named through the link instead of replacing the link itself.
StagingPaths prepareStaging(const std::string& destination) {
    namespace fs = std::filesystem;
    fs::path dest(destination);
    std::error_code ec;
    if (auto canonical = fs::canonical(dest, ec); !ec) {
        dest = canonical;
    } else {
        ec.clear();
        for (int hop = 0; hop < 40 && fs::is_symlink(dest, ec); ++hop) {
            auto target = fs::read_symlink(dest, ec);
            if (ec)
                break;
            dest = target.is_absolute() ? target : (dest.parent_path() / target);
            ec.clear();
            if (auto resolved = fs::canonical(dest, ec); !ec) {
                dest = resolved;
                break;
            }
        }
        dest = dest.lexically_normal();
    }
    StagingPaths out;
    out.publishPath = dest.string();
    if (!g_helperStagingFile.empty()) {
        out.stagedPath = g_helperStagingFile;
        return out;
    }
    fs::path dir = dest.parent_path();
    if (dir.empty())
        dir = ".";
    std::random_device random;
    for (int attempt = 0; attempt < 100; ++attempt) {
        std::ostringstream name;
        name << ".aestra-part-" << std::hex << random() << random();
        std::string candidate = (dir / name.str()).string();
        std::error_code existsEc;
        if (!fs::exists(candidate, existsEc)) {
            out.stagedPath = candidate;
            return out;
        }
    }
    out.stagedPath = (dir / ".aestra-part").string();
    return out;
}

// Publish a finished file over its destination: staged beside it and renamed once complete, so a
// failed or killed render never truncates the WAV that was there. A failed publication leaves the
// destination exactly as it was (POSIX rename replaces atomically; Windows gets MoveFileEx with
// REPLACE_EXISTING, which likewise preserves the destination on failure).
bool publishStagedFile(const std::string& stagedPath, const std::string& destination) {
    std::error_code ec;
    std::filesystem::rename(stagedPath, destination, ec);
    if (!ec)
        return true;
#ifdef _WIN32
    const std::filesystem::path staged(stagedPath);
    const std::filesystem::path dest(destination);
    return ::MoveFileExW(staged.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    return false;
#endif
}

// Interleaved stereo float32 WAV — the format the offline test renderer uses.
bool writeFloat32Wav(const std::string& path, const std::vector<float>& samples,
                     uint32_t sampleRate) {
    if (samples.size() > (std::numeric_limits<uint32_t>::max() - 48u) / sizeof(float))
        return false; // would not fit a RIFF WAV; refusing beats publishing a truncated file
    const StagingPaths staging = prepareStaging(path);
    std::ofstream file(staging.stagedPath, std::ios::binary);
    if (!file) return false;

    const uint32_t dataBytes = static_cast<uint32_t>(samples.size() * sizeof(float));
    const uint16_t channels = 2;
    const uint16_t bitsPerSample = 32;
    const uint16_t blockAlign = channels * bitsPerSample / 8;

    auto u32 = [&](uint32_t v) { file.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { file.write(reinterpret_cast<const char*>(&v), 2); };
    file.write("RIFF", 4);
    u32(36 + dataBytes);
    file.write("WAVE", 4);
    file.write("fmt ", 4);
    u32(16);
    u16(3); // IEEE float
    u16(channels);
    u32(sampleRate);
    u32(sampleRate * blockAlign);
    u16(blockAlign);
    u16(bitsPerSample);
    file.write("data", 4);
    u32(dataBytes);
    file.write(reinterpret_cast<const char*>(samples.data()), dataBytes);
    file.close(); // a failed flush on close must not report success
    if (file.fail() || !publishStagedFile(staging.stagedPath, staging.publishPath)) {
        std::error_code ec;
        std::filesystem::remove(staging.stagedPath, ec);
        return false;
    }
    return true;
}

// Render the whole timeline through AudioExporter and report the measurements
// the exporter already made.
//
// Shared by render_song and verify_render so the two cannot drift: a verdict
// computed from a different render path than the one the agent used to make the
// file would be measuring something other than what it claims to confirm.
//
// The body is render_song's, lifted out unchanged. What it guarantees on every
// exit path: transport stopped, pattern mode restored, slot map rebuilt for
// tracks added since the engine was wired, and the audio graph drained — which
// in the app happens continuously in AestraApp::run() and has to be done by
// hand here.
// What part of the song to render, and whose output. The defaults are the whole
// timeline through the master: render_song as it always was.
struct SongRenderScope {
    double startBeat = 0.0;
    double endBeat = 0.0; // <= startBeat: to the end of the timeline
    uint32_t channelId = TrackOutputTap::kNoChannel;
    bool postFader = true;
};

bool renderFullSong(AudioEngine& engine, TrackManager& trackManager,
                    const std::string& outputPath, double tailSeconds,
                    const SongRenderScope& scope, AudioExporter::Result& outResult) {
    // This drives processBlock by hand; the live callback stands down meanwhile.
    ManualRenderLease lease(engine);
    trackManager.buildAndShareSlotMap();
    if (auto slotMap = trackManager.getChannelSlotMapShared()) {
        engine.setChannelSlotMap(slotMap);
    }

    // The timeline render path routes tracks to master through the published
    // audio graph; in the app AestraApp::run() drains rebuilds continuously,
    // headless we drain here.
    PlaybackGraphController graphController;
    graphController.setTrackManager(&trackManager);
    graphController.setAudioEngine(&engine);
    graphController.requestRebuild(GraphDirtyReason::TimelineChanged);
    graphController.drainIfDirty(static_cast<double>(engine.getSampleRate()));

    {
        // TrackManager::play() is what schedules timeline MIDI clip instances
        // into the pattern engine — the exporter only drives the engine
        // transport. Guarantee stop + pattern-mode restore on every exit.
        struct TimelineGuard {
            TrackManager& trackManager;
            AudioEngine& engine;
            ~TimelineGuard() {
                trackManager.stop();
                std::vector<float> settle(1024, 0.0f);
                for (int i = 0; i < 2; ++i) {
                    engine.processBlock(settle.data(), nullptr, 512, 0.0);
                    engine.performNonRealtimeMaintenance();
                }
            }
        } guard{trackManager, engine};

        // Leave any Arsenal pattern-mode state behind: TrackManager's play() only
        // schedules timeline MIDI clip instances when its own pattern-mode flag
        // is clear.
        trackManager.stopArsenalPlayback(false);
        engine.setPatternPlaybackMode(false, 4.0);
        trackManager.setPosition(0.0);
        trackManager.play();

        AudioExporter exporter(engine, trackManager);
        AudioExporter::Config config;
        const StagingPaths staging = prepareStaging(outputPath);
        config.outputPath = staging.stagedPath;
        config.scope = AudioExporter::RenderScope::FullSong;
        config.sampleRate = engine.getSampleRate();
        config.bitDepth = AudioExporter::BitDepth::Float_32;
        config.numChannels = 2;
        config.tailSeconds = tailSeconds;
        config.startBeat = scope.startBeat;
        config.endBeat = scope.endBeat;
        config.captureMixerChannelId = scope.channelId;
        config.captureAfterFader = scope.postFader;
        outResult = exporter.render(config);
        if (outResult.success) {
            if (publishStagedFile(staging.stagedPath, staging.publishPath)) {
                outResult.outputPath = outputPath;
            } else {
                outResult.success = false;
                outResult.errorMessage = "could not publish rendered file to " + outputPath;
            }
        }
        if (!outResult.success) {
            std::error_code ec;
            std::filesystem::remove(staging.stagedPath, ec);
        }
    }
    return outResult.success;
}

// Parse the optional range and channel args shared by render_song and
// verify_render. Returns an error message, or empty when the args are usable.
std::string parseSongRenderScope(JSON& args, TrackManager& trackManager, SongRenderScope& out) {
    const bool hasStart = args.has("start");
    const bool hasEnd = args.has("end");
    if (hasStart) {
        if (!args["start"].isNumber() || !std::isfinite(args["start"].asNumber()) ||
            args["start"].asNumber() < 0.0) {
            return "arg 'start' must be a beat position >= 0";
        }
        out.startBeat = args["start"].asNumber();
    }
    if (hasEnd) {
        if (!args["end"].isNumber() || !std::isfinite(args["end"].asNumber())) {
            return "arg 'end' must be a beat position";
        }
        out.endBeat = args["end"].asNumber();
        if (!(out.endBeat > out.startBeat)) {
            return "arg 'end' must be after 'start'";
        }
        // The exporter stops at the end of the timeline, so an end past it
        // renders less than asked. Clamp here, so the range echoed back is the
        // range that was rendered.
        const double total = trackManager.getPlaylistModel().getTotalDurationBeats();
        if (!(total > out.startBeat)) {
            return "arg 'start' is at or past the end of the timeline";
        }
        out.endBeat = std::min(out.endBeat, total);
    } else if (hasStart) {
        // The exporter reads end <= start as "the whole song", which would
        // silently drop the start the caller asked for.
        const double total = trackManager.getPlaylistModel().getTotalDurationBeats();
        if (!(total > out.startBeat)) {
            return "arg 'start' is at or past the end of the timeline";
        }
        out.endBeat = total;
    }
    if (args.has("channel")) {
        uint64_t channel = 0;
        if (!args["channel"].isNumber() || !numberToId(args["channel"].asNumber(), channel) ||
            channel == 0 || channel > 0xFFFFFFFEull) {
            return "arg 'channel' must be a mixer channel id from list_tracks (0 is the master)";
        }
        if (!trackManager.getChannelById(static_cast<uint32_t>(channel))) {
            return "no mixer channel with id " + std::to_string(channel);
        }
        out.channelId = static_cast<uint32_t>(channel);
    }
    if (args.has("post_fader")) {
        if (!args["post_fader"].isBool()) {
            return "arg 'post_fader' must be true or false";
        }
        if (out.channelId == TrackOutputTap::kNoChannel) {
            return "arg 'post_fader' needs 'channel'";
        }
        out.postFader = args["post_fader"].asBool();
    }
    return {};
}

bool isSongScopeArg(const std::string& key) {
    return key == "start" || key == "end" || key == "channel" || key == "post_fader";
}

void addSongScopeToResult(JSON& result, const SongRenderScope& scope) {
    if (scope.endBeat > scope.startBeat) {
        result.set("startBeat", JSON(scope.startBeat));
        result.set("endBeat", JSON(scope.endBeat));
    }
    if (scope.channelId != TrackOutputTap::kNoChannel) {
        result.set("channel", JSON(static_cast<double>(scope.channelId)));
        result.set("postFader", JSON(scope.postFader));
    }
}


// FD-106: the render half of Bounce in Place for a host with no live stream (MuseRepl, a snapshot). Same preparation
// as renderFullSong: the engine is driven by hand, the slot map and the audio graph are current. Does not touch the
// transport (the bounce schedules the timeline itself).
BounceRender renderBounceHeadless(AudioEngine& engine, TrackManager& trackManager, const BouncePlan& plan,
                                  const std::function<void(float)>& progress) {
    ManualRenderLease lease(engine);
    trackManager.buildAndShareSlotMap();
    if (auto slotMap = trackManager.getChannelSlotMapShared()) {
        engine.setChannelSlotMap(slotMap);
    }
    PlaybackGraphController graphController;
    graphController.setTrackManager(&trackManager);
    graphController.setAudioEngine(&engine);
    graphController.requestRebuild(GraphDirtyReason::TimelineChanged);
    graphController.drainIfDirty(static_cast<double>(engine.getSampleRate()));
    BounceRender out = renderBounce(engine, trackManager, plan, progress);
    std::vector<float> settle(1024, 0.0f);
    for (int i = 0; i < 2; ++i) {
        engine.processBlock(settle.data(), nullptr, 512, 0.0);
        engine.performNonRealtimeMaintenance();
    }
    return out;
}

// Whole-percent progress lines only: a long render must not flood the pipe.
std::function<void(float)> throttledProgress(const std::function<void(float)>* sink) {
    if (!sink || !*sink) return nullptr;
    auto last = std::make_shared<int>(-1);
    const std::function<void(float)> target = *sink;
    return [target, last](float f) {
        const int pct = static_cast<int>(std::clamp(f, 0.0f, 1.0f) * 100.0f);
        if (pct == *last) return;
        *last = pct;
        target(static_cast<float>(pct) / 100.0f);
    };
}

// args.clips: a non-empty array of clip id strings (list_clips). Empty string on success, else the reason.
std::string parseClipIds(JSON& args, TrackManager& trackManager, std::vector<ClipInstanceID>& out) {
    if (!args.has("clips") || !args["clips"].isArray() || args["clips"].size() == 0)
        return "arg 'clips' must be a non-empty array of clip ids from list_clips";
    for (size_t i = 0; i < args["clips"].size(); ++i) {
        const JSON& entry = args["clips"][i];
        if (!entry.isString()) return "every entry of 'clips' must be a clip id string";
        const ClipInstanceID id = ClipInstanceID::fromString(entry.asString());
        if (!id.isValid() || !trackManager.getPlaylistModel().getClip(id))
            return "no clip with id " + entry.asString();
        if (std::find(out.begin(), out.end(), id) == out.end())
            out.push_back(id);
    }
    return {};
}

} // namespace

void MuseService::setHelperStagingFile(std::string path) {
    g_helperStagingFile = std::move(path);
}

namespace MuseInternal {

std::optional<std::string> handleRenderVerbs(const RequestContext& ctx, const ResponseEnvelope& env) {
    // Bound to the names the moved bodies already use, so no verb body had to be
    // edited to make the move.
    const double id = ctx.id;
    const std::string& verb = ctx.verb;
    JSON& request = *ctx.request;
    TrackManager* const m_trackManager = ctx.trackManager;
    AudioEngine* const m_engine = ctx.engine;
    // A reference, not a pointer: get_project_load_report tests this for a value
    // and then dereferences it, so it has to carry std::optional's own semantics.
    // A pointer would be truthy whenever the address is non-null — including when
    // the optional it points at is empty — which is not the same question.
    const std::optional<JSON>& m_projectLoadReport = *ctx.projectLoadReport;

    const auto makeOk = [&env]() { return env.ok(); };
    const auto finish = [&env](JSON& response) { return env.finish(response); };

    if (verb == "render_song") {
        if (!m_trackManager || !m_engine) {
            return makeError(id, "execution_error",
                             "render_song needs a track manager and an audio engine", verb)
                .toString();
        }
        if (!request.has("args") || !request["args"].isObject()) {
            return makeError(id, "validation_error",
                             "render_song requires args: {\"file\": <path>}", verb)
                .toString();
        }
        JSON& args = request["args"];
        for (auto& entry : args.asObject()) {
            if (entry.first != "file" && entry.first != "tail" && !isSongScopeArg(entry.first)) {
                return makeError(id, "validation_error",
                                 "unknown arg for render_song: " + entry.first, verb)
                    .toString();
            }
        }
        if (!args.has("file") || !args["file"].isString() || args["file"].asString().empty()) {
            return makeError(id, "validation_error", "arg 'file' must be a non-empty string",
                             verb)
                .toString();
        }
        double tailSeconds = 1.0;
        if (args.has("tail")) {
            if (!args["tail"].isNumber()) {
                return makeError(id, "validation_error", "arg 'tail' must be a number", verb)
                    .toString();
            }
            tailSeconds = args["tail"].asNumber();
            if (!(tailSeconds >= 0.0 && tailSeconds <= 30.0)) {
                return makeError(id, "validation_error", "arg 'tail' must be 0..30 seconds",
                                 verb)
                    .toString();
            }
        }

        SongRenderScope scope;
        if (const std::string bad = parseSongRenderScope(args, *m_trackManager, scope); !bad.empty()) {
            return makeError(id, "validation_error", bad, verb).toString();
        }

        AudioExporter::Result exportResult;
        renderFullSong(*m_engine, *m_trackManager, args["file"].asString(), tailSeconds, scope,
                       exportResult);

        if (!exportResult.success) {
            return makeError(id, "execution_error", exportResult.errorMessage, verb)
                .toString();
        }

        JSON result = JSON::object();
        result.set("file", JSON(exportResult.outputPath));
        result.set("durationSeconds", JSON(exportResult.durationSeconds));
        result.set("frames", JSON(static_cast<double>(exportResult.framesRendered)));
        result.set("sampleRate", JSON(static_cast<double>(m_engine->getSampleRate())));
        result.set("peakDb", JSON(exportResult.peakDb));
        addSongScopeToResult(result, scope);
        JSON response = makeOk();
        response.set("result", result);
        return finish(response);
    }

    if (verb == "render_bounce" || verb == "bounce_in_place") {
        if (!m_trackManager || !m_engine) {
            return makeError(id, "execution_error", verb + " needs a track manager and an audio engine", verb).toString();
        }
        const bool applies = verb == "bounce_in_place";
        if (!request.has("args") || !request["args"].isObject()) {
            return makeError(id, "validation_error",
                             applies ? "bounce_in_place requires args: {\"clips\": [<clip id>, ...]}"
                                     : "render_bounce requires args: {\"clips\": [<clip id>, ...], \"file\": <path>}",
                             verb)
                .toString();
        }
        JSON& args = request["args"];
        for (auto& entry : args.asObject()) {
            if (entry.first != "clips" && (applies || entry.first != "file")) {
                return makeError(id, "validation_error", "unknown arg for " + verb + ": " + entry.first, verb).toString();
            }
        }
        if (!applies && (!args.has("file") || !args["file"].isString() || args["file"].asString().empty())) {
            return makeError(id, "validation_error", "arg 'file' must be a non-empty string", verb).toString();
        }
        std::vector<ClipInstanceID> clips;
        if (const std::string bad = parseClipIds(args, *m_trackManager, clips); !bad.empty()) {
            return makeError(id, "validation_error", bad, verb).toString();
        }
        const BouncePlan plan = planBounce(*m_trackManager, clips);
        if (!plan.ok) {
            return makeError(id, "execution_error", plan.error, verb).toString();
        }
        const double spanSeconds =
            (plan.spanEnd - plan.spanStart) * 60.0 / std::max(1.0, m_trackManager->getPlaylistModel().getBPM());
        const double estimatedBytes =
            (spanSeconds + 30.0) * static_cast<double>(m_engine->getSampleRate()) * 2.0 * sizeof(float);
        if (estimatedBytes > static_cast<double>(std::numeric_limits<uint32_t>::max() - 48u)) {
            return makeError(id, "validation_error", "this bounce is too long for a WAV file", verb).toString();
        }
        BounceRender rendered = renderBounceHeadless(*m_engine, *m_trackManager, plan, throttledProgress(ctx.progressSink));
        if (!rendered.ok || !rendered.buffer) {
            return makeError(id, "execution_error", rendered.error.empty() ? "The render produced no audio." : rendered.error, verb)
                .toString();
        }
        JSON result = JSON::object();
        result.set("frames", JSON(static_cast<double>(rendered.buffer->numFrames)));
        result.set("sampleRate", JSON(static_cast<double>(rendered.buffer->sampleRate)));
        result.set("spanStartBeat", JSON(plan.spanStart));
        result.set("spanEndBeat", JSON(plan.spanEnd));
        result.set("tailBeats", JSON(rendered.tailBeats));
        result.set("toMaster", JSON(plan.toMaster));
        if (applies) {
            const BounceInPlaceResult done =
                applyBounce(*m_trackManager, clips, plan, std::move(rendered.buffer), rendered.tailBeats);
            if (!done.ok) {
                return makeError(id, "execution_error", done.error, verb).toString();
            }
            result.set("clip", JSON(done.clip.toString()));
            result.set("undoable", JSON(true));
        } else {
            if (!writeFloat32Wav(args["file"].asString(), rendered.buffer->interleavedData, rendered.buffer->sampleRate)) {
                return makeError(id, "execution_error", "cannot write output file: " + args["file"].asString(), verb)
                    .toString();
            }
            result.set("file", JSON(args["file"].asString()));
        }
        JSON response = makeOk();
        response.set("result", result);
        return finish(response);
    }

    if (verb == "render_pattern") {
        if (!m_trackManager || !m_engine) {
            return makeError(id, "execution_error",
                             "render_pattern needs a track manager and an audio engine", verb)
                .toString();
        }
        if (!request.has("args") || !request["args"].isObject()) {
            return makeError(
                       id, "validation_error",
                       "render_pattern requires args: {\"pattern\": <id>, \"file\": <path>}",
                       verb)
                .toString();
        }
        JSON& args = request["args"];
        for (auto& entry : args.asObject()) {
            if (entry.first != "pattern" && entry.first != "file" && entry.first != "tail") {
                return makeError(id, "validation_error",
                                 "unknown arg for render_pattern: " + entry.first, verb)
                    .toString();
            }
        }
        uint64_t patternValue = 0;
        if (!args.has("pattern") || !args["pattern"].isNumber() ||
            !numberToId(args["pattern"].asNumber(), patternValue)) {
            return makeError(id, "validation_error",
                             "arg 'pattern' must be a non-negative integer", verb)
                .toString();
        }
        if (!args.has("file") || !args["file"].isString() || args["file"].asString().empty()) {
            return makeError(id, "validation_error", "arg 'file' must be a non-empty string",
                             verb)
                .toString();
        }
        double tailSeconds = 1.0;
        if (args.has("tail")) {
            if (!args["tail"].isNumber()) {
                return makeError(id, "validation_error", "arg 'tail' must be a number", verb)
                    .toString();
            }
            tailSeconds = args["tail"].asNumber();
            if (!(tailSeconds >= 0.0 && tailSeconds <= 30.0)) {
                return makeError(id, "validation_error", "arg 'tail' must be 0..30 seconds",
                                 verb)
                    .toString();
            }
        }

        const PatternID patternId{patternValue};  // already validated by numberToId above
        const PatternSource* pattern =
            m_trackManager->getPatternManager().getPattern(patternId);
        if (!pattern) {
            return makeError(id, "execution_error",
                             "no such pattern: " + std::to_string(patternId.value), verb)
                .toString();
        }
        if (!pattern->isMidi()) {
            return makeError(id, "execution_error", "pattern is not a MIDI pattern", verb)
                .toString();
        }

        const double bpm = std::max(1.0, static_cast<double>(m_engine->getBPM()));
        // playPatternInArsenal resolves pattern length to at least 8 beats.
        const double lengthBeats = std::max(8.0, pattern->lengthBeats);
        const double durationSeconds = lengthBeats * 60.0 / bpm + tailSeconds;
        const uint32_t sampleRate = m_engine->getSampleRate();
        const uint64_t totalFrames =
            static_cast<uint64_t>(durationSeconds * static_cast<double>(sampleRate));
        constexpr uint32_t kBlockFrames = 512;

        // Bound the render before touching engine state: the whole take
        // is buffered in memory and the RIFF format caps a WAV at 4 GiB.
        constexpr double kMaxRenderSeconds = 600.0;
        const uint64_t dataBytes = totalFrames * 2ull * sizeof(float);
        if (durationSeconds > kMaxRenderSeconds ||
            36ull + dataBytes > 0xFFFFFFFFull) {
            return makeError(id, "validation_error",
                             "render too long: " + std::to_string(durationSeconds) +
                                 "s (max " + std::to_string(kMaxRenderSeconds) + "s)",
                             verb)
                .toString();
        }

        // Pattern playback now shares the mixer graph with Timeline playback.
        // Headless callers do not have the app loop to publish recent unit or
        // channel changes, so prepare the current graph before pumping audio.
        m_trackManager->buildAndShareSlotMap();
        if (auto slotMap = m_trackManager->getChannelSlotMapShared()) {
            m_engine->setChannelSlotMap(slotMap);
        }
        PlaybackGraphController graphController;
        graphController.setTrackManager(m_trackManager);
        graphController.setAudioEngine(m_engine);
        graphController.requestRebuild(GraphDirtyReason::TimelineChanged);
        graphController.drainIfDirty(static_cast<double>(sampleRate));

        // Keep-length samplers play pre-rendered copies: never bounce the resampled fallback.
        if (!m_trackManager->prewarmSamplerKeepLength(true)) {
            return makeError(id, "execution_error", "keep-length sampler renders did not finish in time", verb)
                .toString();
        }

        ManualRenderLease lease(*m_engine); // drives processBlock by hand; the live callback stands down
        std::vector<float> rendered;
        rendered.reserve(static_cast<size_t>(totalFrames) * 2u);
        std::vector<float> block(static_cast<size_t>(kBlockFrames) * 2u, 0.0f);
        float peak = 0.0f;
        bool nonFinite = false;

        {
            // Everything after playback starts must be undone even if the
            // pump throws: stop the transport, drain the stop command with
            // settle blocks, and leave pattern mode (app default length).
            struct TransportGuard {
                AudioEngine& engine;
                TrackManager& trackManager;
                std::vector<float>& block;
                ~TransportGuard() {
                    // Full Arsenal teardown: stop, clear the scheduled
                    // instance, and leave pattern mode — a lingering
                    // pattern-mode flag or instance would bleed into the
                    // next timeline play/render.
                    trackManager.stopArsenalPlayback(false);
                    for (int i = 0; i < 2; ++i) {
                        std::memset(block.data(), 0, block.size() * sizeof(float));
                        engine.processBlock(block.data(), nullptr, kBlockFrames, 0.0);
                        engine.performNonRealtimeMaintenance();
                    }
                    engine.setPatternPlaybackMode(false, 4.0);
                }
            } guard{*m_engine, *m_trackManager, block};

            // Offline bounce through the exact live engine path, the same
            // way the headless test renderer pumps it. Arsenal preview
            // routing is what the user hears when a pattern plays, so it
            // is what the agent gets back. Pattern playback needs both
            // sides armed: the scheduler (playPatternInArsenal) and the
            // engine's pattern mode (the app sets it wherever it starts
            // pattern playback).
            m_engine->setPatternPlaybackMode(true, lengthBeats);
            m_trackManager->playPatternInArsenal(patternId, 0.0);

            uint64_t framesRemaining = totalFrames;
            while (framesRemaining > 0 && !nonFinite) {
                const uint32_t framesThisBlock =
                    static_cast<uint32_t>(std::min<uint64_t>(kBlockFrames, framesRemaining));
                std::memset(block.data(), 0, block.size() * sizeof(float));
                m_engine->processBlock(block.data(), nullptr, framesThisBlock, 0.0);
                // The pattern scheduler's RT queue is refilled from the
                // control thread; offline that's us (AudioExporter does
                // the same per block).
                m_engine->performNonRealtimeMaintenance();
                for (uint32_t i = 0; i < framesThisBlock * 2u; ++i) {
                    // Plugin output is untrusted: NaN/Inf must fail the
                    // render, not land in the file as "ok".
                    if (!std::isfinite(block[i])) {
                        nonFinite = true;
                        break;
                    }
                    peak = std::max(peak, std::abs(block[i]));
                }
                if (nonFinite) break;
                rendered.insert(rendered.end(), block.begin(),
                                block.begin() + static_cast<size_t>(framesThisBlock) * 2u);
                framesRemaining -= framesThisBlock;
            }
        }

        if (nonFinite) {
            return makeError(id, "execution_error",
                             "engine produced non-finite audio; render aborted", verb)
                .toString();
        }

        if (!writeFloat32Wav(args["file"].asString(), rendered, sampleRate)) {
            return makeError(id, "execution_error",
                             "cannot write output file: " + args["file"].asString(), verb)
                .toString();
        }

        const double peakDb = peak > 0.0f ? 20.0 * std::log10(static_cast<double>(peak))
                                          : -144.0;
        JSON result = JSON::object();
        result.set("file", JSON(args["file"].asString()));
        result.set("durationSeconds", JSON(durationSeconds));
        result.set("frames", JSON(static_cast<double>(totalFrames)));
        result.set("sampleRate", JSON(static_cast<double>(sampleRate)));
        result.set("peakDb", JSON(peakDb));
        JSON response = makeOk();
        response.set("result", result);
        return finish(response);
    }
    // --- verify_render -------------------------------------------------------
    //
    // The confirmation verb. render_song reports what came out; this one says
    // whether that is acceptable, so an agent is not left eyeballing peakDb and
    // deciding for itself whether -96 dBFS means "quiet" or "broken".
    //
    // It reports the exporter's OWN measurements rather than re-deriving them
    // from the samples: peakDb and the true-peak ceiling are already computed
    // during the render, and a second estimate of the same number would be a
    // second thing that can be wrong.
    if (verb == "verify_render") {
        if (!m_trackManager || !m_engine) {
            return makeError(id, "execution_error",
                             "verify_render needs a track manager and an audio engine", verb)
                .toString();
        }
        if (!request.has("args") || !request["args"].isObject()) {
            return makeError(id, "validation_error",
                             "verify_render requires args: {\"file\": <path>}", verb)
                .toString();
        }
        JSON& args = request["args"];
        for (auto& entry : args.asObject()) {
            const std::string& key = entry.first;
            const bool known = key == "file" || key == "tail" || key == "against" ||
                               key == "expect_peak_min_db" || key == "expect_peak_max_db" ||
                               key == "expect_not_silent" || key == "expect_no_clipping" ||
                               isSongScopeArg(key);
            if (!known) {
                return makeError(id, "validation_error", "unknown arg for verify_render: " + key,
                                 verb)
                    .toString();
            }
        }
        if (!args.has("file") || !args["file"].isString() || args["file"].asString().empty()) {
            return makeError(id, "validation_error", "arg 'file' must be a non-empty string",
                             verb)
                .toString();
        }

        double tailSeconds = 1.0;
        if (args.has("tail")) {
            if (!args["tail"].isNumber()) {
                return makeError(id, "validation_error", "arg 'tail' must be a number", verb)
                    .toString();
            }
            tailSeconds = args["tail"].asNumber();
            if (!(tailSeconds >= 0.0 && tailSeconds <= 30.0)) {
                return makeError(id, "validation_error", "arg 'tail' must be 0..30 seconds",
                                 verb)
                    .toString();
            }
        }

        // Defaults chosen to catch the two failures that actually happen: a
        // render that came out silent, and one that clipped. Both default on,
        // because "did I hear anything" and "is it too loud" are questions with
        // no comfortable answer when you have to guess. A caller who wants a
        // quiet render on purpose turns the first off explicitly.
        double peakMinDb = -89.0;
        if (args.has("expect_peak_min_db")) {
            if (!args["expect_peak_min_db"].isNumber()) {
                return makeError(id, "validation_error",
                                 "arg 'expect_peak_min_db' must be a number", verb)
                    .toString();
            }
            peakMinDb = args["expect_peak_min_db"].asNumber();
        }
        double peakMaxDb = 0.0;
        if (args.has("expect_peak_max_db")) {
            if (!args["expect_peak_max_db"].isNumber()) {
                return makeError(id, "validation_error",
                                 "arg 'expect_peak_max_db' must be a number", verb)
                    .toString();
            }
            peakMaxDb = args["expect_peak_max_db"].asNumber();
        }
        bool expectNotSilent = true;
        if (args.has("expect_not_silent")) {
            if (!args["expect_not_silent"].isBool()) {
                return makeError(id, "validation_error",
                                 "arg 'expect_not_silent' must be true or false", verb)
                    .toString();
            }
            expectNotSilent = args["expect_not_silent"].asBool();
        }
        bool expectNoClipping = true;
        if (args.has("expect_no_clipping")) {
            if (!args["expect_no_clipping"].isBool()) {
                return makeError(id, "validation_error",
                                 "arg 'expect_no_clipping' must be true or false", verb)
                    .toString();
            }
            expectNoClipping = args["expect_no_clipping"].asBool();
        }
        std::string against;
        if (args.has("against")) {
            if (!args["against"].isString() || args["against"].asString().empty()) {
                return makeError(id, "validation_error",
                                 "arg 'against' must be a non-empty string", verb)
                    .toString();
            }
            against = args["against"].asString();
        }

        // Hash the reference BEFORE rendering. If 'against' names the same file as
        // 'file', the render overwrites it, and hashing afterwards would compare
        // the new file against itself — matches_previous_render would then pass
        // unconditionally, which is the one failure mode this verb must not have.
        // Reading it first also keeps "render again to the same path and compare"
        // working, which is the natural way an agent checks reproducibility.
        std::string wantDigest;
        if (!against.empty()) {
            wantDigest = fnv1aFileDigest(against);
            if (wantDigest.empty()) {
                return makeError(id, "execution_error",
                                 "could not digest '" + against + "' for comparison", verb)
                    .toString();
            }
        }

        SongRenderScope scope;
        if (const std::string bad = parseSongRenderScope(args, *m_trackManager, scope); !bad.empty()) {
            return makeError(id, "validation_error", bad, verb).toString();
        }

        AudioExporter::Result exportResult;
        renderFullSong(*m_engine, *m_trackManager, args["file"].asString(), tailSeconds, scope,
                       exportResult);
        if (!exportResult.success) {
            // A render that could not happen is not a verdict, so it stays an
            // error rather than becoming verdict:"fail".
            return makeError(id, "execution_error", exportResult.errorMessage, verb).toString();
        }

        JSON checks = JSON::array();
        bool allPassed = true;
        const auto addCheck = [&](const char* name, bool passed, const std::string& expected,
                                  const std::string& actual) {
            JSON check = JSON::object();
            check.set("name", JSON(std::string(name)));
            check.set("pass", JSON(passed));
            check.set("expected", JSON(expected));
            check.set("actual", JSON(actual));
            checks.push(check);
            if (!passed) allPassed = false;
        };
        const auto fmt = [](double value, int places) {
            char buf[48];
            std::snprintf(buf, sizeof(buf), "%.*f", places, value);
            return std::string(buf);
        };

        if (expectNotSilent) {
            const bool silent = !(exportResult.peakDb > peakMinDb);
            addCheck("not_silent", !silent,
                     "peak above " + fmt(peakMinDb, 1) + " dBFS",
                     "peak " + fmt(exportResult.peakDb, 2) + " dBFS");
        }
        {
            const bool inRange = exportResult.peakDb <= peakMaxDb;
            addCheck("peak_in_range", inRange,
                     "peak at or below " + fmt(peakMaxDb, 1) + " dBFS",
                     "peak " + fmt(exportResult.peakDb, 2) + " dBFS");
        }
        if (expectNoClipping) {
            const bool clipped = exportResult.truePeakCeilingExceeded;
            addCheck("no_clipping", !clipped, "true peak under the ceiling",
                     fmt(static_cast<double>(exportResult.maxTruePeakdBTP), 2) + " dBTP" +
                         (clipped ? " (ceiling exceeded)" : ""));
        }

        JSON result = JSON::object();
        result.set("file", JSON(exportResult.outputPath));
        result.set("durationSeconds", JSON(exportResult.durationSeconds));
        result.set("frames", JSON(static_cast<double>(exportResult.framesRendered)));
        result.set("sampleRate", JSON(static_cast<double>(m_engine->getSampleRate())));
        result.set("peakDb", JSON(exportResult.peakDb));
        // dBTP, so the key reads maxTruePeakDbTp — not maxTruePeakDbTtp.
        result.set("maxTruePeakDbTp", JSON(static_cast<double>(exportResult.maxTruePeakdBTP)));
        result.set("truePeakCeilingExceeded", JSON(exportResult.truePeakCeilingExceeded));
        addSongScopeToResult(result, scope);

        if (!against.empty()) {
            // Byte-for-byte reproducibility: an unchanged session must render
            // to an identical file. A digest is the only way to say that.
            // wantDigest was taken BEFORE the render, so this cannot end up
            // comparing the new file against itself.
            const std::string got = fnv1aFileDigest(exportResult.outputPath);
            if (got.empty()) {
                return makeError(id, "execution_error",
                                 "could not digest '" + exportResult.outputPath +
                                     "' for comparison", verb)
                    .toString();
            }
            result.set("digest", JSON(got));
            result.set("comparedWith", JSON(against));
            addCheck("matches_previous_render", got == wantDigest,
                     "identical bytes to " + against,
                     got == wantDigest ? got : got + " != " + wantDigest);
        }

        result.set("checks", checks);
        result.set("verdict", JSON(std::string(allPassed ? "pass" : "fail")));

        // status stays "ok" even when the verdict is "fail": the verb did its job
        // and the thing it judged is wrong. Conflating the two would teach an
        // agent to retry a failing render instead of fixing the mix.
        JSON response = makeOk();
        response.set("result", result);
        return finish(response);
    }

    // No verb matched. In the single-file version this fell out of the if-chain
    // into the next family's checks and eventually the mutation path, which is
    // exactly what nullopt asks handleRequest to do.
    return std::nullopt;
}

} // namespace MuseInternal
} // namespace Audio
} // namespace Aestra
