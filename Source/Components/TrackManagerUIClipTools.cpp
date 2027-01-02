// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Stretch, Brush, Slip and Erase: the second half of the timeline's tool switch (owner, 26 Dec 2026: at the top, with
// Select, Draw, Split and Mute), with Keep pitch. How to use one is in its tooltip, not in the row. What each does to a clip
// is in ClipToolEdits.h; this is the pointer and the picture. Nothing is changed until the button comes up, except Slip,
// which moves the sound in the clip as you drag so you can see it, and commits once at the end.
#include "TrackManagerUI.h"
#include "../../AestraUI/Core/NUIAppIcons.h"

#include "../AestraUI/Base/NUIIcon.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Platform/NUIPlatformBridge.h"
#include "Commands/AddClipCommand.h"
#include "Commands/ClipToolEdits.h"
#include "Commands/MacroCommand.h"
#include "Commands/RemoveClipCommand.h"
#include "TrackManagerUIInternal.h"
#include "TrackUIComponent.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Aestra {
namespace Audio {

namespace {
constexpr int kKeepPitch = 4; // m_clipToolHover

struct ClipTool {
    PlaylistTool tool;
    const char* name;
    const char* tip;
    const char* svg;
};

const std::array<ClipTool, 4>& clipTools() {
    static const std::array<ClipTool, 4> tools{{
        {PlaylistTool::Stretch, "Stretch", "Stretch (5)\nDrag an audio clip's end to make it longer or shorter",
         AestraUI::Icons::kStretch},
        {PlaylistTool::Brush, "Brush", "Brush (6)\nDrag a clip along its track to repeat it",
         AestraUI::Icons::kPaint},
        {PlaylistTool::Slip, "Slip", "Slip (7)\nDrag inside a clip to move its sound",
         AestraUI::Icons::kSlip},
        {PlaylistTool::Erase, "Erase", "Erase (8)\nClick or drag over clips to remove them",
         AestraUI::Icons::kErase},
    }};
    return tools;
}

/// "4 bars", "1 bar", "2.5 beats": a length as a producer says it.
std::string lengthText(double beats, int beatsPerBar) {
    const double bars = beats / std::max(1, beatsPerBar);
    const bool inBars = std::abs(bars - std::round(bars)) < 0.005 && bars >= 0.995;
    const double value = inBars ? bars : beats;
    char text[32];
    std::snprintf(text, sizeof text, "%.2f", value);
    std::string number = text;
    number.erase(number.find_last_not_of('0') + 1);
    if (number.back() == '.') number.pop_back();
    return number + (inBars ? " bar" : " beat") + (number == "1" ? "" : "s");
}
} // namespace

int TrackManagerUI::clipToolIndexOf(PlaylistTool tool) {
    for (size_t i = 0; i < clipTools().size(); ++i)
        if (clipTools()[i].tool == tool) return static_cast<int>(i);
    return -1;
}

const char* TrackManagerUI::clipToolName(PlaylistTool tool) {
    const int i = clipToolIndexOf(tool);
    return i < 0 ? "" : clipTools()[static_cast<size_t>(i)].name;
}

void TrackManagerUI::renderClipToolButtons(AestraUI::NUIRenderer& renderer) {
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const float size = theme.getFontSize("s");
    const auto text = theme.getColor("textPrimary"), muted = theme.getColor("textMuted");
    const int active = clipToolIndexOf(m_currentTool);
    constexpr float kGlyph = 16.0f;
    for (int i = 0; i < 4; ++i) {
        const auto& r = m_clipToolBounds[static_cast<size_t>(i)];
        auto& icon = m_clipToolIcons[static_cast<size_t>(i)];
        if (!icon) icon = std::make_shared<AestraUI::NUIIcon>(clipTools()[static_cast<size_t>(i)].svg);
        icon->setIconSize(kGlyph, kGlyph);
        icon->setBounds({std::round(r.x + (r.width - kGlyph) * 0.5f), std::round(r.y + (r.height - kGlyph) * 0.5f), kGlyph, kGlyph});
        icon->setColor(i == active || i == m_clipToolHover ? text : muted);
        icon->onRender(renderer);
    }
    if (m_keepPitchBounds.width <= 0.0f) return;

    // In the row's free middle, so nothing moves when Stretch is picked.
    const auto& r = m_keepPitchBounds;
    renderer.drawText("Keep pitch", {r.x, renderer.calculateTextY(r, size)}, size,
                      m_stretchKeepsPitch || m_clipToolHover == kKeepPitch ? text : muted);
    const AestraUI::NUIRect sw(r.right() - 28.0f, std::round(r.y + (r.height - 15.0f) * 0.5f), 28.0f, 15.0f);
    renderer.fillRoundedRect(sw, 7.5f, theme.getColor(m_stretchKeepsPitch ? "primary" : "surfaceRaised"));
    renderer.fillCircle({m_stretchKeepsPitch ? sw.right() - 7.5f : sw.x + 7.5f, sw.y + 7.5f}, 5.0f,
                        m_stretchKeepsPitch ? theme.getColor("textOnPrimary") : muted);
}

bool TrackManagerUI::handleClipToolMouse(const AestraUI::NUIMouseEvent& event) {
    int over = -1;
    for (int i = 0; i < 4; ++i)
        if (m_clipToolBounds[static_cast<size_t>(i)].contains(event.position)) over = i;
    if (m_keepPitchBounds.contains(event.position)) over = kKeepPitch;
    if (over != m_clipToolHover && !event.cursorCaptured) {
        m_clipToolHover = over;
        if (over >= 0)
            showRemoteTooltip(over == kKeepPitch ? "Keep pitch\nOff: slower is lower, like tape"
                                                 : clipTools()[static_cast<size_t>(over)].tip,
                              over == kKeepPitch ? m_keepPitchBounds : m_clipToolBounds[static_cast<size_t>(over)], this);
        else if (!m_selectToolHovered && !m_paintToolHovered && !m_splitToolHovered && !m_muteToolHovered)
            hideRemoteTooltip(this); // straight from Stretch onto Mute, the tooltip is already Mute's
        AestraUI::NUIComponent::setDirty(true);
    }
    if (!event.pressed || over < 0) return false;
    if (event.button != AestraUI::NUIMouseButton::Left) return true;
    if (over == kKeepPitch) {
        m_stretchKeepsPitch = !m_stretchKeepsPitch;
        AestraUI::NUIComponent::setDirty(true);
    } else {
        setCurrentTool(clipTools()[static_cast<size_t>(over)].tool);
    }
    return true;
}

bool TrackManagerUI::beginClipToolStroke(const AestraUI::NUIMouseEvent& event) {
    // Draw's right button is the rubber for as long as it is down (owner, 29 Dec 2026). Shift is the clip's menu.
    if (m_currentTool == PlaylistTool::Paint && !m_rubberHeld && event.pressed && event.button == AestraUI::NUIMouseButton::Right &&
        !(event.modifiers & AestraUI::NUIModifiers::Shift)) {
        m_currentTool = PlaylistTool::Erase;
        m_rubberHeld = true;
        if (beginClipToolStroke(event)) return true;
        m_currentTool = PlaylistTool::Paint; // not on a track
        m_rubberHeld = false;
        return false;
    }
    if (clipToolIndexOf(m_currentTool) < 0 || !event.pressed || !m_trackManager ||
        event.button != (m_rubberHeld ? AestraUI::NUIMouseButton::Right : AestraUI::NUIMouseButton::Left))
        return false;
    const AestraUI::NUIRect bounds = getBounds();
    const float gridX = timelineGridStartX(bounds.x, AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth);
    if (event.position.x < gridX || event.position.y < bounds.y + kTimelineTimeBandHeight) return false;

    auto& playlist = m_trackManager->getPlaylistModel();
    for (const auto& row : m_trackUIComponents) {
        if (!row || !row->isVisible() || row->isAutomationRow() || row->getPlaylistMode() == PlaylistMode::Automation ||
            !row->getBounds().contains(event.position))
            continue;
        ClipToolStroke stroke;
        stroke.lane = row->getLaneId();
        stroke.row = row->getBounds();
        stroke.pressBeat = stroke.beat = gridOffsetToBeat(event.position.x - gridX);
        const ClipInstance* clip = nullptr;
        for (const auto& [id, rect] : row->getAllClipBounds())
            if (rect.contains(event.position)) clip = playlist.getClip(id);
        const auto* split = clip ? nullptr : row->splitClipAt(event.position);
        if (split && m_currentTool != PlaylistTool::Erase) { // the other tools work on one sound: they get the lanes
            row->openSplitLanes();
            return true; // the rows were rebuilt
        }

        if (m_currentTool == PlaylistTool::Brush) {
            if (!clip && !canPaintClip()) return true; // nothing to paint with: the tooltip says how to use it
            stroke.clip = clip ? *clip : paintSource();
            stroke.from = clip ? clip->startBeat : snapPlacementToGrid(stroke.pressBeat);
        } else if (clip) {
            stroke.clip = *clip;
            stroke.leftEnd = stroke.pressBeat < clip->startBeat + clip->durationBeats * 0.5;
            if (m_currentTool == PlaylistTool::Erase) stroke.crossed.push_back(clip->id);
        } else if (split) {
            stroke.crossed = split->clips; // it goes as the one clip it was
        } else if (m_currentTool != PlaylistTool::Erase) {
            return true; // empty grid is still the tool's: a miss must not start a marquee
        }
        stroke.audio = clip && playlist.isAudioClip(*clip);
        stroke.active = true;
        stroke.last = event.position;
        m_stroke = std::move(stroke);
        if (m_window) m_window->setMouseCapture(true);
        AestraUI::NUIComponent::setDirty(true);
        return true;
    }
    return false;
}

void TrackManagerUI::continueClipToolStroke(const AestraUI::NUIMouseEvent& event) {
    const float gridX = timelineGridStartX(getBounds().x, AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().trackControlsWidth);
    m_stroke.beat = gridOffsetToBeat(event.position.x - gridX);
    if (m_currentTool == PlaylistTool::Erase) {
        // Everything on the line from the last place the pointer was seen, or a fast sweep would jump over short clips.
        const AestraUI::NUIPoint a = m_stroke.last, b = event.position;
        m_stroke.last = b;
        const float top = getBounds().y + kTimelineTimeBandHeight; // rows scrolled under the ruler are not swept
        for (const auto& row : m_trackUIComponents) {
            if (!row || !row->isVisible() || row->isAutomationRow() || row->getPlaylistMode() == PlaylistMode::Automation) continue;
            const auto* lane = m_trackManager->getPlaylistModel().getLane(row->getLaneId());
            const AestraUI::NUIRect r = row->getBounds();
            const float y0 = std::max(r.y, top), y1 = r.bottom();
            if (!lane || std::max(a.y, b.y) < y0 || std::min(a.y, b.y) >= y1) continue;
            const auto xAt = [&](float y) { return a.y == b.y ? b.x : a.x + (b.x - a.x) * (std::clamp(y, std::min(a.y, b.y), std::max(a.y, b.y)) - a.y) / (b.y - a.y); };
            const float xa = a.y == b.y ? a.x : xAt(y0), xb = xAt(y1);
            const double from = gridOffsetToBeat(std::max(gridX, std::min(xa, xb)) - gridX);
            const double to = gridOffsetToBeat(std::max(xa, xb) - gridX);
            for (const auto& clip : lane->clips)
                if (clip.startBeat <= to && clip.endBeat() > from &&
                    std::find(m_stroke.crossed.begin(), m_stroke.crossed.end(), clip.id) == m_stroke.crossed.end())
                    m_stroke.crossed.push_back(clip.id);
            for (const auto& split : row->splitClips()) {
                if (split.bounds.x > std::max(xa, xb) || split.bounds.right() <= std::max(gridX, std::min(xa, xb))) continue;
                for (const auto& id : split.clips)
                    if (std::find(m_stroke.crossed.begin(), m_stroke.crossed.end(), id) == m_stroke.crossed.end()) m_stroke.crossed.push_back(id);
            }
        }
    } else if (m_currentTool == PlaylistTool::Slip) {
        // Seen as it is dragged; the audio follows on release, when it is committed.
        auto* clip = m_trackManager->getPlaylistModel().getClip(m_stroke.clip.id);
        const double by = m_stroke.beat - m_stroke.pressBeat;
        const auto to = clip ? ClipTools::slip(*m_trackManager, m_stroke.clip, m_stroke.audio ? by : snapBeatToGrid(by)) : std::nullopt;
        if (to) {
            clip->sourceOffsetSeconds = to->seconds;
            clip->sourceOffset = to->beats;
            invalidateCache();
        }
    }
    AestraUI::NUIComponent::setDirty(true);
    if (event.released && event.button == (m_rubberHeld ? AestraUI::NUIMouseButton::Right : AestraUI::NUIMouseButton::Left))
        endClipToolStroke(!event.synthetic); // synthetic: focus was lost
}

void TrackManagerUI::endClipToolStroke(bool commit) {
    const ClipToolStroke stroke = std::move(m_stroke);
    m_stroke = ClipToolStroke{};
    const PlaylistTool tool = m_currentTool;
    if (m_rubberHeld) {
        m_rubberHeld = false;
        m_currentTool = PlaylistTool::Paint;
        m_rubberShown = 0.4;
    }
    if (m_window) m_window->setMouseCapture(false);
    AestraUI::NUIComponent::setDirty(true);
    if (!m_trackManager) return;
    auto& tracks = *m_trackManager;
    auto& playlist = tracks.getPlaylistModel();
    const double by = stroke.beat - stroke.pressBeat;

    switch (tool) {
    case PlaylistTool::Slip:
        if (auto* clip = playlist.getClip(stroke.clip.id)) {
            clip->sourceOffsetSeconds = stroke.clip.sourceOffsetSeconds; // back, so the command sees the whole move
            clip->sourceOffset = stroke.clip.sourceOffset;
            invalidateCache();
        }
        if (!commit || !ClipTools::slipClip(tracks, stroke.clip.id, stroke.audio ? by : snapBeatToGrid(by))) return;
        break;
    case PlaylistTool::Stretch: {
        const double end = stroke.leftEnd ? stroke.clip.startBeat : stroke.clip.endBeat();
        // A press with no drag must not snap the clip to the grid.
        if (!commit || std::abs(by * m_pixelsPerBeat) < 3.0 ||
            !ClipTools::stretchClip(tracks, stroke.clip.id, stroke.leftEnd, snapBeatToGrid(end + by), m_stretchKeepsPitch))
            return;
        break;
    }
    case PlaylistTool::Brush: {
        const auto* lane = playlist.getLane(stroke.lane);
        if (!commit || !lane) return;
        auto macro = std::make_shared<MacroCommand>("Brush Clips");
        const auto starts = ClipTools::brushStarts(lane->clips, stroke.clip.durationBeats, stroke.from, stroke.beat);
        for (const double start : starts) {
            ClipInstance copy = stroke.clip;
            copy.id = ClipInstanceID::generate();
            copy.startBeat = start;
            copy.edits.crossfadeFrom = ClipInstanceID{}; // it names a clip the copy does not touch
            macro->addCommand(std::make_shared<AddClipCommand>(playlist, stroke.lane, copy));
        }
        if (starts.empty()) return;
        tracks.getCommandHistory().pushAndExecute(macro);
        break;
    }
    case PlaylistTool::Erase: {
        if (!commit || stroke.crossed.empty()) return;
        auto macro = std::make_shared<MacroCommand>(stroke.crossed.size() == 1 ? "Erase Clip" : "Erase Clips");
        for (const auto& id : stroke.crossed) macro->addCommand(std::make_shared<RemoveClipCommand>(playlist, id));
        tracks.getCommandHistory().pushAndExecute(macro);
        clearClipSelection(); // it may name a clip that is gone
        m_selectedClipId = ClipInstanceID{};
        break;
    }
    default: return;
    }
    clipToolChangedSong();
}

void TrackManagerUI::clipToolChangedSong() {
    // Heard at once while playing: patterns come from the scheduler's set, audio from the graph.
    m_trackManager->refreshTimelinePatternInstances();
    m_trackManager->requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
    refreshTracks();
    invalidateCache();
    scheduleTimelineMinimapRebuild();
}

void TrackManagerUI::renderClipToolStroke(AestraUI::NUIRenderer& renderer) {
    if (!m_stroke.active || !m_trackManager) return;
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const AestraUI::NUIRect bounds = getBounds();
    const float gridX = timelineGridStartX(bounds.x, theme.getLayoutDimensions().trackControlsWidth);
    const float top = bounds.y + kTimelineTimeBandHeight;
    const AestraUI::NUIRect grid(gridX, top, std::max(0.0f, bounds.right() - kTimelineScrollbarWidth - gridX),
                                 std::max(0.0f, bounds.bottom() - top));
    if (grid.isEmpty()) return;
    const auto ghost = theme.getColor("selectionFill"), text = theme.getColor("textPrimary");
    const auto span = [&](double start, double beats) {
        return AestraUI::NUIRect(gridX + beatToGridOffset(start), m_stroke.row.y + 1.0f,
                                 static_cast<float>(beats * m_pixelsPerBeat), m_stroke.row.height - 2.0f);
    };
    std::string label;
    AestraUI::NUIRect at;
    renderer.setClipRect(grid);
    if (m_currentTool == PlaylistTool::Stretch) {
        if (!m_stroke.audio) {
            at = span(m_stroke.clip.startBeat, m_stroke.clip.durationBeats);
            label = "Stretch works on audio clips";
        } else {
            const double end = m_stroke.leftEnd ? m_stroke.clip.startBeat : m_stroke.clip.endBeat();
            const bool moved = std::abs((m_stroke.beat - m_stroke.pressBeat) * m_pixelsPerBeat) >= 3.0;
            const auto to = ClipTools::stretch(m_stroke.clip, m_stroke.leftEnd,
                                               moved ? snapBeatToGrid(end + m_stroke.beat - m_stroke.pressBeat) : end,
                                               m_stretchKeepsPitch, m_trackManager->getPlaylistModel().getBPM());
            at = span(to.startBeat, to.beats);
            renderer.fillRect(at, ghost.withAlpha(0.56f));
            renderer.fillRect({m_stroke.leftEnd ? at.x : at.right() - 2.0f, at.y, 2.0f, at.height}, text);
            label = lengthText(m_stroke.clip.durationBeats, m_beatsPerBar) + " \xe2\x86\x92 " + lengthText(to.beats, m_beatsPerBar);
        }
    } else if (m_currentTool == PlaylistTool::Brush) {
        const auto* lane = m_trackManager->getPlaylistModel().getLane(m_stroke.lane);
        if (lane)
            for (const double start :
                 ClipTools::brushStarts(lane->clips, m_stroke.clip.durationBeats, m_stroke.from, m_stroke.beat)) {
                const AestraUI::NUIRect r = span(start, m_stroke.clip.durationBeats);
                renderer.fillRoundedRect({r.x + 0.5f, r.y, std::max(1.0f, r.width - 1.0f), r.height}, 3.0f, ghost.withAlpha(0.72f));
            }
    } else if (m_currentTool == PlaylistTool::Slip && m_stroke.audio) {
        // Where the sound cannot go further, say so: a drag that moves nothing looks broken.
        const auto* now = m_trackManager->getPlaylistModel().getClip(m_stroke.clip.id);
        const auto first = ClipTools::slip(*m_trackManager, m_stroke.clip, 1.0e6), last = ClipTools::slip(*m_trackManager, m_stroke.clip, -1.0e6);
        at = span(m_stroke.clip.startBeat, m_stroke.clip.durationBeats);
        if (now && first && last) {
            if (last->seconds - first->seconds < 0.001) label = "The whole sound is already showing";
            else if (now->sourceOffsetSeconds - first->seconds < 0.0005) label = "Start of the sound";
            else if (last->seconds - now->sourceOffsetSeconds < 0.0005) label = "End of the sound";
        }
    } else if (m_currentTool == PlaylistTool::Erase) {
        for (const auto& row : m_trackUIComponents) {
            if (!row || !row->isVisible()) continue;
            for (const auto& [id, rect] : row->getAllClipBounds())
                if (std::find(m_stroke.crossed.begin(), m_stroke.crossed.end(), id) != m_stroke.crossed.end())
                    renderer.fillRect(rect, theme.getColor("backgroundPrimary").withAlpha(0.78f));
        }
    }
    if (!label.empty()) {
        const float size = theme.getFontSize("s");
        const float w = renderer.measureText(label, size).width + 20.0f;
        // Beside the clip; inside its end when there is no room.
        const float x = std::clamp(at.right() + 8.0f, grid.x + 4.0f, std::max(grid.x + 4.0f, grid.right() - w - 4.0f));
        const AestraUI::NUIRect card(x, at.y + (at.height - 22.0f) * 0.5f, w, 22.0f);
        AestraUI::Depth::floatingCard(renderer, card, 7.0f, theme.getColor("surfaceRaised"));
        renderer.drawTextCentered(label, card, size, text);
    }
    renderer.clearClipRect();
}

ClipInstance TrackManagerUI::paintSource() const {
    if (m_clipboardClip.id.isValid() || !m_openPattern || !m_trackManager) return m_clipboardClip;
    ClipInstance clip = m_clipboardClip; // nothing touched yet
    const PatternID open = m_openPattern();
    const auto* pattern = open.isValid() ? m_trackManager->getPatternManager().getPattern(open) : nullptr;
    if (!pattern || pattern->lengthBeats <= 0.0) return clip;
    clip.id = ClipInstanceID::generate();
    clip.durationBeats = pattern->lengthBeats;
    clip.patternId = open;
    clip.sourceId = open.value;
    return clip;
}

} // namespace Audio
} // namespace Aestra
