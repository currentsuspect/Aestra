// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// A sliced audio clip on the timeline (CE-2, FD-107): each piece drawn from its own stretch of the recording, where
// and how it plays (a reversed piece mirrored), so the clip shows what the engine plays (AudioPieces::layout).
// Also the fade drag, which has nothing to do with pieces and lives here because TrackUIComponent.cpp is full.
#include "Commands/SetClipEditsCommand.h"
#include "Models/AudioPieces.h"
#include "NUIRenderer.h"
#include "TrackManager.h"
#include "TrackManagerUI.h"
#include "TrackManagerUIMath.h"
#include "TimelineClipGeometry.h"
#include "TrackUIComponent.h"
#include "WaveformCache.h"

#include <algorithm>
#include <cmath>

namespace Aestra {
namespace Audio {

TrackUIComponent::RowsClip::RowsClip(const TrackUIComponent& row, AestraUI::NUIRenderer& r, const AestraUI::NUIRect& rect)
    : renderer(r) {
    if (const auto* timeline = dynamic_cast<const TrackManagerUI*>(row.getParent())) {
        rows = timeline->getBounds();
        rows.y += kTimelineTimeBandHeight;
        rows.height = std::max(0.0f, rows.height - kTimelineTimeBandHeight);
    }
    renderer.setClipRect(rows.isEmpty() ? rect : AestraUI::intersectRects(rect, rows));
}

bool TrackUIComponent::dragHighlightsAt(const AestraUI::NUIPoint& point) const {
    const auto it = m_allClipBounds.find(splitTargetAt(point));
    return it != m_allClipBounds.end() && ClipPaint::showsHeaderBand(it->second.width, it->second.height);
}

TrackUIComponent::RowsClip::~RowsClip() {
    if (rows.isEmpty()) renderer.clearClipRect();
    else renderer.setClipRect(rows);
}

bool TrackUIComponent::pressFadeHandle(const ClipInstanceID& clipId, const AestraUI::NUIRect& clipBounds,
                                       const AestraUI::NUIMouseEvent& event) {
    ClipInstance* clip = m_trackManager ? m_trackManager->getPlaylistModel().getClip(clipId) : nullptr;
    const FadeHandle handle = clip ? fadeHandleAt(clipBounds, *clip, event.position) : FadeHandle::None;
    if (handle == FadeHandle::None) return false;
    float& fade = handle == FadeHandle::In ? clip->edits.fadeInBeats : clip->edits.fadeOutBeats;
    if (event.doubleClick && !(fade > 0.0f)) return false; // nothing to clear: the double-click opens the clip
    m_fadeDragHandle = handle;
    m_fadeDragClipId = clipId;
    m_fadeOriginalEdits = clip->edits; // the undo "before"
    m_activeClipId = clipId;
    // No mouse capture, unlike trim: m_fadeDragHandle is in isActiveOperation, which already keeps the gesture alive
    // off the row, and capture would warp the pointer.
    if (!event.doubleClick) return true;
    fade = 0.0f;
    AestraUI::NUIMouseEvent release = event; // finish as a drag to zero would: one undo step, one rebuild
    release.pressed = false;
    release.released = true;
    return handleFadeDrag(release);
}

bool TrackUIComponent::handleFadeDrag(const AestraUI::NUIMouseEvent& event) {
    if (m_fadeDragHandle == FadeHandle::None) return false;
    ClipInstance* clip = m_trackManager ? m_trackManager->getPlaylistModel().getClip(m_fadeDragClipId) : nullptr;

    if (!event.pressed && event.button == AestraUI::NUIMouseButton::Left) {
        // A press that never moved is not an undo step, matching the trim and automation gestures.
        if (clip && (clip->edits.fadeInBeats != m_fadeOriginalEdits.fadeInBeats ||
                     clip->edits.fadeOutBeats != m_fadeOriginalEdits.fadeOutBeats)) {
            const ClipEdits newEdits = clip->edits;
            m_trackManager->getCommandHistory().pushAndExecute(
                std::make_shared<SetClipEditsCommand>(m_trackManager->getPlaylistModel(), m_fadeDragClipId,
                                                      m_fadeOriginalEdits, newEdits, /*alreadyExecuted=*/true));
            // Fades are applied by ClipRenderKernel from the runtime snapshot: inaudible until a rebuild.
            m_trackManager->requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
            m_trackManager->markModified();
        }
        m_fadeDragHandle = FadeHandle::None;
        m_fadeDragClipId = ClipInstanceID{};
        m_activeClipId = ClipInstanceID{};
        if (!getBounds().contains(event.position)) clearPointerHover();
        repaint();
        if (m_onCacheInvalidationCallback) m_onCacheInvalidationCallback();
        return true;
    }

    // The model is changed live, like a trim, so the ramp follows the pointer; the undo step is pushed once at release.
    const auto bounds = m_allClipBounds.find(m_fadeDragClipId);
    if (!clip || bounds == m_allClipBounds.end() || !(m_pixelsPerBeat > 0.0f)) return true;
    const auto& cb = bounds->second;
    const bool in = m_fadeDragHandle == FadeHandle::In;
    const float fromEdge = in ? event.position.x - cb.x : cb.right() - event.position.x;
    // The far edge is zero, and so is the strip beside it: a fade that ended there would sit under the trim strip,
    // where its grip cannot be picked up again.
    double beats = fromEdge <= TRIM_EDGE_WIDTH ? 0.0 : static_cast<double>(fromEdge) / m_pixelsPerBeat;
    // The two ramps can meet but never cross: the render path cannot express an overlap.
    const double partner = in ? clip->edits.fadeOutBeats : clip->edits.fadeInBeats;
    beats = std::min(beats, std::max(0.0, clip->durationBeats - partner));
    (in ? clip->edits.fadeInBeats : clip->edits.fadeOutBeats) = static_cast<float>(beats);
    setDirty(true);
    repaint();
    if (m_onCacheInvalidationCallback) m_onCacheInvalidationCallback();
    return true;
}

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
                            clip.edits.timeRate(), clip.edits.pitchSemitones, 1.0f, skip);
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
            AudioPieces::varispeed(clip.edits.timeRate(), clip.edits.pitchSemitones, pieces.pieces[seg.pieceIndex]);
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
        drawChannelWaveform(renderer, x0, bounds.y, x1 - x0, bounds.height, m_waveformPeaksL, tint, isClipHighlighted(clip.id),
                            stereo && !m_waveformPeaksR.empty() ? &m_waveformPeaksR : nullptr);
        if (static_cast<double>(seg.startTime) > visStart &&
            seg.startTime > 0) // the slice: a line where a piece begins
            renderer.fillRect({x0, bounds.y, 1.0f, bounds.height}, tint.withAlpha(0.55f));
    }
    return true;
}

} // namespace Audio
} // namespace Aestra
