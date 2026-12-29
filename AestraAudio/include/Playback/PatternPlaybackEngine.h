// © 2025 Aestra Studios — All Rights Reserved.
#pragma once

#include "../Models/PatternManager.h"
#include "../Models/PatternSource.h"
#include "../Plugin/PluginHost.h" // For MidiBuffer
#include "ScheduleLoop.h"
#include "TimelineClock.h"
#include "../Models/UnitManager.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace Aestra {
namespace Audio {

// Forward declaration
class MixerChannel;

/**
 * @brief Compact, cache-aligned scheduled MIDI event (32 bytes)
 */
struct ScheduledEvent {
    /** @brief Absolute sample frame at which the event should fire. */
    uint64_t sampleFrame; // 8 bytes
    /** @brief Destination unit identifier. */
    UnitID unitId;        // 8 bytes (Moved)
    /** @brief Which scheduled instance (slot) the event belongs to. */
    uint32_t instanceId;  // 4 bytes
    /** @brief Resolved MIDI channel index. */
    uint16_t channelIdx;  // 2 bytes
    /** @brief MIDI status byte. */
    uint8_t statusByte;   // 1 byte (MIDI status)
    /** @brief First MIDI data byte, usually note number. */
    uint8_t data1;        // 1 byte (note number)
    /** @brief Second MIDI data byte, usually velocity. */
    uint8_t data2;        // 1 byte (velocity)
    /** @brief Event priority inside a frame (low 6 bits) plus the kOverdue and kReplanned flags. */
    uint8_t priority;     // 1 byte (0=note-off, 1=per-note pan, 2=note-on)
    /** @brief Queue epoch the event was scheduled in; stale epochs are dropped unplayed. */
    uint16_t epoch;       // 2 bytes (fills the former padding before noteId)
    /** @brief Note identity shared by a note's on and off (0 = none). 4 bytes, aligned -> Total 32. */
    uint32_t noteId;

    /** Order bits of `priority`; compare these, never the raw byte. */
    static constexpr uint8_t kPriorityMask = 0x3F;
    /**
     * Set on a note-on (and its pan) re-queued by a content-edit replan for a frame the old queue
     * already covered. The replan plans from the playhead the audio thread published one or more
     * blocks ago, so such an event can arrive with a frame already played: the old queue sounded
     * it then. processAudio drops it when late instead of playing it again at the block start
     * (the doubled hi-hat / restruck 808 on an edit, duplicate or Piano Roll open while playing).
     */
    static constexpr uint8_t kReplanned = 0x80;
    /**
     * Set on a note-off whose time has passed: play it at once. It is the last one its note will get, so it outlives
     * the planning it came from, as long as the voices do (an edit or a tempo change, not a stop or a seek).
     */
    static constexpr uint8_t kOverdue = 0x40;
};
static_assert(sizeof(ScheduledEvent) == 32, "ScheduledEvent must be 32 bytes");

/**
 * @brief Lock-free SPSC (single-producer, single-consumer) ring buffer
 *
 * Simple bounded queue for RT-safe event transfer
 */
template <typename T, size_t Capacity> class LockFreeSPSCQueue {
public:
    /**
     * @brief Create an empty single-producer/single-consumer queue.
     */
    LockFreeSPSCQueue() : m_head(0), m_tail(0) {}

    /**
     * @brief Push an item into the queue.
     * @param item Item to enqueue.
     * @return False when the queue is full.
     */
    bool push(const T& item) {
        uint32_t head = m_head.load(std::memory_order_relaxed);
        uint32_t nextHead = (head + 1) % Capacity;

        if (nextHead == m_tail.load(std::memory_order_acquire)) {
            return false; // Queue full
        }

        m_buffer[head] = item;
        m_head.store(nextHead, std::memory_order_release);
        return true;
    }

    /**
     * @brief Read the next queued item without removing it.
     * @param item Output slot for the queued item.
     * @return False when the queue is empty.
     */
    bool peek(T& item) const {
        uint32_t tail = m_tail.load(std::memory_order_relaxed);
        if (tail == m_head.load(std::memory_order_acquire)) {
            return false; // Queue empty
        }
        item = m_buffer[tail];
        return true;
    }

    /**
     * @brief Remove the current front item.
     */
    void pop() {
        uint32_t tail = m_tail.load(std::memory_order_relaxed);
        m_tail.store((tail + 1) % Capacity, std::memory_order_release);
    }

    /**
     * @brief Get the current queue occupancy.
     * @return Number of queued items.
     */
    size_t size() const {
        uint32_t head = m_head.load(std::memory_order_acquire);
        uint32_t tail = m_tail.load(std::memory_order_acquire);
        return (head >= tail) ? (head - tail) : (Capacity - tail + head);
    }

private:
    std::array<T, Capacity> m_buffer;
    std::atomic<uint32_t> m_head;
    std::atomic<uint32_t> m_tail;
};

/// What a written note sounds like on its unit: the key it plays and the beat it is let go, by the scheduler's own rules
/// (a pitched sampler's root and gate, a slide into the next step). @p midi holds the notes around it; transpose not applied.
struct HeardNote {
    int pitch;
    double endBeat;
    bool slides; ///< it is held into the note that starts at endBeat: let go only once that one has begun
};
HeardNote heardNote(const MidiPayload& midi, const MidiNote& note, const UnitInfo* unit);
/// The same for @p note of @p played (the notes after swing): a slide lasts until swing lets the next one start. Which one
/// is next is read off @p written, as the scheduler does.
HeardNote heardNote(const MidiPayload& written, const MidiPayload& played, float swing, const MidiNote& note, const UnitInfo* unit);

/**
 * @brief Pattern playback engine with lookahead scheduling
 *
 * Scheduler thread: schedulePatternInstance() → refillWindow()
 * Audio thread: processAudio() (RT-safe)
 */
class PatternPlaybackEngine {
public:
    /**
     * @brief Create the pattern scheduler.
     * @param clock Timeline clock used for beat/frame conversion.
     * @param patternMgr Pattern manager containing the source note data.
     * @param unitMgr Unit manager used for routing and channel lookup.
     */
    PatternPlaybackEngine(TimelineClock* clock, PatternManager* patternMgr, UnitManager* unitMgr);

