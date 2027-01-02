// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Playback Context Authority, PR 2: PlaybackContextController is the single writer of
// the playback-mode mirrors (engine pattern flag, TrackManager pattern flag, pattern loop
// override, timeline UI pattern mode, audition mode).
//
// Two kinds of assertion:
//  1. The documented table: each transition leaves the mirrors exactly as the inline
//     code it replaced did, odd rows included. PR 2 is behaviour-preserving, so these
//     pin today's behaviour, not an ideal one.
//  2. The invariant that makes the controller worth having: entering Timeline or
//     Audition clears EVERY pattern mirror from EVERY prior state. The [ModeProbe]
//     caught a stopped Arsenal -> Timeline switch leaving the loop override set. That
//     leak is one of the prior states below.

#include "Core/AudioCommandQueue.h"
#include "Core/AudioEngine.h"
#include "Models/TrackManager.h"
#include "Playback/PlaybackContextController.h"

#include <cmath>
#include <functional>
#include <iostream>
#include <memory>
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

std::string describe(const PlaybackMirrors& m) {
    return "{engine=" + std::to_string(m.enginePattern) + " tm=" + std::to_string(m.trackManagerPattern) +
           " override=" + std::to_string(m.loopOverride) + " ui=" + std::to_string(m.uiPattern) +
           " audition=" + std::to_string(m.audition) + "}";
}

PlaybackMirrors mirrors(bool engine, bool tm, bool override, bool ui, bool audition) {
    PlaybackMirrors m;
    m.enginePattern = engine;
    m.trackManagerPattern = tm;
    m.loopOverride = override;
    m.uiPattern = ui;
    m.audition = audition;
    return m;
}

struct Fixture {
    TrackManager tm;
    AudioEngine engine;
    PlaybackContextController ctx{tm};
    PatternID pattern;
    bool uiMirror = false;
    int uiWrites = 0;

    std::vector<float> block = std::vector<float>(512 * 2, 0.0f);

    Fixture() {
        // PR 3: engine-side context changes apply on the audio thread, in queue order, so the
        // engine must actually process blocks for the mirrors to move.
        engine.setSampleRate(48000);
        engine.setBufferConfig(512, 2);
        engine.setMetronomeEnabled(false);
        engine.initialize();
        tm.setOutputSampleRate(48000.0);
        tm.setCommandSink([](const AudioQueueCommand&) { return true; });
        auto& patterns = tm.getPatternManager();
        pattern = patterns.createPattern();
        if (auto* source = patterns.getPattern(pattern)) {
            source->type = PatternSource::Type::Midi;
            source->lengthBeats = 8.0;
            source->payload = MidiPayload{};
        }
        ctx.setEngine(&engine);
        ctx.setUiPatternMirror([this](bool on) {
            uiMirror = on;
            ++uiWrites;
        });
        ctx.initializeTimeline();
    }

    /** One audio block: drains the command queue, applying every requested context. */
    void settle() {
        engine.processBlock(block.data(), nullptr, 512, 0.0);
        check(ctx.settled(), "one block applies every requested context");
    }

    // The UI mirror has exactly one writer now, so what the controller reports and what
    // the UI was actually told must never differ.
    void expect(const PlaybackMirrors& want, const std::string& step) {
        settle();
        const PlaybackMirrors got = ctx.observe();
        check(got == want, step + ": expected " + describe(want) + ", got " + describe(got));
        check(uiMirror == got.uiPattern, step + ": the UI was told something the controller does not report");
    }
};

// A Fixture holds a TrackManager and an AudioEngine BY VALUE, about 324 KB. Several
// on one stack frame overflowed MSVC's 1 MB default stack (a SegFault on the Windows
// lane only; Linux's 8 MB stack hid it). They live on the heap.
std::unique_ptr<Fixture> makeFixture() { return std::make_unique<Fixture>(); }

// ------------------------------------------------------------------ the table --

void testDocumentedTable() {
    auto owned = makeFixture();
    Fixture& f = *owned;
    check(f.pattern.isValid(), "fixture pattern exists");
    f.expect(mirrors(false, false, false, false, false), "Timeline at first engine attachment");
    check(f.ctx.context() == PlaybackContext::Timeline, "context starts as Timeline");

    f.ctx.enterArsenal(8.0);
    // The half-switch, preserved on purpose: TrackManager and the override join on play.
    f.expect(mirrors(true, false, false, true, false), "Arsenal, entered only");
    check(f.ctx.context() == PlaybackContext::Arsenal, "context is Arsenal after entering it");

    f.ctx.startArsenalPlayback(f.pattern, 8.0);
    f.expect(mirrors(true, true, true, true, false), "Arsenal, after play");
    check(f.tm.isPlaying(), "Arsenal play actually started the transport");

    f.ctx.enterTimeline();
    f.expect(mirrors(false, false, false, false, false), "Timeline after leaving Arsenal playback");
    check(!f.tm.isPlaying(), "leaving Arsenal playback stopped the transport");

    f.ctx.startClipPreview(f.pattern);
    // The other odd row: pattern playback with the engine left in timeline mode.
    f.expect(mirrors(false, true, false, true, false), "ClipPreview");
    check(f.ctx.context() == PlaybackContext::ClipPreview, "context is ClipPreview");

    check(f.ctx.endClipPreview(true), "ending a playing preview reports a teardown");
    f.expect(mirrors(false, false, false, false, false), "Timeline after the preview ends");

    f.ctx.enterAudition();
    f.expect(mirrors(false, false, false, false, true), "Audition");
    check(f.ctx.context() == PlaybackContext::Audition, "context is Audition");
}

// ------------------------------------------------- Arsenal while timeline plays --

