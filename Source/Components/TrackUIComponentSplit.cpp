// © 2027 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Split by sound: its items in the clip menu, and the split clip on the track's own row, which is picked, dragged and
// deleted as the one clip it was. Folded it shows every sound's notes; open, the lanes under it do and it steps back.
#include "Commands/SplitBySound.h"
#include "NUIRenderer.h"
#include "SplitGroups.h"
#include "TimelineClipPaint.h"
#include "TrackManagerUI.h"
#include "TrackManagerUIInternal.h"
#include "TrackUIComponent.h"
#include "../AestraUI/Widgets/TrackColorPalette.h"

#include <algorithm>
#include <cmath>

namespace Aestra {
namespace Audio {

void TrackManagerUI::addSplitBySoundItems(AestraUI::NUIContextMenu& menu, PatternID pattern) {
    if (!m_trackManager) return;
    // With several clips picked, the patterns all of them play, first in the song first. Else the clicked clip's.
    std::vector<std::pair<double, PatternID>> played;
    m_clipSelection.forEachClip([&](const ClipInstanceID& id) {
        const auto* clip = m_trackManager->getPlaylistModel().getClip(id);
        if (clip) played.emplace_back(clip->startBeat, clip->patternId);
    });
    std::stable_sort(played.begin(), played.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<PatternID> patterns;
    for (const auto& [start, id] : played)
        if (std::find(patterns.begin(), patterns.end(), id) == patterns.end()) patterns.push_back(id);
    if (std::find(patterns.begin(), patterns.end(), pattern) == patterns.end()) patterns = {pattern};

    const auto split = [this](const std::vector<PatternID>& from, const std::vector<UnitID>& only) {
        const PlaylistLaneID lane = splitBySound(*m_trackManager, from, only);
        if (lane.isValid()) revealLane(lane); // rebuilds the rows, the one this menu belongs to with them
    };
    const auto sounds = soundsOf(*m_trackManager, pattern);
    if (std::none_of(patterns.begin(), patterns.end(), [&](PatternID id) { return soundsOf(*m_trackManager, id).size() > 1; })) return;
    menu.addSeparator();
    menu.addItem("Split by sound", [split, patterns]() { split(patterns, {}); });
    if (sounds.size() < 2) return;
    auto one = std::make_shared<AestraUI::NUIContextMenu>();
    for (const auto& sound : sounds) one->addItem(sound.name, [split, pattern, unit = sound.unit]() { split({pattern}, {unit}); });
    menu.addSubmenu("Split one sound out", one);
}

void TrackUIComponent::drawSplitClips(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& bounds, float controlAreaWidth) {
    const auto* lane = m_trackManager ? m_trackManager->getPlaylistModel().getLane(m_laneId) : nullptr;
    const Track* track = lane && !m_isNestedLane ? m_trackManager->getTrack(lane->trackId) : nullptr;
    if (!track || track->laneIds.size() < 2) return;
    const float gridStart = timelineGridStartX(bounds.x, controlAreaWidth);
    const AestraUI::NUIColor identity = ClipPaint::laneIdentity(m_trackManager, *lane);
    const bool light = AestraUI::NUIThemeManager::getInstance().getCurrentTheme().mode == 1;
    for (const auto& group : splitGroups(*m_trackManager, *track)) {
        const AestraUI::NUIRect full(gridStart + static_cast<float>(group.startBeat * m_pixelsPerBeat) - m_timelineScrollOffset,
                                     bounds.y + 2.0f, static_cast<float>(group.durationBeats * m_pixelsPerBeat), bounds.height - 4.0f);
        const float left = std::max(full.x, gridStart), right = std::min(full.right(), bounds.right());
        if (right <= left) continue;
        const AestraUI::NUIRect visible(left, full.y, right - left, full.height);
        m_splitClips.push_back({visible, group.clips});
        const bool picked = std::all_of(group.clips.begin(), group.clips.end(), [this](const auto& id) { return isClipHighlighted(id); });
        ClipPaint::paintBody(renderer, visible, identity, picked);
        const bool band = ClipPaint::showsHeaderBand(visible);
        if (band) {
            const std::string sounds = group.clips.size() > 1 ? ", " + std::to_string(group.clips.size()) + " sounds" : "";
            ClipPaint::paintHeaderBand(renderer, visible, identity, group.name + sounds, 9.5f);
        }
        if (m_trackCollapsed)
            ClipPaint::paintMiniPianoRoll(renderer, visible, full, band ? ClipPaint::headerBandHeight(visible.height) : 0.0f, m_pixelsPerBeat,
                                          group.notes, group.patternLength, group.sourceOffset, group.durationBeats,
                                          AestraUI::waveformInkTone(identity, picked, light));
        if (group.muted || !m_trackCollapsed) ClipPaint::paintMuted(renderer, visible); // open: the lanes below show it
        if (picked) ClipPaint::paintSelection(renderer, visible);
    }
}

const TrackUIComponent::SplitClip* TrackUIComponent::splitClipAt(const AestraUI::NUIPoint& point) const {
    for (const auto& [id, bounds] : m_allClipBounds)
        if (bounds.contains(point)) return nullptr;
    const auto hit = std::find_if(m_splitClips.rbegin(), m_splitClips.rend(), [&](const SplitClip& c) { return c.bounds.contains(point); });
    return hit == m_splitClips.rend() ? nullptr : &*hit;
}

void TrackUIComponent::openSplitLanes() {
    if (m_trackCollapsed && m_onExpandToggled) m_onExpandToggled();
}

bool TrackUIComponent::pressSplitClip(const AestraUI::NUIMouseEvent& event) {
    const bool leftPress = event.button == AestraUI::NUIMouseButton::Left;
    if (m_splitClips.empty() || (!leftPress && event.button != AestraUI::NUIMouseButton::Right)) return false;
    const SplitClip* hit = splitClipAt(event.position);
    auto* timeline = dynamic_cast<TrackManagerUI*>(getParent());
    if (!hit || !timeline) return false;
    const auto clips = hit->clips; // picking redraws, and that builds the list again
    const auto tool = timeline->getCurrentTool();
    if (leftPress && tool != PlaylistTool::Select && tool != PlaylistTool::Draw) {
        // The other tools work on one clip: they get the lanes to work on.
        openSplitLanes();
        return true;
    }
    const auto now = std::chrono::steady_clock::now();
    const bool sameSpot = m_splitClipPressedId == clips.front() && std::abs(event.position.x - m_splitClipPressedAt.x) < 6.0f &&
                          std::abs(event.position.y - m_splitClipPressedAt.y) < 6.0f;
    const bool again = leftPress && sameSpot && (event.doubleClick || now - m_splitClipPressed < std::chrono::milliseconds(400));
    m_splitClipPressedId = clips.front();
    m_splitClipPressedAt = event.position;
    m_splitClipPressed = leftPress && !again ? now : std::chrono::steady_clock::time_point{};
    const bool add = leftPress && (event.modifiers & AestraUI::NUIModifiers::Shift);
    timeline->selectClips(clips, add ? TrackSelectionIntent::Add : TrackSelectionIntent::Replace);
    if (!leftPress) {
        if (timeline->rightClickDeletes() && !(event.modifiers & AestraUI::NUIModifiers::Shift)) timeline->deleteSelectedClip();
        else showSplitClipMenu(event.position);
        return true;
    }
    if (again) {
        if (m_onExpandToggled) m_onExpandToggled(); // opens the lanes, or closes them; rebuilds the rows, this one too
        return true;
    }
    if (!add) {
        m_clipDragPotential = true;
        m_clipDragStartPos = event.position;
        m_activeClipId = clips.front();
    }
    return true;
}

void TrackUIComponent::showSplitClipMenu(const AestraUI::NUIPoint& position) {
    auto* timeline = dynamic_cast<TrackManagerUI*>(getParent());
    if (!timeline) return;
    detachContextMenu(m_clipRoutingMenu);
    m_clipRoutingMenu = std::make_shared<AestraUI::NUIContextMenu>();
    m_clipRoutingMenu->setOnHide([this, weakSelf = weak_from_this()]() {
        if (!weakSelf.expired()) detachContextMenu(m_clipRoutingMenu);
    });
    const auto add = [this](const std::string& label, const std::string& shortcut, std::function<void()> action) {
        auto item = std::make_shared<AestraUI::NUIContextMenuItem>(label);
        item->setShortcut(shortcut);
        item->setOnClick(std::move(action));
        m_clipRoutingMenu->addItem(item);
    };
    if (m_onExpandToggled) {
        add(m_trackCollapsed ? "Open the lanes" : "Close the lanes", "", [toggle = m_onExpandToggled]() { toggle(); });
        m_clipRoutingMenu->addSeparator();
    }
    add("Cut", "Ctrl+X", [timeline]() { timeline->cutSelectedClip(); });
    add("Copy", "Ctrl+C", [timeline]() { timeline->copySelectedClip(); });
    add("Duplicate", "Ctrl+D", [timeline]() { timeline->duplicateSelectedClip(); });
    m_clipRoutingMenu->addSeparator();
    add("Delete", "Delete", [timeline]() { timeline->deleteSelectedClip(); });
    attachAndShowContextMenu(this, m_clipRoutingMenu, position);
}

} // namespace Audio
} // namespace Aestra
