// © 2025 Aestra Studios — All Rights Reserved.
#include "PatternPlaybackEngine.h"

#include "RealtimeThreadGuard.h"
#include "../../AestraCore/include/AestraLog.h"
#include "Playback/NoteExpression.h"
#include "Playback/PatternRepeat.h"
#include "Plugin/SamplerPlugin.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace Aestra {
namespace Audio {

namespace {
uint8_t toMidiVelocity(float velocity) {
    const float clamped = std::max(0.0f, velocity);
    if (clamped <= 1.0f) {
        return static_cast<uint8_t>(std::clamp<int>(static_cast<int>(std::lround(clamped * 127.0f)), 0, 127));
    }
    return static_cast<uint8_t>(std::clamp<int>(static_cast<int>(std::lround(clamped)), 0, 127));
}

// One id per note occurrence: its instance, its ON and OFF frames (distinct per loop pass; the
// off frame tells apart stacked same-pitch notes of different lengths) and its resolved pitch.
// The note-off is often scheduled in a later window than the note-on, so the id must be
// recomputable from the occurrence alone. Never 0 (0 means "no id"). An edit that moves a
// sounding note changes this id; the gate record keeps the voice's id (see refillWindow).
uint32_t noteOccurrenceId(uint32_t instanceId, uint64_t noteFrame, uint64_t offFrame, uint8_t midiNote) {
    uint64_t h = 0x9E3779B97F4A7C15ull ^ (static_cast<uint64_t>(instanceId) << 32) ^ midiNote;
    h ^= noteFrame + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    h ^= offFrame + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdull;
    h ^= h >> 33;
    const uint32_t id = static_cast<uint32_t>(h ^ (h >> 32));
    return id != 0 ? id : 1u;
}

bool eventComesBefore(const ScheduledEvent& a, const ScheduledEvent& b) {
    if (a.sampleFrame != b.sampleFrame) {
        return a.sampleFrame < b.sampleFrame;
    }
    const uint8_t pa = a.priority & ScheduledEvent::kPriorityMask;
    const uint8_t pb = b.priority & ScheduledEvent::kPriorityMask;
    if (pa != pb) {
        return pa < pb;
    }
    if (a.instanceId != b.instanceId) {
        return a.instanceId < b.instanceId;
    }
    if (a.statusByte != b.statusByte) {
        return a.statusByte < b.statusByte;
    }
    if (a.data1 != b.data1) {
        return a.data1 < b.data1;
    }
    return a.data2 < b.data2;
}

constexpr double kPitchedSamplerStepBeats = 0.25;

const MidiNote* findNextActiveStepForUnit(const MidiPayload& midi, const MidiNote& currentNote) {
    const double nextStepBeat = currentNote.startBeat + kPitchedSamplerStepBeats;
    for (const auto& candidate : midi.notes) {
        if (candidate.unitId != currentNote.unitId || candidate.durationBeats <= 0.0) {
            continue;
        }
        if (std::abs(candidate.startBeat - nextStepBeat) <= 0.001) {
            return &candidate;
        }
    }
    return nullptr;
}

// When a scheduled note ends, and whether it ends at all. ONE definition, used by the refill
// that queues the note-off and by the live-edit reconciliation that decides whether a sounding
// note still exists: a pitched-sampler gate can outlast the note's duration, so the two
// computing it differently released notes early (or kept stale ones).
struct NoteOffTiming {
    double offBeat;
    bool suppressNoteOff; // pitched-sampler slide into the next step holds the voice
};

// How far past its own start one repeat of a pattern can still ring: its longest note, plus a beat for swing
// delay and pitched-sampler gates. Bounds the repeats a window walks (PatternRepeat::inWindow).
double repeatReachBeats(const std::vector<MidiNote>& notes, double patternLengthBeats) {
    double reach = patternLengthBeats;
    // A pitched-sampler gate holds a note up to twice its length (calculateNoteOffTiming).
    for (const auto& n : notes)
        reach = std::max(reach, n.startBeat + n.durationBeats * std::clamp(static_cast<double>(n.gate), 1.0, 2.0));
    return reach + 1.0;
}

NoteOffTiming calculateNoteOffTiming(const MidiPayload& midi, const MidiNote& note, double instanceStartBeat,
                                     double sourceEndBeatAbsolute, bool isPitchedSampler) {
    const double noteBeat = instanceStartBeat + note.startBeat;
    NoteOffTiming timing{std::min(noteBeat + note.durationBeats, sourceEndBeatAbsolute), false};
    if (isPitchedSampler) {
        // Gate is the share of the note's OWN length that sounds, as on a step sequencer: a grid step
        // (one step long) rings for gate x a step, and a note drawn at any length in the piano roll
        // rings for that length. Timing it from the step alone cut every drawn note to a blip.
        const double gate = std::clamp(static_cast<double>(note.gate), 0.1, 2.0);
        const double length = note.durationBeats > 0.0 ? note.durationBeats : kPitchedSamplerStepBeats;
        timing.offBeat = std::min(noteBeat + gate * length, sourceEndBeatAbsolute);
        if (const auto* nextStep = findNextActiveStepForUnit(midi, note)) {
            if (note.slide) {
                timing.suppressNoteOff = true;
            } else {
                timing.offBeat = std::min(timing.offBeat, instanceStartBeat + nextStep->startBeat);
            }
        }
    }
    return timing;
}

int resolvePitchedSamplerMidiNote(const MidiNote& note, int rootMidiNote) {
    if (note.pitchOffset == 0 && note.pitch > 0 && note.pitch != rootMidiNote) {
        return std::clamp(note.pitch, 0, 127);
    }
    return std::clamp(rootMidiNote + static_cast<int>(note.pitchOffset), 0, 127);
}
} // namespace

HeardNote heardNote(const MidiPayload& midi, const MidiNote& note, const UnitInfo* unit) {
    const bool pitched = unit && unit->type == UnitType::PitchedSampler;
    const auto sampler = unit ? std::dynamic_pointer_cast<Plugins::SamplerPlugin>(unit->plugin) : nullptr;
    const NoteOffTiming off = calculateNoteOffTiming(midi, note, 0.0, std::numeric_limits<double>::max(), pitched);
    const MidiNote* next = off.suppressNoteOff ? findNextActiveStepForUnit(midi, note) : nullptr;
    return {pitched ? resolvePitchedSamplerMidiNote(note, sampler ? sampler->getRootMidiNote() : 60) : std::clamp(note.pitch, 0, 127),
            next ? next->startBeat : off.offBeat, next != nullptr};
}

HeardNote heardNote(const MidiPayload& written, const MidiPayload& played, float swing, const MidiNote& note, const UnitInfo* unit) {
    HeardNote heard = heardNote(written, note, unit);
    if (heard.slides)
        heard.endBeat = std::max(heard.endBeat + swingDelayBeats(heard.endBeat, swing), heardNote(played, note, unit).endBeat);
    return heard;
}

PatternPlaybackEngine::PatternPlaybackEngine(TimelineClock* clock, PatternManager* patternMgr, UnitManager* unitMgr)
    : m_clock(clock), m_patternManager(patternMgr), m_unitManager(unitMgr), m_overflowCounter(0),
      m_processedCounter(0) {
    m_scratchEvents.reserve(1024);
}

void PatternPlaybackEngine::schedulePatternInstance(PatternID pid, double startBeat, uint32_t instanceId,
                                                    double sourceStartBeat, double durationBeats, bool repeatPattern) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        PatternInstance inst;
        inst.patternId = pid;
        inst.startBeat = startBeat;
        inst.instanceId = instanceId;
        inst.sourceStartBeat = std::max(0.0, sourceStartBeat);
        inst.sourceEndBeat =
            durationBeats > 0.0 ? (inst.sourceStartBeat + durationBeats) : std::numeric_limits<double>::infinity();
        inst.repeatPattern = repeatPattern;
        inst.scheduledThroughFrame = 0;