void testEnteringArsenalLeavesPlayingTimelineUntouched() {
    auto owned = makeFixture();
    Fixture& f = *owned;

    f.tm.play();
    check(f.tm.isPlaying(), "(a) timeline playing before entering Arsenal");
    check(!f.tm.isPatternMode(), "(a) timeline is not in pattern mode");
    f.settle();
    check(!f.ctx.observe().enginePattern, "(a) engine starts in timeline mode");

    f.ctx.enterArsenal(8.0);
    f.settle();
    const PlaybackMirrors m = f.ctx.observe();
    check(!m.enginePattern, "(a) entering Arsenal does NOT ask for pattern context");
    check(!m.trackManagerPattern, "(a) TrackManager stays in timeline mode");
    check(!m.loopOverride, "(a) no pattern-loop override is armed");
    check(m.uiPattern, "(a) Arsenal UI shown");
    check(f.tm.isPlaying(), "(a) timeline still playing");
    check(!f.tm.isPatternMode(), "(a) timeline still not in pattern mode");
    check(f.ctx.arsenalArmDeferred(), "(a) pattern arm is deferred");
}

void testEnteringArsenalWhileStoppedArmsPattern() {
    auto owned = makeFixture();
    Fixture& f = *owned;

    check(!f.tm.isPlaying(), "(b) stopped before entering Arsenal");
    f.ctx.enterArsenal(8.0);
    f.settle();
    const PlaybackMirrors m = f.ctx.observe();
    check(m.enginePattern, "(b) stopped: engine is armed (unchanged)");
    check(!m.trackManagerPattern, "(b) stopped: TrackManager joins on play");
    check(m.uiPattern, "(b) stopped: Arsenal UI shown");
    check(!f.ctx.arsenalArmDeferred(), "(b) stopped: arm is not deferred");
}

void testTimelinePlayingEnterArsenalReturnTimelineKeepsPlayingPosition() {
    auto owned = makeFixture();
    Fixture& f = *owned;

    f.tm.play();
    f.settle();
    const double beforeEnter = f.tm.getPosition();
    f.ctx.enterArsenal(8.0);
    f.settle();
    check(f.tm.isPlaying(), "(c) still playing inside Arsenal");
    check(!f.tm.isPatternMode(), "(c) still timeline mode inside Arsenal");
    check(f.tm.getPosition() + 1e-9 >= beforeEnter, "(c) position not moved backwards entering Arsenal");
    const double beforeReturn = f.tm.getPosition();

    // Controller half; setViewFocus's stop/position restore half is guarded by arsenalArmDeferred().
    check(f.ctx.arsenalArmDeferred() && !f.tm.isPatternMode(), "(c) case 1 leaving Arsenal");
    if (f.ctx.arsenalArmDeferred() && !f.tm.isPatternMode()) {
        // mimic setViewFocus case-1: no stop, no panic, no setPosition restore
    }
    f.ctx.enterTimeline();
    f.settle();
    check(f.tm.isPlaying(), "(c) return to Timeline: nothing stopped");
    check(!f.tm.isPatternMode(), "(c) return to Timeline: still timeline mode");
    check(f.tm.getPosition() + 1e-9 >= beforeReturn, "(c) return to Timeline: position not moved backwards");
    check(!f.ctx.arsenalArmDeferred(), "(c) deferred-arm flag cleared on enterTimeline");
}

void testPatternContentEditDoesNotRearmDeferredArsenal() {
    auto owned = makeFixture();
    Fixture& f = *owned;

    f.tm.play();
    f.ctx.enterArsenal(8.0);
    f.settle();
    check(!f.ctx.observe().enginePattern, "deferred pattern edit test: engine still timeline");
    check(!f.ctx.observe().loopOverride, "deferred pattern edit test: no loop override");

    // Arsenal grid + Piano Roll call patternContentEdited(); updatePatternLoopLength then calls this.
    f.tm.patternContentEdited();
    f.ctx.applyArsenalLoopLength(8.0); // same or changed length; must not re-arm case 1
    f.settle();
    const PlaybackMirrors m = f.ctx.observe();
    check(!m.enginePattern, "pattern content edit while timeline plays does not re-arm pattern");
    check(!m.loopOverride, "pattern content edit while timeline plays does not set pattern loop override");
    check(m.uiPattern, "Arsenal stays shown");
    check(f.tm.isPlaying() && !f.tm.isPatternMode(), "timeline keeps playing in timeline mode");
    check(f.ctx.arsenalArmDeferred(), "still deferred until Play or Stop");
}

void testStoppingInArsenalAfterDeferredArmArmsPattern() {
    auto owned = makeFixture();
    Fixture& f = *owned;

    f.tm.play();
    check(f.tm.isPlaying(), "stop test: timeline playing");
    f.ctx.enterArsenal(8.0);
    check(f.ctx.arsenalArmDeferred(), "stop test: deferred arm set");
    check(!f.ctx.observe().enginePattern, "stop test: engine not armed yet");

    // The app's Arsenal stop route stops transport first; controller receives the deferred-arm stop hook.
    f.tm.stopArsenalPlayback(true);
    f.ctx.onArsenalStop(8.0);
    f.settle();
    const PlaybackMirrors m = f.ctx.observe();
    check(m.enginePattern, "timeline playing -> enterArsenal -> stop: engine armed");
    check(!m.trackManagerPattern || !f.tm.isPlaying(), "stop test: stopped");
    check(!f.ctx.arsenalArmDeferred(), "stop test: deferred flag cleared");
}

// ------------------------------------------------------------- the invariant --

struct PriorState {
    const char* name;
    std::function<void(Fixture&)> reach;
};

