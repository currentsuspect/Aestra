// ¶¸ 2025 Aestra Studios ƒ?" All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include <cstddef>
#include <cstdint>

#include "NUITypes.h"

namespace AestraUI {

struct TimelineSummarySnapshot;

enum class TimelineMinimapMode
{
    Clips = 0,
    Energy = 1,
    Automation = 2,
};

enum class TimelineMinimapAggregation
{
    MaxPresence = 0,
    SumDensity = 1,
};

enum class TimelineMinimapMarkKind
{
    ClipMissing = 0,
    MasterClip = 1,
    XRun = 2,
    SearchHit = 3,
    Marker = 4,
};

struct TimelineRange
{
    double start = 0.0;
    double end = 0.0;

    bool isValid() const { return end > start; }
};

struct TimelineMinimapMark
{
    double t = 0.0;
    TimelineMinimapMarkKind kind = TimelineMinimapMarkKind::Marker;
    float severity = 1.0f;
};

// A "one-shot" state bundle. The controller fills it; the bar renders it.
struct TimelineMinimapModel
{
    const TimelineSummarySnapshot* summary = nullptr;

    // Canonical unit: beats (controller converts from seconds/tempo as needed).
    TimelineRange view;
    double playheadBeat = 0.0;

    TimelineRange loop;
    TimelineRange selection;

    const TimelineMinimapMark* marks = nullptr;
    size_t markCount = 0;

    TimelineMinimapMode mode = TimelineMinimapMode::Clips;
    TimelineMinimapAggregation aggregation = TimelineMinimapAggregation::MaxPresence;

    int beatsPerBar = 4;

    bool showSelection = true;
    bool showLoop = true;
    bool showMarkers = true;
    bool showDiagnostics = true;
    bool showPlayhead = true; // New visibility toggle

    // The colour the timeline paints each lane's clips in (its first clip's display colour: the
    // routed channel's, or the clip's own), indexed like the clip spans' trackIndex. The minimap
    // used a palette slot and a clip-TYPE tint, colours no clip on screen had (owner: "false colour
    // advertisement"). The hash lets setModel notice a colour change without comparing arrays.
    // Borrowed: points into the owner's storage (TrackManagerUI::m_minimapLaneColors), which is
    // only valid until the owner's next update. The owner refreshes the model before every render.
    const NUIColor* laneColors = nullptr;
    size_t laneColorCount = 0;
    uint64_t laneColorsHash = 0;

    // Per-lane render hints, indexed like laneColors / the spans' trackIndex.
    // A lane can hold clips and have no row on the timeline — a collapsed track's take lanes
    // still sound in the arrangement while the timeline shows none of them. The minimap keeps
    // such a lane present (dropping it would make the map disagree with the project) but draws
    // it as ghost ink: dashed, half height, desaturated. The difference has to survive a 2-3 px
    // tick, so the pattern, not the alpha, carries it.
    static constexpr uint8_t kLaneHidden = 1u << 0;
    const uint8_t* laneFlags = nullptr;
    size_t laneFlagCount = 0;
    uint64_t laneFlagsHash = 0;
};

} // namespace AestraUI