        // An instanceId identifies a SLOT, not an occurrence. This used to push_back
        // unconditionally: the Arsenal preview always re-arms slot 1, and nothing ever
        // erased entries (rewindScheduledInstances() only rewinds scheduledThroughFrame),
        // so a session accumulated dozens of overlapping copies — 31 observed in one
        // sitting — each emitting its own events into the same units. Re-arming a slot
        // must replace it.
        if (auto* existing = findInstanceLocked(instanceId)) {
            *existing = inst;
        } else {
            m_activeInstances.insert(std::upper_bound(m_activeInstances.begin(), m_activeInstances.end(), instanceId,
                                                      [](uint32_t id, const PatternInstance& e) { return id < e.instanceId; }),
                                     inst);
        }
        m_instanceCount.store(m_activeInstances.size(), std::memory_order_release);
    }
}

void PatternPlaybackEngine::updatePatternInstance(PatternID pid, double startBeat, uint32_t instanceId,
                                                  double sourceStartBeat, double durationBeats, bool repeatPattern) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (auto* existing = findInstanceLocked(instanceId)) {
            existing->patternId = pid;
            existing->startBeat = startBeat;
            existing->sourceStartBeat = std::max(0.0, sourceStartBeat);
            existing->sourceEndBeat = durationBeats > 0.0 ? (existing->sourceStartBeat + durationBeats)
                                                          : std::numeric_limits<double>::infinity();
            existing->repeatPattern = repeatPattern;
            // scheduledThroughFrame deliberately kept: see the header.
            return;
        }
    }
    schedulePatternInstance(pid, startBeat, instanceId, sourceStartBeat, durationBeats, repeatPattern);
}

PatternPlaybackEngine::PatternInstance* PatternPlaybackEngine::findInstanceLocked(uint32_t instanceId) {
    const auto it = std::lower_bound(m_activeInstances.begin(), m_activeInstances.end(), instanceId,
                                     [](const PatternInstance& e, uint32_t id) { return e.instanceId < id; });
    return it != m_activeInstances.end() && it->instanceId == instanceId ? &*it : nullptr;
}

// A song holds thousands of clips and a refill concerns the few around the playhead. The rest cost one comparison
// here, not a hash of their notes. The margin covers swing delay and slides held past a clip's end; a clip still
// holding a note is near wherever it sits, so an edit to it is seen and the note released.
void PatternPlaybackEngine::markNearInstancesLocked(uint64_t currentFrame, uint64_t windowEnd, int sampleRate,
                                                    const ScheduleLoop& loop) {
    constexpr double kMarginBeats = 1.0;
    constexpr uint64_t kMaxPasses = 8; // a loop shorter than the window: everything in it is near
    const uint64_t firstPass = loop.active() ? loop.passOf(currentFrame) : 0;
    const uint64_t lastPass = loop.active() ? loop.passOf(std::max(currentFrame, windowEnd - 1)) : 0;
    const bool all = lastPass - firstPass >= kMaxPasses;
    m_instanceNear.assign(m_activeInstances.size(), all ? 1 : 0);
    if (all) return;
    for (uint64_t pass = firstPass; pass <= lastPass; ++pass) {
        const uint64_t base = loop.baseOf(pass);
        const double from =
            m_clock->beatAtSampleFrame(currentFrame > base ? currentFrame - base : 0, sampleRate) - kMarginBeats;
        const double to = m_clock->beatAtSampleFrame(windowEnd > base ? windowEnd - base : 0, sampleRate) + kMarginBeats;
        for (size_t i = 0; i < m_activeInstances.size(); ++i) {
            const auto& inst = m_activeInstances[i];
            if (m_instanceNear[i] || inst.startBeat + inst.sourceEndBeat < from) continue;
            // A trimmed clip can start inside a note, which is placed at its own start: count from that repeat's top.
            double start = inst.startBeat;
            if (inst.repeatPattern && inst.sourceStartBeat > 0.0 && start <= to) {
                const auto* pattern = m_patternManager->getPattern(inst.patternId);
                if (pattern && pattern->lengthBeats > 0.0)
                    start += std::floor(inst.sourceStartBeat / pattern->lengthBeats) * pattern->lengthBeats;
            }
            if (start <= to) m_instanceNear[i] = 1;
        }
    }
    for (const auto& gated : m_gatedNotes)
        if (auto* inst = findInstanceLocked(gated.instanceId))
            m_instanceNear[static_cast<size_t>(inst - m_activeInstances.data())] = 1;
}

void PatternPlaybackEngine::removePatternInstance(uint32_t instanceId) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_activeInstances.erase(
        std::remove_if(m_activeInstances.begin(), m_activeInstances.end(),
                       [instanceId](const PatternInstance& inst) { return inst.instanceId == instanceId; }),
        m_activeInstances.end());
    m_instanceCount.store(m_activeInstances.size(), std::memory_order_release);
}

uint16_t PatternPlaybackEngine::getChannelForUnit(UnitID unitId) const {
    auto* unit = m_unitManager->getUnit(unitId);
    if (!unit || unit->targetMixerRoute < 0) {
        return 0; // Fallback to channel 0
    }
    return static_cast<uint16_t>(std::max(0, std::min(unit->targetMixerRoute, 15)));
}

void PatternPlaybackEngine::refillWindow(uint64_t currentFrame, int sampleRate, int lookaheadSamples,
                                         uint64_t loopLengthSamples) {
    ScheduleLoop loop;
    loop.length = loopLengthSamples;
    refillWindow(refillTicket(), currentFrame, sampleRate, lookaheadSamples, loop);
}

