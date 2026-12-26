// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/EditAutomationCurvesCommand.h"
#include "Core/AutomationRef.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

/// Where one knob of one effect is automated, or can be (SPEC-033).
struct KnobPlace {
    AutomationRef ref;
    PlaylistLaneID lane;      ///< the lane to show it on; invalid when no track plays through the effect
    PlaylistLaneID curveLane; ///< the lane holding its curve; invalid when it is not automated
};

/// "EQ: Band 2 Gain": the effect without Aestra's own name in front, then the knob.
inline std::string knobName(const IPluginInstance& plugin, uint32_t param) {
    std::string effect = plugin.getInfo().name, knob = "Knob " + std::to_string(param);
    if (effect.rfind("Aestra ", 0) == 0) effect.erase(0, 7);
    for (const auto& p : plugin.getParameters())
        if (p.id == param && !p.name.empty()) knob = p.name;
    return effect.empty() ? knob : effect + ": " + knob;
}

/// Does a clip on @p lane play through @p channelId? A clip goes where its pattern does, an Arsenal pattern where each of
/// its sounds does, whatever track it lies on.
inline bool lanePlaysThrough(TrackManager& tm, const PlaylistLane& lane, uint32_t channelId) {
    for (const auto& clip : lane.clips) {
        const auto* pattern = tm.getPatternManager().getPattern(clip.patternId);
        if (!pattern) continue;
        if (pattern->isAudio()) {
            if (pattern->getMixerChannelId() == channelId) return true;
        } else if (const auto* midi = std::get_if<MidiPayload>(&pattern->payload)) {
            for (const auto& note : midi->notes) {
                const auto* unit = tm.getUnitManager().getUnit(static_cast<UnitID>(note.unitId));
                if (unit && unit->targetMixerChannelId == channelId) return true;
            }
        }
    }
    return false;
}

/// Finds @p plugin in the mixer, and the track its knob would be drawn under. Nothing when it is not an insert (an
/// Arsenal sound), or has no such parameter to automate.
inline std::optional<KnobPlace> findKnob(TrackManager& tm, const IPluginInstance* plugin, uint32_t param) {
    if (!plugin) return std::nullopt;
    const auto params = plugin->getParameters();
    const auto known = std::find_if(params.begin(), params.end(), [param](const auto& p) { return p.id == param; });
    if (known == params.end() || !known->isAutomatable) return std::nullopt;

    uint64_t instance = 0;
    uint32_t channelId = 0;
    const auto look = [&](const MixerChannel* channel) {
        if (!channel || instance != 0) return;
        const auto& chain = channel->getEffectChain();
        for (size_t i = 0; i < chain.slotCount(); ++i) {
            if (chain.getPlugin(i).get() != plugin) continue;
            instance = chain.getSlotInstanceId(i);
            channelId = channel->getChannelId();
        }
    };
    for (size_t i = 0; i < tm.getChannelCount(); ++i) look(tm.getChannel(i));
    look(tm.getMasterChannel());
    if (instance == 0) return std::nullopt;

    KnobPlace place;
    place.ref = AutomationRef::knob(instance, param, knobName(*plugin, param), plugin->getParameter(param));
    place.ref.channel = channelId;
    PlaylistLaneID playing;
    bool playingOwn = false;
    for (const auto& id : tm.getPlaylistModel().getLaneIDs()) {
        const auto* lane = tm.getPlaylistModel().getLane(id);
        if (!lane) continue;
        const int curve = automationCurveIndexFor(lane->automationCurves, place.ref);
        if (curve >= 0 && !place.curveLane.isValid()) {
            place.curveLane = id;
            place.ref = AutomationRef::of(lane->automationCurves[static_cast<size_t>(curve)]);
        }
        if (channelId == MASTER_MIXER_CHANNEL_ID) continue; // the engine moves no knobs on the master yet
        const bool own = tm.resolveLaneChannelId(id) == channelId, plays = lanePlaysThrough(tm, *lane, channelId);
        if (own && !place.lane.isValid()) place.lane = id;
        if (plays && (!playing.isValid() || (own && !playingOwn))) {
            playing = id;
            playingOwn = own;
        }
    }
    // Where its music is: the channel's own track when that plays, else a track whose clips do. A track with nothing on it
    // yet comes last, but it does count: a knob can be drawn before the part is recorded.
    if (playing.isValid()) place.lane = playing;
    if (place.curveLane.isValid()) place.lane = place.curveLane;
    return place;
}

