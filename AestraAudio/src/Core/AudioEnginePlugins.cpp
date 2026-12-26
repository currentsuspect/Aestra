// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Telling the plugins which sample rate and block size the engine runs at.
#include "AudioEngine.h"

namespace Aestra {
namespace Audio {

// A plugin works out pitch, delay times and filter curves from the rate it was told. Told 44.1 kHz in a 48 kHz engine, an
// instrument plays a semitone and a half sharp; and a block longer than it was told to expect is not played at all.
void AudioEngine::preparePlugins(uint32_t maxBlockSize) {
    if (auto project = m_trackManager.lock()) preparePluginsOf(*project, maxBlockSize);
}

void AudioEngine::preparePluginsOf(TrackManager& project, uint32_t maxBlockSize) {
    const double sampleRate = static_cast<double>(m_sampleRate.load(std::memory_order_relaxed));
    if (maxBlockSize == 0) maxBlockSize = m_maxBufferFrames.load(std::memory_order_relaxed);
    for (size_t i = 0, n = project.getChannelCount(); i < n; ++i) {
        if (auto* channel = project.getChannel(i)) channel->getEffectChain().prepare(sampleRate, maxBlockSize);
    }
    if (auto* master = project.getMasterChannel()) master->getEffectChain().prepare(sampleRate, maxBlockSize);
    project.getUnitManager().preparePlugins(sampleRate, maxBlockSize);
}

} // namespace Audio
} // namespace Aestra