std::vector<PriorState> priorStates() {
    return {
        {"Timeline", [](Fixture&) {}},
        {"Arsenal entered", [](Fixture& f) { f.ctx.enterArsenal(8.0); }},
        {"Arsenal playing", [](Fixture& f) {
             f.ctx.enterArsenal(8.0);
             f.ctx.startArsenalPlayback(f.pattern, 8.0);
         }},
        // stopArsenalPlayback(true) keeps pattern mode: a stop pressed inside Arsenal.
        {"Arsenal stopped after play", [](Fixture& f) {
             f.ctx.enterArsenal(8.0);
             f.ctx.startArsenalPlayback(f.pattern, 8.0);
             f.tm.stopArsenalPlayback(true);
         }},
        // The live leak: a pattern edit in Arsenal sets the override with nothing playing.
        {"Arsenal entered, pattern length edited", [](Fixture& f) {
             f.ctx.enterArsenal(8.0);
             f.ctx.applyArsenalLoopLength(16.0);
         }},
        {"ClipPreview", [](Fixture& f) { f.ctx.startClipPreview(f.pattern); }},
        {"Audition", [](Fixture& f) { f.ctx.enterAudition(); }},
    };
}

void testEnteringTimelineOrAuditionClearsEveryPatternMirror() {
    for (const auto& prior : priorStates()) {
        {
            auto owned = makeFixture();
        Fixture& f = *owned;
            prior.reach(f);
            f.ctx.enterTimeline();
            f.expect(mirrors(false, false, false, false, false), std::string(prior.name) + " -> Timeline");
            check(f.ctx.context() == PlaybackContext::Timeline, std::string(prior.name) + " -> Timeline context");
            check(!f.tm.isPatternMode() || !f.tm.isPlaying(),
                  std::string(prior.name) + " -> Timeline: no pattern playback survives");
        }
        {
            auto owned = makeFixture();
        Fixture& f = *owned;
            prior.reach(f);
            f.ctx.enterAudition();
            f.expect(mirrors(false, false, false, false, true), std::string(prior.name) + " -> Audition");
            check(!f.tm.isPlaying(), std::string(prior.name) + " -> Audition: the DAW transport is parked");
        }
    }
}

// -------------------------------------------------------- loop-length paths --

void testLoopLengthOnlyActsInArsenal() {
    {
        auto owned = makeFixture();
        Fixture& f = *owned;
        f.ctx.enterArsenal(8.0);
        f.ctx.applyArsenalLoopLength(16.0);
        f.expect(mirrors(true, false, true, true, false), "a length edit in Arsenal arms the override before play");
        f.settle();
        check(f.engine.getPatternLengthBeats() == 16.0, "the engine loop follows the edited length");

        f.ctx.resizeArsenalLoop(4.0);
        f.settle();
        check(f.engine.getPatternLengthBeats() == 4.0, "resizeArsenalLoop updates the engine loop in Arsenal");
    }
    {
        // The one intended change: a piano-roll length edit during a timeline clip preview used to arm
        // the engine's pattern mode (TrackManager's flag is set there), muting the whole timeline.
        auto owned = makeFixture();
        Fixture& f = *owned;
        f.ctx.startClipPreview(f.pattern);
        f.ctx.resizeArsenalLoop(16.0);
        f.ctx.applyArsenalLoopLength(16.0);
        f.settle(); // without this the engine read below would pass vacuously on the old context
        check(!f.engine.isPatternPlaybackMode(), "no loop-length path can seize the engine during a clip preview");
        check(!f.tm.isPatternLoopOverrideActive(), "nor arm the pattern loop override there");
    }
    {
        // A preview started under Arsenal focus must not strip the Arsenal context: loop-length
        // edits there still have to reach the engine (review finding on #954).
        auto owned = makeFixture();
        Fixture& f = *owned;
        f.ctx.enterArsenal(8.0);
        f.ctx.startClipPreview(f.pattern);
        check(f.ctx.context() == PlaybackContext::Arsenal, "a preview under Arsenal focus keeps the Arsenal context");
        f.ctx.applyArsenalLoopLength(16.0);
        f.settle();
        check(f.engine.getPatternLengthBeats() == 16.0, "and Arsenal loop-length edits still reach the engine");
    }
    {
        auto owned = makeFixture();
        Fixture& f = *owned;
        f.ctx.resizeArsenalLoop(16.0);
        f.ctx.applyArsenalLoopLength(16.0);
        f.expect(mirrors(false, false, false, false, false), "loop-length paths are inert on the Timeline");
    }
}

// ---------------------------------------------------------------- teardown --

void testTeardownOnlyStopsPatternPlayback() {
    auto owned = makeFixture();
    Fixture& f = *owned;
    f.ctx.playTimeline();
    check(f.tm.isPlaying(), "timeline play started the transport");
    check(!f.ctx.teardownPatternPlayback(), "teardown reports nothing to do during timeline playback");
    check(f.tm.isPlaying(), "and leaves timeline playback running: that transport is not the pattern's to stop");

    f.ctx.enterArsenal(8.0);
    f.ctx.startArsenalPlayback(f.pattern, 8.0);
    check(f.ctx.teardownPatternPlayback(), "teardown reports it stopped pattern playback");
    check(!f.tm.isPatternMode() && !f.tm.isPlaying(), "and pattern playback is really gone");
}

void testTimelinePlayEndsTheOverride() {
    auto owned = makeFixture();
    Fixture& f = *owned;
    f.ctx.enterArsenal(8.0);
    f.ctx.applyArsenalLoopLength(8.0);
    check(f.tm.isPatternLoopOverrideActive(), "precondition: the override is set");
    f.ctx.playTimeline();
    check(!f.tm.isPatternLoopOverrideActive(), "timeline play ends the pattern loop override");
}

// ------------------------------------------------------------ PR 3: the queue --

// The context rides the audio command queue: nothing changes until the block that applies it.
// A direct store would pass the first check below and fail this test.
void testContextAppliesAtTheBlockNotBefore() {
    auto owned = makeFixture();
    Fixture& f = *owned;
    f.settle();
    f.engine.requestPlaybackContext(true, 8.0, false);
    check(!f.engine.isPatternPlaybackMode(), "a requested context is not applied before the audio thread drains it");
    check(f.engine.getAppliedContextGeneration() < f.engine.getRequestedContextGeneration(),
          "and the applied generation trails the requested one until then");
    f.engine.processBlock(f.block.data(), nullptr, 512, 0.0);
    check(f.engine.isPatternPlaybackMode() && f.engine.getPatternLengthBeats() == 8.0,
          "the next block applies it");
    check(f.engine.getAppliedContextGeneration() == f.engine.getRequestedContextGeneration(), "and settles");
}

