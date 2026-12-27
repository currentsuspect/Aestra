// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// V82-T2 (canvas-2 board 7): a project can hold a run of untouched numbered tracks (older saved ones have forty or
// fifty). They are in view until the producer presses "hide empty tracks" under the last track; then all but the first
// fold into that row, "31 empty tracks · show", and the header counts them. Adding a track brings them back into view.
// Only tracks nobody has touched fold: no clips, no automation, the default "Track N" name, one lane. A renamed or
// used track always shows.
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../../AestraUI/Graphics/ButtonShape.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "TimelineFold.h"
#include "TrackManager.h"
#include "TrackManagerUI.h"

#include <algorithm>
#include <functional>
#include <string>

#include <functional>
#include <functional>
#include <string>

namespace Aestra {
namespace Audio {

bool TrackManagerUI::isFoldableEmptyLane(const PlaylistLane& lane, size_t laneCountOfItsTrack) const {
    return isUntouchedTrackLane(lane, laneCountOfItsTrack); // TimelineFold.h
}

PlaylistLaneID TrackManagerUI::firstFoldedEmptyLane() const {
    // Same walk as refreshTracks: playlist order, each owned track once by its first lane. The first untouched track
    // wins whether it is in view (a new project's one track) or folded away, so a drop below the rows fills it.
    if (!m_trackManager)
        return {};
    auto& playlist = m_trackManager->getPlaylistModel();
    for (size_t i = 0; i < playlist.getLaneCount(); ++i) {
        const auto laneId = playlist.getLaneId(i);
        // A sound still loading has its track already: the next one of the same drop landed on top of it.
        if (std::any_of(m_pendingImports.begin(), m_pendingImports.end(), [&](const PendingImport& p) { return p.laneId == laneId; }))
            continue;
        const auto* lane = playlist.getLane(laneId);
        const auto* track = lane && lane->trackId != 0 ? m_trackManager->getTrack(lane->trackId) : nullptr;
        if (track && !track->laneIds.empty() && track->laneIds.front() == laneId &&
            isFoldableEmptyLane(*lane, track->laneIds.size()))
            return laneId;
    }
    return {};
}

// Below the last track the timeline ends: the ground drops, the grid stops and nothing looks like a row. The button for
// the empty tracks used to sit in a row shaped like a track, so a producer looking only at the grid would drop a clip on
// it (owner, 2026-12-22). A drop here is still taken, and renderDropPreview shows the track it will land on.
void TrackManagerUI::renderTracksEnd(AestraUI::NUIRenderer& renderer, float viewportBottom) {
    if (m_foldedRowRect.isEmpty() || m_foldedRowRect.y >= viewportBottom)
        return;
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const bool light = theme.getColor("timelineBed").g > 0.5f;
    // On a light theme the ground is the theme's own deeper paper and its brown shade: black over cream turned it a cool grey.
    const AestraUI::NUIColor shadow = light ? theme.getColor("shadow") : AestraUI::NUIColor::black();
    const float width = getBounds().right() - m_foldedRowRect.x;
    const AestraUI::NUIRect ground(m_foldedRowRect.x, m_foldedRowRect.y, width, viewportBottom - m_foldedRowRect.y);
    renderer.fillRect(ground, theme.getColor(light ? "surfaceTertiary" : "timelineBed"));
    if (!light) renderer.fillRect(ground, shadow.withAlpha(0.24f));
    renderer.fillRectGradient({ground.x, ground.y, ground.width, std::min(10.0f, ground.height)},
                              shadow.withAlpha(light ? 0.10f : 0.30f), shadow.withAlpha(0.0f), true);

    if (m_foldedToggleRect.isEmpty())
        return;
    const bool hide = emptyTracksRow(m_showEmptyTracks, m_foldableEmptyTracks) == EmptyTracksRow::Hide;
    const std::string label = std::string(hide ? "Hide " : "Show ") + std::to_string(m_foldableEmptyTracks) +
                              (m_foldableEmptyTracks == 1 ? " empty track" : " empty tracks");
    renderer.fillRoundedRect(m_foldedToggleRect, AestraUI::buttonRadius(m_foldedToggleRect.height),
                             theme.getColor(light ? "backgroundSecondary" : "surfaceTertiary"));
    renderer.drawTextCentered(label, m_foldedToggleRect, theme.getFontSize("s"), theme.getColor("textSecondary"));
}

void TrackManagerUI::layoutFoldButton() {
    m_foldedToggleRect = {};
    if (m_foldedRowRect.isEmpty() || emptyTracksRow(m_showEmptyTracks, m_foldableEmptyTracks) == EmptyTracksRow::None)
        return;
    const float controlsW = AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth;
    constexpr float kMargin = 12.0f, kHeight = 24.0f;
    m_foldedToggleRect = {m_foldedRowRect.x + kMargin, m_foldedRowRect.y + kMargin, std::max(0.0f, controlsW - 2.0f * kMargin), kHeight};
}

bool TrackManagerUI::handleFoldedRowMouse(const AestraUI::NUIMouseEvent& event) {
    if (!event.pressed || event.button != AestraUI::NUIMouseButton::Left)
        return false;
    if (m_foldedToggleRect.isEmpty() || !m_foldedToggleRect.contains(event.position))
        return false;
    m_showEmptyTracks = !m_showEmptyTracks;
    refreshTracks();
    layoutTracks();
    invalidateCache();
    setDirty(true);
    return true;
}

size_t TrackManagerUI::trackListKey() const {
    if (!m_trackManager) return 0;
    size_t key = 1469598103934665603ull;
    const auto mix = [&key](size_t v) { key = (key ^ v) * 1099511628211ull; };
    m_trackManager->getPlaylistModel().withLanes([&](const std::vector<PlaylistLane>& lanes) {
        for (const auto& lane : lanes) {
            mix(static_cast<size_t>(lane.id.low));
            mix(static_cast<size_t>(lane.id.high));
            mix(static_cast<size_t>(lane.trackId));
            mix(std::hash<std::string>{}(lane.name));
        }
        return 0;
    });
    return key;
}

void TrackManagerUI::refreshTracksIfChanged() {
    if (m_needsTrackRefresh || !m_trackManager || trackListKey() == m_builtTrackListKey) return;
    // A track that just arrived is empty: show it rather than add it to the folded row, as + Track does.
    if (m_trackManager->getPlaylistModel().getLaneCount() > m_builtLaneCount) m_showEmptyTracks = true;
    m_needsTrackRefresh = true;
}

} // namespace Audio
} // namespace Aestra
