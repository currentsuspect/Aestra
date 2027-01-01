// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Models/ClipInstance.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

class AudioEngine;
struct AudioBufferData;
class TrackManager;

/** @brief What Bounce in Place did, or why it refused. A refusal changes nothing. */
struct BounceInPlaceResult {
    bool ok = false;
    std::string error;   ///< one sentence the user can act on; empty on success
    ClipInstanceID clip; ///< the clip that replaced the selection
};

/**
 * @brief What a bounce will render, decided from the project alone (no engine).
 *
 * Bounce in Place is three steps so the render can run somewhere else (FD-106): plan (checks, span, destinations),
 * render (the heavy part: in the app's engine, or in a MuseRepl snapshot), apply (the undoable project edit).
 */
struct BouncePlan {
    bool ok = false;
    std::string error; ///< why the clips cannot be bounced; empty when ok
    std::vector<uint32_t> channels;
    bool toMaster = false;
    double spanStart = 0.0;
    double spanEnd = 0.0;
    bool freeze = false;
};

/** @brief The rendered audio and the tail the apply step needs. */
struct BounceRender {
    bool ok = false;
    std::string error;
    std::shared_ptr<AudioBufferData> buffer;
    double tailBeats = 0.0;
};

BouncePlan planBounce(TrackManager& trackManager, const std::vector<ClipInstanceID>& clipIds, bool freeze = false);

/** @brief Blocking render of @p plan through @p engine. @p progress gets 0..1; @p cancelled is polled. */
BounceRender renderBounce(AudioEngine& engine, TrackManager& trackManager, const BouncePlan& plan,
                          const std::function<void(float)>& progress = nullptr,
                          const std::function<bool()>& cancelled = nullptr);

/** @brief Push BounceInPlaceCommand with an already rendered buffer.
 *  @p prerenderedPath (already written off the UI thread) is registered instead of writing again. */
BounceInPlaceResult applyBounce(TrackManager& trackManager, const std::vector<ClipInstanceID>& clipIds,
                                const BouncePlan& plan, std::shared_ptr<AudioBufferData> buffer, double tailBeats,
                                const std::string& prerenderedPath = "");

/**
 * @brief Bounce the selected audio clips in place (V8-W5).
 *
 * Clips on ONE track: renders that track's output over their span through the
 * live engine (inserts, insert-parameter automation, delay compensation; before
 * the fader, no master stage), then replaces the clips with the result on that
 * track as one undo step, bypassing the inserts and muting their automation so
 * nothing is applied twice.
 *
 * Clips whose sounds play on SEVERAL tracks, or straight to Master (a drum
 * pattern usually does): renders each track after its fader and pan, plus what
 * goes to Master directly, sums them, and places one clip on Master. It sounds
 * the same and passes through none of those tracks, so nothing is bypassed.
 *
 * Refuses, with a reason, rather than guess: clips that are neither audio nor
 * patterns, or that share their span with unselected clips playing through the
 * same tracks (those would be baked into the result and then play a second time).
 *
 * Blocking: call from a control/worker thread, never the audio callback.
 */
BounceInPlaceResult bounceClipsInPlace(AudioEngine& engine, TrackManager& trackManager,
                                       const std::vector<ClipInstanceID>& clipIds, bool freeze = false);

/**
 * @brief Freeze a track (V83-E11): render everything the track plays into one clip, keep the source clips muted in
 * the project, bypass the inserts. Saved with the project, so thawTrack works after a reopen. The render runs a
 * short tail past the last clip so a reverb or delay is not cut off. One track only, never Master; refuses, changing
 * nothing, if the track is already frozen or has nothing to render.
 */
BounceInPlaceResult freezeTrack(AudioEngine& engine, TrackManager& trackManager, const PlaylistLaneID& lane);

/** @brief What freezing this timeline row renders: every audible clip of its track (all its lanes, this one first)
 *  that has something to play. Empty when there is nothing. Pass it to planBounce with freeze = true. */
std::vector<ClipInstanceID> freezableClips(TrackManager& trackManager, const PlaylistLaneID& lane);

/** @brief The mixer channel whose freeze this row's track holds (for thawTrack), or 0 when it is not frozen. Found by
 *  the clips freeze made or muted, so it still answers after the frozen clip was deleted. */
uint32_t frozenChannelOf(TrackManager& trackManager, const PlaylistLaneID& lane);

/** @brief Thaw a frozen mixer channel. False, changing nothing, when it is not frozen. */
bool thawTrack(TrackManager& trackManager, uint32_t mixerChannelId);

} // namespace Audio
} // namespace Aestra
