// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The Arsenal's sideways scroll (Scroll mode): one offset for the ruler and every row, its glide, its bar, and following
// the playhead.
#include "ArsenalGridScroll.h"
#include "ArsenalPanel.h"

#include "../AestraUI/Graphics/NUIDepth.h"

#include <algorithm>
#include <cmath>

using namespace AestraUI;

namespace Aestra {
namespace Audio {
namespace {
constexpr float kGroupGap = UnitRow::kStepGroupGap;
} // namespace

float ArsenalPanel::gridStepWidth() const {
    // Mirrors the UnitRow grid geometry (control block + 8px context inset + 6px lane padding + min 20px
    // pads) so the shared scroll clamps against the real content.
    const float availWidth = std::max(1.0f, gridSpan().second);
    const float groupTotal = static_cast<float>((m_stepCount + 3) / 4) * kGroupGap;
    return std::max(std::max(0.0f, availWidth - groupTotal) / static_cast<float>(std::max(1, m_stepCount)), 20.0f);
}

float ArsenalPanel::computeGridMaxScrollX() const {
    if (m_fitToWidth) return 0.0f; // Whole loop shown → nothing to scroll
    if (m_progressHeaderRect.width <= 0.0f) return 0.0f;
    const float availWidth = std::max(1.0f, gridSpan().second);
    const float groupTotal = static_cast<float>((m_stepCount + 3) / 4) * kGroupGap;
    return std::max(0.0f, gridStepWidth() * static_cast<float>(m_stepCount) + groupTotal - availWidth);
}

// The offset the grid is gliding to. The wheel, a trackpad and the playhead all set it; glideGrid() gets there.
void ArsenalPanel::scrollGridBy(float deltaPx) {
    m_gridScrollTarget = std::clamp(m_gridScrollTarget + deltaPx, 0.0f, computeGridMaxScrollX());
    repaint();
}

void ArsenalPanel::placeGrid(float offset) {
    m_gridScrollX = std::clamp(offset, 0.0f, computeGridMaxScrollX());
    for (auto& row : m_unitRows)
        if (row) row->setScrollX(m_gridScrollX);
    repaint();
}

void ArsenalPanel::glideGrid(double dt) {
    m_gridScrollTarget = std::clamp(m_gridScrollTarget, 0.0f, computeGridMaxScrollX());
    if (m_gridScrollTarget != m_gridScrollX) placeGrid(ArsenalGridScroll::glide(m_gridScrollX, m_gridScrollTarget, dt));
}

// Where the bar sits: its own lane between the ruler and the first group, as wide as the pads, so it covers neither.
NUIRect ArsenalPanel::gridBarRect() const {
    if (computeGridMaxScrollX() <= 0.0f) return {};
    const auto [left, width] = gridSpan();
    return {std::round(left), std::round(m_progressHeaderRect.bottom()) + 1.0f, std::round(width), 6.0f};
}

void ArsenalPanel::drawGridBar(NUIRenderer& renderer) {
    const NUIRect lane = gridBarRect();
    if (lane.width <= 0.0f) return;
    const auto thumb = ArsenalGridScroll::thumbFor(lane.width, m_gridScrollX, computeGridMaxScrollX());
    const NUIRect piece{lane.x + thumb.x, lane.y, thumb.width, lane.height};
    if (AestraUI::Skin::dark()) {
        AestraUI::Depth::bed(renderer, lane, 3.0f);
        if (m_gridBarGrab >= 0.0f || m_gridBarHover) AestraUI::Depth::lightKey(renderer, piece, 3.0f);
        else AestraUI::Depth::key(renderer, piece, 3.0f);
        return;
    }
    auto& theme = NUIThemeManager::getInstance();
    renderer.fillRoundedRect(lane, 3.0f, theme.getColor("surfaceTertiary").withAlpha(0.6f));
    renderer.fillRoundedRect(piece, 3.0f, theme.getColor("textSecondary").withAlpha(m_gridBarGrab >= 0.0f || m_gridBarHover ? 0.8f : 0.5f));
}

// The thumb follows the hand exactly; a press beside it brings the thumb's middle under the pointer first.
bool ArsenalPanel::handleGridBar(const AestraUI::NUIMouseEvent& event) {
    const NUIRect lane = gridBarRect();
    const bool over = lane.width > 0.0f && NUIRect{lane.x, lane.y - 1.0f, lane.width, lane.height + 4.0f}.contains(event.position);
    if (over != m_gridBarHover) { m_gridBarHover = over; repaint(); }
    const float maxScroll = computeGridMaxScrollX();
    if (over && event.pressed && event.button == NUIMouseButton::Left) {
        const auto thumb = ArsenalGridScroll::thumbFor(lane.width, m_gridScrollX, maxScroll);
        const float at = event.position.x - lane.x - thumb.x;
        m_gridBarGrab = at >= 0.0f && at <= thumb.width ? at : thumb.width * 0.5f;
    } else if (m_gridBarGrab < 0.0f) return false;
    m_gridFollowSuspended = true; // the hand wins over the playhead
    placeGrid(ArsenalGridScroll::offsetFor(event.position.x - lane.x - m_gridBarGrab, lane.width, maxScroll));
    m_gridScrollTarget = m_gridScrollX;
    if (event.released && event.button == NUIMouseButton::Left) m_gridBarGrab = -1.0f;
    return true;
}

void ArsenalPanel::followGridPlayhead() {
    const int playStep = calculateCurrentStep();
    if (playStep < 0) {
        m_gridFollowSuspended = false; // Transport stopped: resume following next play
        return;
    }
    if (m_progressHeaderRect.width <= 0.0f) return;
    const float availWidth = std::max(1.0f, gridSpan().second);
    const float stepWidth = gridStepWidth();
    const float maxScroll = computeGridMaxScrollX();
    // The same x the rows draw a step at: its width plus the gap after every earlier group of four.
    const auto stepX = [&](int step) { return static_cast<float>(step) * stepWidth + static_cast<float>(step / 4) * kGroupGap; };
    if (maxScroll <= 0.0f) return; // Whole loop fits: nothing to follow

    const float stepLeft = stepX(playStep);
    const bool visible = stepLeft >= m_gridScrollX &&
                         stepLeft + stepWidth <= m_gridScrollX + availWidth;
    if (visible) {
        m_gridFollowSuspended = false; // Playhead in view again: re-arm following
        return;
    }
    if (m_gridFollowSuspended) return; // Don't fight a deliberate manual scroll
    // Page to the playing bar's start so a full musical bar reads at once.
    const int stepsPerBar = beatsPerBar() * 4;
    const float barLeft = stepX((playStep / stepsPerBar) * stepsPerBar);
    m_gridScrollTarget = std::clamp(barLeft, 0.0f, maxScroll); // glides there
}

} // namespace Audio
} // namespace Aestra
