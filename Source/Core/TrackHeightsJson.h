// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// The timeline's track heights in the project's UI state: the shared height and the rows resized away from it
// (keyed by lane id), and the timeline loop. Optional on load: a file without them opens at the default heights,
// looping the whole song.

#include "AestraJSON.h"

#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {

/// The timeline loop as saved. The default (6, TimelineLoopPreset::Project) follows the song.
struct TimelineLoopState {
    int preset = 6;
    double startBeat = 0.0;
    double endBeat = 0.0;
};

inline void timelineLoopToJson(JSON& ui, const TimelineLoopState& loop) {
    JSON obj = JSON::object();
    obj.set("preset", JSON(static_cast<double>(loop.preset)));
    obj.set("start", JSON(loop.startBeat));
    obj.set("end", JSON(loop.endBeat));
    ui.set("loop", obj);
}

inline TimelineLoopState timelineLoopFromJson(const JSON& ui) {
    if (!ui.has("loop") || !ui["loop"].isObject()) return {};
    const JSON& obj = ui["loop"];
    for (const char* key : {"preset", "start", "end"})
        if (!obj.has(key) || !obj[key].isNumber() || !std::isfinite(obj[key].asNumber())) return {};
    const double preset = obj["preset"].asNumber(), start = obj["start"].asNumber(), end = obj["end"].asNumber();
    if (preset < 0.0 || preset > 6.0 || start < 0.0 || end > 1.0e7) return {};
    const bool needsRange = preset >= 1.0 && preset <= 5.0;
    if (needsRange && end <= start) return {};
    return {static_cast<int>(preset), start, end};
}

inline void trackHeightsToJson(JSON& ui, float trackHeight, const std::vector<std::pair<std::string, float>>& rows) {
    if (trackHeight <= 0.0f) return;
    JSON obj = JSON::object();
    obj.set("default", JSON(static_cast<double>(trackHeight)));
    JSON list = JSON::array();
    for (const auto& [lane, h] : rows) {
        JSON item = JSON::object();
        item.set("lane", JSON(lane));
        item.set("height", JSON(static_cast<double>(h)));
        list.push(item);
    }
    obj.set("rows", list);
    ui.set("trackHeights", obj);
}

inline void trackHeightsFromJson(const JSON& ui, float& trackHeight, std::vector<std::pair<std::string, float>>& rows) {
    if (!ui.has("trackHeights") || !ui["trackHeights"].isObject()) return;
    const JSON& obj = ui["trackHeights"];
    if (obj.has("default") && obj["default"].isNumber()) {
        const double d = obj["default"].asNumber();
        if (std::isfinite(d) && d > 0.0 && d < 2000.0) trackHeight = static_cast<float>(d);
    }
    if (!obj.has("rows") || !obj["rows"].isArray()) return;
    const JSON& list = obj["rows"];
    for (size_t i = 0; i < list.size() && rows.size() < 4096; ++i) { // a hostile file cannot grow this without bound
        const JSON& item = list[i];
        if (!item.isObject() || !item.has("lane") || !item["lane"].isString() || !item.has("height") ||
            !item["height"].isNumber())
            continue;
        const double h = item["height"].asNumber();
        if (std::isfinite(h) && h > 0.0 && h < 2000.0) rows.emplace_back(item["lane"].asString(), static_cast<float>(h));
    }
}

/// Everything about the timeline's view, from and to ProjectSerializer::UIState.
template <typename State> void timelineViewToJson(JSON& ui, const State& state) {
    trackHeightsToJson(ui, state.trackHeight, state.trackHeights);
    timelineLoopToJson(ui, state.loop);
}
template <typename State> void timelineViewFromJson(const JSON& ui, State& state) {
    trackHeightsFromJson(ui, state.trackHeight, state.trackHeights);
    state.loop = timelineLoopFromJson(ui);
}

} // namespace Aestra
