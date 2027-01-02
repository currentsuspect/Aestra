// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Clips that share a pattern and clips that lie on top of each other (ClipStack.h): the chain and the number on the name
// strip, the number's menu, and which clip is on top. Kept out of TrackUIComponent.cpp, which is full.
#include "ClipStack.h"
#include "Commands/MoveClipToNewLane.h"
#include "NUIRenderer.h"
#include "TimelineClipPaint.h"
#include "TrackManager.h"
#include "TrackManagerUI.h"
#include "TrackManagerUIInternal.h"
#include "TrackUIComponent.h"

#include <algorithm>
#include <limits>

namespace Aestra {
namespace Audio {

bool TrackUIComponent::isClipLit(const ClipInstance& clip) const {
    return isClipHighlighted(clip.id) || (m_linkedClips && m_linkedClips->changesWithPicked(clip));
}

std::vector<const ClipInstance*> TrackUIComponent::orderClips(const std::vector<ClipInstance>& clips) {
    auto order = ClipStack::drawOrder(clips, [this](const ClipInstanceID& id) { return isClipHighlighted(id); });
    m_clipOrder.clear();
    for (const auto* clip : order) m_clipOrder.push_back(clip->id);
    const float room = ClipPaint::kStackNumberWidth + 20.0f; // the menu's slot and a gap
    m_stackMarks = ClipStack::marks(order, m_pixelsPerBeat > 0.0f ? room / m_pixelsPerBeat : 0.0);
    m_stackNumberRects.clear();
    return order;
}

std::vector<std::pair<ClipInstanceID, AestraUI::NUIRect>> TrackUIComponent::clipsTopDown() const {
    std::vector<std::pair<ClipInstanceID, AestraUI::NUIRect>> out;
    for (auto id = m_clipOrder.rbegin(); id != m_clipOrder.rend(); ++id)
        if (const auto it = m_allClipBounds.find(*id); it != m_allClipBounds.end()) out.emplace_back(*it);
    return out;
}

AestraUI::NUIRect TrackUIComponent::stackNumberRect(const AestraUI::NUIRect& visible, const ClipInstance& clip, const StackMark& mark) const {
    const auto full = m_allClipBounds.find(clip.id);
    if (mark.carrier != clip.id || full == m_allClipBounds.end() || !ClipPaint::showsHeaderBand(visible)) return {};
    const float end = full->second.x + static_cast<float>((mark.endBeat - clip.startBeat) * m_pixelsPerBeat);
    if (mark.partial && end > visible.right() + 1.0f) return {}; // the overlap starts off screen
    return ClipPaint::stackNumberSlot(visible, std::min(end, visible.right()));
}

// Where the name must stop: at the number, or where a clip that starts later covers this one.
float TrackUIComponent::clipLabelRight(const ClipInstance& clip, const AestraUI::NUIRect& visible) const {
    const auto full = m_allClipBounds.find(clip.id);
    const auto* lane = m_trackManager ? m_trackManager->getPlaylistModel().getLane(m_laneId) : nullptr;
    if (full == m_allClipBounds.end() || !lane) return std::numeric_limits<float>::max();
    double covered = clip.endBeat();
    for (const auto& other : lane->clips)
        if (other.id != clip.id && other.startBeat > clip.startBeat) covered = std::min(covered, other.startBeat);
    float right = full->second.x + static_cast<float>((covered - clip.startBeat) * m_pixelsPerBeat);
    for (const auto& mark : m_stackMarks)
        if (const auto number = stackNumberRect(visible, clip, mark); number.width > 0.0f) right = std::min(right, number.x);
    return right;
}

void TrackUIComponent::drawClipMarks(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& visible, const ClipInstance& clip) {
    if (!isClipHighlighted(clip.id) && isClipLit(clip)) ClipPaint::paintTwin(renderer, visible, resolveClipDisplayColor(clip));
    for (size_t i = 0; i < m_stackMarks.size(); ++i) {
        const AestraUI::NUIRect number = stackNumberRect(visible, clip, m_stackMarks[i]);
        if (number.width <= 0.0f) continue;
        m_stackNumberRects[i] = number;
        ClipPaint::paintStackNumber(renderer, number, m_stackMarks[i].clips.size());
    }
}

const StackMark* TrackUIComponent::stackNumberAt(const AestraUI::NUIPoint& point) const {
    if (m_playlistMode == PlaylistMode::Automation || m_stackNumberRects.empty()) return nullptr;
    for (const auto& [clipId, bounds] : clipsTopDown()) {
        if (!bounds.contains(point)) continue;
        for (const auto& [index, rect] : m_stackNumberRects)
            if (index < m_stackMarks.size() && m_stackMarks[index].carrier == clipId && rect.contains(point)) return &m_stackMarks[index];
        return nullptr; // a clip on top covers whatever number lies under it
    }
    return nullptr;
}

ClipInstanceID TrackUIComponent::clipMenuAt(const AestraUI::NUIPoint& point) const {
    const auto hit = [&](const ClipInstanceID& clipId) {
        const auto glyph = m_clipMenuGlyphRects.find(clipId);
        return glyph != m_clipMenuGlyphRects.end() && clipMenuHitRect(glyph->second).contains(point);
    };
    for (const auto& [clipId, bounds] : clipsTopDown())
        if (bounds.contains(point)) return hit(clipId) ? clipId : ClipInstanceID{}; // the clip that shows there, no other
    for (const auto& [clipId, glyph] : m_clipMenuGlyphRects)
        if (hit(clipId)) return clipId;
    return ClipInstanceID{};
}

std::string TrackUIComponent::clipDisplayName(const ClipInstance& clip) const {
    const auto* pattern = m_trackManager ? m_trackManager->getPatternManager().getPattern(clip.patternId) : nullptr;
    if (pattern && (pattern->isAudio() || clip.name.empty())) return pattern->name;
    return clip.name.empty() ? "Clip" : clip.name;
}

std::vector<const ClipInstance*> TrackUIComponent::stackedClips(const StackMark& mark) const {
    std::vector<const ClipInstance*> out;
    if (!m_trackManager) return out;
    for (const auto& id : mark.clips)
        if (const auto* clip = m_trackManager->getPlaylistModel().getClip(id)) out.push_back(clip);
    return out;
}

std::string TrackUIComponent::stackHint(const StackMark& mark, bool names) const {
    const auto clips = stackedClips(mark);
    if (clips.size() < 2) return {};
    std::string text = std::to_string(clips.size()) + " clips here";
    size_t playing = 0;
    for (size_t i = clips.size(); i-- > 0;) { // top first, as the menu lists them
        if (names) text += (i + 1 == clips.size() ? ": " : ", ") + clipDisplayName(*clips[i]);
        playing += clips[i]->edits.muted ? 0 : 1;
    }
    if (playing == clips.size()) return text + (playing == 2 ? ". Both play." : ". All play.");
    return text + ". " + std::to_string(playing) + (playing == 1 ? " plays." : " play.");
}

bool TrackUIComponent::pressStackNumber(const AestraUI::NUIPoint& point) {
    const StackMark* mark = stackNumberAt(point);
    if (!mark) return false;
    const auto clips = stackedClips(*mark);
    if (clips.size() < 2) return false;

    detachContextMenu(m_clipRoutingMenu);
    m_clipRoutingMenu = std::make_shared<AestraUI::NUIContextMenu>();
    m_clipRoutingMenu->setOnHide([this, weakSelf = weak_from_this()]() {
        if (!weakSelf.expired()) detachContextMenu(m_clipRoutingMenu);
    });
    const auto add = [this](const std::string& label, const std::string& note, std::function<void()> action) {
        auto item = std::make_shared<AestraUI::NUIContextMenuItem>(label);
        if (!note.empty()) item->setNote(note);
        if (action) item->setOnClick(std::move(action));
        else item->setEnabled(false);
        m_clipRoutingMenu->addItem(item);
    };

    add(stackHint(*mark, false), "", nullptr);
    const ClipInstance& top = *clips.back();
    const auto* lane = m_trackManager->getPlaylistModel().getLane(m_laneId);
    const ClipInstanceID copy = lane ? ClipStack::copyUnder(clips, lane->clips) : ClipInstanceID{};
    auto* timeline = dynamic_cast<TrackManagerUI*>(getParent());
    for (size_t i = clips.size(); i-- > 0;) {
        const ClipInstanceID id = clips[i]->id;
        std::string note = i + 1 == clips.size() ? "on top" : (id == copy ? "under it, the same" : "under it");
        if (clips[i]->edits.muted) note += ", muted";
        add(clipDisplayName(*clips[i]), note, [timeline, id]() {
            if (timeline) timeline->pickClip(id); // a choice, not a press: it does not wait for a drag of the whole selection
        });
    }
    m_clipRoutingMenu->addSeparator();
    const Track* track = lane && lane->trackId != 0 ? m_trackManager->getTrack(lane->trackId) : nullptr;
    if (track && !track->compLaneId.isValid() && timeline) // a comp plays its picked takes: a new lane would be silent
        add("Move to a new lane", "", [manager = m_trackManager, timeline, id = top.id, name = clipDisplayName(top)]() {
            const PlaylistLaneID laneId = moveClipToNewLane(*manager, id, name);
            if (laneId.isValid()) timeline->revealLane(laneId); // rebuilds the rows, this one with them
        });
    if (copy.isValid())
        add("Remove the copy", "", [this, copy, point]() {
            if (m_onClipDeletedCallback) m_onClipDeletedCallback(this, copy, point);
        });
    attachAndShowContextMenu(this, m_clipRoutingMenu, point);
    return true;
}

} // namespace Audio
} // namespace Aestra
