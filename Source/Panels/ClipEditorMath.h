// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// The clip editor's pure arithmetic (no UI): the hero's zoom window, a click on the hero as a source frame, the
// song's position as a playhead on the clip, and the limits of a trim. Frames are OUTPUT frames at the source's
// rate unless a name says source: the axis the "plays as" strip is drawn on. Tested by ClipEditorMathTest.

#include "Models/AudioPiecesEdit.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace Aestra {
namespace Audio {
namespace ClipEditorMath {

// --- the zoom window --------------------------------------------------------------------------------------------

constexpr int kZoomSteps[] = {1, 2, 4, 8, 16};
constexpr int kZoomStepCount = 5;

/// One step in or out along 1, 2, 4, 8, 16, stopping at both ends. A factor between steps snaps to the nearest below.
inline int stepZoom(int zoom, int direction) {
    int index = 0;
    for (int i = 0; i < kZoomStepCount; ++i)
        if (kZoomSteps[i] <= zoom)
            index = i;
    index = std::clamp(index + (direction > 0 ? 1 : direction < 0 ? -1 : 0), 0, kZoomStepCount - 1);
    return kZoomSteps[index];
}

/// The slice of the axis the hero shows: where it starts and how long it is, both in output frames.
struct Window {
    double start{0.0};
    double length{0.0};
};

inline Window windowFor(uint64_t axisFrames, int zoom, double viewStart) {
    const double axis = static_cast<double>(axisFrames);
    const double length = axis / static_cast<double>(std::max(1, zoom));
    return {std::clamp(viewStart, 0.0, std::max(0.0, axis - length)), length};
}

inline double frameToX(double frame, const Window& window, float width) {
    return window.length > 0.0 ? (frame - window.start) / window.length * static_cast<double>(width) : 0.0;
}

/// The frame under @p x of the hero, kept on the axis (a click left or right of the hero lands on its end).
inline double xToFrame(float x, const Window& window, float width, uint64_t axisFrames) {
    if (!(width > 0.0f))
        return 0.0;
    const double frame = window.start + static_cast<double>(x) / static_cast<double>(width) * window.length;
    return std::clamp(frame, 0.0, static_cast<double>(axisFrames));
}

/// The view start after zooming from @p oldZoom to @p newZoom with the frame at @p anchorFraction (0..1 across the
/// hero, where the mouse is) staying where it is.
inline double zoomedViewStart(double viewStart, uint64_t axisFrames, int oldZoom, int newZoom, double anchorFraction) {
    const Window before = windowFor(axisFrames, oldZoom, viewStart);
    const double anchor = before.start + std::clamp(anchorFraction, 0.0, 1.0) * before.length;
    const double newLength = static_cast<double>(axisFrames) / static_cast<double>(std::max(1, newZoom));
    return windowFor(axisFrames, newZoom, anchor - std::clamp(anchorFraction, 0.0, 1.0) * newLength).start;
}

/// The view start after the wheel: a tenth of the window a notch (positive = later), kept on the axis.
inline double scrolledViewStart(double viewStart, uint64_t axisFrames, int zoom, double notches) {
    const Window w = windowFor(axisFrames, zoom, viewStart);
    return windowFor(axisFrames, zoom, w.start + notches * 0.1 * w.length).start;
}

/// While playing at zoom > 1 the window keeps the playhead in view: it stays put while the playhead is inside, and
/// pages (the playhead lands a tenth in from the left) when it leaves. @p playhead < 0 means none.
inline double followedViewStart(double viewStart, int64_t playhead, uint64_t axisFrames, int zoom) {
    if (zoom <= 1)
        return 0.0;
    if (playhead < 0)
        return windowFor(axisFrames, zoom, viewStart).start;
    const Window w = windowFor(axisFrames, zoom, viewStart);
    const double p = static_cast<double>(playhead);
    if (p >= w.start && p < w.start + w.length)
        return w.start;
    return windowFor(axisFrames, zoom, p - 0.1 * w.length).start;
}

/// The window's box on the overview strip (x and width in the strip's own pixels).
struct Box {
    double x{0.0};
    double width{0.0};
};

inline Box overviewBox(const Window& window, uint64_t axisFrames, float stripWidth) {
    if (axisFrames == 0)
        return {};
    const double axis = static_cast<double>(axisFrames);
    return {window.start / axis * static_cast<double>(stripWidth), window.length / axis * static_cast<double>(stripWidth)};
}

/// The view start for a drag of the box: the mouse at @p mouseX on the strip, grabbing the box @p grabOffsetPx in.
inline double viewStartFromOverviewDrag(float mouseX, float grabOffsetPx, float stripWidth, uint64_t axisFrames,
                                        int zoom) {
    if (!(stripWidth > 0.0f))
        return 0.0;
    const double start = static_cast<double>(mouseX - grabOffsetPx) / static_cast<double>(stripWidth) *
                         static_cast<double>(axisFrames);
    return windowFor(axisFrames, zoom, start).start;
}

// --- a click on the hero ------------------------------------------------------------------------------------------

/// The source frame an output frame plays, through the span it falls in: proportional inside the span (so a stretched
/// piece maps right), mirrored for a reversed piece. False when no piece plays there.
inline bool outputToSource(const std::vector<AudioPieces::PlaySpan>& spans, const AudioPieceList& list,
                           uint64_t outputFrame, uint64_t sourceFrames, uint64_t& sourceFrame) {
    for (const auto& s : spans) {
        if (s.length == 0 || s.piece >= list.pieces.size() || outputFrame < s.start || outputFrame >= s.start + s.length)
            continue;
        const AudioPiece& p = list.pieces[s.piece];
        const double f = static_cast<double>(outputFrame - s.start) / static_cast<double>(s.length);
        const double offset = f * static_cast<double>(p.length);
        const double at = p.reversed ? static_cast<double>(p.end()) - offset : static_cast<double>(p.start) + offset;
        sourceFrame = std::min<uint64_t>(
            std::clamp<uint64_t>(static_cast<uint64_t>(std::llround(std::max(0.0, at))), p.start, p.end()), sourceFrames);
        return true;
    }
    return false;
}

/// The piece boundary (a span's start, the first excluded) within @p tolerancePx of @p x on the hero, as the span's
/// index (>= 1), nearest first; -1 when none.
inline int boundaryNear(const std::vector<AudioPieces::PlaySpan>& spans, const Window& window, float width, float x,
                        float tolerancePx) {
    int found = -1;
    float best = tolerancePx;
    for (size_t i = 1; i < spans.size(); ++i) {
        const float distance = std::fabs(static_cast<float>(frameToX(static_cast<double>(spans[i].start), window, width)) - x);
        if (distance <= best) {
            best = distance;
            found = static_cast<int>(i);
        }
    }
    return found;
}

/// The slice line behind the boundary at span @p index: where the piece before it ends (its right edge in play
/// direction), else where the piece after it begins. False when neither is a cut, e.g. after pieces were reordered.
inline bool cutForBoundary(const AudioPieceList& list, const std::vector<AudioPieces::PlaySpan>& spans, int index,
                           uint64_t& cut) {
    if (index < 1 || static_cast<size_t>(index) >= spans.size())
        return false;
    const size_t before = spans[static_cast<size_t>(index) - 1].piece, after = spans[static_cast<size_t>(index)].piece;
    if (before >= list.pieces.size() || after >= list.pieces.size())
        return false;
    const AudioPiece& a = list.pieces[before];
    const AudioPiece& b = list.pieces[after];
    const uint64_t candidates[2] = {a.reversed ? a.start : a.end(), b.reversed ? b.end() : b.start};
    for (uint64_t c : candidates)
        if (std::find(list.cuts.begin(), list.cuts.end(), c) != list.cuts.end()) {
            cut = c;
            return true;
        }
    return false;
}

// --- the song's position as a clip playhead ---------------------------------------------------------------------------

/// Where the song's position sits on the clip's axis, in output frames at @p rate; -1 before the clip, at or after its
/// end, or with no length or rate. @p startFrames is the clip's source start: the axis frame the clip begins at.
inline int64_t songToClipFrame(double songSeconds, double clipStartSeconds, double clipSeconds, uint64_t startFrames,
                               double rate) {
    if (!(rate > 0.0) || !(clipSeconds > 0.0))
        return -1;
    const double local = songSeconds - clipStartSeconds;
    if (local < 0.0 || local >= clipSeconds)
        return -1;
    return static_cast<int64_t>(startFrames) + static_cast<int64_t>(std::llround(local * rate));
}

// --- trim -----------------------------------------------------------------------------------------------------------

/// The clip's start on the axis, in [0, end - minLength].
inline double clampTrimStart(double start, double end, double minLength) {
    return std::clamp(start, 0.0, std::max(0.0, end - minLength));
}

/// The clip's end on the axis, in [start + minLength, the source's length].
inline double clampTrimEnd(double end, double start, uint64_t sourceEndFrames, double minLength) {
    const double top = static_cast<double>(sourceEndFrames);
    return std::clamp(end, std::min(start + minLength, top), top);
}

inline double framesToBeats(double frames, double rate, double bpm) {
    return rate > 0.0 ? frames / rate * bpm / 60.0 : 0.0;
}

inline double beatsToFrames(double beats, double rate, double bpm) {
    return bpm > 0.0 ? beats * 60.0 / bpm * rate : 0.0;
}

} // namespace ClipEditorMath
} // namespace Audio
} // namespace Aestra
