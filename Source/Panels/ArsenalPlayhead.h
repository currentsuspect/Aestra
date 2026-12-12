// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Models/PlaylistModel.h"

#include <vector>

namespace Aestra {
namespace Audio {

// The Arsenal grid's playhead, in pattern-local beats (-1 = no playhead).
//
// Pattern mode: the caller passes its existing loop beat (transport position
// wrapped over the pattern length) and it passes through untouched. Timeline
// mode: opening the Arsenal never switches the transport out of Timeline, but
// while the timeline plays a clip of this pattern the grid shows where the
// song is inside the pattern — the same patternLocalBeatAt resolution the
// Piano Roll playhead uses. No clip of this pattern under the playhead, or
// transport stopped, means no playhead.
inline double arsenalPlayheadBeat(const std::vector<MidiClipPlaybackInstance>& instances, PatternID pattern,
                                  double arrangementBeat, bool playing, bool patternMode, double patternModeBeat) {
    if (patternMode) return patternModeBeat;
    if (!playing) return -1.0;
    return patternLocalBeatAt(instances, pattern, arrangementBeat).value_or(-1.0);
}

} // namespace Audio
} // namespace Aestra
