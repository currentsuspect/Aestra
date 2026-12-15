// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "Models/AudioPiecesEdit.h"
#include "NUIComponent.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief The clip editor's two strips (CE-2, FD-107): the recording on top, what plays underneath.
 *
 * "Source" is the recording itself. It never changes; slice lines cut it, and the picked piece lights up
 * where it came from. "Plays as" is the pieces in play order on the clip's time, each drawn from its own
 * stretch (a reversed piece mirrored, with an R), the clip's end marked. With the Slice tool a click on
 * the source cuts there and a click on a line removes it; with Select a click on either strip picks a
 * piece. The view only reports what was clicked: the panel decides what that does and makes the undo step.
 */
class ClipPiecesView final : public AestraUI::NUIComponent {
public:
    enum class Tool { Select, Slice };

    /// The recording: min/max pairs across the whole source, its length and rate.
    void setSource(std::vector<float> peaks, uint64_t frames, double rate);
    /// What plays: the list, the clip's speed (rate, pitch) and its length in output frames at the source's rate.
    void setPieces(const AudioPieceList& list, double clipRate, double clipPitchSemitones, uint64_t clipFrames);
    void setSelected(int piece);
    /// Pick every piece (Ctrl+A in the clip editor). The anchor stays the first piece, so the
    /// panel's knobs keep reading a piece while the actions edit the whole pick.
    void selectAllPieces();
    int selected() const { return m_selected; }
    /// Every picked piece, ascending; a plain click picks one, Ctrl+A picks them all.
    const std::vector<int>& selectedPieces() const { return m_selectedPieces; }
    bool isSelectedPiece(int piece) const;
    void setTool(Tool tool);
    /// The snap grid on the source, in frames (0 = off): drawn under the Slice tool, where cuts will land.
    void setSnapFrames(double framesPerStep);
    /// The waveform wears its output channel's colour; a transparent colour means the theme's neutral ink.
    void setInk(const AestraUI::NUIColor& color);
    /// Play clip's position in output frames, or -1 when it is not playing.
    void setPlayhead(int64_t outputFrame);

    std::function<void(uint64_t frame)> onCut;                 ///< Slice tool, a click on the source away from a line
    std::function<void(uint64_t cut)> onRemoveCut;             ///< Slice tool, a click on a line
    std::function<void(int piece)> onSelect;                   ///< Select tool, a click on a piece (-1: on nothing)
    std::function<void(size_t from, size_t slot)> onMovePiece; ///< Select tool, a piece dragged to a gap (CE-3)

    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;

private:
    AestraUI::NUIRect sourceRect() const;
    AestraUI::NUIRect playsRect() const;
    uint64_t axisFrames() const;
    void drawPeaks(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& rect, uint64_t from, uint64_t to,
                   bool reversed, const AestraUI::NUIColor& color, float gain = 1.0f) const;

    std::vector<float> m_peaks;
    uint64_t m_sourceFrames{0};
    double m_sourceRate{0.0};
    AudioPieceList m_list;
    std::vector<AudioPieces::PlaySpan> m_spans;
    uint64_t m_clipFrames{0};
    int m_selected{-1}; ///< the picked piece the knobs read (the anchor of a multi-pick)
    std::vector<int> m_selectedPieces; ///< every picked piece, ascending
    Tool m_tool{Tool::Select};
    double m_snapFrames{0.0};
    int64_t m_playhead{-1};
    float m_cutPreviewX{-1.0f};
    int m_pressPiece{-1}; ///< the piece a press in Plays as landed on, until release
    float m_pressX{0.0f};
    bool m_dragging{false}; ///< moved far enough to be a drag: a line shows where it will land
    size_t m_dropSlot{0};
    AestraUI::NUIColor m_ink{0.0f, 0.0f, 0.0f, 0.0f};
};

} // namespace Audio
} // namespace Aestra