void PatternPlaybackEngine::refillWindow(uint16_t ticket, uint64_t currentFrame, int sampleRate,
                                         int lookaheadSamples, const ScheduleLoop& loop) {
    // RT safety: this method must NOT be called from the audio callback.
    // It acquires a mutex, allocates from scratch buffer, and calls pattern lookup.
    // See performNonRealtimeMaintenance() for the correct call site.
    if (reportRealtimeMisuse("PatternPlaybackEngine::refillWindow")) {
        return;
    }

    uint64_t windowEnd = currentFrame + lookaheadSamples;

    std::lock_guard<std::mutex> lock(m_mutex);

    // A rewind requested since the last refill (from the audio thread or the UI) bumped the
    // queue epoch; everything queued under the old one is already dead to processAudio().
    // The ticket predates the caller's playhead read, so a rewind after that read leaves
    // this refill stamping an epoch that is already stale: its events drop unplayed and
    // the next refill replans from the new position.
    bool retimed = false;
    if (ticket != m_scheduledEpoch) {
        for (auto& inst : m_activeInstances) {
            inst.scheduledThroughFrame = 0;
        }
        m_lastRefillFrame = 0;
        // Only a retime leaves voices sounding: keep the ones that had really started, and match them to their notes
        // below. After a cut (play, stop, seek) nothing sounds, so nothing is kept.
        const bool cut = static_cast<int16_t>(m_cutEpoch.load(std::memory_order_acquire) - m_scheduledEpoch) > 0;
        const uint64_t played = m_playedThroughInPlan.load(std::memory_order_acquire);
        m_gatedNotes.erase(std::remove_if(m_gatedNotes.begin(), m_gatedNotes.end(),
                                          [&](const GatedNote& g) { return cut || g.onFrame >= played || g.offFrame <= played; }),
                           m_gatedNotes.end());
        for (auto& g : m_gatedNotes) g.carried = true;
        retimed = !m_gatedNotes.empty();
        const auto overdue = cut ? std::vector<ScheduledEvent>{} : takeOverdueNoteOffsLocked(played + 1);
        m_scheduledEpoch = ticket;
        releaseOverdueLocked(overdue, currentFrame);
    }

    if (currentFrame < m_lastRefillFrame) {
        for (auto& inst : m_activeInstances) {
            inst.scheduledThroughFrame = 0;
        }
        // The frame domain jumped backwards (bounce restart, stop→locate):
        // events already queued for the old, higher frames — including the
        // next loop iteration pre-scheduled before a wrap — would sit at the
        // queue head and block everything queued below them. Discard them; the
        // window below re-queues whatever is actually due.
        invalidateQueuedEventsLocked();
    }
    m_lastRefillFrame = currentFrame;

    // Gate records whose note-off already fired are dead weight.
    m_gatedNotes.erase(std::remove_if(m_gatedNotes.begin(), m_gatedNotes.end(),
                                      [currentFrame](const GatedNote& g) { return !g.carried && g.offFrame < currentFrame; }),
                       m_gatedNotes.end());

    // Content edit while playing: pull each instance's frontier back to the
    // playhead so this pass re-queues from live pattern data. Deletions drop
    // out of the queue immediately and additions ahead of the playhead enter
    // at their exact frame. The frontier stays > 0, so the entry catch-up in
    // the loop below stays dormant — a full rewind here re-fired every
    // currently-sounding note (flam on each grid edit) and made fresh
    // placements sound before the playhead reached them (#823).
    // Edits announce themselves through patternContentEdited() from the Arsenal grid, but the
    // Piano Roll, Muse note verbs, undo and a dozen direct note writes do not. With the longer
    // lookahead (performNonRealtimeMaintenance) an unannounced edit would wait up to a quarter
    // second to be heard, so every active pattern is fingerprinted on each pass and any change is
    // treated exactly like an announced edit. First sight of an instance only records its print.
    bool patternContentEdited = m_contentEditRequested.exchange(false, std::memory_order_acq_rel);
    bool contentEdited = patternContentEdited;
    // The global transpose (FD-76) moves the note numbers of every key-following unit, so a change to it, or to
    // who follows while it is not zero, is handled as a content edit: notes queued ahead are re-queued at their
    // new pitch, and a note sounding at its old pitch no longer matches its gate and is released below.
    std::shared_ptr<const PlaybackHarmony> harmony = m_unitManager ? m_unitManager->playbackHarmony() : nullptr;
    if (!harmony) harmony = std::make_shared<const PlaybackHarmony>();
    if (m_refillHarmony && (harmony->transposeSemitones != m_refillHarmony->transposeSemitones ||
                            (harmony->transposeSemitones != 0 &&
                             harmony->followingUnits != m_refillHarmony->followingUnits))) {
        contentEdited = true;
    }
    m_refillHarmony = std::move(harmony);
    markNearInstancesLocked(currentFrame, windowEnd, sampleRate, loop);
    for (size_t i = 0; i < m_activeInstances.size(); ++i) {
        auto& inst = m_activeInstances[i];
        if (!m_instanceNear[i]) {
            inst.contentFingerprint = 0; // nothing of it is queued: it is read afresh when the playhead gets there
            continue;
        }
        const PatternSource* pattern = m_patternManager ? m_patternManager->getPattern(inst.patternId) : nullptr;
        const uint64_t print = pattern ? contentFingerprint(*pattern) : 0;
        if (inst.contentFingerprint != 0 && print != inst.contentFingerprint) {
            contentEdited = true;
            patternContentEdited = true;
        }
        inst.contentFingerprint = print;
    }
    // Everything is being planned afresh from live data, edits included, and gates are on the old axis: the edit
    // reconciliation below has nothing to add and could only misread them.
    if (retimed) contentEdited = patternContentEdited = false;
    struct MatchedOccurrence {
        uint32_t instanceId;
        uint64_t unitId;
        uint8_t noteNumber;
        uint32_t occurrenceId;
    };
    std::vector<MatchedOccurrence> editMatchedOccurrences;
    if (contentEdited) {
        // A note deleted while still inside its gate leaves a hung voice: its
        // ON already fired but its queued OFF dies with the drain below, and
        // the note is gone from the pattern so the refill loop cannot re-emit
        // it. Dispatch immediate OFFs for tracked gates whose note no longer
        // exists; survivors are untouched — their OFFs are re-queued normally
        // by the loop below.
        std::vector<ScheduledEvent> deletedOffs;
        const uint64_t playheadPass = loop.passOf(currentFrame);
        const uint64_t loopBase = loop.baseOf(playheadPass);
        const auto overdue = takeOverdueNoteOffsLocked(currentFrame);
        invalidateQueuedEventsLocked();
        releaseOverdueLocked(overdue, currentFrame);
        // This post-invalidation snapshot marks both the scheduling frontier and which queued
        // ONs have actually reached the audio thread before this edit.
        const uint64_t dispatched = m_dispatchedThroughFrame.load(std::memory_order_acquire);
        const uint64_t dispatchedBeforeMatching = dispatched;
        for (auto& inst : m_activeInstances) {
            inst.replannedBelowFrame = std::min(inst.scheduledThroughFrame, dispatched);
            inst.scheduledThroughFrame = std::min(inst.scheduledThroughFrame, currentFrame);
        }
        // Gate records released here, or already past, are dropped after the pass. A surviving
        // record takes its note's CURRENT off frame: an edit that lengthened a sounding note left
        // the old one, the record was purged once that passed while the note still sounded, and a
        // later edit deleting the note then had nothing to release it with (review, #956).
        std::vector<size_t> consumedGates;
        // Each gate follows ITS note: first the note whose id is unchanged (an unedited note,
        // even among overlapping same-pitch notes); only for gates left over, a same-pitch note
        // still spanning the playhead that no other gate claimed (the note was moved or resized
        // while sounding; the gate adopts its new id and keeps its voice's). Exact matches run
        // for every gate before any fallback, so a fallback can't take another gate's note.
        struct GateMatch {
            bool found = false;
            uint64_t offFrame = 0;
            uint32_t currentId = 0;
        };
        std::vector<GateMatch> matches(m_gatedNotes.size());
        std::vector<uint32_t> claimedIds;
        const auto forEachOccurrence = [&](const GatedNote& gated, auto&& visit, bool includeFuture = false) {
            PatternInstance* instPtr = findInstanceLocked(gated.instanceId);
            // A removed slot (a clip deleted, muted or moved out of the timeline while its
            // note sounds) can re-emit nothing, so its held note is released below or it hangs.
            auto* pattern = instPtr ? m_patternManager->getPattern(instPtr->patternId) : nullptr;
            if (!instPtr || !pattern || !pattern->isMidi()) return;
            const auto& patternNotes = std::get<MidiPayload>(pattern->payload).notes;
            const bool expressive = needsExpression(patternNotes, *pattern);
            // The repeats that can be sounding at the playhead (V82-T3); just repeat 0 when the clip doesn't repeat.
            const double repeatLength = instPtr->repeatPattern ? pattern->lengthBeats : 0.0;
            const double playheadBeat =
                m_clock->beatAtSampleFrame(currentFrame > loopBase ? currentFrame - loopBase : 0, sampleRate);
            const double occurrenceWindowEndBeat =
                includeFuture
                    ? m_clock->beatAtSampleFrame(windowEnd > loopBase ? windowEnd - loopBase : 0, sampleRate)
                    : playheadBeat;
            const PatternRepeat::Range repeatsHere = PatternRepeat::inWindow(
                repeatLength, instPtr->sourceStartBeat, instPtr->sourceEndBeat, instPtr->startBeat, playheadBeat,
                occurrenceWindowEndBeat, instPtr->repeatPattern ? repeatReachBeats(patternNotes, repeatLength) : 0.0);
            for (int64_t repeat = repeatsHere.first; repeat <= repeatsHere.last; ++repeat) {
            const double repeatStartBeat = instPtr->startBeat + static_cast<double>(repeat) * repeatLength;
            const std::vector<MidiNote> expandedNotes =
                expressive ? expandForPlayback(patternNotes, *pattern, pattern->id.value, instPtr->instanceId,
                                               PatternRepeat::passSeed(
                                                   playheadPass, repeat))
                           : std::vector<MidiNote>{};
            for (const auto& note : (expressive ? expandedNotes : patternNotes)) {
                if (note.unitId != gated.unitId || (repeatLength > 0.0 && note.startBeat >= repeatLength))
                    continue;
                const UnitInfo* unit = m_unitManager->getUnit(note.unitId);
                const bool isPitchedSampler = unit && unit->type == UnitType::PitchedSampler;
                int resolved = std::clamp(note.pitch, 0, 127);
                if (isPitchedSampler) {
                    const auto sampler =
                        unit ? std::dynamic_pointer_cast<Plugins::SamplerPlugin>(unit->plugin) : nullptr;
                    resolved = resolvePitchedSamplerMidiNote(note, sampler ? sampler->getRootMidiNote() : 60);
                }
                resolved = transposedMidiNote(resolved, m_refillHarmony->transposeFor(note.unitId));
                if (resolved != static_cast<int>(gated.noteNumber))
                    continue;
                const double onBeat = repeatStartBeat + note.startBeat;
                uint64_t onFrame = loopBase + m_clock->sampleFrameAtBeat(onBeat, sampleRate);
                // The note must still SPAN the playhead at its current placement. Started
                // before the playhead is not enough: a clip moved (or a note shortened) so the
                // note has already ended there gets no re-queued off, so the old voice would hang.
                const NoteOffTiming offTiming =
                    calculateNoteOffTiming(std::get<MidiPayload>(pattern->payload), note, repeatStartBeat,
                                           instPtr->startBeat + instPtr->sourceEndBeat, isPitchedSampler);
                uint64_t offFrame = loopBase + m_clock->sampleFrameAtBeat(offTiming.offBeat, sampleRate);
                uint64_t gateThroughFrame = offFrame;
                if (offTiming.suppressNoteOff) {
                    if (const auto* nextStep = findNextActiveStepForUnit(
                            std::get<MidiPayload>(pattern->payload), note)) {
                        gateThroughFrame = loopBase + m_clock->sampleFrameAtBeat(
                                                          repeatStartBeat + nextStep->startBeat, sampleRate);
                    }
                }
                if (!loop.placeInPass(playheadPass, onFrame, offFrame))
                    continue;
                const bool spansPlayhead = onFrame < currentFrame && gateThroughFrame > currentFrame;
                const bool isFuture = includeFuture && onFrame >= currentFrame;
                if (spansPlayhead || isFuture) {
                    const uint32_t id =
                        noteOccurrenceId(gated.instanceId, onFrame, offFrame, static_cast<uint8_t>(resolved));
                    if (visit(id, gateThroughFrame, isFuture)) return;
                }
            }
            } // repeat
        };
        const auto claimed = [&](uint32_t id) {
            return std::find(claimedIds.begin(), claimedIds.end(), id) != claimedIds.end();
        };
        std::vector<bool> queuedFutureGates(m_gatedNotes.size(), false);
        std::vector<bool> unstartedGates(m_gatedNotes.size(), false);
        for (size_t i = 0; i < m_gatedNotes.size(); ++i) { // exact: the unedited note
            const auto& gated = m_gatedNotes[i];
            if (gated.offFrame <= currentFrame) continue;
            if (gated.onFrame >= dispatchedBeforeMatching) {
                unstartedGates[i] = true;
                continue;
            }
            forEachOccurrence(gated, [&](uint32_t id, uint64_t offFrame, bool) {
                if (id != gated.currentId || claimed(id)) return false;
                matches[i] = {true, offFrame, id};
                claimedIds.push_back(id);
                return true;
            });
        }
        // Gate records are created when note-ons are queued, so an edit can leave
        // unplayed future occurrences here too. Drop those stale records and let
        // the refill below enqueue them again; otherwise fallback could mistake
        // a future same-pitch note for the sounding note that was just moved.
        for (size_t i = 0; i < m_gatedNotes.size(); ++i) {
            const auto& gated = m_gatedNotes[i];
            if (gated.offFrame <= currentFrame || matches[i].found) continue;
            forEachOccurrence(gated, [&](uint32_t id, uint64_t, bool isFuture) {
                if (!isFuture || id != gated.currentId) return false;
                queuedFutureGates[i] = true;
                return true;
            }, true);
        }
        for (size_t i = 0; i < m_gatedNotes.size(); ++i) { // fallback: the note was edited
            const auto& gated = m_gatedNotes[i];
            if (gated.offFrame <= currentFrame || matches[i].found || queuedFutureGates[i] || unstartedGates[i])
                continue;
            forEachOccurrence(gated, [&](uint32_t id, uint64_t offFrame, bool) {
                if (claimed(id)) return false;
                matches[i] = {true, offFrame, id};
                claimedIds.push_back(id);
                return true;
            });
        }
        for (size_t i = 0; i < matches.size(); ++i) {
            if (!matches[i].found) continue;
            const auto& gated = m_gatedNotes[i];
            editMatchedOccurrences.push_back(
                {gated.instanceId, gated.unitId, gated.noteNumber, matches[i].currentId});
        }
        for (size_t gateIndex = 0; gateIndex < m_gatedNotes.size(); ++gateIndex) {
            auto& gated = m_gatedNotes[gateIndex];
            if (queuedFutureGates[gateIndex] || unstartedGates[gateIndex]) {
                consumedGates.push_back(gateIndex);
                continue;
            }
            if (gated.offFrame <= currentFrame) {
                consumedGates.push_back(gateIndex);
                continue;
            }
            if (matches[gateIndex].found) {
                gated.offFrame = matches[gateIndex].offFrame;
                gated.currentId = matches[gateIndex].currentId;
                continue;
            }
            ScheduledEvent off{};
            off.sampleFrame = currentFrame;
            off.instanceId = gated.instanceId;
            off.unitId = gated.unitId;
            off.channelIdx = gated.channelIdx;
            off.statusByte = 0x80;
            off.data1 = gated.noteNumber;
            off.data2 = 0;
            off.priority = ScheduledEvent::kOverdue; // its gate goes below, so this is its only one
            off.noteId = gated.noteId;
            deletedOffs.push_back(off);
            consumedGates.push_back(gateIndex);
        }
        // Drop consumed gate records in the same pass (indices ascend; erase from the back).
        for (auto it = consumedGates.rbegin(); it != consumedGates.rend(); ++it) {
            m_gatedNotes.erase(m_gatedNotes.begin() + static_cast<std::ptrdiff_t>(*it));
        }
        for (const auto& ev : deletedOffs) {
            pushScheduledLocked(ev);
        }
    }

    m_scratchEvents.clear();

    bool anyLate = false;
    uint64_t maxLate = 0;
    uint64_t missed = 0;
    for (size_t instanceIndex = 0; instanceIndex < m_activeInstances.size(); ++instanceIndex) {
        auto& inst = m_activeInstances[instanceIndex];
        // Far from the playhead: planned through the window, with nothing in it. After a late refill it is read all
        // the same, to count the hits that were missed.
        if (!m_instanceNear[instanceIndex] &&
            (inst.scheduledThroughFrame == 0 || currentFrame <= inst.scheduledThroughFrame)) {
            inst.scheduledThroughFrame = std::max(inst.scheduledThroughFrame, windowEnd);
            inst.replannedBelowFrame = 0;
            continue;
        }

        // Get pattern events
        auto* pattern = m_patternManager->getPattern(inst.patternId);
        if (!pattern) {
            continue;
        }
        if (!pattern->isMidi()) {
            continue;
        }

        auto& midi = std::get<MidiPayload>(pattern->payload);

        const uint64_t previousScheduledThroughFrame = inst.scheduledThroughFrame;
        const uint64_t scheduleFromFrame = std::max(currentFrame, previousScheduledThroughFrame);
        // The playhead passed the last queued frame: this refill came later than the lookahead
        // (a main-loop stall). Hits in [frontier, playhead) are gone; count them below.
        const bool lateRefill = previousScheduledThroughFrame > 0 && currentFrame > previousScheduledThroughFrame;
        if (lateRefill) {
            anyLate = true;
            maxLate = std::max(maxLate, currentFrame - previousScheduledThroughFrame);
        }
        if (scheduleFromFrame >= windowEnd) {
            continue;
        }

        // Looped pattern mode works in a monotonic frame domain: iterate every
        // loop pass that intersects the window so the next iteration's events
        // (downbeat included) are queued BEFORE the wrap, sample-accurately.
        uint64_t iterBegin = 0;
        uint64_t iterEnd = 0;
        if (loop.active()) {
            iterBegin = loop.passOf(scheduleFromFrame);
            iterEnd = loop.passOf(windowEnd - 1);
        }

        // A clip longer than its pattern plays it again every pattern length (V82-T3). Only the repeats that
        // can sound in this window are walked; repeat r sits r * length later, in source and on the timeline.
        // Without repeats the range is the single repeat 0 and nothing below moves.
        const double repeatLength = inst.repeatPattern ? pattern->lengthBeats : 0.0;
        const double repeatReach = inst.repeatPattern ? repeatReachBeats(midi.notes, repeatLength) : 0.0;
        for (uint64_t loopIter = iterBegin; loopIter <= iterEnd; ++loopIter) {
        const uint64_t loopBase = loop.baseOf(loopIter);
        uint64_t minimumResumeTailFrames = 0;
        if (patternContentEdited) {
            const uint64_t localPlayheadFrame = currentFrame > loopBase ? currentFrame - loopBase : 0;
            const double playheadBeat = m_clock->beatAtSampleFrame(localPlayheadFrame, sampleRate);
            const uint64_t playheadBeatFrame =
                loopBase + m_clock->sampleFrameAtBeat(playheadBeat, sampleRate);
            const uint64_t thresholdFrame =
                loopBase + m_clock->sampleFrameAtBeat(playheadBeat + (1.0 / 16.0), sampleRate);
            minimumResumeTailFrames =
                std::max<uint64_t>(1, thresholdFrame > playheadBeatFrame ? thresholdFrame - playheadBeatFrame : 0);
        }
        const PatternRepeat::Range repeatsHere = PatternRepeat::inWindow(
            repeatLength, inst.sourceStartBeat, inst.sourceEndBeat, inst.startBeat,
            m_clock->beatAtSampleFrame(scheduleFromFrame > loopBase ? scheduleFromFrame - loopBase : 0, sampleRate),
            m_clock->beatAtSampleFrame(windowEnd - loopBase, sampleRate), repeatReach);
        for (int64_t repeat = repeatsHere.first; repeat <= repeatsHere.last; ++repeat) {
        const double repeatOffset = static_cast<double>(repeat) * repeatLength;
        const double repeatStartBeat = inst.startBeat + repeatOffset;
        std::vector<MidiNote> expandedNotes;
        const bool expressive = needsExpression(midi.notes, *pattern);
        if (expressive) expandedNotes = expandForPlayback(midi.notes, *pattern, pattern->id.value, inst.instanceId, PatternRepeat::passSeed(loopIter, repeat));
        for (const auto& note : (expressive ? expandedNotes : midi.notes)) {
            if (repeatLength > 0.0 && note.startBeat >= repeatLength) {
                continue; // past the pattern's end: a repeating clip wraps there, so the note never plays
            }
            const double noteStartInSource = repeatOffset + note.startBeat;
            const double noteEndInSource = noteStartInSource + note.durationBeats;
            if (noteEndInSource <= inst.sourceStartBeat || noteStartInSource >= inst.sourceEndBeat) {
                continue;
            }

            const UnitInfo* unit = m_unitManager->getUnit(note.unitId);
            const bool isPitchedSampler = unit && unit->type == UnitType::PitchedSampler;
            const auto sampler = unit ? std::dynamic_pointer_cast<Plugins::SamplerPlugin>(unit->plugin) : nullptr;
            const int writtenMidiNote = isPitchedSampler
                                            ? resolvePitchedSamplerMidiNote(note,
                                                                            sampler ? sampler->getRootMidiNote() : 60)
                                            : std::clamp(note.pitch, 0, 127);
            // Played where the global transpose puts it; a unit that does not follow the key plays as written.
            const int resolvedMidiNote =
                transposedMidiNote(writtenMidiNote, m_refillHarmony->transposeFor(note.unitId));
            double noteBeat = repeatStartBeat + note.startBeat;
            uint64_t noteFrame = loopBase + m_clock->sampleFrameAtBeat(noteBeat, sampleRate);
            // A one-shot sample may continue to its natural endpoint when no
            // note gate is present, but a Piano Roll note still owns an ADSR
            // gate. Always emit its note-off so the sampler can enter release
            // when the note ends. Pitched-sampler slides are the one explicit
            // exception because they intentionally hold the voice across the
            // next step.
            const NoteOffTiming offTiming =
                calculateNoteOffTiming(midi, note, repeatStartBeat, inst.startBeat + inst.sourceEndBeat, isPitchedSampler);
            const double offBeat = offTiming.offBeat;
            const bool suppressNoteOff = offTiming.suppressNoteOff;

            uint64_t offFrame = loopBase + m_clock->sampleFrameAtBeat(offBeat, sampleRate);
            uint64_t gateThroughFrame = offFrame;
            if (suppressNoteOff) {
                if (const auto* nextStep = findNextActiveStepForUnit(midi, note)) {
                    gateThroughFrame = loopBase + m_clock->sampleFrameAtBeat(
                                                          repeatStartBeat + nextStep->startBeat, sampleRate);
                }
            }
            if (!loop.placeInPass(loopIter, noteFrame, offFrame)) {
                continue; // a timeline loop pass this note does not sound in
            }
            const uint32_t noteId =
                noteOccurrenceId(inst.instanceId, noteFrame, offFrame, static_cast<uint8_t>(resolvedMidiNote));
            const bool alreadySoundingMatchedOccurrence =
                patternContentEdited &&
                std::any_of(editMatchedOccurrences.begin(), editMatchedOccurrences.end(),
                            [&](const MatchedOccurrence& match) {
                                return match.instanceId == inst.instanceId && match.unitId == note.unitId &&
                                       match.noteNumber == static_cast<uint8_t>(resolvedMidiNote) &&
                                       match.occurrenceId == noteId;
                            });
            const bool editedNoteSpansPlayhead = patternContentEdited && noteFrame < currentFrame &&
                                                 gateThroughFrame > currentFrame;
            const bool editedNoteHasEnoughTail = gateThroughFrame > currentFrame &&
                                                 gateThroughFrame - currentFrame >= minimumResumeTailFrames;
            const bool resumeAfterContentEdit = editedNoteSpansPlayhead && editedNoteHasEnoughTail &&
                                                !alreadySoundingMatchedOccurrence;

            uint16_t channelIdx = getChannelForUnit(note.unitId);

            // Still sounding from before a retime: the voice carries on, and only its end moves.
            constexpr uint64_t kRetimeRounding = 64; // a rescaled playhead can land just before a note already played
            GatedNote* carried = nullptr;
            if (retimed && noteFrame < currentFrame + kRetimeRounding && gateThroughFrame > currentFrame) {
                for (auto& g : m_gatedNotes) {
                    if (g.carried && g.instanceId == inst.instanceId && g.unitId == note.unitId &&
                        g.noteNumber == static_cast<uint8_t>(resolvedMidiNote) && std::abs(g.onBeat - noteBeat) < 1e-6) {
                        carried = &g;
                        break;
                    }
                }
            }
            if (carried) {
                carried->carried = false;
                carried->onFrame = noteFrame;
                carried->offFrame = gateThroughFrame;
                carried->currentId = noteId;
            }

            // Off-centre notes ship their pan as a polyphonic-aftertouch event
            // (0xA0, note, pan) at the same frame with priority 1, so it lands
            // after note-offs but before every note-on of that frame. Keyed by
            // note number, simultaneous chord notes each latch their own pan.
            // Centred notes emit nothing — the sampler defaults to centre.
            // Encoded 1..127 (64 = centre); 0 is the sampler's "no pan" slot.
            const bool hasPan = std::abs(note.pan) > 0.004f;
            const uint8_t panByte =
                static_cast<uint8_t>(std::clamp<long>(64 + std::lround(note.pan * 64.0f), 1, 127));

            if (carried) {
                // nothing to strike; its note-off is queued below
            } else if (noteFrame >= scheduleFromFrame && noteFrame < windowEnd) {
                // Re-queued by a content edit for a frame the old queue already held: played late it
                // would sound twice (see ScheduledEvent::kReplanned), so processAudio may drop it.
                const uint8_t replanned = noteFrame < inst.replannedBelowFrame ? ScheduledEvent::kReplanned : 0;
                if (hasPan) {
                    ScheduledEvent panEvent{};
                    panEvent.sampleFrame = noteFrame;
                    panEvent.instanceId = inst.instanceId;
                    panEvent.unitId = note.unitId;
                    panEvent.channelIdx = channelIdx;
                    panEvent.statusByte = 0xA0;
                    panEvent.data1 = static_cast<uint8_t>(resolvedMidiNote);
                    panEvent.data2 = panByte;
                    panEvent.priority = static_cast<uint8_t>(1 | replanned);
                    m_scratchEvents.push_back(panEvent);
                }
                ScheduledEvent onEvent{};
                onEvent.sampleFrame = noteFrame;
                onEvent.instanceId = inst.instanceId;
                onEvent.unitId = note.unitId;
                onEvent.channelIdx = channelIdx;
                onEvent.statusByte = 0x90;
                onEvent.data1 = static_cast<uint8_t>(resolvedMidiNote);
                onEvent.data2 = toMidiVelocity(note.velocity);
                onEvent.priority = static_cast<uint8_t>(2 | replanned);
                onEvent.noteId = noteId;
                m_scratchEvents.push_back(onEvent);
                m_gatedNotes.push_back({inst.instanceId, note.unitId,
                                        static_cast<uint8_t>(resolvedMidiNote), channelIdx, noteFrame, gateThroughFrame,
                                        noteId, noteId, noteBeat});
            } else if (lateRefill && noteFrame >= previousScheduledThroughFrame && noteFrame < scheduleFromFrame &&
                       offFrame <= scheduleFromFrame) {
                ++missed; // fell in the gap and already over (the branch below restarts the rest): never sounded
            } else if ((noteFrame < scheduleFromFrame && offFrame > scheduleFromFrame &&
                        noteFrame >= previousScheduledThroughFrame) ||
                       resumeAfterContentEdit) {
                // Playback entered while this note was already active; start it immediately at the buffer edge once.
                if (hasPan) {
                    ScheduledEvent panEvent{};
                    panEvent.sampleFrame = scheduleFromFrame;
                    panEvent.instanceId = inst.instanceId;
                    panEvent.unitId = note.unitId;
                    panEvent.channelIdx = channelIdx;
                    panEvent.statusByte = 0xA0;
                    panEvent.data1 = static_cast<uint8_t>(resolvedMidiNote);
                    panEvent.data2 = panByte;
                    panEvent.priority = 1;
                    m_scratchEvents.push_back(panEvent);
                }
                ScheduledEvent resumeOnEvent{};
                resumeOnEvent.sampleFrame = scheduleFromFrame;
                resumeOnEvent.instanceId = inst.instanceId;
                resumeOnEvent.unitId = note.unitId;
                resumeOnEvent.channelIdx = channelIdx;
                resumeOnEvent.statusByte = 0x90;
                resumeOnEvent.data1 = static_cast<uint8_t>(resolvedMidiNote);
                resumeOnEvent.data2 = toMidiVelocity(note.velocity);
                resumeOnEvent.priority = 2;
                resumeOnEvent.noteId = noteId;
                m_scratchEvents.push_back(resumeOnEvent);
                m_gatedNotes.push_back({inst.instanceId, note.unitId,
                                        static_cast<uint8_t>(resolvedMidiNote), channelIdx, scheduleFromFrame,
                                        gateThroughFrame, noteId, noteId, noteBeat});
            }

            if (!suppressNoteOff && offFrame >= scheduleFromFrame && offFrame < windowEnd) {
                ScheduledEvent offEvent{};
                offEvent.sampleFrame = offFrame;
                offEvent.instanceId = inst.instanceId;
                offEvent.unitId = note.unitId;
                offEvent.channelIdx = channelIdx;
                offEvent.statusByte = 0x80;
                offEvent.data1 = static_cast<uint8_t>(resolvedMidiNote);
                offEvent.data2 = 0;
                offEvent.priority = 0;
                // An edited sounding note: its gate keeps the id its voice was started with.
                offEvent.noteId = noteId;
                for (const auto& gated : m_gatedNotes) {
                    if (gated.currentId == noteId && gated.instanceId == inst.instanceId &&
                        gated.unitId == note.unitId && gated.noteNumber == static_cast<uint8_t>(resolvedMidiNote)) {
                        offEvent.noteId = gated.noteId;
                        break;
                    }
                }
                m_scratchEvents.push_back(offEvent);
            }
        }
        } // repeat
        } // loopIter

        inst.scheduledThroughFrame = windowEnd;
        inst.replannedBelowFrame = 0;
    }
    // A voice whose note is not there any more (shortened, moved, deleted) ends now, or it would ring for good.
    for (const auto& g : m_gatedNotes) {
        if (!g.carried) continue;
        ScheduledEvent off{};
        off.sampleFrame = currentFrame;
        off.instanceId = g.instanceId;
        off.unitId = g.unitId;
        off.channelIdx = g.channelIdx;
        off.statusByte = 0x80;
        off.data1 = g.noteNumber;
        off.noteId = g.noteId;
        off.priority = ScheduledEvent::kOverdue; // the only one it gets
        m_scratchEvents.push_back(off);
    }
    m_gatedNotes.erase(std::remove_if(m_gatedNotes.begin(), m_gatedNotes.end(), [](const GatedNote& g) { return g.carried; }),
                       m_gatedNotes.end());

    if (anyLate) {
        m_lateRefills.fetch_add(1, std::memory_order_relaxed);
        m_missedNoteOns.fetch_add(missed, std::memory_order_relaxed);
        uint64_t prev = m_maxLateFrames.load(std::memory_order_relaxed);
        while (maxLate > prev && !m_maxLateFrames.compare_exchange_weak(prev, maxLate, std::memory_order_relaxed)) {
        }
    }

    std::sort(m_scratchEvents.begin(), m_scratchEvents.end(), eventComesBefore);
    for (const auto& event : m_scratchEvents) {
        pushScheduledLocked(event);
    }
    flushBacklogLocked();
    // Published last: once this equals the live epoch, the queue holds this playhead's notes.
    m_plannedEpoch.store(m_scheduledEpoch, std::memory_order_release);
}

