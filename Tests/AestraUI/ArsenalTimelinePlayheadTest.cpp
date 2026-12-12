// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "ArsenalPlayhead.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << "\n";
        std::exit(1);
    }
}

bool near(double a, double b) { return std::abs(a - b) < 1e-9; }

using namespace Aestra::Audio;

MidiClipPlaybackInstance clip(PatternID pattern, double startBeat, double durationBeats, double patternLengthBeats,
                              double sourceOffsetBeats = 0.0) {
    MidiClipPlaybackInstance instance;
    instance.patternId = pattern;
    instance.startBeat = startBeat;
    instance.durationBeats = durationBeats;
    instance.patternLengthBeats = patternLengthBeats;
    instance.sourceOffsetBeats = sourceOffsetBeats;
    return instance;
}

void testTimelinePlayingInsideClip() {
    const PatternID p{7};
    const std::vector<MidiClipPlaybackInstance> instances{clip(p, 8.0, 8.0, 8.0)};
    require(near(arsenalPlayheadBeat(instances, p, 10.0, true, false, -1.0), 2.0),
            "timeline playing inside a clip of the pattern shows the pattern-local beat");
}

void testTimelineBeforeClip() {
    const PatternID p{7};
    const std::vector<MidiClipPlaybackInstance> instances{clip(p, 8.0, 8.0, 8.0)};
    require(near(arsenalPlayheadBeat(instances, p, 4.0, true, false, -1.0), -1.0),
            "before the pattern's clip there is no playhead");
}

void testOtherPatternsClip() {
    const PatternID p{7};
    const PatternID other{9};
    const std::vector<MidiClipPlaybackInstance> instances{clip(other, 8.0, 8.0, 8.0)};
    require(near(arsenalPlayheadBeat(instances, p, 10.0, true, false, -1.0), -1.0),
            "a clip of a different pattern under the playhead shows no playhead");
}

void testNotPlaying() {
    const PatternID p{7};
    const std::vector<MidiClipPlaybackInstance> instances{clip(p, 8.0, 8.0, 8.0)};
    require(near(arsenalPlayheadBeat(instances, p, 10.0, false, false, -1.0), -1.0),
            "stopped in timeline mode shows no playhead");
}

void testPatternModeUnchanged() {
    const PatternID p{7};
    const std::vector<MidiClipPlaybackInstance> instances{clip(p, 8.0, 8.0, 8.0)};
    require(near(arsenalPlayheadBeat(instances, p, 10.0, false, true, 3.25), 3.25),
            "pattern mode passes the existing loop beat through untouched");
    require(near(arsenalPlayheadBeat(instances, p, 10.0, true, true, 3.25), 3.25),
            "pattern mode wins over any timeline clip");
}

void testRepeatWrapAndOffset() {
    const PatternID p{7};
    const std::vector<MidiClipPlaybackInstance> repeated{clip(p, 8.0, 16.0, 8.0)};
    require(near(arsenalPlayheadBeat(repeated, p, 19.0, true, false, -1.0), 3.0),
            "a clip longer than the pattern wraps the playhead every pattern length");
    const std::vector<MidiClipPlaybackInstance> offset{clip(p, 12.0, 8.0, 8.0, 4.0)};
    require(near(arsenalPlayheadBeat(offset, p, 13.0, true, false, -1.0), 5.0),
            "an offset clip measures from the clip's pattern start, like the scheduler");
}

} // namespace

int main() {
    testTimelinePlayingInsideClip();
    testTimelineBeforeClip();
    testOtherPatternsClip();
    testNotPlaying();
    testPatternModeUnchanged();
    testRepeatWrapAndOffset();
    std::cout << "ArsenalTimelinePlayheadTest passed\n";
    return EXIT_SUCCESS;
}
