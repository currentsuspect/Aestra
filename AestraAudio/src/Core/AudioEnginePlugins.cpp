// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Telling the plugins which sample rate and block size the engine runs at.
#include "AudioEngine.h"

namespace Aestra {
namespace Audio {

// A plugin works out pitch, delay times and filter curves from the rate it was told. Told 44.1 kHz in a 48 kHz engine, an
// instrument plays a semitone and a half sharp; and a block longer than it was told to expect is not played at all.
void AudioEngine::preparePlugins(uint32_t maxBlockSize) {
    const double sampleRate = static_cast<double>(m_sampleRate.load(std::memory_order_relaxed));
    if (maxBlockSize == 0) maxBlockSize = m_maxBufferFrames.load(std::memory_order_relaxed);
    auto trackMgr = m_trackManager.lock();
    if (!trackMgr) return;
    for (size_t i = 0, n = trackMgr->getChannelCount(); i < n; ++i) {
        if (auto* channel = trackMgr->getChannel(i)) channel->getEffectChain().prepare(sampleRate, maxBlockSize);
    }
    if (auto* master = trackMgr->getMasterChannel()) master->getEffectChain().prepare(sampleRate, maxBlockSize);
    trackMgr->getUnitManager().preparePlugins(sampleRate, maxBlockSize);
}

} // namespace Audio
} // namespace Aestra
