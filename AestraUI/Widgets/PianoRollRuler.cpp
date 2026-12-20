// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "NUIPianoRollWidgets.h"
#include "PianoRollChordLabels.h"
#include "PlayheadMarker.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "PianoRollWidgetShared.h"
#include <algorithm>
#include <cmath>

namespace AestraUI {

// =============================================================================
// PianoRollRuler (split from NUIPianoRollWidgets.cpp)
// =============================================================================
PianoRollRuler::PianoRollRuler()
    : scrollX_(0.0f), pixelsPerBeat_(80.0f), beatsPerBar_(4)
{
}

bool PianoRollRuler::onMouseEvent(const NUIMouseEvent& event) {
    const auto bounds = getBounds();
    if (!bounds.contains(event.position) && !isScrubbing_ && !isDrawingZone_) return false;

    // Zoom on Wheel
    if (event.wheelDelta != 0.0f) {
        if (onZoomRequested) {
            float localX = event.position.x - bounds.x;
            onZoomRequested(event.wheelDelta, localX);
            return true;
        }
    }

    auto scrubToPointer = [&]() {
        const double localX = static_cast<double>(event.position.x - bounds.x + scrollX_);
        const double beat = std::max(0.0, localX / static_cast<double>(pixelsPerBeat_));
        playheadBeat_ = beat;
        if (onPlayheadScrubbed) onPlayheadScrubbed(beat, true);
        repaint();
    };

    // Loop zone (SPEC 3 §5.2): right-drag, or Ctrl+left-drag, like the timeline ruler. A plain
    // left press still scrubs the playhead.
    auto zoneBeatAtPointer = [&]() {
        const double localX = static_cast<double>(event.position.x - bounds.x + scrollX_);
        const double beat = std::max(0.0, localX / static_cast<double>(pixelsPerBeat_));
        return snapBeat ? std::max(0.0, snapBeat(beat)) : beat;
    };
    const bool zonePress = event.pressed && (event.button == NUIMouseButton::Right ||
                                             (event.button == NUIMouseButton::Left &&
                                              (event.modifiers & NUIModifiers::Ctrl)));
    if (zonePress && allowLoopZone_ && !isScrubbing_ && !isDrawingZone_) {
        isDrawingZone_ = true;
        zoneButton_ = event.button;
        zoneAnchorBeat_ = zoneBeatAtPointer();
        zoneDragBeat_ = zoneAnchorBeat_;
        repaint();
        return true;
    }
    if (isDrawingZone_) {
        zoneDragBeat_ = zoneBeatAtPointer();
        if (event.released && event.button == zoneButton_) {
            isDrawingZone_ = false;
            zoneButton_ = NUIMouseButton::None;
            const double start = std::min(zoneAnchorBeat_, zoneDragBeat_);
            const double end = std::max(zoneAnchorBeat_, zoneDragBeat_);
            if (end - start > 1e-6 && onLoopZoneDrawn) {
                onLoopZoneDrawn(start, end);
            } else if (onLoopZoneCleared) {
                onLoopZoneCleared(); // a click, not a drag: it clears the highlight
            }
        }
        repaint();
        return true;
    }

    if (event.pressed && event.button == NUIMouseButton::Left) {
        isScrubbing_ = true;
        scrubToPointer();
        return true;
    }
    if (isScrubbing_) {
        if (event.released && event.button == NUIMouseButton::Left) {
            scrubToPointer();
            isScrubbing_ = false;
            if (onPlayheadScrubbed) onPlayheadScrubbed(playheadBeat_, false);
            return true;
        }
        scrubToPointer();
        return true;
    }
    return NUIComponent::onMouseEvent(event);
}

// Ruler Render: "Mature" Playlist Style
void PianoRollRuler::onRender(NUIRenderer& renderer) {
    if (!isVisible()) return;
    const auto bounds = getBounds();
    auto& theme = NUIThemeManager::getInstance();

    // FD-63, board "A + C": one cell per bar on the bed, a rule at its left edge and its number at the top left. The
    // chord the harmony service finds goes under the number (V83-HS1); the loop range is a 4 px accent strip on top.
    const auto bed = theme.getColor("backgroundPrimary");
    const auto rule = theme.getColor("textDisabled");
    const auto number = theme.getColor("textMuted");
    const auto accent = theme.getColor("selected");
    // Arsenal's ruler (beat numbers on) is the board's: numbers and ticks over the grid, no bed, no boxes.
    if (!showBeatNumbers_) {
        renderer.fillRect(bounds, bed);
        renderer.drawLine(NUIPoint(bounds.x, bounds.bottom() - 0.5f), NUIPoint(bounds.right(), bounds.bottom() - 0.5f), 1.0f,
                          theme.getColor("border"));
    }

    renderer.setClipRect(bounds);

    {
        const bool drawing = isDrawingZone_;
        const double zs = drawing ? std::min(zoneAnchorBeat_, zoneDragBeat_) : loopZoneStart_;
        const double ze = drawing ? std::max(zoneAnchorBeat_, zoneDragBeat_) : loopZoneEnd_;
        if ((drawing || loopZoneActive_) && ze > zs) {
            const float x1 = bounds.x + static_cast<float>(zs * pixelsPerBeat_) - scrollX_;
            const float x2 = bounds.x + static_cast<float>(ze * pixelsPerBeat_) - scrollX_;
            renderer.fillRect(NUIRect(x1, bounds.y, x2 - x1, 4.0f), accent);
        }
    }

    const int beatsPerBar = std::max(1, beatsPerBar_);
    const float pixelsPerBar = pixelsPerBeat_ * beatsPerBar;
    int barStride = 1;
    while ((pixelsPerBar * static_cast<float>(barStride)) < 28.0f && barStride < 128) {
        barStride *= 2;
    }

    int startBar = static_cast<int>(std::floor(scrollX_ / pixelsPerBar));
    startBar = static_cast<int>(std::floor(static_cast<double>(startBar) / barStride)) * barStride;
    const int visibleBars = static_cast<int>(std::ceil((scrollX_ + bounds.width) / pixelsPerBar)) - startBar;
    const int endBar = startBar + visibleBars + barStride;

    // With beat numbers, bar and beat labels share one baseline and one gap after their tick, so "2" and "2.2"
    // read as one row of addresses (they were 2 px apart vertically, 8 vs 4 px from their ticks). The baseline is a
    // whole pixel and each top is that minus the font's ascent, unrounded: drawText() rounds top + ascent once, so
    // both land on it exactly (rounding the top first left the beat numbers a pixel low).
    constexpr float kBarSize = 12.0f, kBeatSize = 9.0f, kLabelGap = 4.0f, kMinClear = 3.0f;
    const float labelBaseline = std::round(bounds.y + 6.0f + renderer.getFontMetrics(kBarSize).ascent);
    const float barTop = labelBaseline - renderer.getFontMetrics(kBarSize).ascent;
    const float beatTop = labelBaseline - renderer.getFontMetrics(kBeatSize).ascent;
    const float barGap = showBeatNumbers_ ? kLabelGap : 8.0f;
    // A beat label must end at least kMinClear before the next tick. "1.4" needs about 16 px plus the gap; at a
    // tight zoom it ran into the next bar's line, so it falls back to the beat alone ("4"), then to the tick alone.
    const float beatRoom = pixelsPerBeat_ - kLabelGap - kMinClear;
    // Measured with the widest label in view (the last bar's last beat), so one zoom never mixes the two forms.
    const bool beatFull =
        renderer.measureText(std::to_string(endBar + 1) + "." + std::to_string(beatsPerBar), kBeatSize).width <= beatRoom;
    const bool beatShort = renderer.measureText(std::to_string(beatsPerBar), kBeatSize).width <= beatRoom;
    for (int bar = startBar; bar <= endBar; bar += barStride) {
        const float x = snapVerticalLineX(bounds.x + bar * pixelsPerBar - scrollX_);
        renderer.drawLine(NUIPoint(x, showBeatNumbers_ ? bounds.bottom() - 9.0f : bounds.y), NUIPoint(x, bounds.bottom()), 1.0f, rule);
        renderer.drawText(std::to_string(bar + 1), NUIPoint(x + barGap, barTop), kBarSize, showBeatNumbers_ ? theme.getColor("textPrimary") : number);
        // Every beat named, quieter than the bar, with a short tick, so a step has an address (Design Spec, Arsenal).
        if (showBeatNumbers_ && barStride == 1 && pixelsPerBeat_ >= 16.0f) {
            for (int b = 1; b < beatsPerBar; ++b) {
                const float bx = snapVerticalLineX(x + b * pixelsPerBeat_);
                renderer.drawLine(NUIPoint(bx, bounds.bottom() - 6.0f), NUIPoint(bx, bounds.bottom()), 1.0f, rule.withAlpha(0.6f));
                if (!beatFull && !beatShort) continue;
                const std::string label = beatFull ? std::to_string(bar + 1) + "." + std::to_string(b + 1) : std::to_string(b + 1);
                renderer.drawText(label, NUIPoint(bx + kLabelGap, beatTop), kBeatSize, number.withAlpha(0.7f));
            }
        }
    }

    // The chords under the numbers: the name, then its numeral. The one under the playhead is lit in the warm accent,
    // a chord the producer named is underlined, and a chord that starts mid-bar gets a short tick (board A + C). Which
    // chords are named follows the zoom like the grid does: every chord up close, the progression's backbone far out.
    if (chords_) {
        const auto lit = NUIColor::fromHex(0xf2a35e);
        const auto name = theme.getColor("textPrimary");
        float lastRight = -1e9f; // a name never runs into the one before it
        for (const auto& l : ChordLabels::labels(*chords_, pixelsPerBeat_, beatsPerBar_)) {
            const auto& c = (*chords_)[l.chord];
            const float x1 = bounds.x + static_cast<float>(l.startBeat * pixelsPerBeat_) - scrollX_;
            const float x2 = bounds.x + static_cast<float>(l.endBeat * pixelsPerBeat_) - scrollX_;
            if (x2 < bounds.x || x1 > bounds.right()) continue;
            const float tx = x1 + 8.0f, ty = bounds.y + 22.0f;
            const float nw = renderer.measureText(c.name, 15.0f).width;
            if (tx < lastRight + 10.0f) continue;
            lastRight = tx + nw;
            const bool now = playheadBeat_ >= l.startBeat && playheadBeat_ < l.endBeat;
            if (std::fmod(l.startBeat, static_cast<double>(beatsPerBar)) > 1e-6)
                renderer.drawLine(NUIPoint(x1, ty), NUIPoint(x1, bounds.bottom()), 1.0f, rule);
            renderer.drawText(c.name, NUIPoint(tx, ty), 15.0f, now ? lit : name);
            if (c.userSet) renderer.fillRect(NUIRect(tx, ty + 17.0f, nw, 1.0f), now ? lit : name);
            if (l.numeral && !c.roman.empty() && tx + nw + 8.0f + renderer.measureText(c.roman, 12.0f).width < x2 - 4.0f) {
                renderer.drawText(c.roman, NUIPoint(tx + nw + 8.0f, ty + 3.0f), 12.0f, number);
                lastRight = tx + nw + 8.0f + renderer.measureText(c.roman, 12.0f).width;
            }
        }
    }

    // Quiet mode (FD-63): a violet dot after the bar number says Muse has an idea for that bar. Tab shows it.
    if (museMarkBeat_ >= 0.0) {
        const float bx = bounds.x + static_cast<float>(museMarkBeat_ * pixelsPerBeat_) - scrollX_;
        const int barNo = static_cast<int>(museMarkBeat_ / std::max(1, beatsPerBar_)) + 1;
        const float cx = bx + 8.0f + renderer.measureText(std::to_string(barNo), 12.0f).width + 10.0f;
        const auto violet = theme.getColor("selectionEdge");
        const auto halo = theme.getColor("selectionTint");
        const auto violetText = theme.getColor("accentText");
        if (cx > bounds.x && cx < bounds.right()) {
            renderer.fillCircle(NUIPoint(cx, bounds.y + 13.0f), 7.0f, halo);
            renderer.fillCircle(NUIPoint(cx, bounds.y + 13.0f), 4.0f, violet);
        } else if (bx >= bounds.right()) {
            // The bar is past the right edge (the usual case: Muse writes the bar after your last note), so the dot
            // waits at the edge with the bar's number, where the eye can find it.
            const std::string label = std::to_string(barNo);
            const float lw = renderer.measureText(label, 11.0f).width;
            const float ex = bounds.right() - 14.0f;
            renderer.fillCircle(NUIPoint(ex, bounds.y + 13.0f), 7.0f, halo);
            renderer.fillCircle(NUIPoint(ex, bounds.y + 13.0f), 4.0f, violet);
            renderer.drawText(label, NUIPoint(ex - 12.0f - lw, bounds.y + 7.0f), 11.0f, violetText);
        }
    }

    const float playheadX =
        snapVerticalLineX(beatToScreenX(playheadBeat_, pixelsPerBeat_, scrollX_, bounds.x));
    if (playheadX >= bounds.x && playheadX <= bounds.right()) {
        const float headScale = isScrubbing_ ? 1.25f : 1.0f;
        renderer.setClipRect(Playhead::headClip(bounds, headScale)); // widened sideways: a head at the edge is whole
        Playhead::drawHead(renderer, playheadX, bounds.bottom(), theme.getColor("playhead"), headScale);
    }

    renderer.clearClipRect();
}
void PianoRollRuler::setPixelsPerBeat(float ppb) { const auto next = std::max(10.0f, ppb); if (pixelsPerBeat_ == next) return; pixelsPerBeat_ = next; repaint(); }
void PianoRollRuler::setScrollX(float scrollX) { const auto next = scrollX; if (scrollX_ == next) return; scrollX_ = next; repaint(); }

} // namespace AestraUI