// The point of PR 3: context and transport pushed together are applied in the SAME block.
void testContextAndTransportLandInOneBlock() {
    auto owned = makeFixture();
    Fixture& f = *owned;
    f.settle();
    f.engine.requestPlaybackContext(true, 8.0, false);
    AudioQueueCommand play{};
    play.type = AudioQueueCommandType::SetTransportState;
    play.value1 = 1.0f;
    play.samplePos = 0;
    f.engine.commandQueue().push(play);
    check(!f.engine.isPatternPlaybackMode() && !f.engine.isTransportPlaying(), "neither applies before the block");
    f.engine.processBlock(f.block.data(), nullptr, 512, 0.0);
    check(f.engine.isPatternPlaybackMode() && f.engine.isTransportPlaying(),
          "the block that starts the transport already renders in the new context");
}

// Generations are monotonic: a context superseded while still queued must not be re-applied.
void testSupersededContextIsNotReapplied() {
    auto owned = makeFixture();
    Fixture& f = *owned;
    f.engine.requestPlaybackContext(true, 8.0, false);
    f.settle();
    const uint64_t applied = f.engine.getAppliedContextGeneration();
    AudioQueueCommand stale{};
    stale.type = AudioQueueCommandType::SetPlaybackContext;
    stale.value1 = 0.0f;
    stale.value2 = 4.0f;
    stale.samplePos = applied; // not newer than what is already applied
    f.engine.commandQueue().push(stale);
    f.engine.processBlock(f.block.data(), nullptr, 512, 0.0);
    check(f.engine.isPatternPlaybackMode(), "a stale-generation context is ignored");
}

AudioQueueCommand metronome(bool on) {
    AudioQueueCommand cmd{};
    cmd.type = AudioQueueCommandType::SetMetronomeEnabled;
    cmd.value1 = on ? 1.0f : 0.0f;
    return cmd;
}

AudioQueueCommand playFromZero() {
    AudioQueueCommand cmd{};
    cmd.type = AudioQueueCommandType::SetTransportState;
    cmd.value1 = 1.0f;
    cmd.samplePos = 0;
    return cmd;
}

// Review, #957: the drain takes 16 commands per block. With 15 queued ahead, a transition's
// context is pop 16 and its transport pop 17. Split across blocks, the context rendered a
// block under the previous transport state.
void testDrainLimitKeepsThePairTogether() {
    auto owned = makeFixture();
    Fixture& f = *owned;
    f.settle();
    for (int i = 0; i < 15; ++i) {
        f.engine.commandQueue().push(metronome(false));
    }
    f.engine.requestPlaybackContext(true, 8.0, false); // pop 16
    f.engine.commandQueue().push(playFromZero());      // pop 17
    f.engine.processBlock(f.block.data(), nullptr, 512, 0.0);
    check(f.engine.isPatternPlaybackMode() && f.engine.isTransportPlaying(),
          "a context/transport pair straddling the drain limit lands in ONE block");
}

// The extra command taken at the limit is applied only if it is the pair's other half; anything
// else is carried to the front of the next block, in order, never dropped.
void testNonPartnerAtTheLimitIsCarriedNotDropped() {
    auto owned = makeFixture();
    Fixture& f = *owned;
    f.settle();
    for (int i = 0; i < 15; ++i) {
        f.engine.commandQueue().push(metronome(false));
    }
    f.engine.commandQueue().push(playFromZero()); // pop 16: half a pair
    f.engine.commandQueue().push(metronome(true)); // pop 17: not its partner
    f.engine.processBlock(f.block.data(), nullptr, 512, 0.0);
    check(f.engine.isTransportPlaying(), "the transport command at the limit applies");
    check(!f.engine.isMetronomeEnabled(), "the non-partner behind it waits for the next block");
    f.engine.processBlock(f.block.data(), nullptr, 512, 0.0);
    check(f.engine.isMetronomeEnabled(), "and is applied there, not dropped");
}

// Review, #957: a saturated queue used to make the PRODUCER write the context directly, racing
// an older command the audio thread was applying (stale context, applied generation going
// backwards). Now it is posted to a slot that only the audio thread applies.
void testSaturatedFallbackIsAppliedByTheAudioThread() {
    auto owned = makeFixture();
    Fixture& f = *owned;
    f.settle();
    int queued = 0;
    while (f.engine.commandQueue().push(metronome(false))) {
        ++queued;
    }
    check(queued > 0, "precondition: the queue fills");
    f.engine.requestPlaybackContext(true, 8.0, false); // reliable push times out: fallback slot
    check(!f.engine.isPatternPlaybackMode(), "the requesting thread does not write the context itself");
    f.engine.processBlock(f.block.data(), nullptr, 512, 0.0);
    check(f.engine.isPatternPlaybackMode() && f.engine.getPatternLengthBeats() == 8.0,
          "the audio thread applies the fallback at its next block");
    check(f.engine.getAppliedContextGeneration() == f.engine.getRequestedContextGeneration(),
          "and the context settles");
}

} // namespace