void PatternPlaybackEngine::pushScheduledLocked(ScheduledEvent event) {
    event.epoch = m_scheduledEpoch;
    m_backlog.push_back(event);
}

// Planning afresh drops what was planned before. A note-off still waiting in the backlog past its frame is the
// exception: its note has sounded and its gate is over, so nothing would plan that note-off again.
std::vector<ScheduledEvent> PatternPlaybackEngine::takeOverdueNoteOffsLocked(uint64_t beforeFrame) {
    std::vector<ScheduledEvent> overdue;
    for (const auto& event : m_backlog)
        if (event.epoch == m_scheduledEpoch && event.statusByte == 0x80 &&
            (event.sampleFrame < beforeFrame || (event.priority & ScheduledEvent::kOverdue)))
            overdue.push_back(event);
    m_backlog.clear();
    return overdue;
}

void PatternPlaybackEngine::releaseOverdueLocked(const std::vector<ScheduledEvent>& noteOffs, uint64_t frame) {
    for (auto event : noteOffs) {
        event.sampleFrame = frame;
        event.priority |= ScheduledEvent::kOverdue;
        pushScheduledLocked(event);
    }
}

// Hands the queue what it has room for, in order. The rest waits here for the next refill, which comes long before it
// is due: dropping it lost note-offs whose note-ons had gone out, and those notes rang on.
void PatternPlaybackEngine::flushBacklogLocked() {
    size_t done = 0;
    for (; done < m_backlog.size(); ++done) {
        auto& event = m_backlog[done];
        if (event.statusByte == 0x80 && event.sampleFrame < m_lastRefillFrame) event.priority |= ScheduledEvent::kOverdue;
        if (event.epoch == m_scheduledEpoch && !m_rtQueue.push(event)) break; // an older epoch: planned before a seek
    }
    m_backlog.erase(m_backlog.begin(), m_backlog.begin() + static_cast<std::ptrdiff_t>(done));
    if (!m_backlog.empty()) m_overflowCounter.fetch_add(1, std::memory_order_relaxed);
}