/// How the effect a curve belongs to writes that knob's values (dB, Hz, a list of names), when it says so.
inline std::optional<ParameterTextInfo> knobText(TrackManager& tm, const AutomationRef& ref) {
    if (!ref.isKnob()) return std::nullopt;
    const auto* channel = tm.getChannelById(ref.channel);
    if (!channel) return std::nullopt;
    const auto& chain = channel->getEffectChain();
    for (size_t i = 0; i < chain.slotCount(); ++i) {
        const auto plugin = chain.getPlugin(i);
        ParameterTextInfo text;
        if (plugin && chain.getSlotInstanceId(i) == ref.device)
            return plugin->describeParameterText(ref.param, text) ? std::optional(text) : std::nullopt;
    }
    return std::nullopt;
}

/// Where the knob stands now; nothing when its effect is not on that channel any more.
inline std::optional<float> knobValueNow(TrackManager& tm, const AutomationRef& ref) {
    const auto* channel = ref.isKnob() ? tm.getChannelById(ref.channel) : nullptr;
    if (!channel) return std::nullopt;
    const auto& chain = channel->getEffectChain();
    for (size_t i = 0; i < chain.slotCount(); ++i)
        if (const auto plugin = chain.getPlugin(i); plugin && chain.getSlotInstanceId(i) == ref.device) return plugin->getParameter(ref.param);
    return std::nullopt;
}

/// A number in the knob's unit: "7.5 dB", "580 Hz", "3.50 kHz". @p sign writes a + as well.
inline std::string knobNumber(const ParameterTextInfo& text, double number, bool sign) {
    const bool kilo = text.unit == "Hz" && std::fabs(number) >= 1000.0;
    if (kilo) number /= 1000.0;
    const int decimals = kilo ? 2 : text.unit == "Hz" || std::fabs(number) >= 100.0 ? 0 : text.unit.empty() ? 2 : 1;
    if (std::fabs(number) < 0.5 * std::pow(10.0, -decimals)) number = 0.0; // never -0.0
    char out[48];
    std::snprintf(out, sizeof(out), sign && number != 0.0 ? "%+.*f" : "%.*f", decimals, number);
    const std::string unit = kilo ? "kHz" : text.unit;
    return out + (unit.empty() || unit == "%" || unit[0] == ':' ? unit : " " + unit);
}

/// What a curve value (0..1) is on the knob.
inline double knobNumberAt(const ParameterTextInfo& text, double value) {
    value = std::clamp(value, 0.0, 1.0);
    return text.curve == ParamCurve::Log ? text.min * std::pow(text.max / text.min, value)
                                         : text.min + value * (text.max - text.min);
}
inline std::string knobValueLabel(const ParameterTextInfo& text, double value) {
    if (text.curve == ParamCurve::Stepped && !text.labels.empty())
        return text.labels[static_cast<size_t>(std::lround(std::clamp(value, 0.0, 1.0) * (text.labels.size() - 1)))];
    return knobNumber(text, knobNumberAt(text, value), text.min < 0.0);
}
/// How far one value is from another, in the knob's unit. Nothing for a knob that picks from a list.
inline std::string knobDeltaLabel(const ParameterTextInfo& text, double value, double neighbour) {
    if (text.curve == ParamCurve::Stepped) return {};
    return knobNumber(text, knobNumberAt(text, value) - knobNumberAt(text, neighbour), true);
}

/// Takes the knob's curve away, as one undo step. The knob is free again.
inline bool clearKnobAutomation(TrackManager& tm, PlaylistLaneID laneId, const AutomationRef& ref) {
    auto* lane = tm.getPlaylistModel().getLane(laneId);
    const int index = lane ? automationCurveIndexFor(lane->automationCurves, ref) : -1;
    if (index < 0) return false;
    const auto before = lane->automationCurves;
    lane->automationCurves.erase(lane->automationCurves.begin() + index);
    tm.getCommandHistory().pushAndExecute(
        std::make_shared<EditAutomationCurvesCommand>(tm, laneId, before, lane->automationCurves, "Clear automation"));
    tm.requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged); // the command counts as done, so it asks for none itself
    return true;
}

} // namespace Audio
} // namespace Aestra