// SPEC 3 §5.2: a piano-roll ruler zone loops only that range of the pattern. The engine loops
// [0, zone length) and the Arsenal instance plays the zone's source range from beat 0.
void testAPianoRollZoneShortensTheArsenalLoop() {
    auto owned = makeFixture();
    auto& f = *owned;
    using Zone = TrackManager::ArsenalLoopZone;

    // Set on Timeline focus: stored, nothing published (the zone only shapes Arsenal).
    f.ctx.setArsenalLoopZone(f.pattern, Zone{{}, 2.0, 6.0}, 8.0);
    f.settle();
    check(f.tm.getArsenalLoopZone().has_value(), "the zone is kept whatever the focus");

    f.ctx.enterArsenal(8.0);
    f.settle();
    check(std::abs(f.engine.getPatternLengthBeats() - 4.0) < 1e-9, "in Arsenal the engine loops the zone's 4 beats");

    f.ctx.startArsenalPlayback(f.pattern, 8.0, 0.0);
    f.settle();
    auto insts = f.tm.getPatternPlaybackEngine().snapshotInstances();
    check(insts.size() == 1, "one Arsenal instance");
    if (insts.size() == 1) {
        check(std::abs(insts[0].startBeat + 2.0) < 1e-9, "pattern beat 0 lands at -2, so the zone starts the loop");
        check(std::abs(insts[0].sourceStartBeat - 2.0) < 1e-9 && std::abs(insts[0].sourceEndBeat - 6.0) < 1e-9,
              "only the zone's [2, 6) sounds");
    }

    // Clearing while playing: the whole pattern loops again, heard at once.
    f.ctx.setArsenalLoopZone(f.pattern, std::nullopt, 8.0);
    f.settle();
    check(std::abs(f.engine.getPatternLengthBeats() - 8.0) < 1e-9, "clearing the zone loops the whole pattern");
    insts = f.tm.getPatternPlaybackEngine().snapshotInstances();
    check(insts.size() == 1 && std::abs(insts[0].startBeat) < 1e-9 && insts[0].sourceStartBeat == 0.0,
          "and the instance plays the whole pattern from beat 0");
}

// Recording places a take by transport beat; inside a zone transport beat 0 is not pattern beat 0.
// Until capture is zone-aware, an armed record loops the whole pattern.
void testAnArmedRecordLoopsTheWholePattern() {
    auto owned = makeFixture();
    auto& f = *owned;
    f.ctx.enterArsenal(8.0);
    f.ctx.setArsenalLoopZone(f.pattern, TrackManager::ArsenalLoopZone{{}, 2.0, 6.0}, 8.0);
    f.settle();
    check(std::abs(f.engine.getPatternLengthBeats() - 4.0) < 1e-9, "the zone applies (so the next check is not vacuous)");
    f.ctx.setRecordArmed(true, 8.0);
    f.settle();
    check(f.tm.isRecordArmed(), "armed");
    check(std::abs(f.engine.getPatternLengthBeats() - 8.0) < 1e-9,
          "arming record re-applies the loop at once: the whole pattern loops");
    f.ctx.setRecordArmed(false, 8.0);
    f.settle();
    check(std::abs(f.engine.getPatternLengthBeats() - 4.0) < 1e-9, "disarming brings the zone back at once");
    check(!f.tm.isRecordArmed(), "disarmed");
}

// Arming record while a zone is PLAYING: the schedule follows too, not just the loop length,
// so engine, scheduler and piano-roll playhead agree (review, #970).
void testArmingRecordWhilePlayingReschedulesTheWholePattern() {
    auto owned = makeFixture();
    auto& f = *owned;
    f.ctx.enterArsenal(8.0);
    f.ctx.setArsenalLoopZone(f.pattern, TrackManager::ArsenalLoopZone{{}, 2.0, 6.0}, 8.0);
    f.ctx.startArsenalPlayback(f.pattern, 8.0, 0.0);
    f.settle();
    check(f.tm.scheduledArsenalLoopZone().has_value(), "playing inside the zone (so the next checks are not vacuous)");
    // One beat into the zone's loop: transport beat 1 is pattern beat 3.
    const double bpm = std::max(1.0, f.tm.getTimelineClock().getCurrentTempo());
    f.tm.setPosition(60.0 / bpm);
    f.ctx.setRecordArmed(true, 8.0);
    // Read the cue before any block runs: it is what the transport command and the take start from.
    check(std::abs(f.tm.getPosition() * bpm / 60.0 - 3.0) < 1e-6,
          "at the same pattern beat (3), so arming neither jumps nor skews the take's start");
    f.settle();
    check(!f.tm.scheduledArsenalLoopZone().has_value(), "armed: rescheduled without the zone");
    auto insts = f.tm.getPatternPlaybackEngine().snapshotInstances();
    check(insts.size() == 1 && std::abs(insts[0].startBeat) < 1e-9 && insts[0].sourceStartBeat == 0.0,
          "and the instance plays the whole pattern");
    f.tm.setPosition(3.0 * 60.0 / bpm);
    f.ctx.setRecordArmed(false, 8.0);
    check(std::abs(f.tm.getPosition() * bpm / 60.0 - 1.0) < 1e-6,
          "disarmed at pattern beat 3: transport beat 1 of the zone");
    f.settle();
    check(f.tm.scheduledArsenalLoopZone().has_value(), "and the zone is scheduled again");
}

