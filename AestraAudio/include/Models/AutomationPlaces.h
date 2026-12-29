// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

/**
 * @file AutomationPlaces.h
 * @brief What a track's Volume and Pan automation can move: the channels its music plays through.
 *
 * Owner, 29 Dec 2026: a pattern's sounds have channels of their own, so a curve on the track's channel moved nothing.
 * "Automate Volume" opens on the first sound, by name, and offers the others; "All" is a bus for them.
 */

#include "Commands/CreateRoleBusCommand.h"
#include "Core/AutomationRef.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <set>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

struct AutomationPlace {
    uint32_t channel{MASTER_MIXER_CHANNEL_ID};
    std::string name; ///< the sound's, or its channel's when several share it; empty for the track's own channel
    UnitID unit{0};   ///< a sound that goes straight to Master: it needs a channel first, or the whole song would move
};

namespace automation_places_detail {

inline bool isMaster(uint32_t channel) { return channel == MASTER_MIXER_CHANNEL_ID || channel == 0xFFFFFFFFu; }

/// The sounds with notes in @p lane's patterns, in the Arsenal's order. @p hasAudio: it has audio clips as well.
inline std::vector<UnitID> soundsOf(TrackManager& tm, PlaylistLaneID laneId, bool& hasAudio) {
    std::set<UnitID> used;
    hasAudio = false;
    if (const auto* lane = tm.getPlaylistModel().getLane(laneId)) {
        for (const auto& clip : lane->clips) {
            const auto* pattern = tm.getPatternManager().getPattern(clip.patternId);
            if (!pattern) continue;
            if (pattern->isAudio()) hasAudio = true;
            else if (const auto* midi = std::get_if<MidiPayload>(&pattern->payload))
                for (const auto& note : midi->notes) used.insert(static_cast<UnitID>(note.unitId));
        }
    }
    std::vector<UnitID> sounds;
    for (const UnitID id : tm.getUnitManager().getAllUnitIDs())
        if (used.count(id) != 0) sounds.push_back(id);
    return sounds;
}

/// Everything that plays or goes into @p channel is one of @p heads (or a sound among @p sounds).
inline bool isFedOnlyBy(TrackManager& tm, uint32_t channel, const std::set<uint32_t>& heads, const std::vector<UnitID>& sounds) {
    for (size_t i = 0; i < tm.getChannelCount(); ++i) {
        const auto* c = tm.getChannel(i);
        if (c && c->getMainOutputId() == channel && heads.count(c->getChannelId()) == 0) return false;
    }
    for (const UnitID id : tm.getUnitManager().getAllUnitIDs())
        if (tm.getUnitManager().getUnitMixerChannel(id) == channel && std::find(sounds.begin(), sounds.end(), id) == sounds.end())
            return false;
    for (const Track* track : tm.getTracks())
        if (track && track->channelId == channel) return false;
    return true;
}

} // namespace automation_places_detail

/// What a curve on @p laneId can move, the one meant first. The track's own channel leads when audio plays through it,
/// and is all there is on a track with no sounds.
inline std::vector<AutomationPlace> automationPlaces(TrackManager& tm, PlaylistLaneID laneId) {
    using namespace automation_places_detail;
    bool hasAudio = false;
    const auto sounds = soundsOf(tm, laneId, hasAudio);
    const uint32_t own = tm.resolveLaneChannelId(laneId);
    const auto& units = tm.getUnitManager();

    std::vector<AutomationPlace> places;
    if (hasAudio || sounds.empty()) places.push_back({own, "", 0});
    for (const UnitID id : sounds) {
        const auto* unit = units.getUnit(id);
        const uint32_t channel = unit ? unit->targetMixerChannelId : MASTER_MIXER_CHANNEL_ID;
        if (!unit) continue;
        if (isMaster(channel) || !tm.getChannelById(channel)) {
            places.push_back({MASTER_MIXER_CHANNEL_ID, unit->name, id});
            continue;
        }
        const auto same = std::find_if(places.begin(), places.end(), [&](const auto& p) { return p.unit == 0 && p.channel == channel; });
        if (same == places.end()) places.push_back({channel, unit->name, 0});
        else if (channel != own) same->name = tm.getChannelById(channel)->getName(); // several sounds on one channel
    }
    return places;
}

/// The curve for @p place: the same channel every time, whatever its sound is called now.
inline AutomationRef automationRefFor(const AutomationPlace& place, AutomationTarget target) {
    AutomationRef ref(target);
    ref.channel = place.channel;
    return ref;
}