    /**
     * @brief Route descriptor for allocation-free MIDI fanout on the audio thread.
     */
    struct UnitMidiRoute {
        /** @brief Destination unit identifier. */
        UnitID unitId{0};
        /** @brief Destination MIDI buffer for that unit. */
        MidiBuffer* midiBuffer{nullptr};
        /** @brief False while the unit is muted or another is soloed: its plugin is not run, and reads no MIDI. */
        bool heard{true};

        UnitMidiRoute() = default;
        /**
         * @brief Create a route entry.
         * @param id Destination unit identifier.
         * @param buf Destination MIDI buffer.
         * @param audible Whether the unit's plugin runs this block.
         */
        UnitMidiRoute(UnitID id, MidiBuffer* buf, bool audible = true) : unitId(id), midiBuffer(buf), heard(audible) {}
    };

    /**
     * Schedule new pattern instance (non-RT thread)
     * @param pid Pattern identifier to schedule.
     * @param startBeat Beat at which the pattern starts.
     * @param instanceId Caller-supplied instance identifier.
     * @param repeatPattern A timeline clip longer than its pattern plays it again from the top every pattern
     *        length (V82-T3, PatternRepeat.h). Needs a finite @p durationBeats; off, the pattern plays once.
     */
    void schedulePatternInstance(PatternID pid, double startBeat, uint32_t instanceId,
                                 double sourceStartBeat = 0.0, double durationBeats = -1.0,
                                 bool repeatPattern = false);

    /**
     * @brief Re-place a slot while playing without disturbing what already sounds (non-RT thread).
     *
     * Like schedulePatternInstance(), but an existing slot keeps its scheduling frontier.
     * schedulePatternInstance() resets it to 0, which wakes the refill's entry catch-up and
     * re-fires every note already sounding. Pair with patternContentEdited(): the next refill
     * re-queues this slot from the playhead at its new placement. Held notes that still span
     * the playhead there carry on, and ones that no longer do are released at once.
     * A slot that did not exist is scheduled fresh, exactly as by schedulePatternInstance().
     */
    void updatePatternInstance(PatternID pid, double startBeat, uint32_t instanceId, double sourceStartBeat = 0.0,
                               double durationBeats = -1.0, bool repeatPattern = false);

    /**
     * @brief Remove a slot while playing (non-RT thread). Pair with patternContentEdited().
     *
     * Events already queued for it still play out, note-offs included, or a note sounding at removal
     * would hang. The next content-edit refill drops them and releases the slot's held notes.
     */
    void removePatternInstance(uint32_t instanceId);

