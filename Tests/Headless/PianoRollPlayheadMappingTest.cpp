// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// SPEC 3 §2.1: during timeline playback the piano roll's playhead follows the clip playing
// its pattern. It used to park at 0 because the panel resolved no clip, so it never moved
// while the song played ("It's set to a fixed position").
//
// patternLocalBeatAt() is the mapping the panel now uses: the first clip of the pattern
// under the arrangement playhead, measured from that clip's start, which is the origin the
// pattern scheduler emits its notes from. Real clips on a real playlist.

#include "Models/PatternManager.h"
#include "Models/PlaylistModel.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

using namespace Aestra::Audio;

namespace {

int g_failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cout << "[FAIL] " << message << '\n';
        ++g_failures;
    }
}

PatternID makeMidiPattern(TrackManager& tm, const char* name) {
    auto& patterns = tm.getPatternManager();
    const PatternID id = patterns.createPattern();
    auto* p = patterns.getPattern(id);
    p->type = PatternSource::Type::Midi;
    p->name = name;
    p->lengthBeats = 8.0;
    p->payload = MidiPayload{};
    return id;
}

ClipInstanceID place(TrackManager& tm, PlaylistLaneID lane, PatternID pattern, double start, double length) {
    ClipInstance clip;
    clip.patternId = pattern;
    clip.sourceId = pattern.value;
    clip.startBeat = start;
    clip.durationBeats = length;
    return tm.getPlaylistModel().addClip(lane, clip);
}

// Not "near": <windef.h> defines near/far as empty macros, which breaks MSVC.
bool approxEqual(const std::optional<double>& got, double want) { return got && std::abs(*got - want) < 1e-9; }

// There used to be room for 254 pattern clips in a song. Clips past that made no MIDI, live or in an export. Every
// clip is scheduled now, so the playhead follows one however many come before it.
void testClipsPast254AreScheduledAndFollowed() {
    constexpr std::size_t kFillers = 600;
    TrackManager tm;
    const PatternID filler = makeMidiPattern(tm, "Filler");
    const PatternID lead = makeMidiPattern(tm, "Lead");
    const PlaylistLaneID laneA = tm.getPlaylistModel().createLane("A");
    const PlaylistLaneID laneB = tm.getPlaylistModel().createLane("B");
    ClipInstanceID firstFiller;
    for (std::size_t i = 0; i < kFillers; ++i) {
        const auto id = place(tm, laneA, filler, static_cast<double>(i), 1.0);
        if (i == 0) firstFiller = id;
    }
    place(tm, laneB, lead, 700.0, 8.0); // collected last: the first one a limit would drop
    const auto follows = [&](double beat) { return patternLocalBeatAt(tm.getScheduledTimelineInstances(), lead, beat); };
    const auto playing = [&] { return tm.getPatternPlaybackEngine().getActiveInstanceCount(); };

    tm.scheduleTimelineForOfflineRender(0.0);
    check(playing() == kFillers + 1, "an export schedules every clip");
    check(approxEqual(follows(702.0), 2.0), "and the last of them is followed");

    tm.play();
    check(playing() == kFillers + 1, "so does pressing play");
    check(approxEqual(follows(702.0), 2.0), "and the last of them is followed");

    // Edits while playing: one clip away, one more in. Every clip keeps a slot of its own.
    tm.getPlaylistModel().removeClip(firstFiller);
    place(tm, laneB, lead, 720.0, 8.0);
    tm.refreshTimelinePatternInstances();
    check(playing() == kFillers + 1, "a clip removed and one added while playing: the count is the song's");
    check(approxEqual(follows(702.0), 2.0) && approxEqual(follows(723.0), 3.0), "both Lead clips are followed");
    std::vector<uint32_t> slots;
    for (const auto& i : tm.getPatternPlaybackEngine().snapshotInstances()) slots.push_back(i.instanceId);
    std::sort(slots.begin(), slots.end());
    check(std::adjacent_find(slots.begin(), slots.end()) == slots.end(), "no two clips share a slot");
    tm.stop();
}