// A zone belongs to the pattern it was drawn on, and only Arsenal playback uses it: a clip
// preview, or another pattern, plays the whole pattern (review, #970).
void testAZoneShapesOnlyItsPatternInArsenal() {
    auto owned = makeFixture();
    auto& f = *owned;
    auto& patterns = f.tm.getPatternManager();
    const PatternID other = patterns.createPattern();
    if (auto* source = patterns.getPattern(other)) {
        source->type = PatternSource::Type::Midi;
        source->lengthBeats = 8.0;
        source->payload = MidiPayload{};
    }
    f.ctx.setArsenalLoopZone(f.pattern, TrackManager::ArsenalLoopZone{{}, 2.0, 6.0}, 8.0);
    check(f.tm.activeArsenalLoopZone(f.pattern).has_value(), "the zone applies to its own pattern");
    check(!f.tm.activeArsenalLoopZone(other).has_value(), "and to no other pattern");
    check(std::abs(f.tm.arsenalLoopLengthBeats(other, 8.0) - 8.0) < 1e-9, "another pattern loops its whole length");

    // Clip preview from the Timeline: the same pattern, but not Arsenal playback.
    f.ctx.startClipPreview(f.pattern);
    f.settle();
    check(!f.tm.scheduledArsenalLoopZone().has_value(), "a clip preview ignores the zone");
    auto insts = f.tm.getPatternPlaybackEngine().snapshotInstances();
    check(insts.size() == 1 && std::abs(insts[0].startBeat) < 1e-9 && insts[0].sourceStartBeat == 0.0,
          "and previews the whole pattern");

    // Arsenal playback of the other pattern: whole pattern, whole-length loop.
    f.ctx.enterArsenal(8.0);
    f.ctx.startArsenalPlayback(other, 8.0, 0.0);
    f.settle();
    check(!f.tm.scheduledArsenalLoopZone().has_value(), "Arsenal playback of another pattern ignores the zone");
    check(std::abs(f.engine.getPatternLengthBeats() - 8.0) < 1e-9, "and loops that pattern's whole length");

    // While `other` plays, editing or clearing the first pattern's zone must not take playback
    // over: no reschedule of the first pattern, no zone-length loop published (review, #970).
    f.ctx.setArsenalLoopZone(f.pattern, TrackManager::ArsenalLoopZone{{}, 1.0, 3.0}, 8.0);
    f.settle();
    insts = f.tm.getPatternPlaybackEngine().snapshotInstances();
    check(insts.size() == 1 && insts[0].patternId == other, "a zone edit on another pattern leaves `other` playing");
    check(std::abs(f.engine.getPatternLengthBeats() - 8.0) < 1e-9, "and does not publish that zone's length");
    check(f.tm.getArsenalLoopZone().has_value(), "the zone is still stored, for when its pattern plays");
    f.ctx.setArsenalLoopZone(f.pattern, std::nullopt, 8.0);
    f.settle();
    insts = f.tm.getPatternPlaybackEngine().snapshotInstances();
    check(insts.size() == 1 && insts[0].patternId == other, "clearing it leaves `other` playing too");
}

// The piano roll's playback keys ask TrackManager which pattern Arsenal scheduled, instead of
// reading the scheduler (its lock is the audio thread's): it must name the playing pattern
// and clear on stop (SPEC 3 §5.1).
void testTheScheduledArsenalPatternIsKnownAndClearsOnStop() {
    auto owned = makeFixture();
    auto& f = *owned;
    check(!f.tm.scheduledArsenalPattern().isValid(), "nothing scheduled before any Arsenal play");
    f.ctx.enterArsenal(8.0);
    f.ctx.startArsenalPlayback(f.pattern, 8.0, 0.0);
    f.settle();
    check(f.tm.scheduledArsenalPattern() == f.pattern, "Arsenal play names the pattern it scheduled");
    f.tm.stopArsenalPlayback(true);
    f.settle();
    check(!f.tm.scheduledArsenalPattern().isValid(), "and stopping clears it");
}

// Switching the active pattern while Arsenal plays: the new pattern takes over at once, at the same
// beat, instead of the old one playing on until the next stop and play. Stopped, nothing is scheduled.
void testSwitchingPatternsWhilePlayingTakesOverAtOnce() {
    auto owned = makeFixture();
    auto& f = *owned;
    auto& patterns = f.tm.getPatternManager();
    const PatternID variation = patterns.createPattern();
    if (auto* source = patterns.getPattern(variation)) {
        source->type = PatternSource::Type::Midi;
        source->lengthBeats = 8.0;
        source->payload = MidiPayload{};
    }
    f.ctx.enterArsenal(8.0);
    f.ctx.switchArsenalPattern(variation, 8.0);
    f.settle();
    check(!f.tm.scheduledArsenalPattern().isValid(), "switching while stopped schedules nothing");

    f.ctx.startArsenalPlayback(f.pattern, 8.0, 1.0);
    f.settle();
    check(f.tm.scheduledArsenalPattern() == f.pattern, "play starts the pattern asked for");
    const double before = f.tm.getPosition();
    f.ctx.switchArsenalPattern(variation, 8.0);
    f.settle();
    check(f.tm.scheduledArsenalPattern() == variation, "switching while playing schedules the new pattern");
    auto insts = f.tm.getPatternPlaybackEngine().snapshotInstances();
    check(insts.size() == 1 && insts[0].patternId == variation, "and only the new pattern sounds");
    check(std::abs(f.tm.getPosition() - before) < 0.05, "at the same place in the loop");
    check(f.tm.isPlaying(), "and the music never stops");

    f.ctx.switchArsenalPattern(f.pattern, 8.0);
    f.settle();
    check(f.tm.scheduledArsenalPattern() == f.pattern, "and back again");
}

// Switching to a pattern of the same loop length while Arsenal plays (Duplicate makes the copy active)
// must not seek the transport. The seek re-located the audio to the UI's copy of the playhead, which
// lags the audio thread, so the hits in between played twice (the doubled hi-hat on Duplicate), and
// the scheduler clear cut every sounding note. The slot's pattern is swapped in place instead.
void testSameLengthSwitchDoesNotSeek() {
    auto owned = makeFixture();
    auto& f = *owned;
    auto& patterns = f.tm.getPatternManager();
    const PatternID copy = patterns.createPattern();
    if (auto* source = patterns.getPattern(copy)) {
        source->type = PatternSource::Type::Midi;
        source->lengthBeats = 8.0;
        source->payload = MidiPayload{};
    }
    f.ctx.enterArsenal(8.0);
    f.ctx.startArsenalPlayback(f.pattern, 8.0, 1.0);
    f.settle();
    int seeks = 0;
    f.tm.setCommandSink([&seeks](const AudioQueueCommand& cmd) {
        if (cmd.type == AudioQueueCommandType::SetTransportState)
            ++seeks;
        return true;
    });
    // The Arsenal panel readies the scheduler before it reports the switch (ArsenalPanel::setActivePattern).
    // Playing, that must not rewind: a rewind re-struck sounding notes and replayed the lag window.
    const uint16_t ticket = f.tm.getPatternPlaybackEngine().refillTicket();
    f.tm.preparePatternForArsenal(copy);
    check(f.tm.getPatternPlaybackEngine().refillTicket() == ticket, "readying a switch while playing does not rewind");
    f.ctx.switchArsenalPattern(copy, 8.0);
    f.settle();
    check(seeks == 0, "a same-length switch sends no transport seek, sent " + std::to_string(seeks));
    check(f.tm.scheduledArsenalPattern() == copy, "the copy is the one scheduled");
    auto insts = f.tm.getPatternPlaybackEngine().snapshotInstances();
    check(insts.size() == 1 && insts[0].patternId == copy, "and it plays in the same slot, alone");
    check(f.tm.isPlaying() && f.tm.isPatternMode(), "and the Arsenal keeps playing");
    f.tm.setCommandSink([](const AudioQueueCommand&) { return true; });
}

