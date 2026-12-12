// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "ClipInstance.h"
#include "ClipJobUi.h"
#include "Models/AudioPieces.h"
#include "PatternSource.h"
#include "WindowPanel.h"

#include <cstdint>
#include <functional>
#include <array>
#include <future>
#include <memory>
#include <vector>

namespace AestraUI {
class NUIButton;
class UIInsertRoutePicker;
class NUILabel;
class NUISlider;
} // namespace AestraUI

namespace Aestra {
namespace Audio {

class TrackManager;
class ClipPiecesView;
class ClipKnob;
struct AudioBuffer;

/**
 * Focused editor for one Playlist audio-clip instance and its shared source route.
 *
 * Instance controls affect only the selected clip. The output selector edits the
 * referenced audio pattern, so every linked instance follows the same destination.
 */
class AudioClipEditorPanel final : public WindowPanel {
public:
    explicit AudioClipEditorPanel(std::shared_ptr<TrackManager> trackManager);

    bool openClip(ClipInstanceID clipId);
    ClipInstanceID getClipId() const { return m_clipId; }

    /// Output "+ Add Channel": create a mixer channel and route this clip's source pattern to it (one undo step).
    void addChannelAndRoute();

    /** @brief Fired after committed clip edits reach the model (slider commit or discrete edit). */
    void setOnClipEditsCommitted(std::function<void()> callback) { m_onClipEditsCommitted = std::move(callback); }

    /// What Play clip and Play song need from the app (CE-2): the preview player and the song's transport.
    struct PlayHooks {
        std::function<bool(std::shared_ptr<AudioBuffer>, double startSeconds)> playLoop; ///< loop this from there
        std::function<void()> stop;
        std::function<double()> position; ///< seconds into what playLoop started
        std::function<bool()> songPlaying;
        std::function<void()> toggleSong;
        std::function<void()> stopSong;
    };
    void setPlayHooks(PlayHooks hooks) { m_play = std::move(hooks); }

    /// Linked, Play and Space play the clip; unlinked they play the song, so opening a clip never takes over.
    bool isLinked() const { return m_linked; }
    void togglePlay(); ///< the header's Play: the clip when linked, the song when not
    /// The editor's keys (V C, arrows, R D Delete, Space when linked). True when the key was used.
    bool handleKey(const AestraUI::NUIKeyEvent& event);
    /// Every left press in the app: one inside the editor gives it the keys, one elsewhere takes them away.
    void notePointerPress(const AestraUI::NUIPoint& position);
    /// After Send to Arsenal added its pads (CE-3): the app refreshes the Arsenal and says how many.
    void setOnSentToArsenal(std::function<void(size_t pads)> callback) { m_onSentToArsenal = std::move(callback); }

    /// FD-105 / FD-106: Denoise starts through these hooks, and its button is its own progress bar.
    void setClipJobHooks(ClipJobUiHooks hooks);

    void onRender(AestraUI::NUIRenderer& renderer) override;
    void onResize(int width, int height) override;
    void onUpdate(double deltaTime) override;
    void onThemeChanged(const AestraUI::NUIThemeProperties& theme) override; ///< re-reads the Reset button's fills

private:
    std::shared_ptr<TrackManager> m_trackManager;
    ClipInstanceID m_clipId;
    PatternID m_patternId;
    std::function<void()> m_onClipEditsCommitted;