// Song-mode scrub (owner report: "the playhead won't move"): the ruler hands the panel a
// PATTERN-LOCAL beat, so the scrub must land inside the clip being edited — the inverse of
// patternLocalBeatAt. The pattern sits at bars 1 and 9 (song beats 0 and 32, 4/4) and the
// playhead is in the bar-9 clip: local beat 2 must scrub to song beat 34. (Before the fix
// the panel fed the local beat straight to the playlist clock and landed at song beat 2.)
void testSongModeScrubLandsInsideTheEditedClip() {
    TrackManager tm;
    const PatternID lead = makeMidiPattern(tm, "Lead");
    const PatternID other = makeMidiPattern(tm, "Other");
    const PlaylistLaneID lane = tm.getPlaylistModel().createLane("A");
    place(tm, lane, lead, 0.0, 8.0);
    place(tm, lane, lead, 32.0, 8.0);
    const auto instances = tm.getPlaylistModel().collectMidiClipInstances(tm.getPatternManager());

    check(approxEqual(arrangementBeatForPatternBeat(instances, lead, 2.0, 36.0), 34.0),
          "with the playhead in the bar-9 clip, local beat 2 maps to song beat 34");
    check(approxEqual(arrangementBeatForPatternBeat(instances, lead, 2.0, 3.0), 2.0),
          "with the playhead in the bar-1 clip, local beat 2 maps to song beat 2");
    check(approxEqual(arrangementBeatForPatternBeat(instances, lead, 0.0, 36.0), 32.0),
          "local beat 0 is the edited clip's own start (32), not the pattern's first clip");
    check(!arrangementBeatForPatternBeat(instances, lead, 2.0, 100.0).has_value(),
          "playhead in neither clip and no opened-from clip: no landing spot (the panel leaves the song put)");
    check(approxEqual(arrangementBeatForPatternBeat(instances, lead, 2.0, 100.0, 33.0), 34.0),
          "opened from the bar-9 clip, a scrub with the playhead elsewhere still lands in that clip");
    check(!arrangementBeatForPatternBeat({}, lead, 2.0, 36.0).has_value(),
          "with no instances at all it returns nullopt (pattern not on the timeline)");
    check(!arrangementBeatForPatternBeat(instances, other, 2.0, 36.0).has_value(),
          "another pattern's clips never answer");

    // Round-trip: the forward display mapping reads the inverse back as the local beat.
    for (const double hint : {1.0, 36.0}) {
        const auto song = arrangementBeatForPatternBeat(instances, lead, 2.0, hint);
        check(song.has_value() && approxEqual(patternLocalBeatAt(instances, lead, *song), 2.0),
              "patternLocalBeatAt(inverse(local)) == local for hint " + std::to_string(hint));
    }
}

// Rounding at the clip-start boundary: start 0.1, offset 8, pattern 8 — the calculated
// repetition lands at 0.09999999999999964, a hair below the clip start, but the next
// repetition (8.1) is a valid landing the scrub must find instead of refusing.
void testInverseSurvivesRoundingAtClipStart() {
    const PatternID lead{42};
    MidiClipPlaybackInstance clip;
    clip.patternId = lead;
    clip.startBeat = 0.1;
    clip.durationBeats = 16.0;
    clip.sourceOffsetBeats = 8.0;
    clip.patternLengthBeats = 8.0;
    const std::vector<MidiClipPlaybackInstance> instances{clip};

    const auto song = arrangementBeatForPatternBeat(instances, lead, 0.0, 1.0);
    check(song.has_value() && std::abs(*song - 8.1) < 1e-9,
          "local beat 0 lands at the next repetition (8.1), not refused for rounding below the clip start");
    check(song.has_value() && approxEqual(patternLocalBeatAt(instances, lead, *song), 0.0),
          "and reads back as local beat 0");
}

// A stale last-in-pattern hint (its clip was deleted) must fall through to the opened-from
// clip instead of answering nothing.
void testStaleLastHintFallsThroughToOpenedFrom() {
    const PatternID lead{42};
    MidiClipPlaybackInstance clip;
    clip.patternId = lead;
    clip.startBeat = 32.0;
    clip.durationBeats = 8.0;
    clip.patternLengthBeats = 8.0;
    const std::vector<MidiClipPlaybackInstance> instances{clip};

    check(approxEqual(arrangementBeatForPatternBeat(instances, lead, 2.0, 0.0, 10.0, 32.0), 34.0),
          "current outside, last-in-pattern stale (clip deleted), opened-from inside: lands in the opened-from clip");
}

// The repetition count is calculated, not searched with a fixed bound: a loader offset can
// exceed any small try count (clip at 64 with offset 40 needs five whole pattern lengths).
void testInverseHandlesALargeSourceOffset() {
    const PatternID lead{42};
    MidiClipPlaybackInstance clip;
    clip.patternId = lead;
    clip.startBeat = 64.0;
    clip.durationBeats = 8.0;
    clip.sourceOffsetBeats = 40.0;
    clip.patternLengthBeats = 8.0;
    const std::vector<MidiClipPlaybackInstance> instances{clip};

    const auto song = arrangementBeatForPatternBeat(instances, lead, 0.0, 65.0);
    check(song.has_value() && std::abs(*song - 64.0) < 1e-9, "local beat 0 lands at the offset clip's start (64)");
    check(song.has_value() && approxEqual(patternLocalBeatAt(instances, lead, *song), 0.0),
          "and reads back as local beat 0");
}