// Owner, 30 Dec 2026: "the playhead doesn't remember its last position when I move it manually, it starts again".
void testTheArsenalRemembersWhereThePlayheadWasPut() {
    auto owned = makeFixture();
    auto& f = *owned;
    const double beat = 60.0 / std::max(1.0, f.tm.getTimelineClock().getCurrentTempo());
    const auto at = [&](double beats) { return std::abs(f.tm.getPosition() - beats * beat) < 1e-9; };

    f.tm.setPosition(21.0 * beat); // the song's playhead, somewhere in its sixth bar
    check(!f.ctx.onPatternClock(), "on the timeline positions are the song's");
    f.ctx.enterArsenal(8.0);
    check(f.ctx.onPatternClock(), "in the Arsenal they are the pattern's, before the first Play too");
    check(at(0.0), "and it opens at the top, not at the song's place wrapped into the pattern");

    f.ctx.setArsenalCue(5.0);
    check(std::abs(f.ctx.arsenalCueSeconds() - 5.0 * beat) < 1e-9, "a playhead put at beat 5 is remembered");
    f.ctx.startArsenalPlayback(f.pattern, 8.0);
    f.tm.setPosition(7.0 * beat);
    f.tm.stopArsenalPlayback(true);
    f.ctx.parkAtArsenalCue();
    check(at(5.0) && std::abs(f.tm.getPlayStartPosition() - 5.0 * beat) < 1e-9, "Stop goes back to it, and the next Play starts there");

    f.ctx.enterTimeline();
    f.tm.setPosition(21.0 * beat);
    f.ctx.enterArsenal(8.0);
    check(at(5.0), "it is still there after a look at the timeline");

    f.ctx.applyArsenalLoopLength(4.0);
    check(f.ctx.arsenalCueSeconds() == 0.0, "past the end of a shorter pattern it is the top");
    check(at(0.0) && f.tm.getPlayStartPosition() == 0.0, "for the next Play too");
    f.ctx.applyArsenalLoopLength(8.0);
    f.ctx.resizeArsenalLoop(4.0);
    check(at(0.0), "a length changed in the piano roll does the same");
    f.ctx.resizeArsenalLoop(8.0);

    f.ctx.startArsenalPlayback(f.pattern, 8.0);
    f.tm.setPosition(6.0 * beat);
    f.tm.pauseArsenalPlayback();
    f.ctx.enterArsenal(8.0); // the routing map opened and closed over it
    check(at(6.0), "a paused pattern goes on from where it was paused");
    f.ctx.applyArsenalLoopLength(8.0);
    check(at(6.0), "also after an edit");
    f.ctx.enterTimeline();
    f.tm.pause();
    f.ctx.enterArsenal(8.0);
    check(at(5.0), "a paused song says nothing about the pattern: it opens at the cue");
    f.tm.stopArsenalPlayback(true);

    f.ctx.setArsenalLoopZone(f.pattern, TrackManager::ArsenalLoopZone{{}, 4.0, 8.0}, 8.0);
    check(std::abs(f.ctx.arsenalCueSeconds() - beat) < 1e-9, "in a loop zone it counts from the zone's start");
    f.ctx.setArsenalCue(2.0);
    check(f.ctx.arsenalCueSeconds() == 0.0, "and outside the zone it is the zone's start");
    f.ctx.setArsenalLoopZone(f.pattern, std::nullopt, 8.0);

    f.ctx.clearArsenalCue();
    f.ctx.parkAtArsenalCue();
    check(at(0.0), "a second Stop clears it: beat 1");
}

// The 9 Dec report this must not bring back: a switch while playing moves the play start, and Stop resumed from there.
void testASwitchWhilePlayingDoesNotMoveTheCue() {
    auto owned = makeFixture();
    auto& f = *owned;
    const double beat = 60.0 / std::max(1.0, f.tm.getTimelineClock().getCurrentTempo());
    f.ctx.enterArsenal(8.0);
    f.ctx.startArsenalPlayback(f.pattern, 8.0);
    f.tm.setPosition(3.0 * beat);
    const PatternID longer = f.tm.getPatternManager().createMidiPattern("Longer", 16.0, MidiPayload{});
    f.ctx.switchArsenalPattern(longer, 16.0);
    check(f.tm.getPlayStartPosition() > 0.0, "the switch moved the play start (so the next check is not vacuous)");
    check(f.ctx.arsenalCueSeconds() == 0.0, "but nobody put the playhead anywhere: Stop goes to beat 1");
}

// While the song plays on under the Arsenal, a position is still a song position.
void testTheSongPlayingUnderTheArsenalKeepsItsClock() {
    auto owned = makeFixture();
    auto& f = *owned;
    f.ctx.playTimeline();
    f.tm.setPosition(4.0);
    f.ctx.enterArsenal(8.0);
    check(!f.ctx.onPatternClock() && f.tm.getPosition() == 4.0, "it is left alone");
}

