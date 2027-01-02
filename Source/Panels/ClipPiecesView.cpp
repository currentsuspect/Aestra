// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "ClipPiecesView.h"

#include "Models/AudioPiecesEdit.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "NUIDepth.h"
#include "NUISkin.h"
#include "TextFit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace AestraUI;
namespace M = Aestra::Audio::ClipEditorMath;

namespace Aestra {
namespace Audio {

namespace {
constexpr float kSideMargin = 4.0f;    // with the panel's 16 px: the 20 px the strips sit in from the edge
constexpr float kHeroFirst = 60.0f; // the hero gets at least this before the overview gets any
constexpr float kOverviewH = 34.0f;
constexpr float kOverviewGap = 10.0f;
constexpr float kBoundaryHitPx = 5.0f; // a click this close to a piece boundary acts on it
constexpr float kHandleHitPx = 7.0f;   // and this close to a trim handle takes it
constexpr float kBarW = 3.0f;
constexpr float kGripW = 12.0f;
constexpr float kGripH = 18.0f;
constexpr float kMinGridPx = 72.0f;    // grid lines no closer than this
constexpr double kMinTrimSeconds = 0.01;

NUIColor themed(const char* name) {
    return NUIThemeManager::getInstance().getColor(name);
}

/// The first of 10 ms .. 60 s steps that puts grid lines at least kMinGridPx apart.
double gridStepSeconds(double secondsPerPixel) {
    static const double steps[] = {0.01, 0.02, 0.05, 0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 30.0, 60.0, 120.0, 300.0};
    for (double s : steps)
        if (s / std::max(1e-9, secondsPerPixel) >= kMinGridPx)
            return s;
    return steps[sizeof(steps) / sizeof(steps[0]) - 1];
}

std::string secondsLabel(double seconds) {
    char text[32];
    std::snprintf(text, sizeof(text), "%g s", std::round(seconds * 1000.0) / 1000.0);
    return text;
}
} // namespace

void ClipPiecesView::setSource(std::vector<float> peaks, uint64_t frames, double rate) {
    m_peaks = std::move(peaks);
    m_sourceFrames = frames;
    m_sourceRate = rate;
    repaint();
}

void ClipPiecesView::setPieces(const AudioPieceList& list, double clipRate, double clipPitchSemitones,
                               uint64_t clipFrames) {
    AudioPieceList shown = list;
    AudioPieces::ensurePieces(shown, m_sourceFrames); // an unsliced clip shows as one piece
    if (shown.pieces != m_list.pieces) { // the pieces changed under a held press (a key, undo): that drag is void
        m_pressPiece = -1;
        m_dragging = false;
    }
    m_list = std::move(shown);
    m_spans = AudioPieces::playSpans(m_list, m_sourceFrames, m_sourceRate, clipRate, clipPitchSemitones);
    m_clipFrames = clipFrames;
    m_dragHandle = false; // the model moved (or a trim landed): a held preview is void
    m_externalPreview = false;
    if (m_selected >= static_cast<int>(m_list.pieces.size()))
        m_selected = m_list.pieces.empty() ? -1 : static_cast<int>(m_list.pieces.size()) - 1;
    // The pick follows the list: pieces that are gone drop out, and the anchor stays picked.
    m_selectedPieces.erase(std::remove_if(m_selectedPieces.begin(), m_selectedPieces.end(),
                                          [&](int p) {
                                              return p < 0 || p >= static_cast<int>(m_list.pieces.size());
                                          }),
                           m_selectedPieces.end());
    if (m_selected >= 0 && std::find(m_selectedPieces.begin(), m_selectedPieces.end(), m_selected) ==
                                m_selectedPieces.end()) {
        m_selectedPieces.push_back(m_selected);
        std::sort(m_selectedPieces.begin(), m_selectedPieces.end());
    }
    repaint();
}

void ClipPiecesView::setStart(uint64_t startFrame) {
    if (startFrame == m_startFrames)
        return;
    m_startFrames = startFrame;
    repaint();
}

void ClipPiecesView::setTrimPreview(uint64_t start, uint64_t end) {
    const double minLen = static_cast<double>(minTrimFrames());
    m_previewStart = start;
    m_previewEnd = static_cast<uint64_t>(std::llround(
        M::clampTrimEnd(static_cast<double>(end), static_cast<double>(start), std::max(spansEnd(), start + 1), minLen)));
    m_externalPreview = true;
    repaint();
}

void ClipPiecesView::clearTrimPreview() {
    m_externalPreview = false;
    repaint();
}

void ClipPiecesView::setSelected(int piece) {
    m_selected = (piece >= 0 && piece < static_cast<int>(m_list.pieces.size())) ? piece : -1;
    m_selectedPieces = m_selected >= 0 ? std::vector<int>{m_selected} : std::vector<int>{};
    repaint();
}

void ClipPiecesView::selectAllPieces() {
    m_selectedPieces.clear();
    for (size_t i = 0; i < m_list.pieces.size(); ++i)
        m_selectedPieces.push_back(static_cast<int>(i));
    m_selected = m_selectedPieces.empty() ? -1 : m_selectedPieces.front();
    repaint();
}

bool ClipPiecesView::isSelectedPiece(int piece) const { // the pick is kept ascending by every writer
    return piece == m_selected ||
           std::binary_search(m_selectedPieces.begin(), m_selectedPieces.end(), piece);
}

void ClipPiecesView::setTool(Tool tool) {
    m_tool = tool;
    repaint();
}

void ClipPiecesView::setSnapFrames(double framesPerStep) {
    m_snapFrames = framesPerStep;
}

void ClipPiecesView::setInk(const NUIColor& color) {
    m_ink = color;
    repaint();
}

void ClipPiecesView::setPlayhead(int64_t outputFrame) {
    if (outputFrame < 0)
        outputFrame = -1;
    if (outputFrame >= 0 && m_zoom > 1 && !m_boxDrag)
        m_viewStart = M::followedViewStart(m_viewStart, outputFrame, axisFrames(), m_zoom);
    if (outputFrame == m_playhead)
        return;
    m_playhead = outputFrame;
    repaint();
}

void ClipPiecesView::setZoom(int zoom, double anchorFraction) {
    const int next = std::clamp(zoom, M::kZoomSteps[0], M::kZoomSteps[M::kZoomStepCount - 1]);
    if (next == m_zoom)
        return;
    m_viewStart = M::zoomedViewStart(m_viewStart, axisFrames(), m_zoom, next, anchorFraction);
    m_zoom = next;
    repaint();
    if (onZoomChanged)
        onZoomChanged();
}

void ClipPiecesView::zoomStep(int direction) {
    setZoom(M::stepZoom(m_zoom, direction));
}

bool ClipPiecesView::hasOverview() const {
    return getBounds().height >= kOverviewH + kOverviewGap + kHeroFirst;
}

NUIRect ClipPiecesView::overviewRect() const {
    const auto b = getBounds();
    return {b.x + kSideMargin, b.y, std::max(0.0f, b.width - kSideMargin * 2.0f), hasOverview() ? kOverviewH : 0.0f};
}

NUIRect ClipPiecesView::heroRect() const {
    const auto b = getBounds();
    const float top = hasOverview() ? b.y + kOverviewH + kOverviewGap : b.y;
    return {b.x + kSideMargin, top, std::max(0.0f, b.width - kSideMargin * 2.0f), std::max(0.0f, b.bottom() - top)};
}

float ClipPiecesView::heroXOfFrame(double outputFrame) const {
    const NUIRect hero = heroRect();
    return hero.x + static_cast<float>(M::frameToX(outputFrame, window(), hero.width));
}

double ClipPiecesView::heroFrameAt(float x) const {
    const NUIRect hero = heroRect();
    return M::xToFrame(x - hero.x, window(), hero.width, axisFrames());
}

uint64_t ClipPiecesView::spansEnd() const {
    uint64_t end = 0;
    for (const auto& s : m_spans)
        end = std::max(end, s.start + s.length);
    return end;
}

/// The hero shows the pieces' time, or the clip's own span when that runs past them.
uint64_t ClipPiecesView::axisFrames() const {
    return std::max(spansEnd(), m_startFrames + m_clipFrames);
}

float ClipPiecesView::minTrimFrames() const {
    return static_cast<float>(std::max(1.0, kMinTrimSeconds * m_sourceRate));
}

void ClipPiecesView::drawPeaks(NUIRenderer& renderer, const NUIRect& rect, uint64_t from, uint64_t to, bool reversed,
                               const NUIColor& color, float gain) const {
    const size_t buckets = m_peaks.size() / 2;
    if (buckets == 0 || m_sourceFrames == 0 || to <= from || rect.width < 1.0f || rect.height < 2.0f)
        return;
    const float mid = rect.y + rect.height * 0.5f;
    const float half = rect.height * 0.5f - 1.0f;
    const int columns = static_cast<int>(rect.width);
    const double framesPerColumn = static_cast<double>(to - from) / columns;
    for (int x = 0; x < columns; ++x) {
        const int col = reversed ? columns - 1 - x : x;
        const double f0 = static_cast<double>(from) + col * framesPerColumn;
        const double f1 = f0 + framesPerColumn;
        size_t b0 = static_cast<size_t>(f0 / static_cast<double>(m_sourceFrames) * buckets);
        size_t b1 = static_cast<size_t>(std::ceil(f1 / static_cast<double>(m_sourceFrames) * buckets));
        b0 = std::min(b0, buckets - 1);
        b1 = std::clamp(b1, b0 + 1, buckets);
        float hi = 0.0f, lo = 0.0f;
        for (size_t b = b0; b < b1; ++b) {
            hi = std::max(hi, m_peaks[b * 2]);
            lo = std::min(lo, m_peaks[b * 2 + 1]);
        }
        const float top = mid - std::clamp(hi * gain, 0.0f, 1.0f) * half;
        const float bottom = mid - std::clamp(lo * gain, -1.0f, 0.0f) * half;
        renderer.fillRect({rect.x + static_cast<float>(x), top, 1.0f, std::max(1.0f, bottom - top)}, color);
    }
}

void ClipPiecesView::drawOverview(NUIRenderer& renderer) {
    if (!hasOverview())
        return;
    const NUIRect strip = overviewRect();
    if (Skin::dark()) Depth::bed(renderer, strip, 7.0f);
    else renderer.fillRect(strip, themed("timelineBed"));
    drawPeaks(renderer, strip, 0, m_sourceFrames, false, themed("textMuted"));
    if (m_sourceFrames > 0) {  // every picked piece lights where it came from in the source
        const auto xOfSource = [&strip, this](uint64_t frame) {
            return strip.x + static_cast<float>(frame) / static_cast<float>(m_sourceFrames) * strip.width;
        };
        for (const int piece : m_selectedPieces) {
            if (piece < 0 || piece >= static_cast<int>(m_list.pieces.size()))
                continue;
            const AudioPiece& pickedPiece = m_list.pieces[piece];
            const float x0 = xOfSource(pickedPiece.start);
            renderer.fillRect(
                {x0, strip.y, std::max(1.0f, xOfSource(pickedPiece.end()) - x0), strip.height},
                themed("primary").withAlpha(0.16f));
        }
    }
    const uint64_t axis = axisFrames();
    if (axis == 0 || strip.width <= 0.0f)
        return;
    // The box: the stretch the hero shows.
    const auto box = M::overviewBox(window(), axis, strip.width);
    const NUIRect r{strip.x + static_cast<float>(box.x), strip.y, std::max(2.0f, static_cast<float>(box.width)), strip.height};
    const float corner = Skin::dark() ? 6.0f : 0.0f;
    if (corner > 0.0f) {
        renderer.fillRoundedRect(r, corner, themed("textPrimary").withAlpha(0.06f));
        renderer.strokeRoundedRect(r, corner, 1.5f, themed("textSecondary"));
    } else {
        renderer.fillRect(r, themed("textPrimary").withAlpha(0.06f));
        renderer.strokeRect(r, 1.5f, themed("textSecondary"));
    }
    if (m_playhead >= 0) {
        const float x = strip.x + static_cast<float>(static_cast<double>(m_playhead) / static_cast<double>(axis)) * strip.width;
        renderer.fillRect({x - 0.75f, strip.y, 1.5f, strip.height}, themed("textPrimary"));
    }
}

void ClipPiecesView::drawGrid(NUIRenderer& renderer, const NUIRect& hero, const M::Window& win) {
    if (!(m_sourceRate > 0.0) || win.length <= 0.0 || hero.width <= 0.0f)
        return;
    const NUIColor muted = themed("textMuted");
    const double step = gridStepSeconds(win.length / m_sourceRate / hero.width);
    const double stepFrames = step * m_sourceRate;
    const float start0 = heroXOfFrame(static_cast<double>(startFrame())), end0 = heroXOfFrame(static_cast<double>(endFrame()));
    for (double f = std::ceil(win.start / stepFrames) * stepFrames; f < win.start + win.length; f += stepFrames) {
        const float x = hero.x + static_cast<float>(M::frameToX(f, win, hero.width));
        renderer.fillRect({std::floor(x), hero.y, 1.0f, hero.height}, muted.withAlpha(0.16f));
        const std::string label = secondsLabel(f / m_sourceRate);
        const float w = renderer.measureText(label, 10.0f).width;
        const NUIRect box{x + 3.0f, hero.y + 2.0f, w, 12.0f};
        const auto under = [&box](float gripX) { return box.right() > gripX - kGripW - 2.0f && box.x < gripX + kGripW + 2.0f; };
        const bool underGrip = under(start0) || under(end0);
        if (box.right() <= hero.right() && !underGrip)
            renderer.drawText(label, {box.x, box.y}, 10.0f, muted);
    }
}

void ClipPiecesView::drawHero(NUIRenderer& renderer) {
    const NUIRect hero = heroRect();
    const NUIColor bed = themed("timelineBed");
    const NUIColor ink = m_ink.a > 0.0f ? m_ink : themed("textSecondary");
    const NUIColor accent = themed("primary");
    const NUIColor line = themed("textPrimary");
    if (Skin::dark()) Depth::bed(renderer, hero, 8.0f);
    else renderer.fillRect(hero, bed);
    const uint64_t axis = axisFrames();
    if (axis == 0 || hero.width <= 0.0f)
        return;
    const M::Window win = window();
    drawGrid(renderer, hero, win);

    const auto xOf = [&](double frame) { return hero.x + static_cast<float>(M::frameToX(frame, win, hero.width)); };
    const double winEnd = win.start + win.length;
    for (const auto& s : m_spans) {
        const double s0 = static_cast<double>(s.start), s1 = static_cast<double>(s.start + s.length);
        const double a = std::max(s0, win.start), b = std::min(s1, winEnd);
        if (b <= a || s.length == 0)
            continue;
        const AudioPiece& p = m_list.pieces[s.piece];
        const float x0 = std::max(hero.x, xOf(a));
        const float x1 = std::min(hero.right(), xOf(b));
        const NUIRect r{x0, hero.y, std::max(1.0f, x1 - x0 - (s1 <= winEnd ? 1.0f : 0.0f)), hero.height}; // 1 px gap between pieces
        const bool isPicked = isSelectedPiece(static_cast<int>(s.piece));
        if (isPicked)
            renderer.fillRect(r, accent.withAlpha(0.16f));
        // The part of the piece in the window, as the stretch of source it plays (a reversed piece is mirrored).
        const double fa = (a - s0) / static_cast<double>(s.length), fb = (b - s0) / static_cast<double>(s.length);
        const double len = static_cast<double>(p.length);
        const uint64_t from = static_cast<uint64_t>(std::llround(p.reversed ? static_cast<double>(p.end()) - fb * len
                                                                           : static_cast<double>(p.start) + fa * len));
        const uint64_t to = static_cast<uint64_t>(std::llround(p.reversed ? static_cast<double>(p.end()) - fa * len
                                                                         : static_cast<double>(p.start) + fb * len));
        // A piece's waveform is drawn at its own gain (CE-3), so a turned-down piece looks quieter.
        drawPeaks(renderer, {r.x, r.y + 6.0f, r.width, r.height - 12.0f}, from, to, p.reversed,
                  isPicked ? accent : ink, std::pow(10.0f, p.gainDb / 20.0f));
        if (isPicked)
            renderer.fillRect({r.x, r.y, r.width, 2.0f}, accent);
        if (p.reversed && a <= s0 + 1.0 && r.width >= 12.0f) // marked by more than colour (kit rule)
            renderer.drawText("R", {r.x + 3.0f, r.y + 16.0f}, 10.0f, line);
    }

    // What is outside the trim is darkened; the handles are the clip's two edges.
    const double start = static_cast<double>(startFrame()), end = static_cast<double>(endFrame());
    const float sx = xOf(start), ex = xOf(end);
    const NUIColor shade{0.0f, 0.0f, 0.0f, 0.6f};
    if (sx > hero.x)
        renderer.fillRect({hero.x, hero.y, std::min(sx, hero.right()) - hero.x, hero.height}, shade);
    if (ex < hero.right())
        renderer.fillRect({std::max(ex, hero.x), hero.y, hero.right() - std::max(ex, hero.x), hero.height}, shade);
    // Both grips sit at the top and point into the clip, like the brackets around what is kept; two notches say they are held.
    const auto drawHandle = [&](float x, bool isStart) {
        if (x < hero.x - 1.0f || x > hero.right() + 1.0f)
            return;
        renderer.fillRect({x - kBarW * 0.5f, hero.y, kBarW, hero.height}, accent);
        const float gx = std::clamp(isStart ? x - kBarW * 0.5f : x + kBarW * 0.5f - kGripW, hero.x, std::max(hero.x, hero.right() - kGripW));
        renderer.fillRoundedRect({gx, hero.y, kGripW, kGripH}, 3.0f, accent);
        for (const float notch : {4.0f, 7.0f})
            renderer.fillRect({gx + notch, hero.y + 5.0f, 1.0f, kGripH - 10.0f}, themed("textOnPrimary").withAlpha(0.75f));
    };
    drawHandle(sx, true);
    drawHandle(ex, false);

    if (m_tool == Tool::Slice && m_cutPreviewX >= hero.x && m_cutPreviewX < hero.right() && !m_dragHandle)
        renderer.fillRect({std::floor(m_cutPreviewX), hero.y, 1.0f, hero.height}, line.withAlpha(0.7f));
    if (m_dragging && !m_spans.empty()) { // where the dragged piece will land
        uint64_t at = m_spans.front().start;
        for (const auto& s : m_spans)
            if (s.piece + 1 == m_dropSlot)
                at = s.start + s.length;
        renderer.fillRect({xOf(static_cast<double>(at)) - 1.0f, hero.y - 3.0f, 2.0f, hero.height + 6.0f}, accent);
    }
    if (m_playhead >= 0) {
        const float x = xOf(static_cast<double>(m_playhead));
        if (x >= hero.x && x <= hero.right())
            renderer.fillRect({x - 1.0f, hero.y, 2.0f, hero.height}, line);
    }
}

void ClipPiecesView::onRender(NUIRenderer& renderer) {
    if (!isVisible())
        return;
    drawOverview(renderer);
    drawHero(renderer);
    setDirty(false);
}

bool ClipPiecesView::trimHandleAt(const NUIPoint& position, Handle& handle) const {
    const NUIRect hero = heroRect();
    if (!hero.contains(position) || axisFrames() == 0)
        return false;
    const float sd = std::fabs(position.x - heroXOfFrame(static_cast<double>(startFrame())));
    const float ed = std::fabs(position.x - heroXOfFrame(static_cast<double>(endFrame())));
    if (std::min(sd, ed) > kHandleHitPx) {
        // The grips reach further into the clip than the bars' own reach: anywhere on one takes it.
        if (position.y > hero.y + kGripH || std::min(sd, ed) > kGripW)
            return false;
        const bool inside = position.x > heroXOfFrame(static_cast<double>(startFrame())) &&
                            position.x < heroXOfFrame(static_cast<double>(endFrame()));
        if (!inside)
            return false;
    }
    handle = sd < ed ? Handle::Start : Handle::End; // both on one spot (a clip squeezed to nothing): the end moves
    return true;
}

bool ClipPiecesView::handleWheel(const NUIMouseEvent& event) {
    const NUIRect hero = heroRect(), strip = overviewRect();
    if (!hero.contains(event.position) && !strip.contains(event.position))
        return false;
    const bool ctrl = static_cast<bool>(event.modifiers & NUIModifiers::Ctrl);
    if (ctrl) {
        const NUIRect over = hero.contains(event.position) ? hero : strip;
        const double fraction = over.width > 0.0f ? (event.position.x - over.x) / over.width : 0.5;
        setZoom(M::stepZoom(m_zoom, event.wheelDelta > 0.0f ? +1 : -1), fraction);
        return true;
    }
    if (m_zoom <= 1)
        return false; // nothing to scroll: leave the wheel to whoever is under it
    m_viewStart = M::scrolledViewStart(m_viewStart, axisFrames(), m_zoom, -static_cast<double>(event.wheelDelta));
    repaint();
    return true;
}

bool ClipPiecesView::onMouseEvent(const NUIMouseEvent& event) {
    if (event.wheelDelta != 0.0f)
        return handleWheel(event);
    const NUIRect strip = overviewRect();
    const NUIRect hero = heroRect();
    const bool inStrip = strip.contains(event.position);
    const bool inHero = hero.contains(event.position);
    const bool isMove = !event.pressed && !event.released && event.button == NUIMouseButton::None;
    const uint64_t axis = axisFrames();

    const float preview = (m_tool == Tool::Slice && inHero) ? event.position.x : -1.0f;
    if (preview != m_cutPreviewX) {
        m_cutPreviewX = preview;
        repaint();
    }

    // The overview's box, held: the window follows the pointer.
    if (m_boxDrag) {
        if (event.released && event.button == NUIMouseButton::Left) {
            m_boxDrag = false;
            return true;
        }
        if (isMove) {
            m_viewStart = M::viewStartFromOverviewDrag(event.position.x - strip.x, m_boxGrab, strip.width, axis, m_zoom);
            repaint();
            return true;
        }
    }

    // A trim handle, held: it previews as it moves and lands once on release.
    if (m_dragHandle) {
        if (isMove) {
            const double frame = heroFrameAt(event.position.x);
            const double minLen = static_cast<double>(minTrimFrames());
            if (m_handle == Handle::Start) {
                m_previewStart = static_cast<uint64_t>(std::llround(M::clampTrimStart(frame, static_cast<double>(m_previewEnd), minLen)));
            } else {
                m_previewEnd = static_cast<uint64_t>(std::llround(
                    M::clampTrimEnd(frame, static_cast<double>(m_previewStart), std::max(spansEnd(), m_previewStart + 1), minLen)));
            }
            repaint();
            if (onTrimPreview)
                onTrimPreview(m_previewStart, m_previewEnd);
            return true;
        }
        if (event.released && event.button == NUIMouseButton::Left) {
            const bool moved = m_previewStart != m_startFrames || m_previewEnd != m_startFrames + m_clipFrames;
            const Handle handle = m_handle;
            const uint64_t s = m_previewStart, e = m_previewEnd;
            repaint();
            if (moved && onTrimCommit)
                onTrimCommit(handle, s, e); // the panel re-reads the model, which clears the preview (setPieces)
            m_dragHandle = false;
            return true;
        }
    }

    // CE-3: a press on a piece, then a move of more than 4 px, is a drag to a new place.
    if (m_pressPiece >= 0 && isMove) {
        if (!m_dragging && std::fabs(event.position.x - m_pressX) > 4.0f)
            m_dragging = true;
        if (m_dragging) {
            m_dropSlot = AudioPieces::slotAtX(m_spans, axis, 1.0f, static_cast<float>(heroFrameAt(event.position.x) / static_cast<double>(std::max<uint64_t>(1, axis))));
            repaint();
        }
        return true;
    }
    if (event.released && event.button == NUIMouseButton::Left && m_pressPiece >= 0) {
        const bool dropped = m_dragging;
        const auto from = static_cast<size_t>(m_pressPiece);
        m_pressPiece = -1;
        m_dragging = false;
        repaint();
        if (dropped && onMovePiece)
            onMovePiece(from, m_dropSlot);
        return true;
    }
    if (!event.pressed || event.button != NUIMouseButton::Left || (!inStrip && !inHero))
        return inStrip || inHero;

    if (inStrip) { // a press on the overview takes the box (by where it is held), or centres it there
        if (axis == 0)
            return true;
        const auto box = M::overviewBox(window(), axis, strip.width);
        const float x = event.position.x - strip.x;
        m_boxGrab = (x >= box.x && x <= box.x + box.width) ? static_cast<float>(x - box.x) : static_cast<float>(box.width * 0.5);
        m_boxDrag = true;
        m_viewStart = M::viewStartFromOverviewDrag(x, m_boxGrab, strip.width, axis, m_zoom);
        repaint();
        return true;
    }

    Handle handle = Handle::Start;
    if (trimHandleAt(event.position, handle)) {
        m_dragHandle = true;
        m_handle = handle;
        m_previewStart = m_startFrames;
        m_previewEnd = m_startFrames + m_clipFrames;
        return true;
    }
    const double frame = heroFrameAt(event.position.x);
    if (m_tool == Tool::Slice) {
        const int boundary = M::boundaryNear(m_spans, window(), hero.width, event.position.x - hero.x, kBoundaryHitPx);
        uint64_t cut = 0;
        if (boundary >= 0 && M::cutForBoundary(m_list, m_spans, boundary, cut)) {
            if (onRemoveCut)
                onRemoveCut(cut);
        } else if (boundary < 0) {
            uint64_t source = 0;
            if (M::outputToSource(m_spans, m_list, static_cast<uint64_t>(frame), m_sourceFrames, source) && onCut)
                onCut(source);
        }
        return true;
    }
    const int piece = AudioPieces::pieceAtX(m_spans, axis, 1.0f, static_cast<float>(frame / static_cast<double>(std::max<uint64_t>(1, axis))));
    m_pressPiece = piece;
    m_pressX = event.position.x;
    setSelected(piece);
    if (onSelect)
        onSelect(piece);
    return true;
}

} // namespace Audio
} // namespace Aestra
