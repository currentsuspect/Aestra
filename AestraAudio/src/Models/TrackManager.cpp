#include "TrackManager.h"

#include "ClipPrefilterService.h"
#include "Commands/PunchTake.h"
#include "Commands/CompStateCommand.h"
#include "Commands/CompSync.h"
#include "Commands/CreateTrackWithLaneCommand.h"
#include "DSP/ClipPrefilter.h"
#include "LoopRecordPasses.h"
#include "Plugin/SamplerPlugin.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace Aestra {
namespace Audio {

// Out-of-line: m_clipPrefilterService is a unique_ptr to a type that is only
// forward-declared in the header. It is the LAST declared member, so it is
// destroyed FIRST here — the worker joins while the graph-dirty atomics its
// completion callback touches are still alive.
TrackManager::~TrackManager() { stopTakeDrainThread(); }

// Move a clip to another beat/lane and keep the track's comp true. A live move (drag, nudge): no history entry, safe
// to call per pointer motion. When the clip leaves a lane the comp plays from, the range covering the clip's span
// follows it to its new lane (same track only) and the master lane is re-derived. The comp is keyed by lane id, so a
// lane reorder cannot make this resolve to the wrong lane. Returns true when the comp changed: callers then owe a
// CompStateCommand for undo.
bool TrackManager::moveClipWithComp(ClipInstanceID clipId, double newStartBeat, PlaylistLaneID newLaneId) {
    const PlaylistLaneID from = m_playlistModel.findClipLane(clipId);
    // Capture the clip's span before the move so the comp redirect targets the
    // take's own comp intervals, not unrelated ranges that happen to overlap
    // the destination span (combined time+lane moves).
    const ClipInstance* beforeClip = m_playlistModel.getClip(clipId);
    const double oldStart = beforeClip ? beforeClip->startBeat : newStartBeat;
    const double oldEnd = beforeClip ? (beforeClip->startBeat + beforeClip->durationBeats) : newStartBeat;
    m_playlistModel.moveClip(clipId, newStartBeat, newLaneId);

    const ClipInstance* clip = m_playlistModel.getClip(clipId);
    const PlaylistLane* fromLane = from.isValid() ? m_playlistModel.getLane(from) : nullptr;
    const PlaylistLane* toLane = newLaneId.isValid() ? m_playlistModel.getLane(newLaneId) : nullptr;
    if (!clip || !fromLane || !toLane || from == newLaneId) return false;
    // A move across tracks is a different take; only the same Track's comp has something to say about it.
    if (fromLane->trackId == 0 || fromLane->trackId != toLane->trackId) return false;

    Track* track = getTrack(fromLane->trackId);
    if (!track) return false;

    if (!followCompForClipLaneChange(m_playlistModel, *track, from, newLaneId, oldStart, oldEnd)) return false;

    markModified();
    requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
    return true;
}

double TrackManager::getCurrentTransportBeat() const {
    return m_position.load(std::memory_order_relaxed) * std::max(1.0, m_playlistModel.getBPM()) / 60.0;
}

double TrackManager::framesToBeats(double frames) const {
    const double sampleRate = std::max(1.0, m_inputSampleRate > 0.0 ? m_inputSampleRate : m_outputSampleRate);
    return (frames / sampleRate) * (std::max(1.0, m_playlistModel.getBPM()) / 60.0);
}

// Decided once, when the take starts: the engine wraps the playhead and the take is cut into passes together, or neither
// happens, even if the switch is pressed or the loop is moved mid-take. Called with m_recordingMutex held.
bool TrackManager::beginLoopRecordSession() {
    m_loopTake.start = m_timelineLoopStart.load(std::memory_order_relaxed);
    m_loopTake.end = m_timelineLoopEnd.load(std::memory_order_relaxed);
    m_loopTake.on = m_loopRecordEnabled.load(std::memory_order_relaxed) &&
                       m_timelineLoopEnabled.load(std::memory_order_relaxed) &&
                       !m_patternOverrideActive.load(std::memory_order_relaxed);
    m_sessionPunch = isPunchEnabled() ? PunchWindow{m_loopTake.start, m_loopTake.end} : PunchWindow{};
    return m_loopTake.on;
}

void TrackManager::changeLoopAfterTake(std::function<void()> apply) {
    {
        std::lock_guard<std::mutex> lock(m_recordingMutex);
        if (m_loopTake.on || m_notesTake) {
            m_loopChange = std::move(apply);
            return;
        }
    }
    apply();
}

LoopTake TrackManager::endLoopTake() {
    LoopTake finished;
    std::function<void()> change;
    {
        std::lock_guard<std::mutex> lock(m_recordingMutex);
        finished = std::exchange(m_loopTake, {});
        if (!m_notesTake) change = std::exchange(m_loopChange, nullptr);
    }
    if (change) change();
    return finished;
}

void TrackManager::setNotesTakeRunning(bool running) {
    std::function<void()> change;
    {
        std::lock_guard<std::mutex> lock(m_recordingMutex);
        m_notesTake = running;
        if (!running && !m_loopTake.on) change = std::exchange(m_loopChange, nullptr);
    }
    if (change) change();
}

void TrackManager::commitRecordingTake(uint64_t trackId, const RecordingCapture& capture, double fallbackStartBeat,
                                       bool forcePlacementStartBeat, const LoopTake& loop) {
    auto* track = getTrack(trackId);
    if (!track) {
        Log::warning("[TrackManager] Could not resolve Track for recorded take: " + std::to_string(trackId));
        return;
    }
    const uint32_t channelId = track->channelId;
    std::vector<float> capturedSamples = capture.stream ? capture.stream->samples() : capture.copy();
    if (capture.stream && capture.stream->lostFrames() > 0) {
        Log::warning("[TrackManager] Recorded take on track " + std::to_string(trackId) + " lost " +
                     std::to_string(capture.stream->lostFrames()) +
                     " frame(s) the disk writer could not keep up with; they are silence in the take.");
    }
    if (capturedSamples.empty()) {
        if (capture.stream) {
            capture.stream->discardPartialFile();
        }
        // Silent no-op here made "record produced nothing" undiagnosable
        // (deferred-capture beat unreachable, #845). Say something.
        Log::warning("[TrackManager] Recorded take on track " + std::to_string(trackId) +
                     " captured zero samples — capture start was never reached during the take.");
        return;
    }

    if (!getChannelById(channelId)) {
        Log::warning("[TrackManager] Could not resolve mixer insert for recorded take " +
                     std::to_string(channelId) + " (track " + std::to_string(trackId) + ")");
        return;
    }

    // A take is what the performer played: no DC removal, no peak scaling, no auto gain. Level belongs to the
    // input gain before capture and to the clip gain the user sets afterwards.
    std::vector<float> conditionedSamples = std::move(capturedSamples);
    const float peak = analyzePeak(conditionedSamples);

    const double captureStartBeat = capture.startBeat.load(std::memory_order_acquire);
    double startBeat = forcePlacementStartBeat
                           ? fallbackStartBeat
                           : (captureStartBeat > 0.0 ? captureStartBeat : fallbackStartBeat);
    // T-6: compensate device latency. The captured signal arrived late by
    // the input latency and was performed against backing heard late by
    // the output latency, so the take as placed sounds late by the sum.
    // Shift placement earlier (samples intact); clamp at zero — a take
    // starting at the very top can only keep a small residual lateness.
    // Values are pulled live through the provider so buffer/device/rate
    // reconfigures from any path are reflected at commit time.
    const double bpm = std::max(1.0, m_playlistModel.getBPM());
    double latencyInMs = 0.0, latencyOutMs = 0.0;
    if (m_recordLatencyProvider) {
        m_recordLatencyProvider(latencyInMs, latencyOutMs);
    }
    const double recordLatencyBeats = (std::max(0.0, latencyInMs) + std::max(0.0, latencyOutMs)) / 1000.0 *
                                      bpm / 60.0;
    startBeat = std::max(0.0, startBeat - recordLatencyBeats);
    // Writes one take (a whole recording, or one pass of a loop recording) and places it. False = its file was not
    // written, so the capture's partial file must stay as the only copy.
    const auto commitTake = [&](std::vector<float> samples, double placeBeat, const std::string& takePath) -> bool {
        return commitRecordedTake(std::move(samples), capture.channels, *track, channelId, placeBeat, takePath, 0.0, m_sessionPunch);
    };

    std::string takePath = buildRecordingTakePath(channelId);
    if (capture.stream && !capture.stream->partialPath().empty()) {
        const std::string& partial = capture.stream->partialPath();
        takePath = partial.substr(0, partial.size() - std::strlen(RecordingTakeStream::kPartialExtension));
    }
    // Loop record: capture ran on across the timeline loop's wraps; each pass becomes its own take (newest lane on top).
    const double framesPerBeat = std::max(1.0, m_inputSampleRate > 0.0 ? m_inputSampleRate : m_outputSampleRate) * 60.0 / bpm;
    const double performedStartBeat = forcePlacementStartBeat ? fallbackStartBeat
                                                              : (captureStartBeat > 0.0 ? captureStartBeat : fallbackStartBeat);
    const size_t capturedFrames = conditionedSamples.size() / capture.channels;
    const std::vector<LoopRecordPass> passes =
        loop.on ? loopRecordPasses(capturedFrames, startBeat, performedStartBeat, recordLatencyBeats,
                                      loop.start, loop.end, framesPerBeat,
                                      static_cast<size_t>(framesPerBeat * 0.25))
                   : std::vector<LoopRecordPass>{{0, capturedFrames, startBeat}};
    bool allWritten = true, kept = false;
    for (size_t i = 0; i < passes.size(); ++i) {
        const auto& pass = passes[i];
        if (m_sessionPunch.active() &&
            !m_sessionPunch.touches(pass.startBeat, pass.startBeat + static_cast<double>(pass.lengthFrames) / framesPerBeat))
            continue; // played outside the punch
        kept = true;
        std::string path = takePath;
        if (passes.size() > 1) {
            const std::filesystem::path base(takePath);
            path = (base.parent_path() / (base.stem().string() + " pass " + std::to_string(i + 1) + base.extension().string())).string();
        }
        const auto first = conditionedSamples.begin() + static_cast<std::ptrdiff_t>(pass.offsetFrames * capture.channels);
        allWritten = commitTake(std::vector<float>(first, first + static_cast<std::ptrdiff_t>(pass.lengthFrames * capture.channels)),
                                pass.startBeat, path) && allWritten;
    }
    m_punchMissed = m_punchMissed || !kept;
    if (allWritten && capture.stream) {
        capture.stream->discardPartialFile();
    }
}

bool TrackManager::commitRecordedTake(std::vector<float> samples, uint32_t channels, Track& track, uint32_t channelId,
                                      double placeBeat, const std::string& takePath, double sampleRateOverride,
                                      const PunchWindow& punch) {
    const double sampleRate = sampleRateOverride > 0.0 ? sampleRateOverride : std::max(1.0, m_inputSampleRate);
    const size_t frames = samples.size() / channels;
    const double durationSeconds = static_cast<double>(frames) / sampleRate;
    const double durationBeats = (sampleRateOverride > 0.0 && sampleRateOverride != m_inputSampleRate)
                                     ? durationSeconds * std::max(1.0, m_playlistModel.getBPM()) / 60.0
                                     : framesToBeats(static_cast<double>(frames));
    if (durationBeats <= 0.0) {
        return false;
    }

    const float peak = analyzePeak(samples);

    auto buffer = std::make_shared<AudioBufferData>();
    buffer->sampleRate = static_cast<uint32_t>(sampleRate);
    buffer->numChannels = 2;
    buffer->numFrames = frames;
    buffer->interleavedData.resize(frames * 2);
    for (size_t i = 0; i < frames; ++i) { // one input plays from both sides, a pair keeps its left and right
        buffer->interleavedData[i * 2] = samples[i * channels];
        buffer->interleavedData[i * 2 + 1] = samples[i * channels + channels - 1];
    }

    if (!writeRecordedTakeWav(takePath, *buffer)) {
        // The partial file stays: it is now the only copy of this take.
        Log::error("[TrackManager] Failed to write recorded take: " + takePath);
        return false;
    }

    const std::string takeName = nextTakeName(m_playlistModel, track);
    ClipSourceID sourceId = m_sourceManager.createRecordedSource(takePath, takeName, buffer);
    if (!sourceId.isValid()) {
        Log::error("[TrackManager] Failed to register recorded source for: " + takePath);
        return true; // the take file is written; the partial is no longer needed
    }

    AudioSlicePayload payload;
    payload.audioSourceId = sourceId;
    payload.durationSeconds = durationSeconds;
    // Populate the sample-domain fields the serializer persists
    // (startSamples/lengthSamples). The old {0.0, numFrames} form set
    // startOffset/duration instead, so the slice saved as start:0 length:0.
    AudioSlice fullSlice;
    fullSlice.startSamples = 0.0;
    fullSlice.lengthSamples = static_cast<double>(buffer->numFrames);
    payload.slices.push_back(fullSlice);

    PatternID patternId = m_patternManager.createAudioPattern(takeName, durationBeats, payload);
    if (!patternId.isValid()) {
        Log::error("[TrackManager] Failed to create audio pattern for recorded take.");
        return true; // the take file is written; the partial is no longer needed
    }
    m_patternManager.setPatternMixerChannel(patternId, channelId);

    ClipInstance clip;
    clip.id = ClipInstanceID::generate();
    clip.name = takeName;
    clip.startBeat = placeBeat;
    clip.durationBeats = durationBeats;
    clip.durationSeconds = durationSeconds;
    clip.patternId = patternId;
    clip.sourceId = patternId.value;
    clip.edits.gainLinear = 1.0f;
    clip.edits.tempoBpm = static_cast<float>(m_playlistModel.getBPM()); // known, but only follows if asked to
    punch.trim(clip, m_playlistModel.getBPM());
    // A punched take plays over what the track had there, as part of the same undo step.
    const auto playPunch = [&](PlaylistLaneID lane) -> std::shared_ptr<ICommand> {
        const auto steps = playPunchOverTrack(*this, track.trackId, lane, clip.id, clip.startBeat, clip.endBeat());
        if (steps.empty()) return nullptr;
        auto all = std::make_shared<CommandTransaction>("Punch");
        for (const auto& step : steps) all->add(step);
        all->markExecuted();
        return all;
    };

    const bool compedActive =
        track.compLaneId.isValid() && track.activeLaneId != track.compLaneId &&
        std::find(track.laneIds.begin(), track.laneIds.end(), track.activeLaneId) != track.laneIds.end();
    CompSnapshot beforeCompActive;
    auto captureBeforeActive = [&]() {
        if (compedActive)
            beforeCompActive = captureComp(m_playlistModel, track);
    };
    auto finalizeCompActive = [&]() -> std::shared_ptr<ICommand> {
        if (punch.active()) return playPunch(track.activeLaneId);
        if (!compedActive)
            return nullptr;
        rebuildComp(m_playlistModel, track);
        CompSnapshot after = captureComp(m_playlistModel, track);
        return std::make_shared<CompStateCommand>(m_playlistModel, *this, track.trackId, beforeCompActive, after);
    };
    if (recordTakeInPlace(m_playlistModel, m_commandHistory, track, clip, captureBeforeActive,
                          finalizeCompActive)) { // the armed lane, if the span is free
        requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
        m_modified.store(true, std::memory_order_relaxed);
        Log::info("[TrackManager] Recorded take committed in the track's own lane: " + takePath);
        if (m_onTakeCommitted)
            m_onTakeCommitted(track.activeLaneId);
        return true;
    }
    // Before minting a new take lane, reuse an existing empty/valid slot on the track (not a comp lane, not a
    // lane whose span is already taken): no unnecessary lane proliferation, ordering preserved.
    if (const PlaylistLaneID reusable = findReusableTakeLane(m_playlistModel, track, clip, track.activeLaneId);
        reusable.isValid() && [&, reusable]() {
            const bool compedReusable =
                track.compLaneId.isValid() && reusable != track.compLaneId &&
                std::find(track.laneIds.begin(), track.laneIds.end(), reusable) != track.laneIds.end();
            CompSnapshot beforeCompReusable;
            auto captureBeforeReusable = [&]() {
                if (compedReusable)
                    beforeCompReusable = captureComp(m_playlistModel, track);
            };
            auto finalizeCompReusable = [&]() -> std::shared_ptr<ICommand> {
                if (punch.active()) return playPunch(reusable);
                if (!compedReusable)
                    return nullptr;
                rebuildComp(m_playlistModel, track);
                CompSnapshot after = captureComp(m_playlistModel, track);
                return std::make_shared<CompStateCommand>(m_playlistModel, *this, track.trackId, beforeCompReusable,
                                                          after);
            };
            return recordTakeOnLane(m_playlistModel, m_commandHistory, track.trackId, reusable, clip,
                                    captureBeforeReusable, finalizeCompReusable);
        }()) {
        requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
        m_modified.store(true, std::memory_order_relaxed);
        Log::info("[TrackManager] Recorded take committed on existing take lane: " + takePath);
        if (m_onTakeCommitted)
            m_onTakeCommitted(reusable);
        return true;
    }

    // Recording destination and Playlist placement are separate: a take lane, the PatternSource keeps the armed insert.
    auto createLane = std::make_shared<CreateLaneCommand>(m_playlistModel, takeName);
    createLane->execute();
    const PlaylistLaneID laneId = createLane->getLaneId();
    if (!laneId.isValid()) {
        m_patternManager.removePattern(patternId);
        Log::error("[TrackManager] Failed to create a Playlist lane for recorded take.");
        return true; // the take file is written; the partial is no longer needed
    }

    auto addClip = std::make_shared<AddClipCommand>(m_playlistModel, laneId, clip);
    addClip->execute();
    if (!m_playlistModel.getClip(clip.id)) {
        createLane->undo();
        m_patternManager.removePattern(patternId);
        Log::error("[TrackManager] Failed to place recorded take on its Playlist lane.");
        return true; // the take file is written; the partial is no longer needed
    }

    // The take lane is owned by the recording Track (FD-14), joined in the same undoable step as its creation.
    auto attachLane = std::make_shared<AttachLaneToTrackCommand>(*this, track.trackId, laneId);
    attachLane->execute();
    auto* ownedLane = m_playlistModel.getLane(laneId);
    if (!ownedLane || ownedLane->trackId != track.trackId) {
        attachLane->undo();
        addClip->undo();
        createLane->undo();
        m_patternManager.removePattern(patternId);
        Log::error("[TrackManager] Failed to attach recorded take lane to track " + std::to_string(track.trackId));
        return true; // the take file is written; the partial is no longer needed
    }

    auto transaction = std::make_shared<CommandTransaction>("Record Take");
    transaction->add(createLane);
    transaction->add(addClip);
    transaction->add(attachLane);
    const std::shared_ptr<ICommand> overOldTake = punch.active() ? playPunch(laneId) : nullptr;
    if (overOldTake) transaction->add(overOldTake);
    transaction->markExecuted();
    if (!m_commandHistory.pushExecuted(transaction)) {
        if (overOldTake) overOldTake->undo();
        attachLane->undo();
        addClip->undo();
        createLane->undo();
        m_patternManager.removePattern(patternId);
        Log::error("[TrackManager] Failed to add recorded take to command history.");
        return true; // the take file is written; the partial is no longer needed
    }
    requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
    m_modified.store(true, std::memory_order_relaxed);
    Log::info("[TrackManager] Recorded take committed: " + takePath + " to mixer insert " + std::to_string(channelId) +
              " at beat " + std::to_string(placeBeat) + " with peak " + std::to_string(peak) + ", clip gain 1.0");

    if (m_onTakeCommitted)
        m_onTakeCommitted(laneId);
    return true;
}

/// Add the takes a crash cut off in @p folder to @p out. Recovering one writes the finished take in @p finishedIn.
static void addUnfinishedIn(const std::filesystem::path& folder, const std::filesystem::path& finishedIn,
                            std::vector<TrackManager::UnfinishedRecording>& out) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::exists(folder, ec) || !fs::is_directory(folder, ec))
        return;
    for (const auto& entry : fs::directory_iterator(folder, ec)) {
        if (!entry.is_regular_file(ec) || entry.path().extension() != RecordingTakeStream::kPartialExtension)
            continue;
        const std::string path = entry.path().string();
        const int64_t frames = RecordingTakeStream::readPartialFrameCount(path);
        if (frames <= 0)
            continue;
        TrackManager::UnfinishedRecording rec;
        rec.partialPath = path;
        rec.finalPath = (finishedIn / entry.path().stem()).string();
        rec.frames = frames;
        rec.sampleRate = static_cast<double>(RecordingTakeStream::readPartialSampleRate(path));
        rec.channels = RecordingTakeStream::readPartialChannels(path);
        const std::string stem = entry.path().stem().stem().string();
        std::vector<std::string> fields;
        for (size_t from = 0; from < stem.size();) {
            const size_t at = stem.find('_', from);
            if (at == std::string::npos) {
                fields.push_back(stem.substr(from));
                break;
            }
            fields.push_back(stem.substr(from, at - from));
            from = at + 1;
        }
        if (fields.empty())
            fields.push_back(stem);
        if (fields.size() >= 2 && fields[0] == "track") {
            bool digits = !fields[1].empty();
            for (const char c : fields[1])
                digits = digits && c >= '0' && c <= '9';
            if (digits) {
                try {
                    rec.channelId = static_cast<uint32_t>(std::stoul(fields[1]));
                    rec.hasChannelId = true;
                } catch (const std::exception&) {}
            }
        }
        out.push_back(std::move(rec));
    }
}