void PatternPlaybackEngine::processAudio(uint64_t currentFrame, int bufferSize, const UnitMidiRoute* routes,
                                         size_t routeCount) noexcept {
    if (!routes || routeCount == 0 || bufferSize <= 0) {
        return;
    }

    ScheduledEvent ev;
    uint16_t epoch = m_queueEpoch.load(std::memory_order_acquire);

    while (m_rtQueue.peek(ev)) {
        const bool overdue = ev.priority & ScheduledEvent::kOverdue;
        // Queued before the last rewind: drop it unplayed. A mismatch re-reads the epoch
        // once, because an event published after a bump on another thread can be newer
        // than the value loaded above.
        if (ev.epoch != epoch) {
            epoch = m_queueEpoch.load(std::memory_order_acquire);
            const bool cut = static_cast<int16_t>(m_cutEpoch.load(std::memory_order_acquire) - ev.epoch) > 0;
            if (ev.epoch != epoch && (cut || !overdue)) {
                m_rtQueue.pop();
                continue;
            }
        }

        // Check if event is in current buffer
        if (!overdue && ev.sampleFrame >= currentFrame + static_cast<uint64_t>(bufferSize)) {
            break; // Event is in the future
        }

        // A content-edit replan re-queued this note-on for a frame that has already played: the old
        // queue sounded it then. Playing it now, late at offset 0, would sound it twice.
        if ((ev.priority & ScheduledEvent::kReplanned) && ev.sampleFrame < currentFrame) {
            m_rtQueue.pop();
            continue;
        }

        // Calculate offset in buffer
        int offset = overdue ? 0 : static_cast<int>(ev.sampleFrame - currentFrame);
        offset = std::max(0, std::min(offset, bufferSize - 1));

        // Route to Unit
        if (ev.unitId != 0) {
            MidiBuffer* target = nullptr;
            for (size_t i = 0; i < routeCount; ++i) {
                if (routes[i].unitId == ev.unitId) {
                    target = routes[i].midiBuffer;
                    break;
                }
            }

            if (target) {
                uint8_t data[3] = {ev.statusByte, ev.data1, ev.data2};
                target->addEvent(static_cast<uint32_t>(offset), data, 3, ev.noteId);
                m_processedCounter.fetch_add(1, std::memory_order_relaxed);
            }
        }

        m_rtQueue.pop();
    }
    m_dispatchedThroughFrame.store(currentFrame + static_cast<uint64_t>(bufferSize), std::memory_order_release);
    if (epoch == m_plannedEpoch.load(std::memory_order_acquire))
        m_playedThroughInPlan.store(currentFrame + static_cast<uint64_t>(bufferSize), std::memory_order_release);
}