    /**
     * Refill lookahead window with events (non-RT thread)
     * Called periodically by scheduler
     *
     * The live caller (AudioEngine::performNonRealtimeMaintenance) runs on the main loop and asks
     * for a quarter second. Any UI stall longer than the lookahead lets the playhead pass the last
     * queued hit, and the hits in between are skipped with no xrun (getSchedulingStats counts
     * them). 4096 samples (~85 ms) was overtaken by ordinary slow frames, and the playhead the
     * audio thread publishes trails by up to a buffer, so at 2048 the real lead was ~43 ms.
     * Edits are not delayed by the longer window: any pattern change re-queues from the playhead.
     * @param currentFrame Current transport frame. In looped pattern mode this
     *        is MONOTONIC (iteration * loopLengthSamples + wrapped position) so
     *        the window can pre-schedule the next iteration's events before the
     *        wrap — rewinding at the wrap and rescheduling on the next UI tick
     *        made every loop's downbeat land late by the maintenance latency.
     * @param sampleRate Active sample rate.
     * @param lookaheadSamples Number of frames to schedule ahead.
     * @param loopLengthSamples Loop length in samples for looped pattern mode
     *        (loop start == 0); 0 = no loop (timeline / offline bounce).
     */
    void refillWindow(uint64_t currentFrame, int sampleRate, int lookaheadSamples = 4096,
                      uint64_t loopLengthSamples = 0);

    /**
     * @brief Refill against an explicit loop and an epoch ticket (the live caller).
     *
     * @param ticket refillTicket(), taken BEFORE @p currentFrame was read. A rewind
     *        landing between the two (a seek on the audio thread) would otherwise get
     *        events planned from the old position stamped with the new epoch, and they
     *        would all fire at the top of the next block.
     * @param loop The loop to plan across (see ScheduleLoop); @p currentFrame is in
     *        its monotonic domain.
     */
    void refillWindow(uint16_t ticket, uint64_t currentFrame, int sampleRate, int lookaheadSamples,
                      const ScheduleLoop& loop);

    /** @brief Epoch ticket for refillWindow(); take it before reading the playhead. Any thread. */
    uint16_t refillTicket() const { return m_queueEpoch.load(std::memory_order_acquire); }
    /** @brief The epoch the last completed refill queued under. Equal to refillTicket() once the
     *  queue holds notes planned from the current playhead. Any thread. */
    uint16_t plannedEpoch() const { return m_plannedEpoch.load(std::memory_order_acquire); }
    /** @brief Whether any pattern instance is scheduled. Any thread. */
    bool hasScheduledInstances() const { return m_instanceCount.load(std::memory_order_acquire) > 0; }

    /**
     * Process audio callback (RT-safe, audio thread only)
     * Allocation-free array-based MIDI routing.
     * @param currentFrame Current transport frame.
     * @param bufferSize Number of frames in the current audio callback.
     * @param routes Route array for unit MIDI fanout.
     * @param routeCount Number of route entries in @p routes.
     */
    void processAudio(uint64_t currentFrame, int bufferSize, const UnitMidiRoute* routes, size_t routeCount) noexcept;

    /**
     * @brief Rewind queued events and all scheduled instances.
     *
     * Rewind, NOT removal: instances stay scheduled and re-emit from the top. That is
     * what a loop restart needs. Use clearScheduledInstances() when the content must not
     * carry forward at all.
     */
    void rewindScheduledInstances();

    /**
     * @brief The time axis changed under playing notes (tempo, pattern length, loop braces). Any thread.
     *
     * Re-queues like a rewind, but nothing cut the voices, so a note already sounding carries on and gets its note-off
     * at its new place. A plain rewind struck it a second time on top of itself: duplicating notes in the piano roll
     * grows the pattern, and every press doubled whatever was playing (owner, 2026-12-22).
     */
    void retimeScheduledInstances();

    /**
     * @brief Pattern content changed while playing (RT-safe producer-side flag).
     *
     * Steps placed or removed in the Arsenal / Piano Roll call this instead of
     * rewindScheduledInstances(): the next refill re-queues from the playhead with
     * current note data — deletions silence immediately and additions enter at their
     * exact frame — WITHOUT resetting the entry state. A full rewind here re-fired
     * every currently-sounding note (audible flam on each edit) and made fresh
     * placements sound before the playhead reached them (#823).
     */
    void patternContentEdited();

