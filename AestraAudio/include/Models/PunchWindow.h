// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "ClipInstance.h"

#include <algorithm>

namespace Aestra::Audio {

/**
 * Punch in and out (FD-114): record only between two points of the timeline. The whole performance is captured and kept
 * in the take's file; the clip shows and plays the part inside the window, so its edges can be dragged out to what was
 * played before or after.
 */
struct PunchWindow {
    double startBeat = 0.0;
    double endBeat = 0.0;

    bool active() const { return endBeat - startBeat > 1e-6; }
    bool touches(double from, double to) const { return std::min(endBeat, to) - std::max(startBeat, from) > 1e-6; }

    /// Cut an audio clip to the part inside the window, reading its audio from the matching place.
    void trim(ClipInstance& clip, double bpm) const {
        if (!active() || !touches(clip.startBeat, clip.endBeat())) return;
        const double secondsPerBeat = 60.0 / std::max(1.0, bpm);
        const double start = std::max(startBeat, clip.startBeat), end = std::min(endBeat, clip.endBeat());
        clip.sourceOffset += start - clip.startBeat;
        clip.sourceOffsetSeconds += (start - clip.startBeat) * secondsPerBeat;
        clip.startBeat = start;
        clip.durationBeats = end - start;
        clip.durationSeconds = clip.durationBeats * secondsPerBeat;
    }
};

} // namespace Aestra::Audio