    // --- CE-2: pieces, tools and Play clip (FD-107) ---
    std::shared_ptr<ClipPiecesView> m_piecesView;
    AudioPieceList m_shownPieces;  ///< what the view shows; a different list on the pattern (undo) re-reads it
    uint64_t m_sourceFrames{0};
    double m_sourceRate{0.0};
    bool m_sliceTool{false};
    bool m_zeroCross{true};
    int m_snapIndex{3};             ///< into kSnapSteps; 1/16 by default
    bool m_hasKeys{false};
    bool m_linked{false};
    PlayHooks m_play;
    bool m_clipPlaying{false};
    bool m_renderWanted{false};     ///< an edit landed while a render was running: render again after it
    double m_playedSeconds{0.0};    ///< length of the buffer now looping
    std::future<std::shared_ptr<AudioBuffer>> m_render;
    std::shared_ptr<AestraUI::NUIButton> m_linkButton;
    std::shared_ptr<AestraUI::NUIButton> m_playButton;
    std::shared_ptr<AestraUI::NUIButton> m_selectToolButton;
    std::shared_ptr<AestraUI::NUIButton> m_sliceToolButton;
    std::shared_ptr<AestraUI::NUILabel> m_sliceByLabel;
    std::vector<std::shared_ptr<AestraUI::NUIButton>> m_sliceByButtons; ///< Even 4 8 16 32, Grid bar 1/4 1/8 1/16
    std::shared_ptr<AestraUI::NUIButton> m_snapButton;
    std::shared_ptr<AestraUI::NUIButton> m_zeroCrossButton;
    std::shared_ptr<AestraUI::NUIButton> m_sliceFadeButton;
    std::vector<std::shared_ptr<AestraUI::NUIButton>> m_pieceButtons; ///< Reverse, Duplicate, Remove, Shuffle, Source order
    // CE-3: the picked piece's own knobs, and Send to Arsenal.
    std::shared_ptr<AestraUI::NUILabel> m_pieceKnobsLabel;
    std::shared_ptr<ClipKnob> m_pieceGainKnob;
    std::shared_ptr<ClipKnob> m_piecePitchKnob;
    AudioPieceList m_knobBefore;    ///< the pattern's pieces when a knob turn began: the turn is one undo step
    int m_knobPiece{-1};            ///< the piece a turn began on: the whole turn edits that piece only
    bool m_knobTurning{false};      ///< a piece knob is held: the editor's keys wait until it lets go
    ClipInstanceID m_sendClip;      ///< the clip a send began on: its pads land only if that clip is still here
    uint64_t m_sendGeneration{0};   ///< the playlist's generation then: a New or a load since voids the send
    void selectPiece(int piece);    ///< pick a piece and bring the knobs and keys to it
    std::shared_ptr<AestraUI::NUIButton> m_sendButton;
    std::future<std::vector<std::pair<std::string, std::string>>> m_sendJob; ///< (name, file) per piece
    std::function<void(size_t)> m_onSentToArsenal;
    void wireKnob(const std::shared_ptr<ClipKnob>& knob, bool gain);
    void sendToArsenal();
    void pollSendToArsenal();
    void buildPiecesUI();
    void layoutPiecesUI(float x, float toolY, float width, float stripTop, float stripBottom, float pieceY);
    void refreshPieces();                    ///< re-read the pattern's pieces into the view
    AudioPieceList currentPieces() const;    ///< the pattern's list, made whole (an unsliced clip as one piece)
    bool applyPieces(const AudioPieceList& after, const std::string& name); ///< one undo step, or none
    void pieceAction(int which);             ///< the piece buttons and keys, on the picked piece
    void sliceBy(int which);
    void cutAt(uint64_t frame);
    double snapFrames() const;
    double framesPerBeat() const;
    float sourceMono(uint64_t frame) const;
    void syncToolButtons();
    void startClipPlay(double fromSeconds);
    void stopClipPlay();
    void pollClipPlay();
    void syncPlayButton();
    ClipEdits m_workingEdits;
    ClipEdits m_gestureStartEdits;
    bool m_editGestureActive{false};
    bool m_dragOrphaned{false}; ///< a slider was held when the editor switched clips: it does nothing until let go
    bool m_suppressCallbacks{false};
    uint64_t m_routeFingerprint{0};
    double m_sourceDurationSeconds{0.0};
    float m_sourcePeak{0.0f};
    std::vector<float> m_waveformData;