    /**
     * @brief Remove every scheduled instance and queued event.
     *
     * For transitions that must not carry pattern content forward — leaving Arsenal, or
     * starting timeline playback. rewindScheduledInstances() alone was insufficient there:
     * it rewinds, so an Arsenal instance survived into timeline playback and kept sounding.
     * Control thread only (takes the scheduler mutex); the RT path reads m_rtQueue only.
     */
    void clearScheduledInstances();

    /**
     * @brief Number of scheduled pattern instances (control thread).
     * @return Count of live instances.
     */
    size_t getActiveInstanceCount() const;

    /**
     * @brief How often refills came too late to queue every hit (control thread or any).
     *
     * Refills run on the main loop. When the UI thread stalls past the lookahead, the
     * playhead overtakes the last queued frame and the hits in between are never queued:
     * the beat skips with no xrun anywhere. These counters make that visible
     * (get_audio_health → patternScheduling).
     */
    struct SchedulingStats {
        uint64_t lateRefills = 0;    //!< refills that found the playhead past the queued frontier
        uint64_t missedNoteOns = 0;  //!< hits that fell in such a gap and never sounded
        uint64_t maxLateFrames = 0;  //!< the worst gap, in frames
    };
    SchedulingStats getSchedulingStats() const;

    /** @brief Order-sensitive hash of everything about a pattern that changes what plays. */
    static uint64_t contentFingerprint(const PatternSource& pattern);

    /** @brief What one scheduled instance plays: pattern beat 0 lands at startBeat; only
     *  pattern beats in [sourceStartBeat, sourceEndBeat) sound. */
    struct InstanceSnapshot {
        PatternID patternId;
        uint32_t instanceId = 0;
        double startBeat = 0.0;
        double sourceStartBeat = 0.0;
        double sourceEndBeat = 0.0;
        bool repeatPattern = false;
    };
    /** @brief Copy of the scheduled instances (control thread; takes the scheduler lock). */
    std::vector<InstanceSnapshot> snapshotInstances() const;
    /** @brief Schedule exactly what snapshotInstances() gave, as fresh slots (control thread). */
    void scheduleSnapshot(const std::vector<InstanceSnapshot>& instances);

    /** @brief How many refills had more events than the queue could take. Nothing is lost: the rest waits a refill. */
    uint32_t getOverflowCount() const { return m_overflowCounter.load(std::memory_order_relaxed); }
    /**
     * @brief Get the number of scheduled events processed so far.
     * @return Processed event counter value.
     */
    uint32_t getProcessedEventCount() const { return m_processedCounter.load(std::memory_order_relaxed); }

private:
    // Pattern instance in scheduler
    struct PatternInstance {
        PatternID patternId;
        double startBeat;
        uint32_t instanceId;
        double sourceStartBeat;
        double sourceEndBeat;
        bool repeatPattern{false}; // the source window wraps every pattern length (PatternRepeat.h)
        uint64_t scheduledThroughFrame;
        // Fingerprint of the pattern's notes when this instance was last scheduled; a change
        // re-queues from the playhead (see refillWindow). 0 = not seen yet.
        uint64_t contentFingerprint{0};
        // Set for one refill after a content edit: the frontier the old queue had reached. A note-on
        // below it was already queued once, so the re-queued copy is marked ScheduledEvent::kReplanned.
        uint64_t replannedBelowFrame{0};
    };

    TimelineClock* m_clock;
    PatternManager* m_patternManager;
    UnitManager* m_unitManager;
    // The transpose and its followers as of the current refill (FD-76); scheduler thread only.
    std::shared_ptr<const PlaybackHarmony> m_refillHarmony;

    // Active instances (scheduler thread only - LOCK REQUIRED if called from RT), in slot order: one per timeline
    // clip, so a song has as many as it has clips.
    std::vector<PatternInstance> m_activeInstances;
    PatternInstance* findInstanceLocked(uint32_t instanceId);
    // Per refill, parallel to m_activeInstances: can this one sound in the window, or is it holding a note?
    std::vector<uint8_t> m_instanceNear;
    void markNearInstancesLocked(uint64_t currentFrame, uint64_t windowEnd, int sampleRate, const ScheduleLoop& loop);
    mutable std::mutex m_mutex;

    // RT event queue
    LockFreeSPSCQueue<ScheduledEvent, 8192> m_rtQueue;