std::vector<PatternPlaybackEngine::InstanceSnapshot> PatternPlaybackEngine::snapshotInstances() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<InstanceSnapshot> out;
    out.reserve(m_activeInstances.size());
    for (const auto& inst : m_activeInstances) {
        out.push_back(
            {inst.patternId, inst.instanceId, inst.startBeat, inst.sourceStartBeat, inst.sourceEndBeat, inst.repeatPattern});
    }
    return out;
}

void PatternPlaybackEngine::scheduleSnapshot(const std::vector<InstanceSnapshot>& instances) {
    for (const auto& i : instances) {
        // Scheduled with a placeholder length, then given the snapshot's own end: the same
        // instance to the bit, which a start + (end - start) round trip need not give.
        schedulePatternInstance(i.patternId, i.startBeat, i.instanceId, i.sourceStartBeat, 1.0, i.repeatPattern);
        std::lock_guard<std::mutex> lock(m_mutex);
        if (auto* inst = findInstanceLocked(i.instanceId)) inst->sourceEndBeat = i.sourceEndBeat;
    }
}

void PatternPlaybackEngine::clearScheduledInstances() {
    // Control thread only — takes the scheduler mutex. processAudio() consumes m_rtQueue
    // and never reads m_activeInstances, so erasing here cannot race the audio thread.
    if (reportRealtimeMisuse("PatternPlaybackEngine::clearScheduledInstances")) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_activeInstances.clear();
        m_instanceCount.store(0, std::memory_order_release);
        m_lastRefillFrame = 0;
        // Discards every queued event; adopting the new epoch also retires any pending rewind.
        invalidateQueuedEventsLocked();
    }
    m_gatedNotes.clear();
}

