// © 2025 Aestra Studios All Rights Reserved. Licensed for personal & educational use only.
// TrackManagerUI — timeline view state: scroll, zoom, minimap, loop region, extent.
// Split out of the former monolithic TrackManagerUI.cpp — bodies moved verbatim.
#include "TrackManagerUI.h"

#include <cstring>

#include "../AestraCore/include/AestraLog.h"
#include "../AestraCore/include/AestraUnifiedProfiler.h"
#include "../AestraUI/Core/NUIDragDrop.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Platform/NUIPlatformBridge.h"
#include "AudioFileValidator.h"
#include "ClipSource.h"
#include "Commands/NewPatternClip.h"
#include "Commands/AddChannelCommand.h"
#include "Commands/AddClipCommand.h"
#include "Commands/CommandTransaction.h"
#include "Commands/CreateLaneCommand.h"
#include "Commands/DuplicateClipCommand.h"
#include "Commands/MoveClipCommand.h"
#include "Commands/RemoveClipCommand.h"
#include "Commands/SplitClipCommand.h"
#include "MiniAudioDecoder.h"
#include "MixerChannel.h"
#include "PluginManager.h"
#include "TrackManager.h"

#include <algorithm>
#include <tuple>
#include <cmath>
#include <map>
#include <memory>

#include "TrackManagerUIInternal.h"