    // Diagnostics (atomic counters)
    std::atomic<uint32_t> m_overflowCounter;
    std::atomic<uint32_t> m_processedCounter;
    // End frame of the last block processAudio() ran (audio thread writes, the scheduler reads it right after
    // a replan's invalidation): only occurrences below it were really dispatched from the old queue.
    std::atomic<uint64_t> m_dispatchedThroughFrame{0};
    uint64_t m_lastRefillFrame{0}; // Detect loop wraps
    // End of the last block played while the queue was in step with the plan (audio thread writes). It stands still
    // from a rewind until the next refill, so it still says, on the old axis, which note-ons were really played.
    std::atomic<uint64_t> m_playedThroughInPlan{0};
    // The epoch of the last rewind that cut the voices; a retime leaves it alone (see refillWindow).
    std::atomic<uint16_t> m_cutEpoch{0};

    // Queue epoch. Discarding queued events is a counter bump, never an index
    // reset: each SPSC index keeps exactly one writer (head: the scheduler,
    // tail: the audio thread). Any thread may bump it (rewindScheduledInstances);
    // processAudio() drops events stamped with an older epoch, and refillWindow()
    // treats a bump it did not make as a rewind request.
    std::atomic<uint16_t> m_queueEpoch{0};
    // The epoch the scheduler stamps onto new events (scheduler thread, under m_mutex).
    uint16_t m_scheduledEpoch{0};
    std::atomic<uint16_t> m_plannedEpoch{0xFFFF}; // see plannedEpoch(); no refill yet
    std::atomic<size_t> m_instanceCount{0};        // m_activeInstances.size(), for hasScheduledInstances()
    // Scheduler side: discard everything queued so far and stamp from a fresh epoch.
    // Bumps only from the epoch this refill planned under: if a rewind landed since, this
    // refill's events are already dead, and adopting the bumped epoch would revive them.
    void invalidateQueuedEventsLocked() {
        uint16_t expected = m_scheduledEpoch;
        if (m_queueEpoch.compare_exchange_strong(expected, static_cast<uint16_t>(expected + 1),
                                                 std::memory_order_acq_rel)) {
            m_scheduledEpoch = static_cast<uint16_t>(expected + 1);
        }
    }
    void pushScheduledLocked(ScheduledEvent event);
    void flushBacklogLocked();
    std::vector<ScheduledEvent> takeOverdueNoteOffsLocked(uint64_t beforeFrame);
    void releaseOverdueLocked(const std::vector<ScheduledEvent>& noteOffs, uint64_t frame);
    std::vector<ScheduledEvent> m_backlog; // planned, and not in the queue yet (scheduler thread)

    // RT-safe content-edit notification: set by editors (Arsenal grid, Piano Roll)
    // when pattern notes change during playback. refillWindow pulls each instance's
    // scheduling frontier back to the playhead and re-queues from live data, without
    // arming the entry catch-up.
    std::atomic<bool> m_contentEditRequested{false};

    // Late-refill diagnostics (see getSchedulingStats)
    std::atomic<uint64_t> m_lateRefills{0};
    std::atomic<uint64_t> m_missedNoteOns{0};
    std::atomic<uint64_t> m_maxLateFrames{0};

    // Pre-allocated scratch buffer for refillWindow (reserved at init, never reallocates)
    std::vector<ScheduledEvent> m_scratchEvents;

    // Helpers
    uint16_t getChannelForUnit(UnitID unitId) const;

    /**
     * @brief A queued note-on and its effective gate, tracked until it expires.
     *
     * Control-thread-only bookkeeping: lets patternContentEdited() dispatch
     * note-offs for notes that were deleted while still sounding (#823 review
     * round 1) — deleted notes vanish from PatternSource, so the refill loop
     * can no longer see them. The ON frame distinguishes a queued future gate
     * from a voice that has actually begun.
     */
    struct GatedNote {
        uint32_t instanceId;
        UnitID unitId;
        uint8_t noteNumber;
        uint16_t channelIdx;
        uint64_t onFrame;  // frame at which this voice's ON is scheduled
        uint64_t offFrame;
        uint32_t noteId;    // the id its voice was started with; every note-off for it carries this
        uint32_t currentId; // the id the scheduler computes for the note now (changes when edited)
        double onBeat = 0.0;  // where the note is written on its instance's axis: the same in any tempo or loop
        bool carried = false; // sounding across a retime, waiting to find its note again
    };

    // Gated-note registry (control thread only; refilled/pruned in refillWindow).
    std::vector<GatedNote> m_gatedNotes;
};

} // namespace Audio
} // namespace Aestra