PatternPlaybackEngine::SchedulingStats PatternPlaybackEngine::getSchedulingStats() const {
    SchedulingStats stats;
    stats.lateRefills = m_lateRefills.load(std::memory_order_relaxed);
    stats.missedNoteOns = m_missedNoteOns.load(std::memory_order_relaxed);
    stats.maxLateFrames = m_maxLateFrames.load(std::memory_order_relaxed);
    return stats;
}

uint64_t PatternPlaybackEngine::contentFingerprint(const PatternSource& pattern) {
    // FNV-1a over the fields that change what plays. Never returns 0 (0 = "not seen yet").
    uint64_t h = 1469598103934665603ull;
    const auto mix = [&h](const void* data, size_t size) {
        const auto* bytes = static_cast<const unsigned char*>(data);
        for (size_t i = 0; i < size; ++i) {
            h ^= bytes[i];
            h *= 1099511628211ull;
        }
    };
    mix(&pattern.lengthBeats, sizeof(pattern.lengthBeats));
    mix(&pattern.swing, sizeof(pattern.swing));
    for (const auto& [unitId, amount] : pattern.unitSwing) {
        mix(&unitId, sizeof(unitId));
        mix(&amount, sizeof(amount));
    }
    if (pattern.isMidi()) {
        for (const auto& n : std::get<MidiPayload>(pattern.payload).notes) {
            mix(&n.pitch, sizeof(n.pitch));
            mix(&n.startBeat, sizeof(n.startBeat));
            mix(&n.durationBeats, sizeof(n.durationBeats));
            mix(&n.velocity, sizeof(n.velocity));
            mix(&n.pan, sizeof(n.pan));
            mix(&n.unitId, sizeof(n.unitId));
            mix(&n.pitchOffset, sizeof(n.pitchOffset));
            mix(&n.gate, sizeof(n.gate));
            mix(&n.slide, sizeof(n.slide));
            mix(&n.chance, sizeof(n.chance));
            mix(&n.ratchet, sizeof(n.ratchet));
        }
    }
    return h == 0 ? 1 : h;
}

