// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "ClipPiecesView.h"

#include "Models/AudioPiecesEdit.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"

#include <algorithm>
#include <cmath>

using namespace AestraUI;

namespace Aestra {
namespace Audio {

namespace {
constexpr float kLabelH = 16.0f; // the strip's name above it
constexpr float kStripGap = 10.0f;
constexpr float kLineHitPx = 5.0f; // a click this close to a slice line acts on the line

NUIColor themed(const char* name) {
    return NUIThemeManager::getInstance().getColor(name);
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
    repaint();
}

void ClipPiecesView::setInk(const NUIColor& color) {
    m_ink = color;
    repaint();
}

void ClipPiecesView::setPlayhead(int64_t outputFrame) {
    if (outputFrame == m_playhead)
        return;
    m_playhead = outputFrame;
    repaint();
}

NUIRect ClipPiecesView::sourceRect() const {
    const auto b = getBounds();
    const float h = std::max(0.0f, (b.height - kLabelH * 2.0f - kStripGap) * 0.42f);
    return {b.x, b.y + kLabelH, b.width, h};
}

NUIRect ClipPiecesView::playsRect() const {
    const auto b = getBounds();
    const auto s = sourceRect();
    const float top = s.bottom() + kStripGap + kLabelH;
    return {b.x, top, b.width, std::max(0.0f, b.bottom() - top)};
}

/// The Plays as strip shows the clip's length, or all the pieces when they run past it.
uint64_t ClipPiecesView::axisFrames() const {
    uint64_t end = 0;
    for (const auto& s : m_spans)
        end = std::max(end, s.start + s.length);
    return std::max(end, m_clipFrames);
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

void ClipPiecesView::onRender(NUIRenderer& renderer) {
    if (!isVisible())
        return;
    const NUIColor bed = themed("backgroundSecondary");
    const NUIColor ink = m_ink.a > 0.0f ? m_ink : themed("textSecondary");
    const NUIColor muted = themed("textMuted");
    const NUIColor accent = themed("accentPrimary");
    const NUIColor line = themed("textPrimary");
    const NUIRect src = sourceRect();
    const NUIRect plays = playsRect();

    // Source: the recording, slice lines across it, the picked piece lit where it came from.
    renderer.drawText("SOURCE", {src.x, src.y - kLabelH + 2.0f}, 10.0f, muted);
    renderer.fillRect(src, bed);
    const auto xOfFrame = [&](double frame) {
        return src.x +
               static_cast<float>(frame / std::max<double>(1.0, static_cast<double>(m_sourceFrames))) * src.width;
    };
    for (size_t i = 0; i < m_list.pieces.size(); ++i) { // every picked piece lights where it came from
        if (!isSelectedPiece(static_cast<int>(i)))
            continue;
        const AudioPiece& pickedPiece = m_list.pieces[i];
        renderer.fillRect({xOfFrame(static_cast<double>(pickedPiece.start)), src.y,
                           std::max(1.0f, xOfFrame(static_cast<double>(pickedPiece.end())) -
                                              xOfFrame(static_cast<double>(pickedPiece.start))),
                           src.height},
                          accent.withAlpha(0.16f));
    }
    if (m_tool == Tool::Slice && m_snapFrames >= 1.0 && m_sourceFrames > 0 &&
        src.width / (static_cast<double>(m_sourceFrames) / m_snapFrames) >= 4.0) { // a grid denser than 4 px is noise
        for (double f = m_snapFrames; f < static_cast<double>(m_sourceFrames); f += m_snapFrames)
            renderer.fillRect({xOfFrame(f), src.y, 1.0f, src.height}, muted.withAlpha(0.18f));
    }
    drawPeaks(renderer, src, 0, m_sourceFrames, false, ink);
    for (uint64_t c : m_list.cuts)
        renderer.fillRect({xOfFrame(static_cast<double>(c)), src.y, 1.0f, src.height}, line);
    if (m_tool == Tool::Slice && m_cutPreviewX >= src.x && m_cutPreviewX < src.right())
        renderer.fillRect({std::floor(m_cutPreviewX), src.y, 1.0f, src.height}, accent);

    // Plays as: the pieces in order on the clip's time, the clip's end marked.
    renderer.drawText("PLAYS AS", {plays.x, plays.y - kLabelH + 2.0f}, 10.0f, muted);
    renderer.fillRect(plays, bed);
    const uint64_t axis = axisFrames();
    if (axis > 0 && plays.width > 0.0f) {
        const auto xOfOut = [&](uint64_t frame) {
            return plays.x + static_cast<float>(static_cast<double>(frame) / static_cast<double>(axis)) * plays.width;
        };
        for (const auto& s : m_spans) {
            const AudioPiece& p = m_list.pieces[s.piece];
            const float x0 = xOfOut(s.start);
            const float x1 = xOfOut(s.start + s.length);
            const NUIRect r{x0, plays.y, std::max(1.0f, x1 - x0 - 1.0f), plays.height}; // 1 px gap between pieces
            const bool isPicked = isSelectedPiece(static_cast<int>(s.piece));
            const bool pastEnd = s.start >= m_clipFrames;
            if (isPicked)
                renderer.fillRect(r, accent.withAlpha(0.16f));
            const NUIColor wave = (isPicked ? accent : ink).withAlpha(pastEnd ? 0.3f : 1.0f);
            // A piece's waveform is drawn at its own gain (CE-3), so a turned-down piece looks quieter.
            drawPeaks(renderer, {r.x, r.y + 6.0f, r.width, r.height - 6.0f}, p.start, p.end(), p.reversed, wave,
                      std::pow(10.0f, p.gainDb / 20.0f));
            if (isPicked)
                renderer.fillRect({r.x, r.y, r.width, 2.0f}, accent);
            if (p.reversed && r.width >= 12.0f) // marked by more than colour (kit rule)
                renderer.drawText("R", {r.x + 3.0f, r.y + 4.0f}, 10.0f, line);
        }
        if (m_clipFrames > 0 && m_clipFrames < axis) {
            const float endX = xOfOut(m_clipFrames);
            renderer.fillRect({endX, plays.y, plays.right() - endX, plays.height}, bed.withAlpha(0.55f));
            renderer.fillRect({endX, plays.y - 4.0f, 1.0f, plays.height + 4.0f}, muted);
        }
        if (m_dragging && !m_spans.empty()) { // where the dragged piece will land
            uint64_t at = m_spans.front().start;
            for (const auto& s : m_spans)
                if (s.piece + 1 == m_dropSlot)
                    at = s.start + s.length;
            renderer.fillRect({xOfOut(at) - 1.0f, plays.y - 3.0f, 2.0f, plays.height + 6.0f}, accent);
        }
        if (m_playhead >= 0)
            renderer.fillRect({xOfOut(static_cast<uint64_t>(m_playhead)), plays.y, 1.0f, plays.height}, accent);
    }
    setDirty(false);
}

bool ClipPiecesView::onMouseEvent(const NUIMouseEvent& event) {
    const NUIRect src = sourceRect();
    const NUIRect plays = playsRect();
    const bool inSource = src.contains(event.position);
    const bool inPlays = plays.contains(event.position);
    const float preview = (m_tool == Tool::Slice && inSource) ? event.position.x : -1.0f;
    if (preview != m_cutPreviewX) {
        m_cutPreviewX = preview;
        repaint();
    }
    // CE-3: a press on a piece in Plays as, then a move of more than 4 px, is a drag to a new place.
    if (m_pressPiece >= 0 && !event.pressed && !event.released && event.button == NUIMouseButton::None) {
        if (!m_dragging && std::fabs(event.position.x - m_pressX) > 4.0f)
            m_dragging = true;
        if (m_dragging) {
            m_dropSlot = AudioPieces::slotAtX(m_spans, axisFrames(), plays.width, event.position.x - plays.x);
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
    if (!event.pressed || event.button != NUIMouseButton::Left || (!inSource && !inPlays))
        return inSource || inPlays;
    if (inSource && m_tool == Tool::Slice) {
        uint64_t cut = 0;
        if (AudioPieces::cutNear(m_list.cuts, m_sourceFrames, src.width, event.position.x - src.x, kLineHitPx, cut)) {
            if (onRemoveCut)
                onRemoveCut(cut);
        } else if (onCut) {
            onCut(AudioPieces::frameAtX(m_sourceFrames, src.width, event.position.x - src.x));
        }
        return true;
    }
    int piece = -1;
    if (inPlays) {
        piece = AudioPieces::pieceAtX(m_spans, axisFrames(), plays.width, event.position.x - plays.x);
        m_pressPiece = piece;
        m_pressX = event.position.x;
    } else { // Select on the source: the first piece that plays that stretch
        const uint64_t f = AudioPieces::frameAtX(m_sourceFrames, src.width, event.position.x - src.x);
        for (size_t i = 0; i < m_list.pieces.size() && piece < 0; ++i)
            if (f >= m_list.pieces[i].start && f < m_list.pieces[i].end())
                piece = static_cast<int>(i);
    }
    setSelected(piece);
    if (onSelect)
        onSelect(piece);
    return true;
}

} // namespace Audio
} // namespace Aestra
