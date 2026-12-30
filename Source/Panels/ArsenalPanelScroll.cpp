// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The Arsenal's zoom and sideways scroll: one step width and one offset for the ruler and every row, their glide, the bar
// that shows and changes both, and following the playhead.
#include "ArsenalGridScroll.h"
#include "ArsenalPanel.h"
#include "ArsenalResponsive.h"
#include "ArsenalSceneStrip.h"

#include "../AestraUI/Graphics/NUIDepth.h"
#include "../App/ServiceLocator.h"
#include "../Core/UISurfaceStore.h"

#include <algorithm>
#include <cmath>

using namespace AestraUI;

namespace Aestra {
namespace Audio {
namespace {
constexpr float kGroupGap = UnitRow::kStepGroupGap;
} // namespace

ArsenalGridScroll::Loop ArsenalPanel::gridLoop() const {
    return {std::max(1.0f, gridSpan().second), std::max(1, m_stepCount), std::max(1, beatsPerBar()), kGroupGap};
}

float ArsenalPanel::zoomTarget() const {
    const auto loop = gridLoop();
    if (m_zoomBars == kZoomFit) return loop.bars();
    return m_zoomBars == kZoomOpening ? ArsenalGridScroll::openingBars(loop) : std::min(m_zoomBars, loop.bars());
}

float ArsenalPanel::gridStepWidth() const {
    return ArsenalGridScroll::stepWidthFor(gridLoop(), m_shownBars > 0.0f ? m_shownBars : zoomTarget());
}

float ArsenalPanel::computeGridMaxScrollX() const {
    if (m_progressHeaderRect.width <= 0.0f) return 0.0f;
    return ArsenalGridScroll::overflowFor(gridLoop(), gridStepWidth());
}

float ArsenalPanel::gridBarRoom() const { return ArsenalGridScroll::canZoom(gridLoop()) ? 5.0f : 0.0f; }

void ArsenalPanel::zoomGrid(float bars, float anchorX, bool atOnce) {
    const auto loop = gridLoop();
    const float wanted = std::clamp(bars, std::min(ArsenalGridScroll::kFewestBars, loop.bars()), loop.bars());
    m_zoomAnchorX = std::clamp(anchorX, 0.0f, loop.room);
    m_zoomAnchorBeat = (m_gridScrollX + m_zoomAnchorX) / (4.0f * gridStepWidth() + kGroupGap);
    m_zoomBars = wanted >= loop.bars() - 0.01f ? kZoomFit : wanted;
    if (atOnce) m_shownBars = zoomTarget();
    repaint();
}

void ArsenalPanel::rememberZoom() {
    if (auto* store = Aestra::ServiceLocator::get<Aestra::UISurfaceStoreFile>())
        store->setBoolPreference(Aestra::UISurfaceKeys::kArsenalFitToWidth, m_zoomBars == kZoomFit);
}

void ArsenalPanel::layoutZoom(float panelWidth) {
    const auto z = ArsenalResponsive::zoomFor(panelWidth);
    const float h = ArsenalSceneStrip::kHeight;
    m_zoomRect = {m_commandHeaderRect.right() - 16.0f - z.width, m_commandHeaderRect.y + (m_commandHeaderRect.height - h) * 0.5f, z.width, h};
    float x = m_zoomRect.x + z.inset;
    const auto next = [&](float width) {
        const NUIRect r{x, m_zoomRect.y + 3.0f, width, h - 6.0f};
        if (width > 0.0f) x += width + z.gap;
        return r;
    };
    m_zoomOutRect = next(z.button);
    m_zoomTextRect = next(z.text);
    m_zoomInRect = next(z.button);
    m_zoomFitRect = next(z.fit);
}

bool ArsenalPanel::handleZoom(const NUIMouseEvent& event) {
    const auto whole = [](const NUIRect& r) { return NUIRect{r.x, r.y - 3.0f, r.width, r.height + 6.0f}; }; // the well's full height presses
    const int over = whole(m_zoomOutRect).contains(event.position) ? 0
                     : whole(m_zoomInRect).contains(event.position) ? 1
                     : whole(m_zoomFitRect).contains(event.position) ? 2 : -1;
    if (over != m_zoomHover) { m_zoomHover = over; repaint(); }
    const auto [left, width] = gridSpan();
    const float at = event.position.x - left;
    if (std::abs(event.wheelDelta) > 0.001f && (event.modifiers & NUIModifiers::Ctrl)) {
        const bool onPads = at >= 0.0f && at <= width && event.position.y >= m_progressHeaderRect.y && event.position.y < m_listViewportRect.bottom();
        if (!onPads) return false;
        zoomGrid(zoomTarget() * std::pow(1.25f, -std::clamp(event.wheelDelta, -3.0f, 3.0f)), at);
        rememberZoom();
        return true;
    }
    if (!event.pressed || event.button != NUIMouseButton::Left || !m_zoomRect.contains(event.position)) return false;
    const auto loop = gridLoop();
    if (over == 2) zoomGrid(loop.bars(), 0.0f);
    else if (over >= 0) zoomGrid(ArsenalGridScroll::nextBars(loop, zoomTarget(), over == 1), 0.0f); // the first bar on screen stays first
    if (over >= 0) rememberZoom();
    return true;
}

// The offset the grid is gliding to. The wheel, a trackpad and the playhead all set it; glideGrid() gets there.
void ArsenalPanel::scrollGridBy(float deltaPx) {
    m_gridScrollTarget = std::clamp(m_gridScrollTarget + deltaPx, 0.0f, computeGridMaxScrollX());
    repaint();
}

void ArsenalPanel::placeGrid(float offset) {
    m_gridScrollX = std::clamp(offset, 0.0f, computeGridMaxScrollX());
    const float step = gridStepWidth();
    const bool scrolls = computeGridMaxScrollX() > 0.0f;
    for (auto& row : m_unitRows) {
        if (!row) continue;
        row->setStepWidth(step, scrolls);
        row->setScrollX(m_gridScrollX);
    }
    repaint();
}

void ArsenalPanel::glideGrid(double dt) {
    if (const float target = zoomTarget(); m_shownBars != target) {
        m_shownBars = ArsenalGridScroll::glideBars(m_shownBars, target, dt);
        placeGrid(m_zoomAnchorBeat * (4.0f * gridStepWidth() + kGroupGap) - m_zoomAnchorX);
        m_gridScrollTarget = m_gridScrollX;
        return;
    }
    if (!m_unitRows.empty() && m_unitRows.front() && m_unitRows.front()->stepPadWidth() != gridStepWidth()) placeGrid(m_gridScrollX); // the panel's width changed
    m_gridScrollTarget = std::clamp(m_gridScrollTarget, 0.0f, computeGridMaxScrollX());
    if (m_gridScrollTarget != m_gridScrollX) placeGrid(ArsenalGridScroll::glide(m_gridScrollX, m_gridScrollTarget, dt));
}

// Where the bar sits: its own lane between the ruler and the first group, as wide as the pads, so it covers neither.
NUIRect ArsenalPanel::gridBarRect() const {
    if (gridBarRoom() <= 0.0f || m_progressHeaderRect.width <= 0.0f) return {};
    const auto [left, width] = gridSpan();
    return {std::round(left), std::round(m_progressHeaderRect.bottom()) + 1.0f, std::round(width), 10.0f};
}

void ArsenalPanel::drawGridBar(NUIRenderer& renderer) {
    const NUIRect lane = gridBarRect();
    if (lane.width <= 0.0f) return;
    const auto thumb = ArsenalGridScroll::thumbFor(lane.width, m_gridScrollX, computeGridMaxScrollX());
    const NUIRect piece{lane.x + thumb.x, lane.y, thumb.width, lane.height};
    const bool lit = m_gridBarGrab >= 0.0f || m_gridBarHover;
    auto& theme = NUIThemeManager::getInstance();
    NUIColor ink = theme.getColor("textSecondary");
    if (AestraUI::Skin::dark()) {
        AestraUI::Depth::bed(renderer, lane, 5.0f);
        if (lit) AestraUI::Depth::lightKey(renderer, piece, 5.0f);
        else AestraUI::Depth::key(renderer, piece, 5.0f);
        if (lit) ink = theme.getCurrentTheme().textOnPrimary;
    } else {
        renderer.fillRoundedRect(lane, 5.0f, theme.getColor("surfaceTertiary").withAlpha(0.6f));
        renderer.fillRoundedRect(piece, 5.0f, theme.getColor("textSecondary").withAlpha(lit ? 0.7f : 0.4f));
        ink = theme.getColor("backgroundPrimary");
    }
    for (const float x : {std::round(piece.x) + 5.0f, std::round(piece.right()) - 7.0f}) renderer.fillRect({x, piece.y + 3.0f, 2.0f, 4.0f}, ink); // its two grips
}

// The middle moves the pattern and follows the hand exactly; a press beside it brings its middle under the pointer first.
// An end zooms: the bar on the far side stays where it is.
bool ArsenalPanel::handleGridBar(const AestraUI::NUIMouseEvent& event) {
    const NUIRect lane = gridBarRect();
    const bool over = lane.width > 0.0f && NUIRect{lane.x, lane.y - 1.0f, lane.width, lane.height + 2.0f}.contains(event.position);
    if (over != m_gridBarHover) { m_gridBarHover = over; repaint(); }
    const float maxScroll = computeGridMaxScrollX();
    if (over && event.pressed && event.button == NUIMouseButton::Left) {
        const auto thumb = ArsenalGridScroll::thumbFor(lane.width, m_gridScrollX, maxScroll);
        const float at = event.position.x - lane.x - thumb.x;
        const bool inside = at >= 0.0f && at <= thumb.width;
        m_gridBarEnd = !inside ? 0 : at < 10.0f ? -1 : at > thumb.width - 10.0f ? 1 : 0;
        m_gridBarGrab = inside ? at : thumb.width * 0.5f;
        m_gridBarFromX = event.position.x;
        m_gridBarFromWidth = std::max(1.0f, thumb.width);
        m_gridBarFromBars = zoomTarget();
        const float edge = m_gridBarEnd < 0 ? lane.width : 0.0f; // the far side
        zoomGrid(m_gridBarFromBars, edge, true);
    } else if (m_gridBarGrab < 0.0f) return false;
    m_gridFollowSuspended = true; // the hand wins over the playhead
    if (m_gridBarEnd != 0) {
        const float moved = (event.position.x - m_gridBarFromX) * static_cast<float>(m_gridBarEnd);
        const auto loop = gridLoop();
        const float bars = std::clamp(m_gridBarFromBars * std::max(1.0f, m_gridBarFromWidth + moved) / m_gridBarFromWidth,
                                      std::min(ArsenalGridScroll::kFewestBars, loop.bars()), loop.bars());
        m_zoomBars = bars >= loop.bars() - 0.01f ? kZoomFit : bars;
        m_shownBars = zoomTarget();
        placeGrid(m_zoomAnchorBeat * (4.0f * gridStepWidth() + kGroupGap) - m_zoomAnchorX);
    } else {
        placeGrid(ArsenalGridScroll::offsetFor(event.position.x - lane.x - m_gridBarGrab, lane.width, maxScroll));
    }
    m_gridScrollTarget = m_gridScrollX;
    if (event.released && event.button == NUIMouseButton::Left) {
        if (m_gridBarEnd != 0) rememberZoom();
        m_gridBarGrab = -1.0f;
    }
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