std::vector<TrackManager::UnfinishedRecording> TrackManager::listUnfinishedRecordings() const {
    std::vector<UnfinishedRecording> out;
    const std::filesystem::path root = recordingRootDirectory();
    addUnfinishedIn(root, root, out);
#ifdef _WIN32
    // Up to v0.9.0-beta.2 a never-saved song's takes went to the folder Aestra was started from (see projectSubfolder).
    // One that a crash cut off there is offered too, and is finished in the folder in use now.
    const char* home = std::getenv("HOME");
    std::error_code ec;
    const std::filesystem::path before = std::filesystem::current_path(ec) / "Recordings";
    if (m_recordingProjectPath.empty() && (!home || !*home) && !ec && !std::filesystem::equivalent(before, root, ec))
        addUnfinishedIn(before, root, out);
#endif
    std::sort(out.begin(), out.end(),
              [](const UnfinishedRecording& a, const UnfinishedRecording& b) { return a.partialPath < b.partialPath; });
    return out;
}

bool TrackManager::recoverUnfinishedRecording(const std::string& partialPath) {
    namespace fs = std::filesystem;
    if (reportRealtimeMisuse("TrackManager::recoverUnfinishedRecording"))
        return false;
    const auto listed = listUnfinishedRecordings();
    const UnfinishedRecording* found = nullptr;
    for (const auto& rec : listed) {
        if (rec.partialPath == partialPath) {
            found = &rec;
            break;
        }
    }
    if (found == nullptr) {
        Log::warning("[TrackManager] Refusing to recover an unlisted partial take: " + partialPath);
        return false;
    }
    const UnfinishedRecording rec = *found;

    std::ifstream in(rec.partialPath, std::ios::binary | std::ios::ate);
    if (!in)
        return false;
    const std::streamoff fileBytes = in.tellg();
    constexpr std::streamoff kHeaderBytes = 44;
    const auto dataBytes = static_cast<int64_t>(rec.frames) * rec.channels * static_cast<int64_t>(sizeof(float));
    if (fileBytes != kHeaderBytes + dataBytes) {
        Log::warning("[TrackManager] Partial take size does not match its header; leaving it in place: " +
                     rec.partialPath);
        return false;
    }
    in.seekg(kHeaderBytes);
    std::vector<float> samples(static_cast<size_t>(rec.frames) * rec.channels);
    if (!in.read(reinterpret_cast<char*>(samples.data()), dataBytes))
        return false;
    in.close();

    Track* track = nullptr;
    if (rec.hasChannelId) {
        for (auto* candidate : getTracks()) {
            if (candidate != nullptr && candidate->channelId == rec.channelId) {
                track = candidate;
                break;
            }
        }
    }
    if (track == nullptr) {
        auto createTrack = std::make_shared<CreateTrackWithLaneCommand>(*this, "Recovered take");
        createTrack->execute();
        track = getTrack(createTrack->getTrackId());
        if (track == nullptr) {
            Log::error("[TrackManager] Failed to create a track for recovered take: " + rec.partialPath);
            return false;
        }
        if (!m_commandHistory.pushExecuted(createTrack)) {
            Log::error("[TrackManager] Recovered take track could not join undo history: " + rec.partialPath);
            return false;
        }
    }
    if (!getChannelById(track->channelId)) {
        Log::warning("[TrackManager] Recovered take channel " + std::to_string(track->channelId) +
                     " has no mixer insert; leaving the partial in place");
        return false;
    }

    std::string finalPath = rec.finalPath;
    for (int attempt = 1; fs::exists(finalPath); ++attempt) {
        const fs::path base(rec.finalPath);
        finalPath = (base.parent_path() / (base.stem().string() + " (recovered " + std::to_string(attempt) + ")" +
                                           base.extension().string()))
                        .string();
    }

    std::error_code ec;
    fs::create_directories(fs::path(finalPath).parent_path(), ec); // may be a folder nothing was recorded in yet
    const double placeBeat = m_playlistModel.secondsToBeats(getPosition());
    if (!commitRecordedTake(std::move(samples), rec.channels, *track, track->channelId, placeBeat, finalPath, rec.sampleRate,
                            PunchWindow{}))
        return false;

    fs::remove(rec.partialPath, ec);
    Log::info("[TrackManager] Recovered unfinished recording " + rec.partialPath + " -> " + finalPath);
    return true;
}

