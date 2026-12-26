// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The strip along the timeline's bottom (owner, 24 Dec 2026): Stretch, Brush, Slip and Erase, with the active one's
// options and a line saying how to use it. The top row keeps Select, Draw, Split and Mute. What each tool does to a clip
// is in ClipToolEdits.h; this is the pointer and the picture. Nothing is changed until the button comes up, except Slip,
// which moves the sound in the clip as you drag so you can see it, and commits once at the end.
#include "TrackManagerUI.h"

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
constexpr float kButtonWidth = 86.0f;
constexpr float kButtonHeight = 25.0f;
constexpr int kKeepPitch = 4; // m_stripHover

struct StripTool {
    PlaylistTool tool;
    const char* name;
    const char* tip;
    const char* hint;
    const char* svg;
};

const std::array<StripTool, 4>& stripTools() {
    static const std::array<StripTool, 4> tools{{
        {PlaylistTool::Stretch, "Stretch", "Stretch (5)\nMake a clip longer or shorter",
         "Drag a clip's end to make it longer or shorter",
         R"(<svg viewBox="0 0 24 24" fill="currentColor"><rect x="8.4" y="5.6" width="7.2" height="12.8" rx="1.6"/><path d="M6.4 7.6v8.8L1.6 12zM17.6 7.6v8.8l4.8-4.4z"/></svg>)"},
        {PlaylistTool::Brush, "Brush", "Brush (6)\nPaint copies of a clip, end to end",
         "Press a clip and drag along its track to repeat it",
         R"(<svg viewBox="0 0 24 24" fill="currentColor"><path d="M20.6 2.6c.9.7 1 1.9.3 2.8l-6 7.4-3.2-2.6 6-7.3c.7-.8 2-1 2.9-.3z"/><path d="M10.6 11.4l3.2 2.6c-.2 3-2.4 4.6-5.8 4.4.9-1 .9-1.8.9-3 0-2 .7-3.4 1.7-4z"/><rect x="2.4" y="19.6" width="5" height="2.4" rx="1"/><rect x="9.4" y="19.6" width="5" height="2.4" rx="1"/><rect x="16.4" y="19.6" width="5" height="2.4" rx="1"/></svg>)"},
        {PlaylistTool::Slip, "Slip", "Slip (7)\nMove the sound inside a clip",
         "Drag inside a clip to move its sound; the clip stays where it is",
         R"(<svg viewBox="0 0 24 24" fill="currentColor"><path fill-rule="evenodd" d="M4 4.6h16a1.8 1.8 0 0 1 1.8 1.8v11.2a1.8 1.8 0 0 1-1.8 1.8H4a1.8 1.8 0 0 1-1.8-1.8V6.4A1.8 1.8 0 0 1 4 4.6zM4.2 6.6v10.8h15.6V6.6z"/><path d="M9.6 8.4v2.7h4.8V8.4L18.2 12l-3.8 3.6v-2.7H9.6v2.7L5.8 12z"/></svg>)"},
        {PlaylistTool::Erase, "Erase", "Erase (8)\nSweep over clips to remove them",
         "Click or drag over clips to remove them",
         R"(<svg viewBox="0 0 24 24" fill="currentColor"><path fill-rule="evenodd" d="M13.2 3.6l7.2 7.2a1.8 1.8 0 0 1 0 2.5L14 19.7h7v2H8.4l-4.8-4.8a1.8 1.8 0 0 1 0-2.5L10.7 3.6a1.8 1.8 0 0 1 2.5 0zM9.2 19.7h2l2.3-2.3-5.9-5.9-2.6 2.7a.9.9 0 0 0 0 1.3z"/></svg>)"},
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

int TrackManagerUI::stripIndexOf(PlaylistTool tool) {
    for (size_t i = 0; i < stripTools().size(); ++i)
        if (stripTools()[i].tool == tool) return static_cast<int>(i);
    return -1;
}

float TrackManagerUI::toolStripHeight() const {
    // A timeline squeezed to a sliver keeps its rows; the tools stay on their keys.
    return getBounds().height >= kTimelineTimeBandHeight + 3.0f * kTimelineToolStripHeight ? kTimelineToolStripHeight : 0.0f;
}

AestraUI::NUIRect TrackManagerUI::toolStripBounds() const {
    const AestraUI::NUIRect bounds = getBounds();
    const float h = m_playlistVisible ? toolStripHeight() : 0.0f;
    return {bounds.x, bounds.bottom() - h, bounds.width, h};
}

void TrackManagerUI::updateToolStripBounds() {
    const AestraUI::NUIRect strip = toolStripBounds();
    const float y = std::round(strip.y + (strip.height - kButtonHeight) * 0.5f);
    for (size_t i = 0; i < m_stripToolBounds.size(); ++i)
        m_stripToolBounds[i] = strip.height > 0.0f
                                   ? AestraUI::NUIRect(strip.x + 13.0f + kButtonWidth * static_cast<float>(i), y, kButtonWidth, kButtonHeight)
                                   : AestraUI::NUIRect();
    m_keepPitchBounds = strip.height > 0.0f && m_currentTool == PlaylistTool::Stretch
                            ? AestraUI::NUIRect(m_stripToolBounds.back().right() + 26.0f, y, 104.0f, kButtonHeight)
                            : AestraUI::NUIRect();
}

void TrackManagerUI::renderToolStrip(AestraUI::NUIRenderer& renderer) {
    updateToolStripBounds();
    const AestraUI::NUIRect strip = toolStripBounds();
    if (strip.height <= 0.0f) return;
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const float size = theme.getFontSize("s");
    const auto text = theme.getColor("textPrimary"), muted = theme.getColor("textMuted");
    renderer.fillRect(strip, theme.getColor("backgroundPrimary"));
    renderer.fillRect({strip.x, strip.y, strip.width, 1.0f}, theme.getColor("border").withAlpha(0.35f));

    // The same segment switch as the top row: a sunk track, the active tool on a lit thumb.
    const AestraUI::NUIRect track(m_stripToolBounds.front().x - 3.0f, m_stripToolBounds.front().y,
                                  kButtonWidth * 4.0f + 6.0f, kButtonHeight);
    AestraUI::Depth::bed(renderer, track, AestraUI::buttonRadius(track.height), AestraUI::Depth::Cut::Shallow);
    const int active = stripIndexOf(m_currentTool);
    if (active >= 0) {
        const AestraUI::NUIRect thumb(track.x + 3.0f + m_stripIndicator.position() * kButtonWidth, track.y + 3.0f, kButtonWidth,
                                      track.height - 6.0f);
        AestraUI::Depth::object(renderer, thumb, AestraUI::buttonRadius(thumb.height));
    }
    constexpr float kGlyph = 14.0f;
    for (int i = 0; i < 4; ++i) {
        const auto& r = m_stripToolBounds[static_cast<size_t>(i)];
        const auto colour = i == active || i == m_stripHover ? text : muted;
        auto& icon = m_stripIcons[static_cast<size_t>(i)];
        if (!icon) icon = std::make_shared<AestraUI::NUIIcon>(stripTools()[static_cast<size_t>(i)].svg);
        const char* name = stripTools()[static_cast<size_t>(i)].name;
        const float w = kGlyph + 6.0f + renderer.measureText(name, size).width;
        const float x = std::round(r.x + (r.width - w) * 0.5f);
        icon->setIconSize(kGlyph, kGlyph);
        icon->setBounds({x, std::round(r.y + (r.height - kGlyph) * 0.5f), kGlyph, kGlyph});
        icon->setColor(colour);
        icon->onRender(renderer);
        renderer.drawText(name, {x + kGlyph + 6.0f, renderer.calculateTextY(r, size)}, size, colour);
    }

    float left = track.right() + 14.0f;
    if (m_keepPitchBounds.width > 0.0f) {
        const auto& r = m_keepPitchBounds;
        renderer.fillRect({r.x - 14.0f, r.y + 4.0f, 1.0f, r.height - 8.0f}, theme.getColor("border").withAlpha(0.5f));
        renderer.drawText("Keep pitch", {r.x, renderer.calculateTextY(r, size)}, size,
                          m_stretchKeepsPitch || m_stripHover == kKeepPitch ? text : muted);
        const AestraUI::NUIRect sw(r.right() - 28.0f, std::round(r.y + (r.height - 15.0f) * 0.5f), 28.0f, 15.0f);
        renderer.fillRoundedRect(sw, 7.5f, theme.getColor(m_stretchKeepsPitch ? "primary" : "surfaceRaised"));
        renderer.fillCircle({m_stretchKeepsPitch ? sw.right() - 7.5f : sw.x + 7.5f, sw.y + 7.5f}, 5.0f,
                            m_stretchKeepsPitch ? theme.getColor("textOnPrimary") : muted);
        left = r.right() + 14.0f;
    }
    if (active >= 0) {
        // Dropped rather than cut short when the window is narrow: the tooltip says the same.
        const char* hint = stripTools()[static_cast<size_t>(active)].hint;
        const float x = strip.right() - 14.0f - renderer.measureText(hint, size).width;
        if (x > left) renderer.drawText(hint, {x, renderer.calculateTextY(strip, size)}, size, muted);
    }
}

bool TrackManagerUI::handleToolStripMouse(const AestraUI::NUIMouseEvent& event) {
    updateToolStripBounds();
    int over = -1;
    for (int i = 0; i < 4; ++i)
        if (m_stripToolBounds[static_cast<size_t>(i)].contains(event.position)) over = i;
    if (m_keepPitchBounds.contains(event.position)) over = kKeepPitch;
    if (over != m_stripHover && !event.cursorCaptured) {
        m_stripHover = over;
        if (over >= 0)
            showRemoteTooltip(over == kKeepPitch ? "Keep pitch\nOff: slower is lower, like tape"
                                                 : stripTools()[static_cast<size_t>(over)].tip,
                              over == kKeepPitch ? m_keepPitchBounds : m_stripToolBounds[static_cast<size_t>(over)], this);
        else
            hideRemoteTooltip(this);
        AestraUI::NUIComponent::setDirty(true);
    }
    // Only a press is the strip's: a clip dragged down here still needs its moves and its release.
    if (!event.pressed || !toolStripBounds().contains(event.position)) return false;
    if (event.button != AestraUI::NUIMouseButton::Left) return true;
    if (over == kKeepPitch) {
        m_stretchKeepsPitch = !m_stretchKeepsPitch;
        AestraUI::NUIComponent::setDirty(true);
    } else if (over >= 0) {
        setCurrentTool(stripTools()[static_cast<size_t>(over)].tool);
    }
    return true;
}

bool TrackManagerUI::beginClipToolStroke(const AestraUI::NUIMouseEvent& event) {
    if (stripIndexOf(m_currentTool) < 0 || !event.pressed || event.button != AestraUI::NUIMouseButton::Left || !m_trackManager)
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

        if (m_currentTool == PlaylistTool::Brush) {
            if (!clip && !canPaintClip()) return true; // nothing to paint with: the strip's hint says what to press
            stroke.clip = clip ? *clip : m_clipboardClip;
            stroke.from = clip ? clip->startBeat : snapPlacementToGrid(stroke.pressBeat);
        } else if (clip) {
            stroke.clip = *clip;
            stroke.leftEnd = stroke.pressBeat < clip->startBeat + clip->durationBeats * 0.5;
            if (m_currentTool == PlaylistTool::Erase) stroke.crossed.push_back(clip->id);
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
    if (event.released && event.button == AestraUI::NUIMouseButton::Left) endClipToolStroke(!event.synthetic); // synthetic: focus was lost
}

void TrackManagerUI::endClipToolStroke(bool commit) {
    const ClipToolStroke stroke = std::move(m_stroke);
    m_stroke = ClipToolStroke{};
    if (m_window) m_window->setMouseCapture(false);
    AestraUI::NUIComponent::setDirty(true);
    if (!m_trackManager) return;
    auto& tracks = *m_trackManager;
    auto& playlist = tracks.getPlaylistModel();
    const double by = stroke.beat - stroke.pressBeat;

    switch (m_currentTool) {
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
                                 std::max(0.0f, toolStripBounds().y - top));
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

} // namespace Audio
} // namespace Aestra