// A save reads the song's playhead, and the Arsenal's own must never take its place.
void testTheSongsPlayheadOutlivesTheArsenal() {
    auto owned = makeFixture();
    auto& f = *owned;
    const double beat = 60.0 / std::max(1.0, f.tm.getTimelineClock().getCurrentTempo());
    f.tm.setPosition(10.5);
    check(f.ctx.songPosition() == 10.5, "on the timeline it is the transport's");
    f.ctx.rememberSongPosition();
    f.ctx.enterArsenal(8.0);
    check(f.tm.getPosition() == 0.0 && f.ctx.songPosition() == 10.5, "with the Arsenal open and never played, the song's place is kept");
    f.ctx.rememberSongPosition(); // the routing map opened and closed over the Arsenal
    f.ctx.enterArsenal(8.0);
    check(f.ctx.songPosition() == 10.5, "entering the Arsenal again does not save its own place over it");
    f.ctx.startArsenalPlayback(f.pattern, 8.0);
    f.tm.setPosition(1.0);
    check(f.ctx.songPosition() == 10.5, "nor does a playing pattern");
    f.tm.stopArsenalPlayback(true);

    // Arsenal to Audition before the first Play: the Arsenal's parked playhead is not the song's.
    f.ctx.enterTimeline();
    f.tm.setPosition(10.5);
    f.ctx.rememberSongPosition();
    f.ctx.enterArsenal(8.0);
    check(f.tm.getPosition() == 0.0 && !f.tm.isPatternMode(), "parked in an Arsenal that never played");
    if (f.ctx.endClipPreview(false)) f.tm.setPosition(f.ctx.rememberedSongPosition()); // as AestraContent does
    f.ctx.rememberSongPosition();
    check(f.ctx.songPosition() == 10.5, "and the song comes back where it was");

    // Stop under a playing song: the engine still has the song's length, the pattern is longer.
    f.ctx.enterTimeline();
    f.ctx.playTimeline();
    f.tm.setPosition(4.0);
    f.ctx.rememberSongPosition();
    f.ctx.enterArsenal(8.0);
    check(f.ctx.arsenalArmDeferred(), "the song plays on (so the next checks are not vacuous)");
    f.tm.setPosition(5.0);
    check(f.ctx.songPosition() == 5.0, "and a save then has where it is now");
    f.ctx.setArsenalCue(5.0);
    const double stopAt = f.ctx.arsenalStopSeconds(8.0);
    check(std::abs(stopAt - 5.0 * beat) < 1e-9, "Stop is told the cue, beat 5 of 8");
    f.ctx.onArsenalStop(8.0);
    check(std::abs(f.ctx.arsenalCueSeconds() - stopAt) < 1e-9, "and the playhead is parked at that same place");
}

void testOnlyTheArsenalMovesItsCue() {
    auto owned = makeFixture();
    auto& f = *owned;
    const double beat = 60.0 / std::max(1.0, f.tm.getTimelineClock().getCurrentTempo());
    f.ctx.enterArsenal(8.0);
    f.ctx.switchArsenalPattern(f.pattern, 8.0);
    f.ctx.setArsenalCue(3.0);
    f.ctx.enterTimeline();
    f.ctx.startClipPreview(f.pattern);
    f.ctx.setArsenalCue(6.0);
    f.ctx.endClipPreview(true);
    f.ctx.enterArsenal(8.0);
    check(std::abs(f.ctx.arsenalCueSeconds() - 3.0 * beat) < 1e-9, "a scrub in a clip preview leaves the Arsenal's place");

    f.ctx.setArsenalLoopZone(f.pattern, TrackManager::ArsenalLoopZone{{}, 4.0, 8.0}, 8.0);
    f.ctx.setArsenalCueInLoop(5.0);
    check(std::abs(f.ctx.arsenalCueSeconds() - beat) < 1e-9, "beat 5 of a four-beat zone is its beat 1, as it plays");
    f.ctx.setArsenalCueInLoop(1.0);
    check(std::abs(f.ctx.arsenalCueSeconds() - beat) < 1e-9, "and beat 1 is beat 1");
}

int main() {
    testTheSongsPlayheadOutlivesTheArsenal();
    testOnlyTheArsenalMovesItsCue();
    testTheArsenalRemembersWhereThePlayheadWasPut();
    testASwitchWhilePlayingDoesNotMoveTheCue();
    testTheSongPlayingUnderTheArsenalKeepsItsClock();
    testEnteringArsenalLeavesPlayingTimelineUntouched();
    testEnteringArsenalWhileStoppedArmsPattern();
    testTimelinePlayingEnterArsenalReturnTimelineKeepsPlayingPosition();
    testStoppingInArsenalAfterDeferredArmArmsPattern();
    testPatternContentEditDoesNotRearmDeferredArsenal();
    testDocumentedTable();
    testEnteringTimelineOrAuditionClearsEveryPatternMirror();
    testLoopLengthOnlyActsInArsenal();
    testTeardownOnlyStopsPatternPlayback();
    testTimelinePlayEndsTheOverride();
    testContextAppliesAtTheBlockNotBefore();
    testContextAndTransportLandInOneBlock();
    testSupersededContextIsNotReapplied();
    testDrainLimitKeepsThePairTogether();
    testNonPartnerAtTheLimitIsCarriedNotDropped();
    testSaturatedFallbackIsAppliedByTheAudioThread();
    testAPianoRollZoneShortensTheArsenalLoop();
    testAnArmedRecordLoopsTheWholePattern();
    testArmingRecordWhilePlayingReschedulesTheWholePattern();
    testAZoneShapesOnlyItsPatternInArsenal();
    testTheScheduledArsenalPatternIsKnownAndClearsOnStop();
    testSwitchingPatternsWhilePlayingTakesOverAtOnce();
    testSameLengthSwitchDoesNotSeek();

    if (g_failures == 0) {
        std::cout << "Playback context tests passed\n";
        return 0;
    }
    std::cout << g_failures << " playback context test(s) failed\n";
    return 1;
}