bool TrackManager::discardUnfinishedRecording(const std::string& partialPath) {
    if (reportRealtimeMisuse("TrackManager::discardUnfinishedRecording"))
        return false;
    for (const auto& rec : listUnfinishedRecordings()) {
        if (rec.partialPath == partialPath) {
            std::error_code ec;
            return std::filesystem::remove(partialPath, ec) && !ec;
        }
    }
    return false;
}

uint64_t TrackManager::recordingFrames() const {
    // No lock: only the control thread changes the map, and the count is the audio thread's atomic.
    uint64_t longest = 0;
    for (const auto& [trackId, capture] : m_recordingCaptures) {
        (void)trackId;
        if (capture) longest = std::max(longest, capture->totalCapturedFrames.load(std::memory_order_relaxed));
    }
    return longest;
}

void TrackManager::drainRecordingCaptures() {
    if (reportRealtimeMisuse("TrackManager::drainRecordingCaptures")) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_recordingMutex);
    for (auto& [trackId, capture] : m_recordingCaptures) {
        (void)trackId;
        if (capture && capture->stream) {
            capture->stream->drain(capture->samples.get(), capture->capacity, capture->totalCapturedFrames);
        }
    }
}

void TrackManager::startTakeDrainThread() {
    if (m_takeDrainThread.joinable()) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(m_takeDrainWakeMutex);
        m_takeDrainStop = false;
    }
    // The capture ring holds m_maxRecordingSeconds; draining every 50 ms
    // leaves that whole span as headroom for a stalled disk.
    m_takeDrainThread = std::thread([this]() {
        std::unique_lock<std::mutex> lock(m_takeDrainWakeMutex);
        while (!m_takeDrainStop) {
            m_takeDrainWake.wait_for(lock, std::chrono::milliseconds(50), [this]() { return m_takeDrainStop; });
            lock.unlock();
            drainRecordingCaptures();
            lock.lock();
        }
    });
}