size_t PatternPlaybackEngine::getActiveInstanceCount() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_activeInstances.size();
}

void PatternPlaybackEngine::rewindScheduledInstances() {
    // Callable from any thread, the audio thread included. Bumping the epoch both
    // discards every queued event (processAudio drops older epochs unplayed) and asks
    // the next refillWindow() to rewind the scheduling frontiers. It used to reset the
    // queue's write index from here, which made the audio thread a second writer of an
    // index the scheduler owns: a reset racing a push resurrected events it meant to drop.
    // The cut is written before the bump that announces it, so a refill holding the new ticket always sees it.
    uint16_t epoch = m_queueEpoch.load(std::memory_order_acquire);
    do {
        m_cutEpoch.store(static_cast<uint16_t>(epoch + 1), std::memory_order_release);
    } while (!m_queueEpoch.compare_exchange_weak(epoch, static_cast<uint16_t>(epoch + 1), std::memory_order_acq_rel));
}

void PatternPlaybackEngine::retimeScheduledInstances() {
    m_queueEpoch.fetch_add(1, std::memory_order_acq_rel);
}

void PatternPlaybackEngine::patternContentEdited() {
    // Producer-side flag only — same safety contract as rewindScheduledInstances().
    // Deliberately NOT a rewind: refillWindow() handles it by pulling the
    // scheduling frontier back to the playhead with entry catch-up left dormant.
    m_contentEditRequested.store(true, std::memory_order_release);
}

} // namespace Audio
} // namespace Aestra
