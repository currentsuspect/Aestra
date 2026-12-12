// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// A sliced audio clip on the timeline (CE-2, FD-107): each piece drawn from its own stretch of the recording, where
// and how it plays (a reversed piece mirrored), so the clip shows what the engine plays (AudioPieces::layout).
#include "Models/AudioPieces.h"
#include "NUIRenderer.h"
#include "TrackManager.h"
#include "TrackUIComponent.h"
#include "WaveformCache.h"

#include <algorithm>
#include <cmath>

namespace Aestra {
namespace Audio {

bool TrackUIComponent::drawPiecesForClip(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& bounds,
                                         const ClipInstance& clip, const ClipSource& source,
                                         const AudioPieceList& pieces, const AestraUI::NUIColor& tint,
                                         float offsetRatio, float visibleRatio) {
    const auto buffer = source.getBuffer();
    if (!m_trackManager || !buffer || buffer->numFrames == 0 || !pieces.active() || bounds.width < 1.0f)
        return false;
    auto& playlist = m_trackManager->getPlaylistModel();
    const double rate = source.getSampleRate();
    const double projectRate = playlist.getProjectSampleRate();
    const double bpm = playlist.getBPM();
    if (!(rate > 0.0) || !(projectRate > 0.0) || !(bpm > 0.0))
        return false;
    const uint64_t n = buffer->numFrames;
    // Everything in output frames at the source's rate, from the clip's start: the engine's layout, rescaled.
    const double clipFrames = clip.durationBeats * 60.0 / bpm * rate;
    const auto skip =
        static_cast<uint64_t>(static_cast<double>(playlist.getClipSourceStartSamples(clip)) * rate / projectRate);
    const auto segments =
        AudioPieces::layout(pieces, n, rate, rate, 0, static_cast<uint64_t>(std::max(0.0, clipFrames)),
                            clip.edits.playbackRate, clip.edits.pitchSemitones, 1.0f, skip);
    const double visStart = static_cast<double>(offsetRatio) * clipFrames;
    const double visEnd = static_cast<double>(offsetRatio + visibleRatio) * clipFrames;
    if (!(visEnd > visStart))
        return true;
    const double pxPerFrame = static_cast<double>(bounds.width) / (visEnd - visStart);
    auto cache = source.getWaveformCache();
    const bool stereo = buffer->numChannels > 1;
    for (const auto& seg : segments) {
        const double a = std::max(visStart, static_cast<double>(seg.startTime));
        const double b = std::min(visEnd, static_cast<double>(seg.startTime + seg.duration));
        if (!(b > a))
            continue;
        const float x0 = bounds.x + static_cast<float>((a - visStart) * pxPerFrame);
        const float x1 = bounds.x + static_cast<float>((b - visStart) * pxPerFrame);
        const int columns = std::max(1, static_cast<int>(x1 - x0));
        // The stretch of the source this part of the piece reads (reversed: read backwards from the piece's end).
        const double speed =
            AudioPieces::varispeed(clip.edits.playbackRate, clip.edits.pitchSemitones, pieces.pieces[seg.pieceIndex]);
        const double r0 = static_cast<double>(seg.sourceStart) + (a - static_cast<double>(seg.startTime)) * speed;
        const double r1 = static_cast<double>(seg.sourceStart) + (b - static_cast<double>(seg.startTime)) * speed;
        const double s0 = std::clamp(seg.reversed ? static_cast<double>(n) - r1 : r0, 0.0, static_cast<double>(n));
        const double s1 = std::clamp(seg.reversed ? static_cast<double>(n) - r0 : r1, 0.0, static_cast<double>(n));
        if (!(s1 > s0))
            continue;
        m_waveformPeaksL.clear();
        m_waveformPeaksR.clear();
        if ((s1 - s0) / columns < static_cast<double>(WaveformCache::DEFAULT_BASE_SAMPLES_PER_PEAK) || !cache ||
            !cache->isReady()) {
            computeDirectPeaks(*buffer, 0, s0, s1, columns, m_waveformPeaksL);
            if (stereo)
                computeDirectPeaks(*buffer, 1, s0, s1, columns, m_waveformPeaksR);
        } else if (stereo) {
            cache->getPeaksForRangePreciseStereo(0, 1, s0, s1, static_cast<uint32_t>(columns), m_waveformPeaksL,
                                                 m_waveformPeaksR);
        } else {
            cache->getPeaksForRangePrecise(0, s0, s1, static_cast<uint32_t>(columns), m_waveformPeaksL);
        }
        if (const float g = std::pow(10.0f, pieces.pieces[seg.pieceIndex].gainDb / 20.0f); g != 1.0f) {
            for (auto* peaks : {&m_waveformPeaksL, &m_waveformPeaksR}) // drawn at the piece's own gain (CE-3)
                for (auto& pk : *peaks) {
                    pk.min *= g;
                    pk.max *= g;
                    pk.rms *= g;
                }
        }
        if (seg.reversed) {
            std::reverse(m_waveformPeaksL.begin(), m_waveformPeaksL.end());
            std::reverse(m_waveformPeaksR.begin(), m_waveformPeaksR.end());
        }
        drawChannelWaveform(renderer, x0, bounds.y, x1 - x0, bounds.height, m_waveformPeaksL, tint,
                            stereo && !m_waveformPeaksR.empty() ? &m_waveformPeaksR : nullptr);
        if (static_cast<double>(seg.startTime) > visStart &&
            seg.startTime > 0) // the slice: a line where a piece begins
            renderer.fillRect({x0, bounds.y, 1.0f, bounds.height}, tint.withAlpha(0.55f));
    }
    return true;
}

} // namespace Audio
} // namespace Aestra
