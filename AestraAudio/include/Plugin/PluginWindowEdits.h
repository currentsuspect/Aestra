// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Models/TrackManager.h"
#include "Plugin/EffectChain.h"
#include "Plugin/PluginHost.h"

namespace Aestra {
namespace Audio {

/**
 * @brief Marks the song changed when the user turns something in another maker's plugin window (AUD-08).
 *
 * Nothing else does: those windows belong to the plugin. Without it a song with only such edits closed without asking,
 * was never autosaved, and lost them. Asks a few times a second, and only plugins whose window is open cost anything.
 */
class PluginWindowEditWatch {
public:
    static constexpr double kAskEverySeconds = 0.2;

    /// Call once a frame, on the UI thread. True when the song was marked changed.
    bool update(TrackManager& song, double dt) {
        m_sinceAsked += dt;
        if (m_sinceAsked < kAskEverySeconds) return false;
        m_sinceAsked = 0.0;
        bool edited = false;
        const auto ask = [&edited](const std::vector<PluginInstancePtr>& plugins) {
            for (const auto& plugin : plugins) edited = plugin->takeWindowEdits() || edited;
        };
        for (const auto& channel : song.getChannelsSnapshot())
            if (channel) ask(channel->getEffectChain().livePluginInstances());
        if (auto* master = song.getMasterChannel()) ask(master->getEffectChain().livePluginInstances());
        ask(song.getUnitManager().livePluginInstances());
        if (edited) song.markModified();
        return edited;
    }

private:
    double m_sinceAsked{0.0};
};

} // namespace Audio
} // namespace Aestra