void TrackManager::stopTakeDrainThread() {
    {
        std::lock_guard<std::mutex> lock(m_takeDrainWakeMutex);
        m_takeDrainStop = true;
    }
    m_takeDrainWake.notify_all();
    if (m_takeDrainThread.joinable()) {
        m_takeDrainThread.join();
    }
}

void TrackManager::publishChannelParams() {
    if (!m_continuousParams || !m_channelSlotMap)
        return;
    for (const auto& channel : m_channels) {
        if (!channel)
            continue;
        const uint32_t slot = m_channelSlotMap->getSlotIndex(channel->getChannelId());
        if (slot == ChannelSlotMap::INVALID_SLOT)
            continue;
        const float volume = channel->getVolume();
        m_continuousParams->setFaderDb(slot, volume <= 0.0f ? -90.0f : 20.0f * std::log10(volume));
        m_continuousParams->setPan(slot, channel->getPan());
        m_continuousParams->setTrimDb(slot, channel->getTrimDb());
    }
}

void TrackManager::rebuildAndPushSnapshot() {
    // Effect chain snapshots are retrieved during graph building (AudioGraphBuilder::buildFromTrackManager)
    // via getSnapshot(). Dirty state is consumed by PlaybackGraphController::consumePendingGraphRebuild().
    // This method is kept as a post-graph-rebuild hook for existing callers.
}

