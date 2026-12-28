// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "MusicHelpers.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace AestraUI {

/**
 * Snap a beat position to the nearest @p snapDur grid line, clamped to >= 0.
 * A non-positive grid returns the position unchanged (nothing to quantize to).
 */
inline double quantizeBeatToGrid(double beat, double snapDur) {
    if (snapDur <= 0.0001) return beat;
    return std::max(0.0, std::round(beat / snapDur) * snapDur);
}

/**
 * Compute the elongated end for a note being "connected" (legato) to the next
 * note in time. The note's end extends forward to the nearest start greater than
 * its own, or to where the music loops when that comes first. The result never
 * precedes the current end — the operation only ever lengthens.
 *
 * @param start      Note start in beats.
 * @param end        Note end in beats (start + duration).
 * @param otherStarts Start beats of the other candidate notes.
 * @param loopEnd    Where the loop the note plays in ends. A note past it would make the pattern longer.
 * @return The new end beat (>= end).
 */
inline double computeConnectedNoteEnd(double start, double end,
                                      const std::vector<double>& otherStarts,
                                      double loopEnd) {
    double next = loopEnd;
    for (double s : otherStarts) {
        if (s > start + 0.0001 && s < next) next = s;
    }
    return std::max(next, end); // fill the gap, but never shorten
}

/**
 * Find the topmost non-deleted note at a given local coordinate.
 *
 * @param notes The note list to search (searched in reverse order for topmost)
 * @param localX X coordinate in note-space (not screen-space)
 * @param localY Y coordinate in note-space (not screen-space)
 * @param pixelsPerBeat Horizontal scale for coordinate conversion
 * @param keyHeight Vertical scale for coordinate conversion
 * @return Index of the found note, or -1 if none found
 */
int findNoteAtLocal(const std::vector<MidiNote>& notes,
                    float localX, float localY,
                    float pixelsPerBeat, float keyHeight);

/**
 * Check if a note is inside a marquee selection rectangle.
 *
 * @param note The note to check
 * @param boxX Box left edge in local coordinates
 * @param boxY Box top edge in local coordinates
 * @param boxW Box width (may be negative)
 * @param boxH Box height (may be negative)
 * @param pixelsPerBeat Horizontal scale
 * @param keyHeight Vertical scale
 * @param scrollX Horizontal scroll offset
 * @param scrollY Vertical scroll offset
 * @return true if note intersects the box
 */
bool isNoteInSelectionBox(const MidiNote& note,
                          float boxX, float boxY, float boxW, float boxH,
                          float pixelsPerBeat, float keyHeight,
                          float scrollX = 0.0f, float scrollY = 0.0f);

/**
 * Convert a pointer Y coordinate in the velocity lane to the normalized
 * velocity representation used by MidiNote (0.0f to 1.0f).
 */
float velocityFromPanelPosition(float pointerY, float bottomY, float availableHeight);

/**
 * Convert a normalized MidiNote velocity to a rendered lane height.
 */
float velocityToPanelHeight(float velocity, float availableHeight);

/**
 * The ratchet a pointer height picks in the Ratchet lane (FD-63): the lane is four equal bands, x1 at the bottom to x4
 * at the top, so a drag steps through them.
 */
uint8_t ratchetFromPanelPosition(float pointerY, float bottomY, float availableHeight);

/** The stem height of a ratchet: x1 is a quarter of the lane, x4 all of it. */
float ratchetToPanelHeight(int ratchet, float availableHeight);

/**
 * Smart Snap (FD-66): the snap the zoom asks for. The finest straight division whose step is still at least
 * @p minStepPx wide on screen: zoomed out that is the bar (only in 4/4, where a bar is the 4 beats SnapGrid::Bar means),
 * zoomed in down to 1/16 of a beat. Triplets are not chosen (FD-66 leaves them undecided).
 */
SnapGrid smartSnapFor(float pixelsPerBeat, int beatsPerBar, float minStepPx = 16.0f);

/**
 * Check if a note should be considered for interaction (not deleted).
 */
/**
 * @brief The pitches with a note under @p beat: start <= beat < end, deleted notes skipped.
 *
 * What the piano roll's keys show as playing while this pattern plays (SPEC 3 §5.1): the
 * notes scheduled at the playhead, not a report of what the audio actually sounded.
 */
inline std::array<bool, 128> pitchesUnderBeat(const std::vector<MidiNote>& notes, double beat) {
    std::array<bool, 128> under{};
    for (const auto& note : notes) {
        if (note.isDeleted || note.pitch < 0 || note.pitch > 127) continue;
        if (beat >= note.startBeat && beat < note.startBeat + note.durationBeats) {
            under[static_cast<size_t>(note.pitch)] = true;
        }
    }
    return under;
}

/// Moves the selected notes in time as one: they stop together when the first reaches the start, so none lands on another.
/// False when nothing moved.
inline bool nudgeSelectedNotes(std::vector<MidiNote>& notes, double beats) {
    double first = std::numeric_limits<double>::max();
    for (const auto& n : notes)
        if (n.selected && !n.isDeleted) first = std::min(first, n.startBeat);
    if (first == std::numeric_limits<double>::max()) return false;
    beats = std::max(beats, -std::max(0.0, first));
    if (beats == 0.0) return false;
    for (auto& n : notes)
        if (n.selected && !n.isDeleted) n.startBeat = std::max(0.0, n.startBeat + beats);
    return true;
}

/// The next note of the key above (@p way 1) or below (-1) @p pitch, or @p pitch itself when the key has none left.
inline int stepInKey(int pitch, int way, int rootKey, ScaleType scale) {
    const int next = way > 0 ? MusicTheory::nextPitchInScale(pitch, rootKey, scale)
                             : MusicTheory::previousPitchInScale(pitch, rootKey, scale);
    return MusicTheory::isNoteInScale(next, rootKey, scale) ? next : pitch;
}

/// Moves the selected notes in pitch as one: @p next gives a note's new pitch. When one of them has nowhere to go, all stay.
template <typename Next>
bool transposeSelectedNotes(std::vector<MidiNote>& notes, Next next) {
    bool any = false;
    for (const auto& n : notes) {
        if (!n.selected || n.isDeleted) continue;
        const int pitch = next(n.pitch);
        if (pitch == n.pitch || pitch < 0 || pitch > 127) return false;
        any = true;
    }
    for (auto& n : notes)
        if (n.selected && !n.isDeleted) n.pitch = next(n.pitch);
    return any;
}

inline bool isNoteActive(const MidiNote& note) {
    return !note.isDeleted;
}

} // namespace AestraUI