/// "Pad volume", or "Volume" when the curve moves the track's own channel. Read on every paint, so it asks no pattern.
inline std::string automationLabel(TrackManager& tm, PlaylistLaneID laneId, const AutomationRef& ref) {
    if (ref.isKnob() || ref.channel == 0 || ref.channel == tm.resolveLaneChannelId(laneId)) return automationTargetLabel(ref);
    const auto* channel = tm.getChannelById(ref.channel);
    if (!channel) return automationTargetLabel(ref);
    std::string name = channel->getName();
    int sounds = 0;
    for (const UnitID id : tm.getUnitManager().getAllUnitIDs())
        if (const auto* unit = tm.getUnitManager().getUnit(id); unit && unit->targetMixerChannelId == ref.channel && ++sounds == 1)
            name = unit->name;
    if (sounds > 1) name = channel->getName();
    return name + (ref.target == AutomationTarget::Pan ? " pan" : " volume");
}

/// How to move all of a track's sounds with one curve.
struct AutomateAll {
    bool possible{false};
    uint32_t bus{0};  ///< they already share this one: nothing has to be made
    RoleBusPlan plan; ///< else the bus to make
    std::vector<std::string> alsoElsewhere; ///< sounds that other tracks play too: they will move there as well
};

inline AutomateAll planAutomateAll(TrackManager& tm, PlaylistLaneID laneId) {
    using namespace automation_places_detail;
    AutomateAll all;
    bool hasAudio = false;
    const auto sounds = soundsOf(tm, laneId, hasAudio);
    std::set<uint32_t> heads;
    std::vector<UnitID> onMaster;
    for (const auto& place : automationPlaces(tm, laneId)) {
        if (place.unit != 0) onMaster.push_back(place.unit);
        else if (!isMaster(place.channel)) heads.insert(place.channel);
    }
    if (heads.size() + onMaster.size() < 2) return all;

    // A bus that holds only these already stands for them (they were grouped before).
    for (bool climbed = true; climbed;) {
        climbed = false;
        for (const uint32_t head : heads) {
            const auto* channel = tm.getChannelById(head);
            const uint32_t out = channel ? channel->getMainOutputId() : 0;
            if (isMaster(out) || !tm.getChannelById(out) || !isFedOnlyBy(tm, out, heads, sounds)) continue;
            std::set<uint32_t> rest{out};
            for (const uint32_t other : heads)
                if (const auto* c = tm.getChannelById(other); c && c->getMainOutputId() != out) rest.insert(other);
            heads = std::move(rest);
            climbed = true;
            break;
        }
    }
    for (const UnitID id : sounds) {
        const auto* unit = tm.getUnitManager().getUnit(id);
        for (const auto& other : tm.getPlaylistModel().getLaneIDs()) {
            bool audio = false;
            if (other == laneId || !unit) continue;
            const auto there = soundsOf(tm, other, audio);
            if (std::find(there.begin(), there.end(), id) == there.end()) continue;
            all.alsoElsewhere.push_back(unit->name);
            break;
        }
    }
    if (heads.size() == 1 && onMaster.empty()) {
        all.bus = *heads.begin();
        all.possible = true;
        return all;
    }

    // The bus goes where they all go now. When they go to different places, one bus would take some out of theirs.
    uint32_t out = MASTER_MIXER_CHANNEL_ID;
    bool first = true;
    const auto meet = [&](uint32_t to) {
        if (isMaster(to)) to = MASTER_MIXER_CHANNEL_ID;
        const bool agrees = first || to == out;
        out = to;
        first = false;
        return agrees;
    };
    for (const uint32_t head : heads)
        if (const auto* c = tm.getChannelById(head); !c || !meet(c->getMainOutputId())) return all;
    if (!onMaster.empty() && !meet(MASTER_MIXER_CHANNEL_ID)) return all;

    const Track* track = tm.getTrackForLane(laneId);
    all.plan.name = (track && !track->name.empty() ? track->name : std::string("Track")) + " bus";
    all.plan.byHand = true;
    all.plan.output = out;
    for (const uint32_t head : heads) {
        RoleBusMember member;
        member.channelId = head;
        all.plan.members.push_back(std::move(member));
    }
    for (const UnitID id : onMaster) {
        RoleBusMember member;
        member.kind = RoleBusMember::Kind::UnitOnMaster;
        member.unit = id;
        all.plan.members.push_back(std::move(member));
    }
    all.possible = true;
    return all;
}

} // namespace Audio
} // namespace Aestra