void TrackManager::ensureClipPrefilters() {
    // Graph-build thread only (see the ClipSource threading contract).
    // Clip editor (CE-1): a source with a reversed piece gets its reversed copy before the snapshot reads it.
    for (const auto& pattern : m_patternManager.getAllPatterns()) {
        if (!pattern || !pattern->isAudio())
            continue;
        const auto& payload = std::get<AudioSlicePayload>(pattern->payload);
        const bool anyReversed = std::any_of(payload.pieces.pieces.begin(), payload.pieces.pieces.end(),
                                             [](const AudioPiece& p) { return p.reversed; });
        if (anyReversed)
            if (ClipSource* source = m_sourceManager.getSource(payload.audioSourceId)) {
                source->ensureReversedVariant();
                source->ensureReversedFilteredVariant(
                    static_cast<uint32_t>(m_playlistModel.getProjectSampleRate()));
            }
    }

    const double projectRate = m_playlistModel.getProjectSampleRate();
    const uint32_t targetRate = projectRate > 0.0 ? static_cast<uint32_t>(projectRate) : 0;

    // 1. Apply finished results whose key still matches the live state.
    if (m_clipPrefilterService) {
        for (auto& result : m_clipPrefilterService->drainCompleted()) {
            ClipSource* source = m_sourceManager.getSource(ClipSourceID{result.sourceId});
            if (source == nullptr || !result.filtered) {
                continue;
            }
            if (source->getContentRevision() != result.contentRevision ||
                result.targetRate != targetRate ||
                result.specVersion != ClipPrefilter::kSpecVersion) {
                continue; // stale (buffer replaced / rate changed since enqueue) — discard
            }
            source->setFilteredVariant(std::move(result.filtered), result.targetRate,
                                       result.contentRevision, result.specVersion);
        }
    }

    if (targetRate == 0) {
        return;
    }

    // 2. Clear stale variants; queue missing work for downsampled sources THAT A CLIP PLAYS. A filtered
    // copy is a full float32 copy of the source, so one made for a source nothing plays (a browser preview,
    // a deleted clip's leftover) is memory for nothing.
    std::unordered_set<uint64_t> playedSources;
    std::unordered_set<uint64_t> variedSources; // played by some clip at a speed or pitch other than 1
    for (size_t l = 0; l < m_playlistModel.getLaneCount(); ++l) {
        const PlaylistLane* lane = m_playlistModel.getLane(m_playlistModel.getLaneId(l));
        if (lane == nullptr) {
            continue;
        }
        for (const ClipInstance& clip : lane->clips) {
            const PatternSource* pattern = m_patternManager.getPattern(clip.patternId);
            if (pattern != nullptr && pattern->isAudio()) {
                const uint64_t sourceKey = std::get<AudioSlicePayload>(pattern->payload).audioSourceId.value;
                playedSources.insert(sourceKey);
                if (std::fabs(static_cast<double>(clip.edits.effectiveVarispeed()) - 1.0) > 1e-6) {
                    variedSources.insert(sourceKey);
                }
            }
        }
    }
    for (const ClipSourceID id : m_sourceManager.getAllSourceIDs()) {
        ClipSource* source = m_sourceManager.getSource(id);
        if (source == nullptr) {
            continue;
        }
        const auto buffer = source->getBuffer();
        const bool needed = buffer && buffer->isValid() && ClipPrefilter::isNeeded(buffer->sampleRate, targetRate) &&
                            playedSources.count(id.value) > 0;

        if (!needed) {
            if (source->hasFilteredVariant()) {
                source->clearFilteredVariant(); // rate no longer qualifies, or nothing plays it — free the copy
            }
            continue;
        }
        if (source->hasFilteredVariant() && !source->getFilteredBufferFor(targetRate)) {
            source->clearFilteredVariant(); // keyed for an old rate/content — free it
        }
        if (source->filteredVariantSpec() != 0 &&
            source->filteredVariantSpec() != ClipPrefilter::kSpecVersion) {
            source->clearFilteredVariant(); // filter spec changed
        }
        // A whole-number rate ratio can be stored decimated: half the memory and no resampling, and the
        // kernel plays it exactly as it played the full-rate copy (bit for bit) at speed and pitch 1. At any
        // other speed the two differ (the decimated data is interpolated close to its Nyquist), so a source
        // some clip plays at another speed needs the full-rate copy. The full-rate copy is sticky: once a
        // source has it, it keeps it. While an upgrade builds, the decimated copy keeps playing.
        const uint32_t factor = ClipPrefilter::decimationFactor(buffer->sampleRate, targetRate);
        const auto current = source->getFilteredBufferFor(targetRate);
        const bool currentIsFullRate = current && current->sampleRate != targetRate;
        const uint32_t wantDecimation =
            (factor > 1 && variedSources.count(id.value) == 0 && !currentIsFullRate) ? factor : 1;
        if (current && (currentIsFullRate || wantDecimation > 1)) {
            continue; // ready
        }

        if (!m_clipPrefilterService) {
            // Completion callback: atomic-only graph-dirty request (thread-safe from
            // the worker), so the app's graph pump applies the copy on next drain.
            m_clipPrefilterService = std::make_unique<ClipPrefilterService>(
                [this] { requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged); });
        }
        ClipPrefilterService::Job job;
        job.sourceId = id.value;
        job.contentRevision = source->getContentRevision();
        job.targetRate = targetRate;
        job.decimation = wantDecimation;
        job.source = source->getSharedBuffer();
        m_clipPrefilterService->enqueue(std::move(job)); // dedupes internally
    }

    if (!m_clipStretchService)
        m_clipStretchService = std::make_unique<ClipStretchService>(
            [this] { requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged); });
    m_clipStretchService->update(m_playlistModel, m_patternManager, m_sourceManager);
}

