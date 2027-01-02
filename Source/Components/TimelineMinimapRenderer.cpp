// ¶¸ 2025 Aestra Studios ƒ?" All Rights Reserved. Licensed for personal & educational use only.
#include "TimelineMinimapRenderer.h"

#include "../AestraUI/Core/NUISkin.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Widgets/TrackColorPalette.h"
#include "TimelineMinimapModel.h"
#include "TimelineSummaryCache.h"

#include <algorithm>
#include <cmath>

namespace AestraUI {

namespace {

constexpr double kEpsilonDomain = 1e-9;

inline float clamp01(float v)
{
    return std::max(0.0f, std::min(1.0f, v));
}

inline float logNorm(float value, float maxValue)
{
    if (!(maxValue > 0.0f)) return 0.0f;
    if (value <= 0.0f) return 0.0f;
    const float n = std::log1p(value) / std::log1p(maxValue);
    return clamp01(n);
}

inline float lerp(float a, float b, float t)
{
    return a + (b - a) * t;
}

inline NUIColor withAlphaClamp(const NUIColor& c, float a)
{
    return c.withAlpha(clamp01(a));
}

inline NUIColor blendAdd(const NUIColor& a, const NUIColor& b)
{
    return NUIColor(
        std::min(1.0f, a.r + b.r),
        std::min(1.0f, a.g + b.g),
        std::min(1.0f, a.b + b.b),
        std::min(1.0f, a.a + b.a)
    );
}

inline float bucketValueClamped(int32_t v)
{
    return static_cast<float>(std::max(0, v));
}

inline float aggregateValue(const TimelineSummaryBucket* buckets, int a, int b, TimelineMinimapAggregation agg,
                            float (*bucketFn)(const TimelineSummaryBucket&))
{
    if (a > b) std::swap(a, b);
    float acc = 0.0f;
    if (agg == TimelineMinimapAggregation::SumDensity) {
        for (int i = a; i <= b; ++i) acc += bucketFn(buckets[i]);
        return acc;
    }

    for (int i = a; i <= b; ++i) acc = std::max(acc, bucketFn(buckets[i]));
    return acc;
}

} // namespace

void TimelineMinimapRenderer::render(NUIRenderer& renderer, const TimelineMinimapLayout& layout,
                                    const TimelineMinimapModel& model, const TimelineMinimapRenderColors& colors) const
{
    const NUIRect& b = layout.bounds;
    if (b.isEmpty()) return;

    // A row of the time band like the ones around it: edge to edge, no box of its own (owner, 22 Dec 2026).
    renderer.fillRect(b, colors.glassFill);

    // Corner separator (matches the ruler corner boundary).
    if (!Skin::dark() && !layout.cornerRect.isEmpty() && colors.cornerSeparator.a > 0.0f) {
        renderer.drawLine(NUIPoint(layout.cornerRect.right(), b.y), NUIPoint(layout.cornerRect.right(), b.bottom()),
                          1.0f, colors.cornerSeparator);
    }

    const TimelineSummarySnapshot snap =
        model.summary
            ? TimelineSummarySnapshot{model.summary->summary, model.summary->version, model.summary->rebuildGeneration}
            : TimelineSummarySnapshot{};
    const TimelineSummary* s = snap.summary;
    if (!s || s->bucketCount == 0 || s->buckets.empty()) {
        return;
    }

    const double domainStart = s->domainStartBeat;
    const double domainEnd = s->domainEndBeat;
    const double denom = domainEnd - domainStart;
    if (!(denom > kEpsilonDomain)) {
        return;
    }

    const NUIRect map = layout.mapRect;
    if (map.isEmpty()) return;
    if (Skin::dark()) renderer.fillRect({map.x, b.y, b.right() - map.x, b.height}, NUIThemeManager::getInstance().getColor("timelineBed"));

    NUIRect viewportRect;
    bool hasViewportRect = false;
    if (model.view.isValid()) {
        const float x0 = timeToX(model.view.start, map, domainStart, domainEnd);
        const float x1 = timeToX(model.view.end, map, domainStart, domainEnd);
        const float vx = std::min(x0, x1);
        const float vw = std::max(1.0f, std::abs(x1 - x0));
        viewportRect = NUIRect(vx, map.y, vw, map.height);
        hasViewportRect = true;
    }

    const int N = static_cast<int>(s->bucketCount);
    if (N <= 0) return; // No data to render
    const int W = std::max(1, static_cast<int>(std::round(map.width)));
    const auto* buckets = s->buckets.data();

    // Histogram bars: one column per pixel (resampling via MAX or SUM).
    const float barTop = map.y + 2.0f;
    const float barBottom = map.bottom() - 2.0f;
    const float barHeight = std::max(0.0f, barBottom - barTop);
    const float minH = 1.0f;
    const float maxH = std::max(minH, barHeight);

    int globalMaxLaneWithContent = -1;
    for (int i = static_cast<int>(TimelineSummaryBucket::kTrackLaneCount) - 1; i >= 0; --i) {
        bool lanePresent = false;
        for (int k = 0; k < N; ++k) {
            if (buckets[k].trackCounts[i] > 0) {
                lanePresent = true;
                break;
            }
        }
        if (lanePresent) {
            globalMaxLaneWithContent = i;
            break;
        }
    }

    const int numTracksToShow = globalMaxLaneWithContent + 1;
    const float availableHeight = barBottom - barTop;
    const float minTrackH = 1.0f;
    const float maxTrackH = 3.0f;

    float trackH = maxTrackH;
    float rowH = maxTrackH;
    if (numTracksToShow > 0) {
        rowH = availableHeight / static_cast<float>(numTracksToShow);
        // Whole pixels, with a gap when there is room: lanes on fractions of a pixel ran together into one bar.
        trackH = std::clamp(std::floor(rowH) - 1.0f, minTrackH, maxTrackH);
    }

    std::vector<char> prevPresent(TimelineSummaryBucket::kTrackLaneCount, 0);
    std::vector<uint32_t> runLen(TimelineSummaryBucket::kTrackLaneCount, 0); // contiguous occupied columns per lane

    // A solid lane is drawn as one rectangle per run of columns, not one per column: the same pixels, but this strip
    // was a fifth of the main thread's work in every frame.
    struct SolidRun { float x = 0.0f, y = 0.0f; int columns = 0; NUIColor tint; };
    std::vector<SolidRun> solid(TimelineSummaryBucket::kTrackLaneCount);
    const auto endRun = [&](uint32_t lane) {
        SolidRun& run = solid[lane];
        if (run.columns > 0) renderer.fillRect(NUIRect(run.x, run.y, static_cast<float>(run.columns), trackH), run.tint);
        run.columns = 0;
    };

    for (int px = 0; px < W; ++px) {
        const int a = std::clamp(static_cast<int>((static_cast<int64_t>(px) * N) / W), 0, N - 1);
        const int b = std::clamp(static_cast<int>(((static_cast<int64_t>(px + 1) * N) / W) - 1), 0, N - 1);

        float value = 0.0f;
        float maxValue = 1.0f;
        NUIColor tint = colors.audioTint;

        if (model.mode == TimelineMinimapMode::Automation) {
            value = aggregateValue(
                buckets, a, b, model.aggregation,
                [](const TimelineSummaryBucket& bk) { return bucketValueClamped(bk.automationCount); });
            maxValue = static_cast<float>(std::max<uint32_t>(1u, s->maxAutomation));
            tint = colors.automationTint;
        } else if (model.mode == TimelineMinimapMode::Energy) {
            value = aggregateValue(
                buckets, a, b, model.aggregation,
                [](const TimelineSummaryBucket& bk) { return std::max(0.0f, bk.energySum); });
            maxValue = std::max(1.0f, s->maxEnergySum);
            tint = colors.densityTint;
        }
        // Clips mode draws no band: a grey block behind the lane lines said how many clips overlap, which the lines
        // already show, and read as a slab (owner, 22 Dec 2026).

        const float x = map.x + static_cast<float>(px);
        const float normValue = (maxValue > 0.0f) ? std::clamp(value / maxValue, 0.0f, 1.0f) : 0.0f;
        if (normValue > 0.0f) {
            const float barHeight = std::max(1.0f, normValue * (barBottom - barTop));
            const float barY = barBottom - barHeight;
            renderer.fillRect(NUIRect(x, barY, 1.0f, barHeight), tint.withAlpha(0.18f));
        }
        
        // Loop through supported lanes.
        for (uint32_t i = 0; i < TimelineSummaryBucket::kTrackLaneCount; ++i) {
             bool isPresent = false;
             // Check presence in any bucket covering this pixel
             for (int k = a; k <= b; ++k) {
                if (buckets[k].trackCounts[i] > 0) {
                    isPresent = true;
                    break;
                }
             }
             
             if (isPresent) {
                 const bool runStart = (prevPresent[i] == 0);
                 const uint32_t runPos = runStart ? 0u : runLen[i]; // dash phase relative to the run's first column
                 prevPresent[i] = 1;
                 float currentY = std::round(barTop + (static_cast<float>(i) * rowH));
                 
                 // Stop drawing if out of bounds (culling)
                 if (currentY + trackH > barBottom) break; 

                 if (solid[i].columns > 0) { // the run goes on: same lane, same colour
                     ++solid[i].columns;
                     runLen[i] = runPos + 1;
                     continue;
                 }

                 // Shared TRACK_PALETTE, same modulo as the track-color fallback.
                 // Restrained through the same helper the timeline's lane strips
                 // use: raw palette hues here read as a second, louder colour
                 // system sitting above a timeline that deliberately tones the
                 // very same lane identity down.
                 // The colour the timeline paints this lane's clips; the palette slot is only a
                 // fallback when the timeline supplied none (a lane with no clips yet).
                 const bool known = model.laneColors && i < model.laneColorCount && model.laneColors[i].a > 0.0f;
                 const NUIColor laneColour = known ? model.laneColors[i]
                                                   : NUIColor::fromARGB(trackPaintARGB(paletteIndexToARGB(assignablePaletteIndex(i))));
                 // A lane with no row on the timeline (a collapsed track's takes) still sounds, so it
                 // stays on the map — but as ghost ink. At 2-3 px the alpha alone would not carry the
                 // difference, so the dash pattern and the half-height tick do the work: a visible
                 // lane is a solid full-height line, a hidden one is a dashed half-height one.
                 const bool hidden =
                     model.laneFlags && i < model.laneFlagCount &&
                     (model.laneFlags[i] & TimelineMinimapModel::kLaneHidden) != 0;
                 const NUIColor lineTint = hidden ? restrainDawColor(laneColour, 0.84f, 0.34f, 0.34f)
                                                  : restrainLaneIdentityColor(laneColour, 0.9f);

                 float tickY = currentY;
                 float tickH = trackH;
                 if (hidden) {
                     // Dashed ghost pattern, but keep at least one tick for every
                     // occupied run (including a one-column run at either parity).
                     if (!runStart && (runPos & 1u) != 0u) { // dash gap within a longer run, phase anchored to its start
                         runLen[i] = runPos + 1;
                         continue;
                     }
                     tickH = std::max(1.0f, std::round(trackH * 0.5f));
                     tickY = currentY + (trackH - tickH) * 0.5f;
                 }
                 runLen[i] = runPos + 1;

                 if (hidden)
                     renderer.fillRect(NUIRect(x, tickY, 1.0f, tickH), lineTint);
                 else
                     solid[i] = {x, tickY, 1, lineTint};
             } else {
                 endRun(i);
                 prevPresent[i] = 0;
                 runLen[i] = 0;
             }
        }
    }

    for (uint32_t i = 0; i < TimelineSummaryBucket::kTrackLaneCount; ++i) endRun(i);

    // Overlays: selection + loop under viewport.
    if (model.showLoop && model.loop.isValid()) {
        const float x0 = timeToX(model.loop.start, map, domainStart, domainEnd);
        const float x1 = timeToX(model.loop.end, map, domainStart, domainEnd);
        const float lx = std::min(x0, x1);
        const float lw = std::abs(x1 - x0);
        if (lw > 0.5f) {
            renderer.fillRect(NUIRect(lx, map.y, lw, map.height), colors.loopFill);
        }
    }

    if (model.showSelection && model.selection.isValid()) {
        const float x0 = timeToX(model.selection.start, map, domainStart, domainEnd);
        const float x1 = timeToX(model.selection.end, map, domainStart, domainEnd);
        const float sx = std::min(x0, x1);
        const float sw = std::abs(x1 - x0);
        if (sw > 0.5f) {
            renderer.fillRect(NUIRect(sx, map.y, sw, map.height), colors.selectionFill);
        }
    }

    // Viewport outline stays above the content; fill was rendered beneath it. It is drawn only when the view shows
    // part of the song: with the whole song in view the frame spanned the band and read as a selection that was
    // not there (owner, 19 Dec 2026).
    if (hasViewportRect && viewportRect.width < map.width * 0.98f) {
        drawViewFrame(renderer, b, viewportRect.x, viewportRect.right(), colors, colors.viewHandle, colors.viewHandle);
    }

    // Playhead: one crisp pixel, the row's full height.
    if (model.showPlayhead) {
        const float phX = timeToX(model.playheadBeat, map, domainStart, domainEnd);
        if (phX >= map.x - 1.0f && phX <= map.right() + 1.0f) {
            renderer.fillRect(NUIRect(std::round(phX), b.y, 1.0f, b.height), colors.playheadBright);
        }
    }
}

void TimelineMinimapRenderer::drawViewFrame(NUIRenderer& renderer, const NUIRect& row, float left, float right,
                                            const TimelineMinimapRenderColors& colors, const NUIColor& leftSide,
                                            const NUIColor& rightSide)
{
    const float x0 = std::round(left);
    const float x1 = std::max(x0 + 5.0f, std::round(right));
    if (Skin::dark()) { // one rounded frame; a side being dragged still lights up
        const NUIRect frame(x0, row.y, x1 - x0, row.height);
        const bool held = leftSide.r != colors.viewHandle.r || rightSide.r != colors.viewHandle.r;
        renderer.fillRoundedRect(frame, 4.0f, colors.viewHandle.withAlpha(0.06f));
        renderer.strokeRoundedRect(frame, 4.0f, 1.2f, held ? colors.text : colors.viewHandle);
        return;
    }
    renderer.fillRect(NUIRect(x0, row.y, x1 - x0, 1.0f), colors.viewOutline);
    renderer.fillRect(NUIRect(x0, row.bottom() - 1.0f, x1 - x0, 1.0f), colors.viewOutline);
    renderer.fillRect(NUIRect(x0, row.y, 2.0f, row.height), leftSide);
    renderer.fillRect(NUIRect(x1 - 2.0f, row.y, 2.0f, row.height), rightSide);
}

float TimelineMinimapRenderer::timeToX(double beat, const NUIRect& mapRect, double domainStartBeat, double domainEndBeat)
{
    const double denom = domainEndBeat - domainStartBeat;
    if (!(denom > kEpsilonDomain)) return mapRect.x;
    const double u = std::max(0.0, std::min(1.0, (beat - domainStartBeat) / denom));
    return mapRect.x + static_cast<float>(u) * mapRect.width;
}

double TimelineMinimapRenderer::xToTime(float x, const NUIRect& mapRect, double domainStartBeat, double domainEndBeat)
{
    const double denom = domainEndBeat - domainStartBeat;
    if (!(denom > kEpsilonDomain)) return domainStartBeat;
    const double u = std::max(0.0, std::min(1.0, static_cast<double>((x - mapRect.x) / mapRect.width)));
    return domainStartBeat + u * denom;
}

} // namespace AestraUI
