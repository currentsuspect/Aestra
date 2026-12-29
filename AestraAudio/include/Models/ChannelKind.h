// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

/**
 * @file ChannelKind.h
 * @brief What a mixer channel is for: a timeline track, or the Arsenal's sounds.
 *
 * Owner, 29 Dec 2026: track 1 gets channel 1, and it is the track's. A new sound then makes a channel of its own, and
 * that one is a sound's. Neither takes the other's, or an effect meant for one is heard on both.
 *
 * The kind is read from who uses the channel and is not saved. A channel an older song gave to a track and a sound at
 * once comes out as Shared: it goes with the sounds, and it keeps its routing, so the song sounds as it did.
 */

#include "Models/TrackManager.h"

#include <cstdint>
#include <unordered_map>
#include <unordered_set>

namespace Aestra {
namespace Audio {

enum class ChannelKind {
    Open,   ///< nothing uses it
    Track,  ///< a track's, or audio clips play into it
    Sound,  ///< one or more Arsenal sounds play into it
    Shared, ///< a track's and a sound's at once (songs from before 29 Dec 2026, or by hand)
    Group,  ///< other channels go into it or send to it: a bus or a return
};

using ChannelKinds = std::unordered_map<uint32_t, ChannelKind>;

/// The kind of every channel. @p exceptUnit is left out, for a sound that is looking for a channel to move to.
inline ChannelKinds channelKinds(TrackManager& manager, UnitID exceptUnit = 0) {
    std::unordered_set<uint32_t> tracks, sounds, fed;
    for (const Track* track : manager.getTracks())
        if (track) tracks.insert(track->channelId);
    for (const auto& pattern : manager.getPatternManager().getAllPatterns())
        if (pattern && pattern->isAudio()) tracks.insert(pattern->getMixerChannelId());
    for (const UnitID id : manager.getUnitManager().getAllUnitIDs())
        if (id != exceptUnit) sounds.insert(manager.getUnitManager().getUnitMixerChannel(id));

    const size_t count = manager.getChannelCount();
    for (size_t i = 0; i < count; ++i) {
        const auto* channel = manager.getChannel(i);
        if (!channel) continue;
        if (channel->getMainOutputId() != channel->getChannelId()) fed.insert(channel->getMainOutputId());
        for (const auto& send : channel->getSends()) fed.insert(send.targetChannelId);
    }

    ChannelKinds kinds;
    for (size_t i = 0; i < count; ++i) {
        const auto* channel = manager.getChannel(i);
        if (!channel) continue;
        const uint32_t id = channel->getChannelId();
        const bool track = tracks.count(id) != 0, sound = sounds.count(id) != 0;
        kinds[id] = track && sound ? ChannelKind::Shared
                    : track        ? ChannelKind::Track
                    : fed.count(id) != 0 ? ChannelKind::Group
                    : sound              ? ChannelKind::Sound
                                         : ChannelKind::Open;
    }
    return kinds;
}

} // namespace Audio
} // namespace Aestra