// A clip with a source offset starts mid-pattern: local beat 0 sounds sourceOffset beats
// into the clip, so the inverse must wrap by one pattern length to land inside the clip.
void testInverseWrapsInsideASourceOffsetClip() {
    const PatternID lead{42};
    MidiClipPlaybackInstance clip;
    clip.patternId = lead;
    clip.startBeat = 32.0;
    clip.durationBeats = 8.0;
    clip.sourceOffsetBeats = 2.0;
    clip.patternLengthBeats = 8.0;
    const std::vector<MidiClipPlaybackInstance> instances{clip};

    const auto song = arrangementBeatForPatternBeat(instances, lead, 0.0, 33.0);
    check(song.has_value() && *song >= 32.0 && *song < 40.0,
          "local beat 0 lands inside the offset clip, not before its start");
    check(song.has_value() && approxEqual(patternLocalBeatAt(instances, lead, *song), 0.0),
          "and reads back as local beat 0");
}

// Review, #961: a live clip drag moves the model on every motion but reschedules only on
// release. Until then the scheduler plays the clip at its old position, so the playhead must too.
void testPlayheadIgnoresAnUnscheduledLiveMove() {
    TrackManager tm;
    const PatternID drums = makeMidiPattern(tm, "Drums");
    const PlaylistLaneID lane = tm.getPlaylistModel().createLane("A");
    const ClipInstanceID clip = place(tm, lane, drums, 8.0, 8.0);
    tm.play();
    check(approxEqual(patternLocalBeatAt(tm.getScheduledTimelineInstances(), drums, 10.5), 2.5),
          "before the drag, the clip at 8 answers 2.5 at beat 10.5");

    tm.getPlaylistModel().setClipStartBeat(clip, 10.0); // a drag motion: model only, no reschedule
    const auto model = tm.getPlaylistModel().collectMidiClipInstances(tm.getPatternManager());
    check(approxEqual(patternLocalBeatAt(model, drums, 10.5), 0.5),
          "the model already has the dragged position (so the next check is not vacuous)");
    check(approxEqual(patternLocalBeatAt(tm.getScheduledTimelineInstances(), drums, 10.5), 2.5),
          "mid-drag the scheduler still plays the old timing, and the playhead shows that");

    tm.refreshTimelinePatternInstances(); // the release
    check(approxEqual(patternLocalBeatAt(tm.getScheduledTimelineInstances(), drums, 10.5), 0.5),
          "after the release reschedules, the playhead follows the new position");
    tm.stop();
}

} // namespace

int main() {
    testSongModeScrubLandsInsideTheEditedClip();
    testInverseSurvivesRoundingAtClipStart();
    testStaleLastHintFallsThroughToOpenedFrom();
    testInverseHandlesALargeSourceOffset();
    testInverseWrapsInsideASourceOffsetClip();
    testPlayheadIgnoresAnUnscheduledLiveMove();
    testClipsPast254AreScheduledAndFollowed();

    TrackManager tm;
    const PatternID drums = makeMidiPattern(tm, "Drums");
    const PatternID bass = makeMidiPattern(tm, "Bass");
    const PlaylistLaneID laneA = tm.getPlaylistModel().createLane("A");
    const PlaylistLaneID laneB = tm.getPlaylistModel().createLane("B");
    // Drums at 8..16 and 24..32; Bass at 0..32 on another lane.
    place(tm, laneA, drums, 8.0, 8.0);
    place(tm, laneA, drums, 24.0, 8.0);
    place(tm, laneB, bass, 0.0, 32.0);
    const auto instances = tm.getPlaylistModel().collectMidiClipInstances(tm.getPatternManager());

    check(approxEqual(patternLocalBeatAt(instances, drums, 10.5), 2.5),
          "inside the first drums clip, the playhead is 2.5 beats into the pattern");
    check(approxEqual(patternLocalBeatAt(instances, drums, 27.0), 3.0),
          "inside the second drums clip, it measures from THAT clip's start");
    check(!patternLocalBeatAt(instances, drums, 20.0).has_value(),
          "between drums clips there is no position (the panel parks at 0)");
    check(!patternLocalBeatAt(instances, drums, 16.0).has_value(), "a clip's end is exclusive");
    check(approxEqual(patternLocalBeatAt(instances, drums, 8.0), 0.0), "a clip's start is inclusive");
    // Bass is an 8-beat pattern in a 32-beat clip: it repeats (V82-T3), so beat 20 is 4 beats into its third pass.
    check(approxEqual(patternLocalBeatAt(instances, bass, 20.0), 4.0),
          "another pattern's clips never answer for this one");

    if (g_failures == 0) {
        std::cout << "Piano roll playhead mapping tests passed\n";
        return 0;
    }
    std::cout << g_failures << " piano roll playhead mapping test(s) failed\n";
    return 1;
}
