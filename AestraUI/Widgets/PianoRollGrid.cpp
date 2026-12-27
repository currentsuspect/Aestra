// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "NUIPianoRollWidgets.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "PianoRollLook.h"
#include "PianoRollWidgetShared.h"
#include "../Helpers/TimelineGridRenderer.h"
#include <algorithm>
#include <cmath>

namespace AestraUI {

// =============================================================================
// PianoRollGrid (split from NUIPianoRollWidgets.cpp)
// =============================================================================
PianoRollGrid::PianoRollGrid()
    : pixelsPerBeat_(80.0f), keyHeight_(24.0f), scrollX_(0.0f), scrollY_(0.0f),
      beatsPerBar_(4)
{
}

void PianoRollGrid::onRender(NUIRenderer& renderer) {
    if (!isVisible()) return;
    const auto bounds = getBounds();
    auto& theme = NUIThemeManager::getInstance();

    renderer.setClipRect(bounds);
    // The timeline's canvas (owner, 5 Dec 2026): warm charcoal in dark, the light bed in light. FD-63's true black read harsh.
    renderer.fillRect(bounds, canvasBed());

    const auto gridInk = theme.getCurrentTheme().textPrimary;

    int startPitch = 127 - static_cast<int>(scrollY_ / keyHeight_);
    int endPitch = 127 - static_cast<int>((scrollY_ + bounds.height) / keyHeight_);
    startPitch = std::clamp(startPitch + 2, 0, 127);
    endPitch = std::clamp(endPitch - 2, 0, 127);

    for (int pitch = startPitch; pitch >= endPitch; --pitch) {
        const float y = bounds.y + (127 - pitch) * keyHeight_ - scrollY_;
        const NUIRect row(bounds.x, y, bounds.width, keyHeight_);
        // FD-63, board "A + C": the root's row violet, the scale's rows a step off black, a line under each.
        renderer.fillRect(row, PianoRollLook::rowFill(pitch, rootKey_, scaleType_));
        renderer.drawLine(NUIPoint(bounds.x, row.bottom() - 0.5f), NUIPoint(bounds.right(), row.bottom() - 0.5f), 1.0f,
                          PianoRollLook::rowLine(pitch));
    }

    // FD-63 chord-tone rows: over each chord's span, the rows of its tones carry a quiet violet (PianoRollLook::hintRow).
    if (chords_) {
        const auto band = PianoRollLook::hintRow(PianoRollLook::rowFill(rootKey_ + 2, rootKey_, ScaleType::Major), false);
        for (const auto& c : *chords_) {
            if (c.root < 0 || c.toneMask == 0) continue;
            const float x1 = std::max(bounds.x, bounds.x + static_cast<float>(c.startBeat * pixelsPerBeat_) - scrollX_);
            const float x2 = std::min(bounds.right(), bounds.x + static_cast<float>(c.endBeat * pixelsPerBeat_) - scrollX_);
            if (x2 <= x1) continue;
            for (int pitch = startPitch; pitch >= endPitch; --pitch) {
                if (!(c.toneMask & (1u << (pitch % 12)))) continue;
                const float y = bounds.y + (127 - pitch) * keyHeight_ - scrollY_;
                if (((pitch - rootKey_) % 12 + 12) % 12 == 0 && scaleType_ != ScaleType::Chromatic) continue; // the root's row already says so
                renderer.fillRect(NUIRect(x1, y, x2 - x1, keyHeight_ - 1.0f), band);
            }
        }
    }

    // While a note is placed or dragged, its row is one tint over the row shading and under the grid
    // lines, so the beat lines run through it (drawn before the rows, the opaque rows hid it).
    if (guideRow_ >= 0 && guideRow_ <= 127) {
        const float guideY = bounds.y + (127 - guideRow_) * keyHeight_ - scrollY_;
        renderer.fillRect(NUIRect(bounds.x, guideY, bounds.width, keyHeight_), theme.getColor("selectionTint"));
    }

    TimelineGridStyle gridStyle;
    // Gamma-space alphas (F3): converted from linear-era tuning, which inflated
    // low-alpha light-on-dark roughly 6x before compositing was unified. Same
    // rendered result, different number to express it.
    // Three clear tiers in the text ink: bars, beats, steps (raised with the stronger rows, 22 Dec 2026).
    gridStyle.barLineAlpha = 0.46f;
    gridStyle.beatLineAlpha = 0.20f;
    gridStyle.subdivisionLineAlpha = 0.07f;
    // No bar zebra (SPEC 3 §5.1, owner): at 0.066 every other bar read as a band of near
    // black (bed RGB 0-4 against 15-19) in which the beat lines vanished. The timeline gets
    // by with lines alone, and at matching line alphas so does this.
    gridStyle.zebraAlpha = 0.0f;
    renderTimelineGrid(renderer, bounds, bounds.x, bounds.right(), scrollX_, pixelsPerBeat_, beatsPerBar_, gridInk,
                       gridStyle, getSnapSubdivisionBeats());

    // The loop zone, over the rows and lines and under the notes: pattern playback loops only this range (SPEC 3 §5.2).
    // It was drawn before the rows, which are opaque, so it never showed.
    if (loopZoneActive_)
        SpanTool::drawSpan(renderer, bounds, bounds.x + static_cast<float>(loopZoneStart_ * pixelsPerBeat_) - scrollX_,
                           bounds.x + static_cast<float>(loopZoneEnd_ * pixelsPerBeat_) - scrollX_, true);

    const float patternEndX =
        beatToScreenX(totalDurationBeats_, pixelsPerBeat_, scrollX_, bounds.x);
    if (patternEndX >= bounds.x && patternEndX <= bounds.right()) {
        renderer.drawLine(NUIPoint(patternEndX, bounds.y),
                          NUIPoint(patternEndX, bounds.bottom()),
                          1.0f,
                          theme.getColor("controlGuide"));
    }

    renderer.clearClipRect();
}
void PianoRollGrid::setPixelsPerBeat(float ppb) { const auto next = std::max(10.0f, ppb); if (pixelsPerBeat_ == next) return; pixelsPerBeat_ = next; repaint(); }
void PianoRollGrid::setKeyHeight(float height) { const auto next = std::max(8.0f, height); if (keyHeight_ == next) return; keyHeight_ = next; repaint(); }
void PianoRollGrid::setScrollOffsetX(float offset) { const auto next = offset; if (scrollX_ == next) return; scrollX_ = next; repaint(); }
void PianoRollGrid::setScrollOffsetY(float offset) { const auto next = offset; if (scrollY_ == next) return; scrollY_ = next; repaint(); }

} // namespace AestraUI
