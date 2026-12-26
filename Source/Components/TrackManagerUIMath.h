// © 2026 Aestra Studios All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Pure numeric and geometry values shared by the TrackManagerUI* translation
// units. Split out of TrackManagerUIInternal.h, which also carries context-menu
// helpers and therefore includes NUIContextMenu.h — nothing here needs a widget,
// and a shared numeric primitive should be reachable by a test without dragging
// the UI framework in behind it (AESTRA_CI=ON disables those targets entirely).
//
// Depends on <algorithm> and <cmath> and nothing else. Keep it that way.

#include <algorithm>
#include <cmath>

namespace Aestra {
namespace Audio {

// Shared by layout, rendering, hit testing, and drag math so visible and
// interactive geometry cannot drift independently.
//
// Above the track rows sits ONE time band, top to bottom: the toolbar row, the
// overview minimap row (cropped to start at the track-controls boundary), then
// the ruler row (whose left corner carries the track count). There is no separate header strip — the header died with
// the 2026-08 plane redesign, and `timelineTrackAreaTopY` is the single place
// that knows the band's total height.
// FD-50 board 7 makes the toolbar the band's first row: labelled tools, the snap value, Follow, Fit song and
// + Track, across the whole width. Every position below is measured from the component's top edge.
constexpr float kTimelineToolbarHeight = 30.0f;
constexpr float kTimelineToolStripHeight = 38.0f; ///< the strip of clip tools along the bottom, below the track rows
// The ruler's lower rows: a marker lane, then the bar numbers over the
// ticks. Song markers are wide (they carry a name) and a chip drawn over the
// number row hides the bar it sits on — the one thing you read while placing a
// section. The lane is the cheap fix: 18 px, and every position below derives
// from kTimelineTimeBandHeight, so nothing else has to move.
constexpr float kTimelineMarkerLaneHeight = 18.0f;
// Above both, the loop has a lane of its own (owner, 22 Dec 2026). It used to fill the whole ruler behind the markers
// and the numbers, which put the loudest colour on screen under the smallest text.
constexpr float kTimelineLoopLaneHeight = 17.0f; // SpanTool::kLaneHeight (checked where it is drawn)
constexpr float kTimelineRulerHeight = 28.0f + kTimelineMarkerLaneHeight + kTimelineLoopLaneHeight;
constexpr float kTimelineMinimapHeight = 24.0f;
constexpr float kTimelineMinimapTop = kTimelineToolbarHeight;
constexpr float kTimelineRulerTop = kTimelineMinimapTop + kTimelineMinimapHeight;
constexpr float kTimelineTimeBandHeight = kTimelineRulerTop + kTimelineRulerHeight;
// Must equal AestraUI::kOverlayScrollbarThickness — the DAW-wide gutter width
// (spec 2 §2). It is restated rather than included because this header is kept
// free of UI-framework dependencies so tests can use it; TrackManagerUI.cpp
// carries a static_assert that turns any drift into a compile error.
constexpr float kTimelineScrollbarWidth = 10.0f;

// FD-14 §10: nested lane rows (owned lanes of an expanded track) indent this
// far inside the track's primary row, leaving a gutter that reads as nesting.
constexpr float kNestedLaneIndent = 24.0f;

/**
 * @brief Gap between the track-controls column and the first grid pixel.
 *
 * Appeared as a bare `+ 5` in 30-odd `gridStartX` expressions across every
 * TrackManagerUI translation unit (#550). Rendering, hit testing and drag math
 * all have to agree on it, and a literal repeated that many times agrees only
 * by luck.
 */
constexpr float kTimelineGridInsetX = 5.0f;

/**
 * @brief Resolve the first grid pixel in the caller's stated coordinate basis.
 *
 * Timeline code uses component-relative, window-absolute, and ruler-relative
 * coordinates. Requiring the basis origin as an argument keeps that choice
 * visible while centralising the layout formula shared by rendering and input.
 */
inline float timelineGridStartX(float basisOriginX, float controlAreaWidth) {
    return basisOriginX + controlAreaWidth + kTimelineGridInsetX;
}

/** @brief Resolve the last interactive grid pixel in the same stated basis. */
inline float timelineGridEndX(float basisOriginX, float boundsWidth) {
    return basisOriginX + boundsWidth - kTimelineScrollbarWidth;
}

/**
 * @brief Width of a track row: the whole plane, up to the scrollbar.
 *
 * Rows used to stop 5px short of timelineGridEndX() while the plane's gridlines ran on to the
 * scrollbar, and clips painted a further 5px short of the row. The result was a strip at the
 * right edge where clips never reached (SPEC 3 §2.3). A row ends exactly where the grid does.
 */
inline float timelineTrackRowWidth(float boundsWidth) {
    return std::max(0.0f, timelineGridEndX(0.0f, boundsWidth));
}

/** @brief Resolve the first track-row pixel in the caller's stated y basis. */
inline float timelineTrackAreaTopY(float basisOriginY) {
    return basisOriginY + kTimelineTimeBandHeight;
}

/** @brief Convert a distance from the grid origin to an unclamped beat. */
inline double timelineGridOffsetToBeat(float offsetFromGridStart, float scrollOffset, float pixelsPerBeat) {
    if (!(pixelsPerBeat > 0.0f) || !std::isfinite(pixelsPerBeat)) {
        return 0.0;
    }
    return (static_cast<double>(offsetFromGridStart) + static_cast<double>(scrollOffset)) /
           static_cast<double>(pixelsPerBeat);
}

/** @brief Convert a beat to a distance from the grid origin. */
inline float timelineBeatToGridOffset(double beat, float scrollOffset, float pixelsPerBeat) {
    if (!(pixelsPerBeat > 0.0f) || !std::isfinite(pixelsPerBeat)) {
        return 0.0f;
    }
    return static_cast<float>(beat * static_cast<double>(pixelsPerBeat)) - scrollOffset;
}

/**
 * @brief Clamp @p value into the interval described by @p a and @p b.
 *
 * The contract, in the order the function decides it:
 *
 * 1. **Bounds that describe no interval** (both non-finite) return `0.0f`. There
 *    is no in-range answer to give, so this stays the defensive sentinel it has
 *    always been. No caller passes such bounds today.
 * 2. **One non-finite bound** collapses to the other, giving a degenerate
 *    interval rather than discarding the call.
 * 3. **Inverted finite bounds are normalised**, not rejected. This is relied
 *    upon: `gridStartX = bounds.x + 236 + 5` and `gridEndX = bounds.x + width - 15`
 *    invert below ~256px of component width, and narrow windows are a supported
 *    layout (#551 audit).
 * 4. **Degenerate bounds** (`lo == hi`) return that bound.
 * 5. **Non-finite values, against a real interval**, resolve where the maths
 *    says they belong: `-inf → lo`, `+inf → hi`, `NaN → lo`. NaN has no ordering,
 *    so its answer is a deterministic choice rather than a derivation; the low
 *    end is picked because every caller's lower bound is a legal value for it.
 * 6. **Finite values** clamp normally.
 *
 * Rule 5 is the one that changed (#551). This previously returned `0.0f` for any
 * non-finite value, which is only in range for 3 of the 12 call sites — the
 * scroll-offset family, whose lower bound happens to be `0.0f`. For the other
 * nine it produced a value outside the caller's own interval, and for the four
 * zoom sites that value is a *divisor* in every x-to-beat conversion.
 *
 * Note this is hardening, not a repair: no path was found that actually feeds a
 * non-finite value in. It removes an invalid-state escape rather than a
 * reproducible defect.
 */
inline float safeClampFloat(float value, float a, float b) {
    // Bounds first — "in range" is meaningless without a range.
    if (!std::isfinite(a) && !std::isfinite(b))
        return 0.0f;
    if (!std::isfinite(a))
        a = b;
    if (!std::isfinite(b))
        b = a;

    const float lo = std::min(a, b);
    const float hi = std::max(a, b);

    // NaN compares false against everything, so it would otherwise fall through
    // both bounds checks and be returned unchanged.
    if (std::isnan(value))
        return lo;

    // These two also absorb -inf and +inf, which order correctly against finite
    // bounds and so need no special case of their own.
    if (value <= lo)
        return lo;
    if (value >= hi)
        return hi;
    return value;
}

/**
 * @brief Whether a hover-based timeline cursor claim is still current.
 *
 * The timeline learns the pointer position only from mouse events that reach
 * it. A popup above it (a clip context menu, a dialog) consumes those events, so
 * the timeline's position freezes where the pointer left it. The window sees
 * every move, so the two positions disagree exactly when something above the
 * timeline took the event, and a claim made from the frozen position must not
 * hide the real pointer.
 *
 * Both positions are the same window-space integers converted to float, so they
 * match exactly when current; the tolerance only absorbs float noise. Before the
 * window has reported any position there is nothing to compare against, and the
 * claim stands.
 */
inline bool isTimelineHoverPointerCurrent(float timelineX, float timelineY, float windowX, float windowY,
                                          bool haveWindowPointer) {
    if (!haveWindowPointer)
        return true;
    return std::abs(timelineX - windowX) < 0.5f && std::abs(timelineY - windowY) < 0.5f;
}

} // namespace Audio
} // namespace Aestra
