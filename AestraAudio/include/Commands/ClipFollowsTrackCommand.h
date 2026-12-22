// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Commands/ICommand.h"
#include "Models/TrackManager.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief Audio that has just landed on a track plays through that track's mixer channel (owner, 22 Dec 2026).
 *
 * An audio clip's sound carries its own channel, so a producer can route it anywhere. The channel it starts with, and
 * the one it takes when it is moved, are its track's: otherwise the volume curve, fader and effects of the track the
 * clip sits on have nothing to act on. A sound its producer routed somewhere else is left exactly where they put it.
 *
 * Goes in the same undo step as the import or the move, after the clip is in place. The channels are looked up each
 * time it runs, because redoing "new track" can give that track a new channel.
 *
 * Linked clips share one sound. When only some of them move, those get their own copy of it, so the clips left behind
 * stay on their track.
 */
class ClipFollowsTrackCommand final : public ICommand {
public:
    struct Landed {
        ClipInstanceID clip;
        PlaylistLaneID from; ///< the lane it came from; invalid for audio that is new to the project
    };

    ClipFollowsTrackCommand(TrackManager& manager, std::vector<Landed> landed)
        : m_manager(manager), m_landed(std::move(landed)) {}

    void execute() override {
        if (m_executed)
            return;
        m_executed = true;
        for (const Group& group : findGroups())
            follow(group);
        if (!m_changes.empty())
            refresh();
    }

    void undo() override {
        if (!m_executed)
            return;
        m_executed = false;
        auto& patterns = m_manager.getPatternManager();
        for (auto it = m_changes.rbegin(); it != m_changes.rend(); ++it) {
            if (it->copy.isValid()) {
                for (const auto& clip : it->clips)
                    m_manager.getPlaylistModel().setClipPattern(clip, it->sound);
                m_undoneCopies.push_back({it->sound, it->copy, patterns.detachPattern(it->copy)});
            } else {
                patterns.setPatternMixerChannel(it->sound, it->channelBefore);
            }
        }
        const bool changed = !m_changes.empty();
        m_changes.clear();
        if (changed)
            refresh();
    }

    void redo() override { execute(); }

    std::string getName() const override { return "Clip Follows Track"; }
    size_t getSizeInBytes() const override { return sizeof(*this) + m_landed.size() * sizeof(Landed); }
    bool changesProjectState() const override { return true; }

private:
    /// Clips of one sound that landed on one track.
    struct Group {
        PatternID sound;
        uint32_t channel{0};
        std::vector<ClipInstanceID> clips;
    };
    struct Change {
        PatternID sound;
        PatternID copy; ///< valid when the moved clips got their own copy of the sound
        uint32_t channelBefore{0};
        std::vector<ClipInstanceID> clips;
    };

    /// A copy taken out by undo. Redo puts the same one back, so later history that names it still finds it.
    struct UndoneCopy {
        PatternID sound;
        PatternID copy;
        std::unique_ptr<PatternSource> pattern;
    };

    PatternID copyOf(PatternID sound) {
        auto& patterns = m_manager.getPatternManager();
        const auto undone = std::find_if(m_undoneCopies.begin(), m_undoneCopies.end(),
                                         [&](const UndoneCopy& c) { return c.sound == sound && c.pattern; });
        if (undone == m_undoneCopies.end())
            return patterns.clonePattern(sound);
        const PatternID copy = undone->copy;
        const bool back = patterns.reinsertPattern(undone->pattern);
        m_undoneCopies.erase(undone);
        return back ? copy : patterns.clonePattern(sound);
    }

    std::vector<Group> findGroups() {
        std::vector<Group> groups;
        auto& playlist = m_manager.getPlaylistModel();
        for (const Landed& landed : m_landed) {
            const auto* clip = playlist.getClip(landed.clip);
            const auto* sound = clip ? m_manager.getPatternManager().getPattern(clip->patternId) : nullptr;
            if (!sound || !sound->isAudio())
                continue;
            const uint32_t home = m_manager.resolveLaneChannelId(landed.from);
            const uint32_t channel = m_manager.resolveLaneChannelId(playlist.findClipLane(landed.clip));
            // Not on its old track's channel: its producer routed it, so it stays routed.
            if (channel == home || sound->getMixerChannelId() != home)
                continue;
            auto it = std::find_if(groups.begin(), groups.end(), [&](const Group& g) {
                return g.sound == clip->patternId && g.channel == channel;
            });
            if (it == groups.end())
                it = groups.insert(groups.end(), Group{clip->patternId, channel, {}});
            it->clips.push_back(landed.clip);
        }
        return groups;
    }

    void follow(const Group& group) {
        auto& patterns = m_manager.getPatternManager();
        auto& playlist = m_manager.getPlaylistModel();
        const auto* sound = patterns.getPattern(group.sound);
        if (!sound)
            return;
        Change change{group.sound, PatternID{}, sound->getMixerChannelId(), group.clips};
        if (isUsedOutside(group)) {
            change.copy = copyOf(group.sound);
            if (!change.copy.isValid())
                return;
            for (const auto& clip : group.clips)
                playlist.setClipPattern(clip, change.copy);
        }
        patterns.setPatternMixerChannel(change.copy.isValid() ? change.copy : group.sound, group.channel);
        m_changes.push_back(std::move(change));
    }

    bool isUsedOutside(const Group& group) {
        auto& playlist = m_manager.getPlaylistModel();
        for (size_t i = 0; i < playlist.getLaneCount(); ++i) {
            const auto* lane = playlist.getLane(playlist.getLaneId(i));
            if (!lane)
                continue;
            for (const auto& clip : lane->clips)
                if (clip.patternId == group.sound &&
                    std::find(group.clips.begin(), group.clips.end(), clip.id) == group.clips.end())
                    return true;
        }
        return false;
    }

    void refresh() {
        m_manager.requestAudioGraphRebuild(GraphDirtyReason::RoutingChanged);
        m_manager.markModified();
    }

    TrackManager& m_manager;
    std::vector<Landed> m_landed;
    std::vector<Change> m_changes;
    std::vector<UndoneCopy> m_undoneCopies;
    bool m_executed{false};
};

} // namespace Audio
} // namespace Aestra
