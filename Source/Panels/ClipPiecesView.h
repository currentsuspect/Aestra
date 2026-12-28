// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "ClipEditorMath.h"
#include "Models/AudioPiecesEdit.h"
#include "NUIComponent.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief The clip editor's waveform (CE-2, FD-107; redesigned 14 Dec 2026): an overview strip over a hero.
 *
 * The overview is the recording, whole, with a box over the stretch the hero shows (drag it to move the window).
 * The hero is what the clip PLAYS: the pieces in play order on the clip's time, in the output's colour, zoomed to
 * that window, with a time grid, the picked piece lit, and the clip's two trim handles (violet bars; what is outside
 * them is darkened). A playhead runs on both while anything plays.
 *
 * With the Slice tool a click on the hero cuts at the source frame it plays and a click on a boundary removes that
 * cut; with Select a click picks a piece and a drag moves it. The view only reports what was done: the panel decides
 * what that means and makes the undo step.
 */
class ClipPiecesView final : public AestraUI::NUIComponent {
public:
    enum class Tool { Select, Slice };
    enum class Handle { Start, End };

    /// The recording: min/max pairs across the whole source, its length and rate.
    void setSource(std::vector<float> peaks, uint64_t frames, double rate);
    /// What plays: the list, the clip's speed (rate, pitch) and its length in output frames at the source's rate.
    void setPieces(const AudioPieceList& list, double clipRate, double clipPitchSemitones, uint64_t clipFrames);
    /// Where the clip begins on the pieces' time (its Start): the first output frame it plays.
    void setStart(uint64_t startFrame);
    void setSelected(int piece);
    /// Pick every piece (Ctrl+A in the clip editor). The anchor stays the first piece, so the
    /// panel's knobs keep reading a piece while the actions edit the whole pick.
    void selectAllPieces();
    int selected() const { return m_selected; }
    /// Every picked piece, ascending; a plain click picks one, Ctrl+A picks them all.
    const std::vector<int>& selectedPieces() const { return m_selectedPieces; }
    bool isSelectedPiece(int piece) const;
    void setTool(Tool tool);
    /// Kept for the panel's snap button; the hero shows no grid (a cut is placed on the source, not the hero).
    void setSnapFrames(double framesPerStep);
    /// The waveform wears its output channel's colour; a transparent colour means the theme's neutral ink.
    void setInk(const AestraUI::NUIColor& color);
    /// The playhead in output frames on the pieces' time, or -1 when nothing plays. At zoom > 1 the window follows it.
    void setPlayhead(int64_t outputFrame);
    int64_t playhead() const { return m_playhead; }

    // --- zoom -------------------------------------------------------------------------------------------------------
    int zoom() const { return m_zoom; }
    double viewStart() const { return m_viewStart; }
    void setZoom(int zoom, double anchorFraction = 0.5); ///< around the frame at that fraction of the hero
    void zoomStep(int direction);
    void fit() { setZoom(1); }
    std::string zoomLabel() const { return std::to_string(m_zoom * 100) + "%"; }
    std::function<void()> onZoomChanged;

    // --- trim -------------------------------------------------------------------------------------------------------
    /// The clip's start and end on the pieces' time as shown now: a handle held shows where it is, not where it was.
    uint64_t startFrame() const { return previewing() ? m_previewStart : m_startFrames; }
    uint64_t endFrame() const { return previewing() ? m_previewEnd : m_startFrames + m_clipFrames; }
    /// Show the handles somewhere else (the End knob turning) until cleared, or until the clip is set again.
    void setTrimPreview(uint64_t start, uint64_t end);
    void clearTrimPreview();
    uint64_t sourceEndFrame() const { return spansEnd(); } ///< how far the end can go
    /// A handle held moved: the panel mirrors it (the End and Start knobs). Nothing is committed yet.
    std::function<void(uint64_t start, uint64_t end)> onTrimPreview;
    /// A handle let go having moved: the panel makes the one undo step.
    std::function<void(Handle handle, uint64_t start, uint64_t end)> onTrimCommit;

    // --- geometry the panel and tests read -----------------------------------------------------------------------------
    bool hasOverview() const; ///< false in a short panel: the hero takes all of it
    AestraUI::NUIRect overviewRect() const;
    AestraUI::NUIRect heroRect() const;
    float heroXOfFrame(double outputFrame) const; ///< x on screen of an output frame (outside the hero when off-window)

    std::function<void(uint64_t frame)> onCut;                 ///< Slice tool, a click on the hero away from a boundary: a SOURCE frame
    std::function<void(uint64_t cut)> onRemoveCut;             ///< Slice tool, a click on a boundary: the SOURCE cut under it
    std::function<void(int piece)> onSelect;                   ///< Select tool, a click on a piece (-1: on nothing)
    std::function<void(size_t from, size_t slot)> onMovePiece; ///< Select tool, a piece dragged to a gap (CE-3)

    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;

private:
    uint64_t spansEnd() const;
    bool previewing() const { return m_dragHandle || m_externalPreview; }
    uint64_t axisFrames() const;
    ClipEditorMath::Window window() const { return ClipEditorMath::windowFor(axisFrames(), m_zoom, m_viewStart); }
    void drawPeaks(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& rect, uint64_t from, uint64_t to,
                   bool reversed, const AestraUI::NUIColor& color, float gain = 1.0f) const;
    void drawOverview(AestraUI::NUIRenderer& renderer);
    void drawHero(AestraUI::NUIRenderer& renderer);
    void drawGrid(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& hero, const ClipEditorMath::Window& win);
    bool trimHandleAt(const AestraUI::NUIPoint& position, Handle& handle) const;
    bool handleWheel(const AestraUI::NUIMouseEvent& event);
    double heroFrameAt(float x) const;
    float minTrimFrames() const;

    std::vector<float> m_peaks;
    uint64_t m_sourceFrames{0};
    double m_sourceRate{0.0};
    AudioPieceList m_list;
    std::vector<AudioPieces::PlaySpan> m_spans;
    uint64_t m_clipFrames{0};
    uint64_t m_startFrames{0};
    int m_selected{-1}; ///< the picked piece the knobs read (the anchor of a multi-pick)
    std::vector<int> m_selectedPieces; ///< every picked piece, ascending
    Tool m_tool{Tool::Select};
    double m_snapFrames{0.0};
    int64_t m_playhead{-1};
    int m_zoom{1};
    double m_viewStart{0.0};
    float m_cutPreviewX{-1.0f};
    int m_pressPiece{-1}; ///< the piece a press on the hero landed on, until release
    float m_pressX{0.0f};
    bool m_dragging{false}; ///< moved far enough to be a drag: a line shows where it will land
    size_t m_dropSlot{0};
    bool m_boxDrag{false};  ///< the overview's box is held
    float m_boxGrab{0.0f};  ///< where in the box it was taken, in pixels
    bool m_dragHandle{false}; ///< a trim handle is held
    bool m_externalPreview{false}; ///< the panel is showing a trim (the End knob) the handles did not make
    Handle m_handle{Handle::Start};
    uint64_t m_previewStart{0};
    uint64_t m_previewEnd{0};
    AestraUI::NUIColor m_ink{0.0f, 0.0f, 0.0f, 0.0f};
};

} // namespace Audio
} // namespace Aestra