void TrackManager::waitForClipPrefilters() {
    if (!m_clipPrefilterService) {
        return;
    }
    m_clipPrefilterService->waitIdle();
    ensureClipPrefilters(); // apply the drained results deterministically
}

void TrackManager::waitForClipStretches() {
    ensureClipPrefilters(); // asks for whatever is missing
    if (m_clipStretchService) {
        m_clipStretchService->waitIdle();
        ensureClipPrefilters();
    }
}

bool TrackManager::prewarmSamplerKeepLength(bool wait) {
    using Plugins::SamplerPlugin;
    // Pitches each unit's notes use, across every pattern (a unit's notes can live in any pattern).
    std::unordered_map<UnitID, std::vector<int>> pitchesByUnit;
    for (const auto& pattern : m_patternManager.getAllPatterns()) {
        if (!pattern || !pattern->isMidi()) continue;
        for (const auto& note : pattern->getMidiNotes()) {
            auto& pitches = pitchesByUnit[note.unitId];
            if (std::find(pitches.begin(), pitches.end(), note.pitch) == pitches.end()) {
                pitches.push_back(note.pitch);
            }
        }
    }
    bool allReady = true;
    for (UnitID id : m_unitManager.getAllUnitIDs()) {
        auto sampler = std::dynamic_pointer_cast<SamplerPlugin>(m_unitManager.getUnitPlugin(id));
        if (!sampler || sampler->getPitchMode() != SamplerPlugin::PitchMode::KeepLength) continue;
        const auto it = pitchesByUnit.find(id);
        if (it == pitchesByUnit.end()) continue;
        allReady = sampler->prewarmKeepLength(it->second, wait) && allReady;
    }
    return allReady;
}

