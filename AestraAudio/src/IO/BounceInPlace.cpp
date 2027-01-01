// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "IO/BounceInPlace.h"

#include "Commands/BounceInPlaceCommand.h"
#include "Commands/ThawTrackCommand.h"
#include "IO/AudioExporter.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <memory>

namespace Aestra {
namespace Audio {

namespace {

BounceInPlaceResult refuse(std::string why) {
    BounceInPlaceResult r;
    r.error = std::move(why);
    return r;
}

// Every mixer destination a timeline clip's pattern plays through, each once: an audio pattern's own, a MIDI
// pattern's units' (MASTER_MIXER_CHANNEL_ID for a unit routed straight to Master). False, with a reason, for a
// pattern that cannot be bounced.
bool patternChannels(const TrackManager& trackManager, const PatternSource& pattern, std::vector<uint32_t>& out,
                     std::string* why) {
    const auto add = [&out](uint32_t c) { if (std::find(out.begin(), out.end(), c) == out.end()) out.push_back(c); };
    if (pattern.isAudio()) {
        add(pattern.getMixerChannelId());
        return true;
    }
    if (!pattern.isMidi()) {
        if (why)
            *why = "Bounce in Place works on audio and pattern clips.";
        return false;
    }
    const auto& units = trackManager.getUnitManager();
    bool any = false;
    for (const auto& note : pattern.getMidiNotes()) {
        const auto* unit = units.getUnit(static_cast<UnitID>(note.unitId));
        if (!unit) {
            if (why)
                *why = "This pattern plays an instrument that no longer exists.";
            return false;
        }
        add(unit->targetMixerChannelId);
        any = true;
    }
    if (!any && why)
        *why = "This pattern has no notes to bounce.";
    return any;
}

bool overlaps(double aStart, double aEnd, double bStart, double bEnd) {
    return aStart < bEnd && bStart < aEnd;
}

BouncePlan planRefuse(std::string why) {
    BouncePlan p;
    p.error = std::move(why);
    return p;
}

BounceRender renderRefuse(std::string why) {
    BounceRender r;
    r.error = std::move(why);
    return r;
}

/// The lanes of the row's track, the row itself first; just the row when it belongs to no track.
std::vector<PlaylistLaneID> trackLanes(TrackManager& trackManager, const PlaylistLaneID& laneId) {
    std::vector<PlaylistLaneID> lanes{laneId};
    const PlaylistLane* lane = trackManager.getPlaylistModel().getLane(laneId);
    if (const Track* track = lane && lane->trackId != 0 ? trackManager.getTrack(lane->trackId) : nullptr)
        for (const auto& id : track->laneIds)
            if (id != laneId)
                lanes.push_back(id);
    return lanes;
}

/// Why these clips cannot be frozen as things stand now; empty when they can. A freeze stands in for the track until
/// it is thawed, so it must not store silence, and the inserts it bypasses must serve nothing but these clips.
std::string whyNotFreeze(TrackManager& trackManager, const std::vector<ClipInstanceID>& clipIds,
                         const std::vector<uint32_t>& channels, bool toMaster) {
    if (toMaster)
        return channels.size() > 1
                   ? "This track plays sounds from several mixer tracks, so it can't be frozen. Bounce in Place works on it."
                   : "This track plays straight to Master, so there are no effects to freeze.";
    const MixerChannel* target = trackManager.getChannelById(channels.front());
    if (target && target->frozenTrack().active())
        return "This track is already frozen.";

    auto& playlist = trackManager.getPlaylistModel();
    bool anySolo = false;
    for (size_t l = 0; l < playlist.getLaneCount(); ++l)
        if (const PlaylistLane* lane = playlist.getLane(playlist.getLaneId(l)))
            anySolo = anySolo || (lane->solo && !lane->muted);
    std::vector<uint64_t> tracks;
    for (const auto& id : clipIds) {
        const PlaylistLane* lane = playlist.getLane(playlist.findClipLane(id));
        if (!lane)
            continue;
        if (lane->muted)
            return "This track is muted, so the freeze would be silent. Unmute it first.";
        if (anySolo && !lane->solo)
            return "Another track is soloed, so the freeze would be silent. Turn solo off first.";
        const Track* track = lane->trackId != 0 ? trackManager.getTrack(lane->trackId) : nullptr;
        if (track && track->compLaneId.isValid())
            return "This track plays a comp, and Freeze can't hold a comp yet.";
        if (track)
            tracks.push_back(track->trackId);
    }

    for (size_t l = 0; l < playlist.getLaneCount(); ++l) {
        const PlaylistLane* lane = playlist.getLane(playlist.getLaneId(l));
        // A muted take of the same track is silent now and stays as it is.
        if (!lane || (lane->muted && std::find(tracks.begin(), tracks.end(), lane->trackId) != tracks.end()))
            continue;
        for (const auto& other : lane->clips) {
            if (other.edits.muted || std::find(clipIds.begin(), clipIds.end(), other.id) != clipIds.end())
                continue;
            const PatternSource* pattern = trackManager.getPatternManager().getPattern(other.patternId);
            std::vector<uint32_t> used;
            if (pattern && patternChannels(trackManager, *pattern, used, nullptr) &&
                std::find(used.begin(), used.end(), channels.front()) != used.end())
                return "Another track plays through the same mixer track, so freezing this one would take its effects away.";
        }
    }
    return {};
}

bool shares(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    return std::any_of(a.begin(), a.end(), [&b](uint32_t c) { return std::find(b.begin(), b.end(), c) != b.end(); });
}

} // namespace

BouncePlan planBounce(TrackManager& trackManager, const std::vector<ClipInstanceID>& clipIds, bool freeze) {
    auto& playlist = trackManager.getPlaylistModel();
    if (clipIds.empty())
        return planRefuse("Select the clips to bounce first.");

    std::vector<uint32_t> channels;
    double spanStart = 0.0;
    double spanEnd = 0.0;
    bool first = true;
    for (const auto& id : clipIds) {
        const ClipInstance* clip = playlist.getClip(id);
        const PatternSource* pattern = clip ? trackManager.getPatternManager().getPattern(clip->patternId) : nullptr;
        if (!clip || !pattern)
            return planRefuse("Bounce in Place works on audio and pattern clips.");
        std::string why;
        if (!patternChannels(trackManager, *pattern, channels, &why))
            return planRefuse(why);
        spanStart = first ? clip->startBeat : std::min(spanStart, clip->startBeat);
        spanEnd = first ? clip->endBeat() : std::max(spanEnd, clip->endBeat());
        first = false;
    }
    if (!(spanEnd > spanStart))
        return planRefuse("The selected clips have no length to bounce.");
    for (const uint32_t c : channels)
        if (c != MASTER_MIXER_CHANNEL_ID && !trackManager.getChannelById(c))
            return planRefuse("The clips' track no longer exists.");

    // One track: the bounce goes back onto that track, rendered before its fader (which stays live) with its
    // inserts bypassed afterwards. Several tracks, or Master directly (owner ruling 2026-10-15): one clip that
    // sounds the same, rendered after each track's fader and pan and summed, placed on Master, so it passes
    // through none of those tracks and nothing is applied twice.
    const bool toMaster = channels.size() != 1 || channels.front() == MASTER_MIXER_CHANNEL_ID;
    if (freeze)
        if (const std::string why = whyNotFreeze(trackManager, clipIds, channels, toMaster); !why.empty())
            return planRefuse(why);

    // Anything else playing through the same tracks across the span would be baked into the bounce and then
    // play again from its own source.
    const auto isSelected = [&clipIds](const ClipInstanceID& id) {
        return std::find(clipIds.begin(), clipIds.end(), id) != clipIds.end();
    };
    // Freeze has already looked at the whole song, above.
    for (size_t l = 0; !freeze && l < playlist.getLaneCount(); ++l) {
        const PlaylistLane* lane = playlist.getLane(playlist.getLaneId(l));
        if (!lane)
            continue;
        for (const auto& other : lane->clips) {
            // A muted clip plays nothing, so it cannot be baked in twice (and a frozen track's own sources are muted).
            if (isSelected(other.id) || other.edits.muted || !overlaps(spanStart, spanEnd, other.startBeat, other.endBeat()))
                continue;
            const PatternSource* otherPattern = trackManager.getPatternManager().getPattern(other.patternId);
            std::vector<uint32_t> otherChannels;
            if (otherPattern && patternChannels(trackManager, *otherPattern, otherChannels, nullptr) &&
                shares(otherChannels, channels))
                return planRefuse(toMaster ? "Other clips play through the same tracks during this stretch. Select them "
                                         "too, or move them away, so nothing plays twice."
                                       : "Other clips on this track play during the same stretch. Select them too, or "
                                         "move them away, so nothing plays twice.");
        }
    }
    BouncePlan plan;
    plan.ok = true;
    plan.channels = std::move(channels);
    plan.toMaster = toMaster;
    plan.spanStart = spanStart;
    plan.spanEnd = spanEnd;
    plan.freeze = freeze;
    return plan;
}

BounceRender renderBounce(AudioEngine& engine, TrackManager& trackManager, const BouncePlan& plan,
                          const std::function<void(float)>& progress, const std::function<bool()>& cancelled) {
    const auto& channels = plan.channels;
    const bool toMaster = plan.toMaster;
    const bool freeze = plan.freeze;
    const double spanStart = plan.spanStart;
    const double spanEnd = plan.spanEnd;
    auto& playlist = trackManager.getPlaylistModel();
    AudioExporter::Config config;
    config.scope = AudioExporter::RenderScope::FullSong;
    config.startBeat = spanStart;
    config.endBeat = spanEnd;
    config.sampleRate = static_cast<uint32_t>(std::max(1.0, playlist.getProjectSampleRate()));
    config.numChannels = 2;
    // A bounce's unit is the clips' span (owner ruling 2026-10-11). A freeze stands in for the live track, so it
    // keeps a reverb or delay tail the span would cut.
    constexpr double kFreezeTailSeconds = 2.0;
    config.tailSeconds = freeze ? kFreezeTailSeconds : 0.0;
    const double tailBeats = freeze ? kFreezeTailSeconds * std::max(1.0, playlist.getBPM()) / 60.0 : 0.0;

    // Pattern clips reach their instruments through the pattern scheduler, which only timeline PLAY fills.
    // Schedule the timeline into it for each render without touching the transport, and take it out again
    // afterwards so nothing leaks into the next play.
    auto& scheduler = trackManager.getPatternPlaybackEngine();
    struct SchedulerGuard {
        PatternPlaybackEngine& scheduler;
        ~SchedulerGuard() { scheduler.clearScheduledInstances(); }
    } schedulerGuard{scheduler};
    const double startSeconds = spanStart * 60.0 / std::max(1.0, playlist.getBPM());

    // One render per destination: a track's own output (before its fader for one track, after it for several),
    // or for Master what the direct sources add. Several are summed.
    std::vector<float> mixed;
    uint64_t frames = 0;
    uint32_t rate = 0;
    size_t renderIndex = 0;
    for (const uint32_t c : toMaster ? channels : std::vector<uint32_t>{channels.front()}) {
        config.captureMixerChannelId = c == MASTER_MIXER_CHANNEL_ID ? TrackOutputTap::kMasterDirect : c;
        config.captureAfterFader = toMaster;
        scheduler.clearScheduledInstances();
        trackManager.scheduleTimelineForOfflineRender(startSeconds);
        AudioExporter exporter(engine, trackManager);
        if (progress) {
            const size_t done = renderIndex;
            const size_t total = toMaster ? channels.size() : 1;
            exporter.setProgressCallback([&progress, done, total](float f) {
                progress((static_cast<float>(done) + std::clamp(f, 0.0f, 1.0f)) / static_cast<float>(total));
            });
        }
        if (cancelled)
            exporter.setCancelCheck(cancelled);
        ++renderIndex;
        AudioExporter::RenderedAudio rendered;
        const auto result = exporter.renderToBuffer(config, rendered);
        if (!result.ok() || rendered.frames == 0)
            return renderRefuse(cancelled && cancelled() ? "The bounce was cancelled." : result.errorMessage.empty() ? "The render produced no audio." : result.errorMessage);
        // The exporter reports at most every 100 ms; a short render could finish without a word. Say where each pass ended.
        if (progress)
            progress(static_cast<float>(renderIndex) / static_cast<float>(toMaster ? channels.size() : 1));
        if (mixed.empty()) {
            mixed = std::move(rendered.interleaved);
            frames = rendered.frames;
            rate = rendered.sampleRate;
        } else {
            frames = std::min<uint64_t>(frames, rendered.frames);
            mixed.resize(static_cast<size_t>(frames) * 2u);
            for (size_t i = 0; i < mixed.size(); ++i)
                mixed[i] += rendered.interleaved[i];
        }
    }

    auto buffer = std::make_shared<AudioBufferData>();
    buffer->interleavedData = std::move(mixed);
    buffer->sampleRate = rate;
    buffer->numChannels = 2;
    buffer->numFrames = frames;

    BounceRender out;
    out.ok = true;
    out.buffer = std::move(buffer);
    out.tailBeats = tailBeats;
    return out;
}

BounceInPlaceResult applyBounce(TrackManager& trackManager, const std::vector<ClipInstanceID>& clipIds,
                                const BouncePlan& plan, std::shared_ptr<AudioBufferData> buffer, double tailBeats,
                                const std::string& prerenderedPath) {
    auto command = std::make_shared<BounceInPlaceCommand>(
        trackManager, clipIds, plan.toMaster ? MASTER_MIXER_CHANNEL_ID : plan.channels.front(), std::move(buffer),
        plan.spanStart, plan.spanEnd - plan.spanStart + tailBeats, plan.freeze, prerenderedPath);
    trackManager.getCommandHistory().pushAndExecute(command);
    if (!command->isUndoable())
        return refuse("The bounced audio could not be saved.");

    BounceInPlaceResult done;
    done.ok = true;
    done.clip = command->bouncedClipId();
    return done;
}

BounceInPlaceResult bounceClipsInPlace(AudioEngine& engine, TrackManager& trackManager,
                                       const std::vector<ClipInstanceID>& clipIds, bool freeze) {
    const BouncePlan plan = planBounce(trackManager, clipIds, freeze);
    if (!plan.ok)
        return refuse(plan.error);
    BounceRender rendered = renderBounce(engine, trackManager, plan);
    if (!rendered.ok)
        return refuse(rendered.error);
    return applyBounce(trackManager, clipIds, plan, std::move(rendered.buffer), rendered.tailBeats);
}

BounceInPlaceResult freezeTrack(AudioEngine& engine, TrackManager& trackManager, const PlaylistLaneID& laneId) {
    const PlaylistLane* lane = trackManager.getPlaylistModel().getLane(laneId);
    if (!lane)
        return refuse("That track no longer exists.");
    const std::vector<ClipInstanceID> ids = freezableClips(trackManager, laneId);
    if (ids.empty())
        return refuse("This track has nothing to freeze.");
    return bounceClipsInPlace(engine, trackManager, ids, true);
}

std::vector<ClipInstanceID> freezableClips(TrackManager& trackManager, const PlaylistLaneID& laneId) {
    std::vector<ClipInstanceID> ids;
    auto& playlist = trackManager.getPlaylistModel();
    for (const auto& id : trackLanes(trackManager, laneId)) {
        const PlaylistLane* lane = playlist.getLane(id);
        // The row that was asked for is listed even when muted, so the plan can say why it refuses.
        if (!lane || (lane->muted && id != laneId))
            continue;
        for (const auto& clip : lane->clips) {
            const PatternSource* pattern = trackManager.getPatternManager().getPattern(clip.patternId);
            // A pattern with no notes plays nothing; any other problem is the plan's to report.
            if (!clip.edits.muted && pattern && !(pattern->isMidi() && pattern->getMidiNotes().empty()))
                ids.push_back(clip.id);
        }
    }
    return ids;
}

uint32_t frozenChannelOf(TrackManager& trackManager, const PlaylistLaneID& laneId) {
    const auto& playlist = trackManager.getPlaylistModel();
    const std::vector<PlaylistLaneID> lanes = trackLanes(trackManager, laneId);
    const auto here = [&](const ClipInstanceID& clip) {
        return std::find(lanes.begin(), lanes.end(), playlist.findClipLane(clip)) != lanes.end();
    };
    for (size_t i = 0; i < trackManager.getChannelCount(); ++i) {
        const MixerChannel* channel = trackManager.getChannel(i);
        if (!channel || !channel->frozenTrack().active())
            continue;
        const FrozenTrackState& state = channel->frozenTrack();
        if (here(state.frozenClip) || std::any_of(state.mutedClips.begin(), state.mutedClips.end(), here))
            return channel->getChannelId();
    }
    return 0;
}

bool thawTrack(TrackManager& trackManager, uint32_t mixerChannelId) {
    auto command = std::make_shared<ThawTrackCommand>(trackManager, mixerChannelId);
    trackManager.getCommandHistory().pushAndExecute(command);
    return command->isUndoable();
}

} // namespace Audio
} // namespace Aestra
