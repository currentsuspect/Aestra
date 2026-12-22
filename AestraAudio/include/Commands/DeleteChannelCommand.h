// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/ICommand.h"
#include "Commands/MuseStubs.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief Delete a mixer channel from the mixer, as one undo step (owner, 22 Dec 2026).
 *
 * DeleteTrackCommand takes the channel out and keeps it, its effects and the routes into it for undo. Timeline tracks
 * that played through it are left alone and play straight into the Master until undone.
 */
class DeleteChannelCommand : public ICommand {
public:
    /// What would change besides the channel itself: the mixer asks first when there is any of it.
    struct Uses {
        size_t tracks = 0;   ///< timeline tracks playing through it
        size_t sounds = 0;   ///< Arsenal sounds playing through it
        size_t channels = 0; ///< other channels routed or sent into it
        size_t effects = 0;  ///< effects on it
        bool any() const { return tracks + sounds + channels + effects > 0; }
    };

    static Uses usesOf(TrackManager& tm, uint32_t channelId) {
        Uses uses;
        const auto* target = tm.getChannelById(channelId);
        if (!target) return uses;
        for (const Track* track : tm.getTracks())
            if (track && track->channelId == channelId) ++uses.tracks;
        for (const UnitID unit : tm.getUnitManager().getAllUnitIDs())
            if (tm.getUnitManager().getUnitMixerChannel(unit) == channelId) ++uses.sounds;
        for (const auto& channel : tm.getChannelsSnapshot()) {
            if (!channel || channel->getChannelId() == channelId) continue;
            const auto sends = channel->getSends();
            if (channel->getMainOutputId() == channelId ||
                std::any_of(sends.begin(), sends.end(), [channelId](const AudioRoute& r) { return r.targetChannelId == channelId; }))
                ++uses.channels;
        }
        const auto& chain = target->getEffectChain();
        for (size_t i = 0; i < chain.slotCount(); ++i)
            if (const auto* slot = chain.getSlot(i); slot && !slot->isEmpty()) ++uses.effects;
        return uses;
    }

    /// The warning, in full sentences: "2 effects go with it. 1 track plays straight to the Master instead."
    static std::string describe(const Uses& uses) {
        const auto count = [](size_t n, const char* one) { return std::to_string(n) + " " + one + (n == 1 ? "" : "s"); };
        std::vector<std::string> players;
        if (uses.tracks) players.push_back(count(uses.tracks, "track"));
        if (uses.sounds) players.push_back(count(uses.sounds, "Arsenal sound"));
        if (uses.channels) players.push_back(count(uses.channels, "channel"));
        std::string text;
        if (uses.effects) text += count(uses.effects, "effect") + (uses.effects == 1 ? " goes" : " go") + " with it. ";
        for (size_t i = 0; i < players.size(); ++i) text += (i == 0 ? "" : i + 1 == players.size() ? " and " : ", ") + players[i];
        if (!players.empty())
            text += uses.tracks + uses.sounds + uses.channels == 1 ? " that used it goes to the Master instead. "
                                                                   : " that used it go to the Master instead. ";
        return text + "This can be undone.";
    }

    DeleteChannelCommand(TrackManager& tm, uint32_t channelId) : m_tm(tm), m_channelId(channelId) {}

    void execute() override {
        if (m_done) return;
        if (m_delete) {
            m_delete->redo();
        } else {
            for (size_t i = 0; i < m_tm.getChannelCount() && !m_delete; ++i)
                if (const auto* ch = m_tm.getChannel(i); ch && ch->getChannelId() == m_channelId)
                    m_delete = std::make_shared<DeleteTrackCommand>(m_tm, static_cast<int>(i));
            if (!m_delete) return; // gone already, or the Master, which is not in this list
            m_delete->execute();
        }
        if (m_tm.getChannelById(m_channelId)) return; // refused
        m_tracks.clear();
        for (const Track* track : m_tm.getTracks())
            if (track && track->channelId == m_channelId) m_tracks.push_back(track->trackId);
        for (const uint64_t id : m_tracks) m_tm.getTrack(id)->channelId = MASTER_MIXER_CHANNEL_ID;
        m_tm.requestAudioGraphRebuild(GraphDirtyReason::TrackStructureChanged);
        m_done = true;
    }

    void undo() override {
        if (!m_done) return;
        m_delete->undo();
        for (const uint64_t id : m_tracks)
            if (auto* track = m_tm.getTrack(id)) track->channelId = m_channelId;
        m_tm.requestAudioGraphRebuild(GraphDirtyReason::TrackStructureChanged);
        m_done = false;
    }

    void redo() override { execute(); }
    std::string getName() const override { return "Delete Channel"; }
    bool isUndoable() const override { return m_delete != nullptr; }
    bool changesProjectState() const override { return m_delete != nullptr; }

private:
    TrackManager& m_tm;
    uint32_t m_channelId;
    std::shared_ptr<DeleteTrackCommand> m_delete;
    std::vector<uint64_t> m_tracks;
    bool m_done = false;
};

} // namespace Audio
} // namespace Aestra