namespace Aestra {
namespace Audio {

void TrackManagerUI::updateScrollbar() {
    if (!m_scrollbar)
        return;

    // In v3.1, panels are floating overlays and do not affect the scrollbar's viewport directly.
    const TimelineLayout layout = currentTimelineLayout();
    const float viewportHeight = layout.rows.height;
    const float totalContentHeight =
        timelineRowsContentHeight(rowHeights(), static_cast<float>(m_trackSpacing), m_trackUIComponents.size());

    // Set scrollbar range
    m_scrollbar->setRangeLimit(0, totalContentHeight);
    m_scrollbar->setCurrentRange(m_scrollOffset, viewportHeight);
    m_scrollbar->setAutoHide(totalContentHeight <= viewportHeight);
}

void TrackManagerUI::onScroll(double position) {
    m_scrollOffset = static_cast<float>(position);
    m_targetScrollOffset = m_scrollOffset;
    layoutTracks();
    invalidateCache();
}

void TrackManagerUI::scheduleTimelineMinimapRebuild() {
    m_minimapNeedsRebuild = true;
}

float TrackManagerUI::getTimelineGridWidthPixels() const {
    auto& themeManager = AestraUI::NUIThemeManager::getInstance();
    const auto& layout = themeManager.getLayoutDimensions();

    const float controlAreaWidth = layout.trackControlsWidth;
    // Grid width is derived from the component bounds, not the minimap surface —
    // the minimap is a cropped overview and no longer defines the plane width.
    const float trackWidth = getBounds().width;
    float gridWidth = trackWidth - kTimelineScrollbarWidth - controlAreaWidth - 10.0f; // Match TrackUIComponent grid width
    return std::max(0.0f, gridWidth);
}

double TrackManagerUI::secondsToBeats(double seconds) const {
    return m_trackManager->getPlaylistModel().secondsToBeats(seconds);
}

void TrackManagerUI::setTimelineViewStartBeat(double viewStartBeat, bool isFinal) {
    const float gridWidthPx = getTimelineGridWidthPixels();
    if (!(m_pixelsPerBeat > 0.0f) || gridWidthPx <= 0.0f)
        return;

    const double viewWidthBeats = static_cast<double>(gridWidthPx / m_pixelsPerBeat);
    const double domainStart = m_minimapDomainStartBeat;
    const double domainEnd = std::max(m_minimapDomainEndBeat, domainStart + viewWidthBeats);
    const double maxStart = std::max(domainStart, domainEnd - viewWidthBeats);

    const double clampedStart = std::max(domainStart, std::min(viewStartBeat, maxStart));
    float newScrollOffset = std::max(0.0f, static_cast<float>(clampedStart * static_cast<double>(m_pixelsPerBeat)));

    // OPTIMIZATION: Only invalidate cache if scroll actually changed
    // Use beat-based threshold to ensure responsiveness at all zoom levels
    const double currentStartBeat = static_cast<double>(m_timelineScrollOffset / m_pixelsPerBeat);
    const double beatThreshold = 0.01; // ~1/100th of a beat is perceptible
    bool scrollChanged = std::abs(clampedStart - currentStartBeat) > beatThreshold;

    if (scrollChanged) {
        m_timelineScrollOffset = newScrollOffset;

        for (auto& trackUI : m_trackUIComponents) {
            trackUI->setTimelineScrollOffset(m_timelineScrollOffset);
        }

        invalidateCache();
        setDirty(true);
    }

    if (!isFinal) {
        updateTimelineMinimap(0.0);
    }
}

void TrackManagerUI::resizeTimelineViewEdgeFromMinimap(AestraUI::TimelineMinimapResizeEdge edge, double anchorBeat,
                                                       double edgeBeat, bool isFinal) {
    const float gridWidthPx = getTimelineGridWidthPixels();
    if (gridWidthPx <= 0.0f)
        return;

    constexpr float kMinPixelsPerBeat = 1.0f; // Allow extreme zoom-out for long clips
    constexpr float kMaxPixelsPerBeat = kMaxTimelinePixelsPerBeat;

    const double domainStart = m_minimapDomainStartBeat;
    const double domainEnd = std::max(m_minimapDomainEndBeat, domainStart + 1.0);

    const double minWidthBeats = static_cast<double>(gridWidthPx / kMaxPixelsPerBeat);
    // Max zoom-out is limited by domain size (can't view beyond domain via minimap resize)
    const double maxWidthBeats = std::min(static_cast<double>(gridWidthPx / kMinPixelsPerBeat),
                                          domainEnd - domainStart // Can't zoom out beyond current domain
    );

    const auto applyZoom = [this](float newPixelsPerBeat) {
        m_pixelsPerBeat = newPixelsPerBeat;
        m_targetPixelsPerBeat = newPixelsPerBeat;
        for (auto& trackUI : m_trackUIComponents) {
            trackUI->setPixelsPerBeat(m_pixelsPerBeat);
        }
    };

    if (edge == AestraUI::TimelineMinimapResizeEdge::Left) {
        // Dragging the left edge: keep right edge anchored.
        const double clampedEdge =
            std::max(domainStart, std::min(edgeBeat, anchorBeat - std::max(1e-6, minWidthBeats)));
        const double desiredWidth = std::max(minWidthBeats, std::min(maxWidthBeats, anchorBeat - clampedEdge));
        const float newPixelsPerBeat =
            safeClampFloat(static_cast<float>(gridWidthPx / desiredWidth), kMinPixelsPerBeat, kMaxPixelsPerBeat);
        applyZoom(newPixelsPerBeat);

        const double viewWidthBeats = static_cast<double>(gridWidthPx / m_pixelsPerBeat);
        const double viewStartBeat = anchorBeat - viewWidthBeats;
        setTimelineViewStartBeat(viewStartBeat, isFinal);
    } else {
        // Dragging the right edge: keep left edge anchored.
        // Clamp to domain - minimap resize does NOT expand domain (only edge-scroll during clip drag does)
        const double clampedEdge = std::min(domainEnd, std::max(edgeBeat, anchorBeat + std::max(1e-6, minWidthBeats)));
        const double desiredWidth = std::max(minWidthBeats, std::min(maxWidthBeats, clampedEdge - anchorBeat));
        const float newPixelsPerBeat =
            safeClampFloat(static_cast<float>(gridWidthPx / desiredWidth), kMinPixelsPerBeat, kMaxPixelsPerBeat);
        applyZoom(newPixelsPerBeat);

        setTimelineViewStartBeat(anchorBeat, isFinal);
    }

    invalidateCache(); // Always invalidate on zoom/resize changes
    updateTimelineMinimap(0.0);
}

void TrackManagerUI::centerTimelineViewAtBeat(double centerBeat) {
    const float gridWidthPx = getTimelineGridWidthPixels();
    if (!(m_pixelsPerBeat > 0.0f) || gridWidthPx <= 0.0f)
        return;

    const double viewWidthBeats = static_cast<double>(gridWidthPx / m_pixelsPerBeat);
    const double start = centerBeat - (viewWidthBeats * 0.5);
    setTimelineViewStartBeat(start, true);
}

void TrackManagerUI::zoomTimelineAroundBeat(double anchorBeat, float zoomMultiplier) {
    const float gridWidthPx = getTimelineGridWidthPixels();
    if (gridWidthPx <= 0.0f)
        return;

    // Calculate min pixels/beat based on domain (can't zoom out beyond domain)
    const double domainWidth = std::max(1.0, m_minimapDomainEndBeat - m_minimapDomainStartBeat);
    float minPPB = std::max(1.0f, static_cast<float>(gridWidthPx / domainWidth));

    // Minimap zoom must feel immediate; keep the smooth-zoom system in sync by updating both.
    const float newPixelsPerBeat = safeClampFloat(m_pixelsPerBeat * zoomMultiplier, minPPB, kMaxTimelinePixelsPerBeat);
    m_pixelsPerBeat = newPixelsPerBeat;
    m_targetPixelsPerBeat = newPixelsPerBeat;

    for (auto& trackUI : m_trackUIComponents) {
        trackUI->setPixelsPerBeat(m_pixelsPerBeat);
    }

    const double viewWidthBeats = static_cast<double>(gridWidthPx / m_pixelsPerBeat);
    const double viewStartBeat = anchorBeat - (viewWidthBeats * 0.5);
    setTimelineViewStartBeat(viewStartBeat, true);
    invalidateCache(); // Always invalidate on zoom changes
    updateTimelineMinimap(0.0);
}

AestraUI::TimelineRange TrackManagerUI::minimapSelection() const {
    double from = 0.0, to = 0.0;
    if (m_marquee.active() && !m_bandHighlight) { // a selection box, for as long as it is open
        const float gridX = timelineGridStartX(getBounds().x, AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth);
        from = std::max(0.0, gridOffsetToBeat(m_marquee.rectMinX() - gridX));
        to = std::max(0.0, gridOffsetToBeat(m_marquee.rectMaxX() - gridX));
    } else if (m_hasRulerSelection || m_isDraggingRulerSelection) {
        from = std::min(m_rulerSelectionStartBeat, m_rulerSelectionEndBeat);
        to = std::max(m_rulerSelectionStartBeat, m_rulerSelectionEndBeat);
    }
    return {from, to};
}

void TrackManagerUI::updateTimelineMinimap(double deltaTime) {
    if (!m_timelineMinimap)
        return;
    if (!m_playlistVisible)
        return;
    if (!m_trackManager)
        return;

    const float gridWidthPx = getTimelineGridWidthPixels();
    if (!(m_pixelsPerBeat > 0.0f) || gridWidthPx <= 0.0f)
        return;

    // Not const: a shrinking domain re-clamps the scroll offset further down, and the
    // model published at the end of this function must describe the viewport we ended
    // up with, not the one we started with.
    double viewStartBeat = static_cast<double>(m_timelineScrollOffset / m_pixelsPerBeat);
    const double viewWidthBeats = static_cast<double>(gridWidthPx / m_pixelsPerBeat);
    double viewEndBeat = viewStartBeat + viewWidthBeats;

    const double playheadBeat = secondsToBeats(m_trackManager->getUIPosition());

    auto& playlist = m_trackManager->getPlaylistModel();
    double clipEndBeat = playlist.getTotalDurationBeats();

    // === SMART DOMAIN CALCULATION ===
    const double beatsPerBarD = static_cast<double>(std::max(1, m_beatsPerBar));

    // Has content?
    bool hasContent = (clipEndBeat > 0.001);

    double requiredEndBeat;
    const bool allowViewDrivenDomainExpand = m_isDraggingClipInstant;
    if (!hasContent) {
        // EMPTY PROJECT: Fixed 16 bars - can't zoom out beyond this
        const double emptyFixedBars = 16.0;
        const double emptyMinBeats = beatsPerBarD * emptyFixedBars;

        // Only an active clip drag may extend the domain beyond the empty-project floor.
        if (allowViewDrivenDomainExpand && viewEndBeat > emptyMinBeats) {
            // Edge scrolling pushed us out - expand domain to current view + small buffer
            requiredEndBeat = viewEndBeat + (beatsPerBarD * 2.0);
        } else {
            // Locked at 16 bars
            requiredEndBeat = emptyMinBeats;
        }

        // Playhead can also push domain (if playing beyond)
        const double playheadBuffer = beatsPerBarD * 2.0;
        if (playheadBeat + playheadBuffer > requiredEndBeat) {
            requiredEndBeat = playheadBeat + playheadBuffer;
        }
    } else {
        // HAS CONTENT: Dynamic padding that scales with content length
        // Short clips (< 16 bars): Add 8 bars padding (50% headroom feels right)
        // Medium clips (16-64 bars): Add ~25% padding
        // Long clips (64+ bars): Add ~12.5% padding (efficient use of space)
        double paddingBars;
        double clipBars = clipEndBeat / beatsPerBarD;

        if (clipBars < 16.0) {
            paddingBars = 8.0; // Short clip: fixed 8 bar padding
        } else if (clipBars < 64.0) {
            paddingBars = clipBars * 0.25; // Medium: 25% of clip length
        } else {
            paddingBars = clipBars * 0.125; // Long: 12.5%, no cap - infinite if PC handles it
        }

        const double padBeats = beatsPerBarD * paddingBars;
        const double playheadBuffer = beatsPerBarD * 4.0; // 4 bars ahead of playhead

        // Normal scrolling/zooming should not mutate the domain; only a real clip edge-drag may do that.
        requiredEndBeat = std::max(clipEndBeat + padBeats, playheadBeat + playheadBuffer);
        if (allowViewDrivenDomainExpand) {
            requiredEndBeat = std::max(requiredEndBeat, viewEndBeat + beatsPerBarD);
        }

        // No hard ceiling - let it grow as big as needed (infinite if PC can handle it)
    }

    // Update domain instantly (no cooldown needed)
    bool domainShrank = false;
    if (!(m_minimapDomainEndBeat > 0.0)) {
        // First init
        m_minimapDomainEndBeat = requiredEndBeat;
        m_minimapNeedsRebuild = true;
    } else if (requiredEndBeat > m_minimapDomainEndBeat + 1e-3) {
        // Domain needs to grow - instant
        m_minimapDomainEndBeat = requiredEndBeat;
        m_minimapNeedsRebuild = true;
    } else if (requiredEndBeat < m_minimapDomainEndBeat - 1e-3) {
        // Domain can shrink - also instant, no reason to delay
        m_minimapDomainEndBeat = requiredEndBeat;
        m_minimapNeedsRebuild = true;
        domainShrank = true;
    }
    // else: domain unchanged, nothing to do

    // A shrinking domain can leave the viewport scrolled past the new end — delete the
    // last clip in a long arrangement and the view stays out where that clip used to
    // be, showing empty grid with a minimap thumb pinned off its own track. Growing is
    // safe (the old view is still inside the larger domain), so only the shrink needs
    // this. setTimelineViewStartBeat applies exactly the clamp this needs and is safe
    // to call here: it only re-enters updateTimelineMinimap when isFinal is false.
    if (domainShrank) {
        setTimelineViewStartBeat(viewStartBeat, /*isFinal=*/true);

        // Re-read what the clamp actually settled on. Zoom is untouched, so the width
        // is unchanged and only the start moves. Without this the minimap model below
        // would publish the pre-clamp viewport — the thumb would stay parked outside
        // the domain for a frame, which is the exact symptom this block exists to fix.
        viewStartBeat = static_cast<double>(m_timelineScrollOffset / m_pixelsPerBeat);
        viewEndBeat = viewStartBeat + viewWidthBeats;
    }

    if (m_minimapNeedsRebuild) {
        // The rebuild publishes asynchronously, but the lane colours below follow the new lane order
        // immediately. Hold them back until the summary catches up, or a reorder/delete would pair
        // the old lane presence at index i with the new lane's colour for a frame or two.
        m_minimapLaneColorsPending = true;

        std::vector<AestraUI::TimelineMinimapClipSpan> spans;

        const auto& laneIds = playlist.getLaneIDs();
        for (size_t i = 0; i < laneIds.size(); ++i) {
            const auto& laneId = laneIds[i];
            if (const auto* lane = playlist.getLane(laneId)) {
                for (const auto& clip : lane->clips) {
                    AestraUI::TimelineMinimapClipSpan span;
                    span.id = static_cast<AestraUI::TimelineMinimapClipId>(clip.id.high ^ clip.id.low);
                    span.type = AestraUI::TimelineMinimapClipType::Audio;

                    span.startBeat = clip.startBeat;
                    span.endBeat = clip.startBeat + clip.durationBeats;
                    span.trackIndex = static_cast<uint32_t>(i); // Track index for minimap matching

                    if (!(span.endBeat > span.startBeat))
                        continue;

                    spans.push_back(span);
                }
            }
        }

        m_minimapLaneColorsGeneration =
            m_timelineSummaryCache.requestRebuild(std::move(spans), m_minimapDomainStartBeat, m_minimapDomainEndBeat);
        m_minimapNeedsRebuild = false;
    }

    m_timelineSummarySnapshot = m_timelineSummaryCache.getSnapshot();
    // Match the exact rebuild: an older rebuild already taken by the worker can still publish
    // after this request, and its summary has the old lane order.
    if (m_minimapLaneColorsPending && m_timelineSummarySnapshot.rebuildGeneration == m_minimapLaneColorsGeneration) {
        m_minimapLaneColorsPending = false;
    }

    AestraUI::TimelineMinimapModel model;
    model.summary = &m_timelineSummarySnapshot;
    model.view.start = viewStartBeat;
    model.view.end = viewEndBeat;
    model.playheadBeat = playheadBeat;
    model.selection = minimapSelection();
    model.mode = m_minimapMode;
    model.aggregation = m_minimapAggregation;
    model.beatsPerBar = m_beatsPerBar;
    model.showSelection = model.selection.isValid();
    model.showLoop = false;
    model.showMarkers = false;
    model.showDiagnostics = false;
    model.showPlayhead = !m_patternMode; // Hide playhead in Arsenal Pattern Mode

    // Each lane's clip colour, exactly as the lane row paints it, indexed like the spans'
    // trackIndex (the lane order). A lane with no clips gets a transparent entry (palette fallback).
    // While the summary is catching up with an edit it still shows the old lanes, so the old lanes' colours stay with it.
    // (Publishing none made the renderer fall back to stand-in colours, a flash of wrong ones on every edit.)
    if (!m_minimapLaneColorsPending) {
        m_minimapLaneColors.clear();
        m_minimapLaneFlags.clear();
        uint64_t laneColorsHash = 1469598103934665603ull; // FNV-1a over the colour bits
        uint64_t laneFlagsHash = 1469598103934665603ull;
        const auto& minimapLaneIds = playlist.getLaneIDs();
        // Rows are matched by lane id, not position: a lane can own secondary rows. The first row
        // for a lane wins, so emplace (which never overwrites) keeps that rule.
        m_minimapRowByLane.clear();
        for (const auto& row : m_trackUIComponents) {
            if (row) {
                m_minimapRowByLane.emplace(row->getLaneId(), row.get());
            }
        }
        // The renderer only draws the first kTrackLaneCount lanes; resolving more is wasted work.
        const size_t minimapLaneCount =
            std::min(minimapLaneIds.size(), static_cast<size_t>(AestraUI::TimelineSummaryBucket::kTrackLaneCount));
        for (size_t i = 0; i < minimapLaneCount; ++i) {
            AestraUI::NUIColor colour(0.0f, 0.0f, 0.0f, 0.0f);
            uint8_t flags = 0;
            const auto* lane = playlist.getLane(minimapLaneIds[i]);
            if (lane && !lane->clips.empty()) {
                const auto rowIt = m_minimapRowByLane.find(minimapLaneIds[i]);
                if (rowIt != m_minimapRowByLane.end()) {
                    colour = rowIt->second->resolveClipDisplayColor(lane->clips.front());
                } else {
                    // Holds clips, has no row: a collapsed track's take lanes. Present on the map (it
                    // sounds), but ghost ink — otherwise the map advertises material the timeline hides.
                    flags |= AestraUI::TimelineMinimapModel::kLaneHidden;
                }
            }
            m_minimapLaneColors.push_back(colour);
            m_minimapLaneFlags.push_back(flags);
            for (const float channel : {colour.r, colour.g, colour.b, colour.a}) {
                uint32_t bits = 0;
                std::memcpy(&bits, &channel, sizeof(bits));
                laneColorsHash = (laneColorsHash ^ bits) * 1099511628211ull;
            }
            laneFlagsHash = (laneFlagsHash ^ flags) * 1099511628211ull;
        }
        m_minimapLaneColorsHash = laneColorsHash;
        m_minimapLaneFlagsHash = laneFlagsHash;
    }
    model.laneColors = m_minimapLaneColors.data();
    model.laneColorCount = m_minimapLaneColors.size();
    model.laneColorsHash = m_minimapLaneColorsHash;
    model.laneFlags = m_minimapLaneFlags.data();
    model.laneFlagCount = m_minimapLaneFlags.size();
    model.laneFlagsHash = m_minimapLaneFlagsHash;

    m_timelineMinimap->setModel(model);
}

void TrackManagerUI::onHorizontalScroll(double position) {
    // Clamp scroll position to valid range (no negative scrolling)
    m_timelineScrollOffset = std::max(0.0f, static_cast<float>(position));

    // Sync horizontal scroll offset to all tracks
    for (auto& trackUI : m_trackUIComponents) {
        trackUI->setTimelineScrollOffset(m_timelineScrollOffset);
    }

    invalidateCache(); // ⚡ Mark cache dirty
}

void TrackManagerUI::deselectAllTracks() {
    clearSelection();
}
// Set loop region (called from Main.cpp when loop preset changes)
void TrackManagerUI::setLoopRegion(double startBeat, double endBeat, bool enabled) {
    m_loopStartBeat = startBeat;
    m_loopEndBeat = endBeat;
    m_loopEnabled = enabled;
    for (auto& trackUI : m_trackUIComponents) {
        if (!trackUI) {
            continue;
        }
        trackUI->setLoopEnabled(enabled);
        trackUI->setLoopRegion(startBeat, endBeat);
    }
    invalidateCache(); // Redraw to show updated markers
}

void TrackManagerUI::selectLoopRange(double startBeat, double endBeat) {
    // The ruler-drag outcome, callable without a mouse: loop markers through the
    // centralized propagation, the Selection preset, then the same two callbacks
    // the drag fires (the app moves the engine and transport loop from them).
    updateSelectionLoopRegion(startBeat, endBeat);
    m_loopPreset = TimelineLoopPreset::Selection;
    if (m_onSelectionMade) {
        m_onSelectionMade(startBeat, endBeat);
    }
    if (m_onLoopPresetChanged) {
        m_onLoopPresetChanged(timelineLoopPresetId(TimelineLoopPreset::Selection));
    }
}

void TrackManagerUI::clearLoopRange() {
    // A ruler click without a drag: no range, loop off, and no selection left
    // behind for the next Duplicate or minimap highlight to pick up.
    setLoopRegion(0.0, 0.0, false);
    m_hasRulerSelection = false;
    m_rulerSelectionStartBeat = 0.0;
    m_rulerSelectionEndBeat = 0.0;
    m_loopPreset = TimelineLoopPreset::Off;
    if (m_onLoopPresetChanged) {
        m_onLoopPresetChanged(timelineLoopPresetId(TimelineLoopPreset::Off));
    }
}

void TrackManagerUI::restoreLoop(int preset, double startBeat, double endBeat) {
    m_loopMove.reset();
    clearLoopRange(); // also the highlighted range, which belonged to the last project
    m_loopPreset = timelineLoopPresetFromId(preset);
    m_lastProjectLoopExtentBeats = -1.0;
    if (m_loopPreset == TimelineLoopPreset::Off) return;
    if (m_loopPreset == TimelineLoopPreset::Project) return followSongWithLoop();
    setLoopRegion(startBeat, endBeat, true);
    if (m_onLoopRegionUpdate) m_onLoopRegionUpdate(startBeat, endBeat);
}

void TrackManagerUI::followSongWithLoop() {
    if (m_loopPreset != TimelineLoopPreset::Project || !m_trackManager) {
        m_lastProjectLoopExtentBeats = -1.0;
        return;
    }
    const double end = resolveProjectLoopEndBeat(m_trackManager->getPlaylistModel().getTotalDurationBeats(), m_beatsPerBar);
    if (std::abs(end - m_lastProjectLoopExtentBeats) <= 1e-3) return;
    m_lastProjectLoopExtentBeats = end;
    setLoopRegion(0.0, end, true);
    if (m_onLoopRegionUpdate) m_onLoopRegionUpdate(0.0, end);
}

void TrackManagerUI::scrollTracksUnderDrag(double deltaTime) {
    if (!m_isDraggingClipInstant) return;
    const AestraUI::NUIRect bounds = getBounds();
    const float top = timelineTrackAreaTopY(bounds.y), bottom = bounds.bottom();
    constexpr float kZone = 32.0f, kSlow = 160.0f, kFast = 1100.0f; // px, px/s
    const float y = m_lastMousePos.y;
    const float into = y < top + kZone ? (y - top) / kZone - 1.0f : y > bottom - kZone ? 1.0f - (bottom - y) / kZone : 0.0f;
    if (into == 0.0f) return;
    const float depth = std::min(1.0f, std::abs(into));
    const float step = (kSlow + (kFast - kSlow) * depth * depth) * static_cast<float>(std::min(deltaTime, 0.05));
    const float maxScroll = timelineMaxVerticalScroll(currentTimelineLayout(), rowHeights(), static_cast<float>(m_trackSpacing),
                                                      m_trackUIComponents.size());
    const float next = std::clamp(m_scrollOffset + (into < 0.0f ? -step : step), 0.0f, maxScroll);
    if (next == m_scrollOffset) return;
    m_scrollOffset = m_targetScrollOffset = next;
    layoutTracks();
    updateInstantClipDrag(m_lastMousePos); // the clip goes to the row now under the pointer
    invalidateCache();
    setDirty(true);
}

bool TrackManagerUI::openTimeMenu(const AestraUI::NUIPoint& windowPos) {
    if (!m_hasRulerSelection || !m_playlistVisible || !m_trackManager) return false;
    const auto [start, end] = getSelectionBeatRange();
    const float gridStartX = timelineGridStartX(getBounds().x, AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth);
    if (windowPos.x < gridStartX) return false;
    const double beat = gridOffsetToBeat(windowPos.x - gridStartX);
    if (beat < start || beat > end) return false;
    if (m_activeContextMenu) detachContextMenu(m_activeContextMenu);
    m_activeContextMenu = std::make_shared<AestraUI::NUIContextMenu>();
    auto menu = m_activeContextMenu;
    const bool idle = !m_trackManager->isRecording(); // a take is being written at the old time
    const double bars = (end - start) / std::max(1, m_beatsPerBar);
    const std::string much = std::abs(bars - std::round(bars)) > 1e-6 ? ""
                             : bars < 1.5                            ? " (1 bar)"
                                                                     : " (" + std::to_string(std::lround(bars)) + " bars)";
    const auto add = [&](const std::string& label, TimeEdit edit) {
        auto item = std::make_shared<AestraUI::NUIContextMenuItem>(label);
        item->setEnabled(idle);
        item->setOnClick([this, edit]() { edit == TimeEdit::Delete ? deleteHighlightedTime() : editSelectedTime(edit); });
        menu->addItem(item);
        return item;
    };
    const auto act = [&](const char* label, const char* keys, bool enabled, void (TrackManagerUI::*action)()) {
        auto item = std::make_shared<AestraUI::NUIContextMenuItem>(label);
        item->setShortcut(keys);
        item->setEnabled(enabled);
        item->setOnClick([this, action]() {
            clearClipSelection(); // it was asked of the stretch, whatever clip is selected too
            selectClip(ClipInstanceID{});
            (this->*action)();
        });
        menu->addItem(item);
    };
    act("Cut", "Ctrl+X", idle, &TrackManagerUI::cutSelectedClip);
    act("Copy", "Ctrl+C", true, &TrackManagerUI::copySelectedClip);
    act("Paste", "Ctrl+V", idle && (hasCopiedTime() || (isGridHighlight() && hasClipboardClip())), &TrackManagerUI::pasteClipboardAtCursor);
    menu->addSeparator();
    // The grid's highlight is on some tracks; time goes in and out of all of them, so the menu says so.
    const std::string where = isGridHighlight() ? " on every track" : "";
    add("Add time" + where + much, TimeEdit::Add);
    add("Clear clips here", TimeEdit::Clear);
    menu->addSeparator();
    const auto deleteTime = add("Delete time" + where + much, TimeEdit::Delete);
    deleteTime->setDestructive(true);
    deleteTime->setShortcut("Shift+Delete");
    attachAndShowContextMenu(this, menu, windowPos);
    return true;
}

void TrackManagerUI::editSelectedTime(TimeEdit edit) {
    if (!m_hasRulerSelection || !m_trackManager || m_trackManager->isRecording()) return;
    const auto [start, end] = getSelectionBeatRange();
    m_trackManager->getCommandHistory().pushAndExecute(std::make_shared<TimeRangeCommand>(*m_trackManager, edit, start, end, m_highlightLanes));
    m_trackManager->refreshTimelinePatternInstances(); // while playing, what was taken out goes quiet at once
    refreshTracks();
    invalidateCache();
    scheduleTimelineMinimapRebuild();
}

bool TrackManagerUI::deleteKeyOnHighlight(const AestraUI::NUIKeyEvent& event) {
    const bool closesUp = (event.modifiers & AestraUI::NUIModifiers::Shift) != 0;
    if (closesUp && event.repeat) return true; // held down, it must not run on into the clips
    if (!m_hasRulerSelection || !m_trackManager) return false;
    if (!closesUp && !isGridHighlight() && (m_selectedClipId.isValid() || !m_clipSelection.empty())) return false; // the clips'
    if (event.repeat || m_trackManager->isRecording()) return true;
    if (closesUp) deleteHighlightedTime();
    else editSelectedTime(TimeEdit::Clear);
    return true;
}

void TrackManagerUI::deleteHighlightedTime() {
    if (!m_hasRulerSelection || !m_trackManager || m_trackManager->isRecording()) return;
    editSelectedTime(TimeEdit::Delete);
    clearRulerSelection(); // what follows has moved in here: the same keys again must not take it too
}

void TrackManagerUI::highlightGrid(double startBeat, double endBeat, std::vector<PlaylistLaneID> lanes) {
    const double from = std::min(startBeat, endBeat), to = std::max(startBeat, endBeat);
    const bool any = to - from > 0.001 && !lanes.empty();
    if (!any) lanes.clear();
    if (any == m_hasRulerSelection && lanes == m_highlightLanes &&
        (!any || (from == m_rulerSelectionStartBeat && to == m_rulerSelectionEndBeat)))
        return;
    m_rulerSelectionStartBeat = from;
    m_rulerSelectionEndBeat = to;
    m_hasRulerSelection = any;
    m_highlightLanes = std::move(lanes);
    invalidateCache(); // only when it reaches another grid line or track, not on every move
}

std::pair<double, double> TrackManagerUI::gridCellAt(double beat) const {
    const double set = m_snapEnabled ? AestraUI::MusicTheory::getSnapDuration(m_snapSetting) : 0.0;
    const double step = set > 0.00001 ? set : 1.0;
    const double start = std::floor(std::max(0.0, beat) / step) * step;
    return {start, start + step};
}

std::vector<PlaylistLaneID> TrackManagerUI::lanesBetween(float top, float bottom) const {
    std::vector<PlaylistLaneID> lanes;
    for (const auto& row : m_trackUIComponents) {
        if (!row || !row->isVisible() || row->isAutomationRow()) continue;
        const auto r = row->getBounds();
        if (r.height > 1.0f && r.y <= bottom && r.bottom() > top) lanes.push_back(row->getLaneId());
    }
    return lanes;
}

void TrackManagerUI::updateBandHighlight(float windowX) {
    if (!m_bandHighlight || m_pixelsPerBeat <= 0.0f) return;
    const AestraUI::NUIRect bounds = getBounds();
    const float left = timelineGridStartX(bounds.x, AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth);
    // Once it is a drag it stays one: back at the press, the first cell stays lit instead of blinking.
    m_bandHighlight->dragged = m_bandHighlight->dragged || std::max(m_marquee.rectWidth(), m_marquee.rectHeight()) >= Aestra::Components::kGridMarqueeClickSlopPx;
    if (!m_bandHighlight->dragged) return highlightGrid(0.0, 0.0, {});
    const float x = std::clamp(windowX, left, std::max(left, bounds.right() - kTimelineScrollbarWidth));
    // The cell that was pressed is always in it, whichever half was pressed; the other end goes to the nearest line.
    const double anchor = m_bandHighlight->anchorBeat;
    const bool snaps = m_snapEnabled && m_snapSetting != AestraUI::SnapGrid::None; // without a grid it starts right there
    auto [first, last] = snaps ? gridCellAt(anchor) : std::pair{anchor, anchor};
    // Pressed on a line, it is the cell on the side the pointer went to.
    const double onLine = std::min(4.0 / m_pixelsPerBeat, (last - first) / 8.0);
    const double pointer = gridOffsetToBeat(x - left);
    if (snaps && pointer < anchor && anchor - first < onLine && first > 0.0)
        std::tie(first, last) = gridCellAt(first - onLine);
    else if (snaps && pointer > anchor && last - anchor < onLine)
        std::tie(first, last) = gridCellAt(last + onLine);
    const double end = std::max(0.0, snapBeatToGrid(pointer));
    highlightGrid(std::min(first, end), std::max(last, end), lanesBetween(m_marquee.rectMinY(), m_marquee.rectMaxY()));
}

void TrackManagerUI::selectClipsInHighlight() {
    // What is lit is what is selected: the clips wholly inside, so they can be moved together by a header.
    if (!isGridHighlight() || !m_trackManager) return;
    const auto [from, to] = getSelectionBeatRange();
    const auto lanes = m_highlightLanes;
    std::vector<ClipInstanceID> inside;
    m_trackManager->getPlaylistModel().withLanes([&, from = from, to = to](const std::vector<PlaylistLane>& all) {
        for (const auto& lane : all) {
            if (std::find(lanes.begin(), lanes.end(), lane.id) == lanes.end()) continue;
            for (const auto& clip : lane.clips)
                if (clip.startBeat >= from - 1e-6 && clip.endBeat() <= to + 1e-6) inside.push_back(clip.id);
        }
        return 0;
    });
    if (inside.empty()) return;
    selectClips(inside, TrackSelectionIntent::Replace);
    highlightGrid(from, to, lanes); // selecting the clips let go of it
}

bool TrackManagerUI::newPatternOnDoubleClick(const AestraUI::NUIMouseEvent& event) {
    if (m_currentTool != PlaylistTool::Select || m_playlistMode != PlaylistMode::Clips || event.modifiers != AestraUI::NUIModifiers::None ||
        !m_onNewPattern || !m_trackManager)
        return false;
    if (!m_gridDoubleClick.press(event.position, event.doubleClick)) {
        m_litBeforeClick.reset();
        if (isGridHighlight()) {
            const auto [from, to] = getSelectionBeatRange();
            m_litBeforeClick = LitGrid{from, to, m_highlightLanes};
        }
        return false;
    }
    const auto lit = std::exchange(m_litBeforeClick, std::nullopt);
    const auto under = lanesBetween(event.position.y, event.position.y);
    if (under.size() != 1 || m_trackManager->isRecording()) return false;
    const double beat = std::max(0.0, gridOffsetToBeat(event.position.x - timelineGridStartX(
        getBounds().x, AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth)));
    const double bar = std::max(1.0, static_cast<double>(m_trackManager->getTimelineClock().getBeatsPerBar()));
    double from = std::floor(beat / bar) * bar, to = from + bar;
    if (lit && beat >= lit->from && beat < lit->to && std::find(lit->lanes.begin(), lit->lanes.end(), under.front()) != lit->lanes.end())
        std::tie(from, to) = std::pair{lit->from, lit->to};
    const auto* lane = m_trackManager->getPlaylistModel().getLane(under.front());
    if (!lane) return false;
    std::tie(from, to) = freeAround(lane->clips, beat, from, to);
    if (to - from < 0.25) return false; // no room for a note between two clips
    m_onNewPattern(under.front(), from, to - from);
    return true;
}

bool TrackManagerUI::beginBand(const AestraUI::NUIPoint& press, bool highlights) {
    const auto left = static_cast<Aestra::Components::MarqueeButton>(AestraUI::NUIMouseButton::Left);
    if (!m_marquee.begin(true, left, press.x, press.y, true)) return false;
    m_marqueeOrigin = Aestra::Components::MarqueeOrigin::Grid;
    m_bandHighlight.reset();
    m_selectBoxPress.reset();
    if (highlights) {
        const float gridStartX = timelineGridStartX(
            getBounds().x, AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth);
        m_bandHighlight = BandHighlight{std::max(0.0, gridOffsetToBeat(press.x - gridStartX))};
    }
    return true;
}

bool TrackManagerUI::beginHighlightInClip(const AestraUI::NUIPoint& press, const AestraUI::NUIMouseEvent& event) {
    if (m_currentTool != PlaylistTool::Select || event.modifiers != AestraUI::NUIModifiers::None) return false;
    clearClipSelection();
    selectClip(ClipInstanceID{});
    clearRulerSelection();
    selectMarker(0);
    if (!beginBand(press, true)) return false;
    return onMouseEvent(event); // the band takes it from here, this first move included
}

bool TrackManagerUI::handleGridRightClick(const AestraUI::NUIMouseEvent& event) {
    const float gridStartX = timelineGridStartX(getBounds().x, AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth);
    if (!m_playlistVisible || m_playlistMode != PlaylistMode::Clips || event.position.x < gridStartX ||
        event.position.x >= getBounds().right() - kTimelineScrollbarWidth)
        return false;
    const auto under = lanesBetween(event.position.y, event.position.y);
    const double beat = gridOffsetToBeat(event.position.x - gridStartX);
    const auto [from, to] = getSelectionBeatRange();
    const auto lanes = m_highlightLanes;
    const bool inside = isGridHighlight() && beat >= from && beat <= to && under.size() == 1 &&
                        std::find(lanes.begin(), lanes.end(), under.front()) != lanes.end();
    bool onClip = false;
    for (const auto& row : m_trackUIComponents) {
        if (!row || !row->isVisible() || !row->getBounds().contains(event.position)) continue;
        for (const auto& [id, rect] : row->getAllClipBounds()) onClip = onClip || rect.contains(event.position);
    }
    if (onClip) {
        // The clip's own menu. Selecting the clip lets go of the highlight, so it is put back: the menu has a row about it.
        if (!inside || rightClickDeletes()) return false;
        m_menuTime = true;
        const bool handled = AestraUI::NUIComponent::onMouseEvent(event);
        m_menuTime = false;
        highlightGrid(from, to, lanes);
        return handled;
    }
    if (rightClickDeletes() && !(event.modifiers & AestraUI::NUIModifiers::Shift)) return false; // the rubber may start anywhere
    if (inside) return openTimeMenu(event.position);
    if (m_currentTool != PlaylistTool::Select || under.size() != 1) return false;
    clearClipSelection();
    selectClip(ClipInstanceID{});
    const auto cell = gridCellAt(beat);
    highlightGrid(cell.first, cell.second, under); // the cell that was clicked is what the menu is about
    return openTimeMenu(event.position);
}

void TrackManagerUI::addHighlightMenuItems(AestraUI::NUIContextMenu& menu) {
    if (!m_menuTime || !m_trackManager) return;
    auto item = std::make_shared<AestraUI::NUIContextMenuItem>("Delete highlighted time on every track");
    item->setShortcut("Shift+Delete");
    item->setEnabled(!m_trackManager->isRecording());
    item->setDestructive(true);
    item->setOnClick([this]() { deleteHighlightedTime(); });
    menu.addSeparator();
    menu.addItem(item);
}

void TrackManagerUI::drawGridHighlight(AestraUI::NUIRenderer& renderer) {
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const AestraUI::NUIRect bounds = getBounds();
    const float left = timelineGridStartX(bounds.x, theme.getLayoutDimensions().trackControlsWidth);
    const float right = bounds.right() - kTimelineScrollbarWidth, top = bounds.y + kTimelineTimeBandHeight;
    const auto [from, to] = getSelectionBeatRange();
    const auto at = [&](double beat) { return left + static_cast<float>(beat * m_pixelsPerBeat) - m_timelineScrollOffset; };
    const float x0 = std::clamp(at(from), left, right), x1 = std::clamp(at(to), left, right);
    if (x1 - x0 < 0.5f) return;
    for (const auto& row : m_trackUIComponents) {
        if (!row || !row->isVisible() || row->isAutomationRow() ||
            std::find(m_highlightLanes.begin(), m_highlightLanes.end(), row->getLaneId()) == m_highlightLanes.end())
            continue;
        const auto r = row->getBounds();
        const float y0 = std::max(r.y, top), y1 = std::min(r.bottom(), bounds.bottom());
        if (y1 <= y0) continue;
        // The grid is filled; a clip keeps its own colour and gets the highlight along its edges (owner, 29 Dec 2026:
        // painted over, the clips went dull).
        const AestraUI::NUIColor lit = theme.getColor("selected");
        std::vector<std::pair<float, float>> clips;
        for (const auto& [id, rect] : row->getAllClipBounds())
            if (rect.right() > x0 && rect.x < x1) clips.push_back({std::max(rect.x, x0), std::min(rect.right(), x1)});
        std::sort(clips.begin(), clips.end());
        const auto fillGrid = [&](float a, float b) {
            if (b - a < 0.5f) return;
            renderer.fillRect({a, y0, b - a, y1 - y0}, lit);
            const double bar = std::max(1, m_beatsPerBar);
            const double step = bar * std::max(1.0, std::ceil(24.0 / (bar * m_pixelsPerBeat))); // no closer than 24 px
            for (double beat = std::ceil(from / step) * step; beat < to; beat += step) // the grid stays readable through it
                if (const float x = std::round(at(beat)); x > a && x < b) renderer.fillRect({x, y0, 1.0f, y1 - y0}, AestraUI::NUIColor::black().withAlpha(0.28f));
        };
        float x = x0;
        for (const auto& [a, b] : clips) {
            fillGrid(x, a);
            const float start = std::max(a, x); // clips can overlap
            if (b > start) {
                renderer.fillRect({start, y0, b - start, 2.0f}, lit);
                renderer.fillRect({start, y1 - 2.0f, b - start, 2.0f}, lit);
            }
            x = std::max(x, b);
        }
        fillGrid(x, x1);
        if (!clips.empty()) { // where it starts and ends, also through a clip
            renderer.fillRect({x0, y0, 2.0f, y1 - y0}, lit);
            renderer.fillRect({x1 - 2.0f, y0, 2.0f, y1 - y0}, lit);
        }
    }
}

bool TrackManagerUI::beginDrawSelectBox(const AestraUI::NUIMouseEvent& event) {
    // Draw's way to select, as in FL Studio (owner, 29 Dec 2026): Ctrl+drag a box, from a clip or from the grid.
    if (m_currentTool != PlaylistTool::Paint || !event.pressed || event.button != AestraUI::NUIMouseButton::Left ||
        !(event.modifiers & (AestraUI::NUIModifiers::Ctrl | AestraUI::NUIModifiers::Super)))
        return false;
    const AestraUI::NUIRect bounds = getBounds();
    const float left = timelineGridStartX(bounds.x, AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth);
    if (event.position.x < left || event.position.x > bounds.right() - kTimelineScrollbarWidth ||
        event.position.y < bounds.y + kTimelineTimeBandHeight || event.position.y > bounds.bottom())
        return false;
    ClipInstanceID pressed;
    for (const auto& row : m_trackUIComponents) {
        if (!row || !row->isVisible() || !row->getBounds().contains(event.position)) continue;
        if (row->isAutomationRow() || row->getPlaylistMode() == PlaylistMode::Automation) return false; // its points have their own
        for (const auto& [id, rect] : row->getAllClipBounds())
            if (rect.contains(event.position)) pressed = id;
    }
    if (!beginBand(event.position, false)) return false;
    clearRulerSelection();
    m_selectBoxPress = pressed;
    return true;
}

bool TrackManagerUI::copySelectedTime() {
    if (!m_hasRulerSelection || !m_trackManager) return false;
    if (!isGridHighlight() && (m_selectedClipId.isValid() || !m_clipSelection.empty())) return false;
    const auto [start, end] = getSelectionBeatRange();
    auto copy = copyTime(*m_trackManager, start, end, m_highlightLanes);
    if (!copy.empty()) m_timeCopy = std::move(copy); // nothing there to copy: the last copy stays
    return true;
}

bool TrackManagerUI::cutSelectedTime() {
    if (m_trackManager && m_trackManager->isRecording() && m_hasRulerSelection) return true;
    if (!copySelectedTime()) return false;
    editSelectedTime(TimeEdit::Clear);
    return true;
}

void TrackManagerUI::pasteTime() {
    if (!m_trackManager || m_trackManager->isRecording() || m_timeCopy.empty()) return;
    const double at = m_hasRulerSelection ? getSelectionBeatRange().first : snapBeatToGrid(secondsToBeats(m_trackManager->getPosition()));
    m_trackManager->getCommandHistory().pushAndExecute(std::make_shared<PasteTimeCommand>(*m_trackManager, m_timeCopy, at));
    m_trackManager->refreshTimelinePatternInstances();
    refreshTracks();
    invalidateCache();
    scheduleTimelineMinimapRebuild();
}

void TrackManagerUI::moveLoopTo(float gridX) {
    // Its length stays; its start lands on the grid, never before the song.
    const double pointerBeat = (gridX + m_timelineScrollOffset) / m_pixelsPerBeat;
    const double length = m_loopMove->endBeat - m_loopMove->startBeat;
    const double travelled = pointerBeat - m_loopMove->pressBeat;
    if (std::abs(travelled) * m_pixelsPerBeat < 3.0 && m_loopStartBeat == m_loopMove->startBeat) return; // still a click
    const double start = std::max(0.0, snapBeatToGrid(m_loopMove->startBeat + travelled));
    if (start == m_loopStartBeat) return;
    updateSelectionLoopRegion(start, start + length);
    invalidateCache();
}

void TrackManagerUI::updateSelectionLoopRegion(double startBeat, double endBeat) {
    setLoopRegion(startBeat, endBeat, true);
    m_rulerSelectionStartBeat = startBeat;
    m_rulerSelectionEndBeat = endBeat;
    m_highlightLanes.clear(); // the ruler's highlight is the whole song's
    m_hasRulerSelection = endBeat > startBeat;
    if (m_onLoopRegionUpdate) {
        m_onLoopRegionUpdate(startBeat, endBeat);
    }
}
// Calculate maximum timeline extent needed based on all samples
// Calculate maximum timeline extent needed based on all clips
double TrackManagerUI::getMaxTimelineExtent() const {
    if (!m_trackManager)
        return 0.0;

    auto& playlist = m_trackManager->getPlaylistModel();
    double totalDurationBeats = playlist.getTotalDurationBeats();

    double bpm = std::max(playlist.getBPM(), 1.0);
    double secondsPerBeat = 60.0 / bpm;

    // Minimum extent - at least 8 bars even if empty
    double minExtent = 8.0 * m_beatsPerBar * secondsPerBeat;

    // Convert beats to seconds for extent
    double totalDurationSeconds = totalDurationBeats * secondsPerBeat;

    // Add 2 bars padding
    double paddedEnd = totalDurationSeconds + (2.0 * m_beatsPerBar * secondsPerBeat);

    return std::max(paddedEnd, minExtent);
}


// --- Track heights -------------------------------------------------------------------------------------------------

TimelineRowHeights TrackManagerUI::rowHeights() const {
    TimelineRowHeights out;
    out.fallback = static_cast<float>(m_trackHeight);
    out.heights.reserve(m_trackUIComponents.size());
    for (const auto& row : m_trackUIComponents) {
        float h = out.fallback;
        if (row && !m_rowHeightOverrides.empty()) {
            const auto it = m_rowHeightOverrides.find(row->getLaneId().toString());
            if (it != m_rowHeightOverrides.end()) h = it->second;
        }
        out.heights.push_back(h);
    }
    return out;
}

void TrackManagerUI::setRowHeight(PlaylistLaneID laneId, float height) {
    height = std::clamp(std::round(height), kMinTrackHeight, kMaxTrackHeight);
    const std::string key = laneId.toString();
    if (std::abs(height - static_cast<float>(m_trackHeight)) < 0.5f) m_rowHeightOverrides.erase(key);
    else m_rowHeightOverrides[key] = height;
    layoutTracks();
    updateScrollbar();
    invalidateCache();
}

void TrackManagerUI::zoomTrackHeights(float factor) {
    const float base = static_cast<float>(m_trackHeight);
    const float next = std::clamp(std::round(base * factor), kMinTrackHeight, kMaxTrackHeight);
    if (next == base) return;
    const float applied = next / base;
    m_trackHeight = static_cast<int>(next);
    for (auto& [key, h] : m_rowHeightOverrides) h = std::clamp(std::round(h * applied), kMinTrackHeight, kMaxTrackHeight);
    layoutTracks();
    updateScrollbar();
    invalidateCache();
}

void TrackManagerUI::restoreTrackHeights(float defaultHeight, const std::unordered_map<std::string, float>& overrides) {
    m_trackHeight = static_cast<int>(std::clamp(std::round(defaultHeight), kMinTrackHeight, kMaxTrackHeight));
    m_rowHeightOverrides.clear();
    for (const auto& [key, h] : overrides)
        if (std::isfinite(h)) m_rowHeightOverrides[key] = std::clamp(std::round(h), kMinTrackHeight, kMaxTrackHeight);
    layoutTracks();
    updateScrollbar();
    invalidateCache();
}

int TrackManagerUI::trackResizeEdgeAt(const AestraUI::NUIPoint& p) const {
    constexpr float kGrab = 4.0f; // px either side of the row's bottom edge
    const float headerRight =
        getBounds().x + AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth;
    if (p.x > headerRight || p.x < getBounds().x) return -1;
    for (size_t i = 0; i < m_trackUIComponents.size(); ++i) {
        const auto& row = m_trackUIComponents[i];
        if (!row || !row->isVisible()) continue;
        const auto b = row->getBounds();
        if (std::abs(p.y - b.bottom()) <= kGrab) return static_cast<int>(i);
    }
    return -1;
}

bool TrackManagerUI::onHeaderEdge(const AestraUI::NUIPoint& p) const {
    if (m_headerDragX >= 0.0f) return true;
    if (!m_playlistVisible || m_resizingRow >= 0 || !AestraUI::Skin::dark()) return false;
    const auto b = getBounds();
    const float edge = b.x + AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth;
    return p.x >= edge - 3.0f && p.x <= edge + 4.0f && p.y > b.y + kTimelineTimeBandHeight && p.y < b.bottom();
}

bool TrackManagerUI::handleHeaderEdgeMouse(const AestraUI::NUIMouseEvent& event, bool doubleClick) {
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const auto resize = [&](float width) {
        const float before = theme.getLayoutDimensions().trackControlsWidth;
        theme.setTrackHeaderWidth(width);
        if (theme.getLayoutDimensions().trackControlsWidth == before) return;
        layoutTracks();
        updateScrollbar();
        invalidateCache();
    };
    if (m_headerDragX >= 0.0f) {
        if (event.released && event.button == AestraUI::NUIMouseButton::Left) m_headerDragX = -1.0f;
        else resize(event.position.x - m_headerDragX);
        return true;
    }
    if (!event.pressed || event.button != AestraUI::NUIMouseButton::Left || !onHeaderEdge(event.position)) return false;
    if (doubleClick) resize(AestraUI::Skin::kHeaderMinWidth);
    else m_headerDragX = std::max(0.0f, event.position.x - theme.getLayoutDimensions().trackControlsWidth);
    return true;
}

bool TrackManagerUI::handleTrackResizeMouse(const AestraUI::NUIMouseEvent& event, bool doubleClick) {
    if (m_resizingRow >= 0) {
        if (m_resizingRow >= static_cast<int>(m_trackUIComponents.size()) || !m_trackUIComponents[m_resizingRow]) {
            m_resizingRow = -1;
            return false;
        }
        if (event.released && event.button == AestraUI::NUIMouseButton::Left) {
            m_resizingRow = -1;
            return true;
        }
        setRowHeight(m_trackUIComponents[m_resizingRow]->getLaneId(),
                     m_resizeStartH + (event.position.y - m_resizeStartY));
        return true;
    }
    if (!(event.pressed && event.button == AestraUI::NUIMouseButton::Left)) return false;
    const int row = trackResizeEdgeAt(event.position);
    if (row < 0) return false;
    const auto laneId = m_trackUIComponents[row]->getLaneId();
    if (doubleClick) { // back to the shared height
        setRowHeight(laneId, static_cast<float>(m_trackHeight));
        return true;
    }
    m_resizingRow = row;
    m_resizeStartY = event.position.y;
    m_resizeStartH = m_trackUIComponents[row]->getBounds().height;
    return true;
}

} // namespace Audio
} // namespace Aestra