// Where a project's renders and recordings go: beside the project file, or under Documents/Aestra before the project
// has been saved. Out of the header to keep it under its size pin.
namespace {
std::filesystem::path projectSubfolder(const std::string& projectPath, const char* leaf) {
    namespace fs = std::filesystem;
    if (!projectPath.empty()) {
        const fs::path p(projectPath);
        // A project with an extension is a file; so is one that exists as a plain file: Aestra saves projects with no
        // extension (Projects/EROS), and treating those as a folder tried to create a directory inside a file. Anything
        // else with no extension is a project folder.
        std::error_code ec;
        const bool isFile = p.has_extension() || fs::is_regular_file(p, ec);
        return (isFile ? p.parent_path() : p) / leaf;
    }
    const char* home = std::getenv("HOME");
#ifdef _WIN32
    if (!home || !*home) home = std::getenv("USERPROFILE"); // Windows sets no HOME, and the folder Aestra started from
#endif                                                      // is its own, which an update or an uninstall removes
    if (home && *home) return fs::path(home) / "Documents" / "Aestra" / leaf;
    return fs::current_path() / leaf;
}
} // namespace

std::string TrackManager::renderRootDirectory() const {
    return projectSubfolder(m_recordingProjectPath, "Renders").string();
}

std::filesystem::path TrackManager::recordingRootDirectory() const {
    return projectSubfolder(m_recordingProjectPath, "Recordings");
}

} // namespace Audio
} // namespace Aestra