    std::shared_ptr<AestraUI::NUIComponent> m_surface;
    std::shared_ptr<AestraUI::NUILabel> m_sourceNameLabel;
    std::shared_ptr<AestraUI::NUILabel> m_sourceMetaLabel;
    std::shared_ptr<AestraUI::NUILabel> m_routeLabel;
    std::shared_ptr<AestraUI::NUILabel> m_routeHintLabel;
    std::shared_ptr<AestraUI::UIInsertRoutePicker> m_routePicker;
    std::shared_ptr<AestraUI::NUILabel> m_instanceLabel;
    std::shared_ptr<AestraUI::NUILabel> m_waveformTitleLabel;
    std::shared_ptr<AestraUI::NUILabel> m_toneSectionLabel;
    std::shared_ptr<AestraUI::NUILabel> m_timingSectionLabel;
    std::shared_ptr<AestraUI::NUILabel> m_gainLabel;
    std::shared_ptr<AestraUI::NUILabel> m_panLabel;
    std::shared_ptr<AestraUI::NUILabel> m_fadeInLabel;
    std::shared_ptr<AestraUI::NUILabel> m_fadeOutLabel;
    std::shared_ptr<AestraUI::NUILabel> m_pitchLabel;
    std::shared_ptr<AestraUI::NUILabel> m_speedLabel;
    std::shared_ptr<AestraUI::NUILabel> m_sourceStartLabel;
    std::shared_ptr<AestraUI::NUILabel> m_gainValueLabel;
    std::shared_ptr<AestraUI::NUILabel> m_panValueLabel;
    std::shared_ptr<AestraUI::NUILabel> m_fadeInValueLabel;
    std::shared_ptr<AestraUI::NUILabel> m_fadeOutValueLabel;
    std::shared_ptr<AestraUI::NUILabel> m_pitchValueLabel;
    std::shared_ptr<AestraUI::NUILabel> m_speedValueLabel;
    std::shared_ptr<AestraUI::NUILabel> m_sourceStartValueLabel;
    std::shared_ptr<AestraUI::NUILabel> m_waveformHintLabel;
    std::shared_ptr<AestraUI::NUISlider> m_gainSlider;
    std::shared_ptr<AestraUI::NUISlider> m_panSlider;
    std::shared_ptr<AestraUI::NUISlider> m_fadeInSlider;
    std::shared_ptr<AestraUI::NUISlider> m_fadeOutSlider;
    std::shared_ptr<AestraUI::NUISlider> m_pitchSlider;
    std::shared_ptr<AestraUI::NUISlider> m_speedSlider;
    std::shared_ptr<AestraUI::NUISlider> m_sourceStartSlider;
    std::shared_ptr<AestraUI::NUILabel> m_fitLabel;
    // The ranked fit targets for this clip (V8-W1, SPEC-001): the top candidates from the
    // generator/ranker in Models/StretchTargets.h, best first, replacing the fixed 1/2/4/8 row.
    static constexpr size_t kFitTargetCount = 5;
    std::array<std::shared_ptr<AestraUI::NUIButton>, kFitTargetCount> m_fitButtons;
    std::array<int, kFitTargetCount> m_fitBars{};
    double m_fitCachedBpm{0.0};
    std::shared_ptr<AestraUI::NUIButton> m_muteButton;
    std::shared_ptr<AestraUI::NUIButton> m_normalizeButton;
    std::shared_ptr<AestraUI::NUIButton> m_resetButton;
    std::shared_ptr<AestraUI::NUIButton> m_makeUniqueButton;
    std::shared_ptr<AestraUI::NUIButton> m_reverseButton;
    std::shared_ptr<AestraUI::NUIButton> m_denoiseButton;
    std::shared_ptr<AestraUI::NUIButton> m_bounceButton; ///< CE-4: FD-106's Bounce in Place on this clip
    ClipInstanceID m_bounceClip; ///< the clip a Bounce started on: its job shows on Bounce, any other clip's on Denoise
    // CE-4: Slice by drum hits, found off the UI thread.
    int m_hitSensitivity{1}; ///< 0 Low, 1 Medium, 2 High
    std::shared_ptr<AestraUI::NUIButton> m_hitsButton;
    std::shared_ptr<AestraUI::NUIButton> m_hitsSensitivityButton;
    std::future<std::vector<uint64_t>> m_hitsJob;
    PatternID m_hitsPattern;        ///< the pattern a Slice by hits began on: its cuts land only there
    uint64_t m_hitsGeneration{0};   ///< and only if no New or load happened meanwhile
    void sliceByHits();
    void pollHits();
    ClipJobUiHooks m_clipJobs;
    void syncDenoiseButton();
    std::shared_ptr<AestraUI::NUIButton> m_commitButton;

    void buildUI();
    bool resolveClip(ClipInstance*& clip, PatternSource*& pattern) const;
    void applyFitToBars(int bars);
    /// Region-aware length of the clip's audible content, in source seconds: what the render consumes.
    bool resolveFitContentSeconds(double& contentSeconds) const;
    /// Recompute the ranked fit buttons from the clip's length and the project tempo.
    void refreshFitTargets();
    void rebuildWaveform();
    void rebuildRoutes(bool force);
    uint64_t calculateRouteFingerprint() const;
    void syncControlsFromModel();
    void updateValueLabels();
    void beginEditGesture();
    void applyWorkingEdits();
    void commitEditGesture();
    void applyDiscreteEdit(const ClipEdits& edits);
    void selectRoute(uint32_t routeId);
};

} // namespace Audio
} // namespace Aestra
