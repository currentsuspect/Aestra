// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "WindowPanel.h"
#include "Harmony/HarmonyAnalysis.h"
#include "Muse/MuseIdeas.h"
#include "../AestraUI/Widgets/NUIPianoRollWidgets.h"
#include "TrackManager.h"
#include "../Core/SelectionModel.h"
#include "../Components/TimelineMinimapBar.h"
#include "../Components/TimelineSummaryCache.h"
#include "../AestraUI/Core/NUIComponent.h"
#include "NUIButton.h"
#include "Models/PatternSource.h"
#include "Models/ClipInstance.h"
#include "Commands/NoteDiff.h"
#include <memory>
#include <functional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Aestra {
namespace Audio {
class AudioEngine;
class CommandTransaction;
class PlaybackContextController;

/**
 * @brief Piano Roll Panel - MIDI editor with piano keyboard
 */
class PianoRollPanel : public WindowPanel {
public:
    /**
     * @brief Create the piano-roll editor bound to the shared track manager.
     * @param trackManager Shared project track manager.
     */
    PianoRollPanel(std::shared_ptr<TrackManager> trackManager);
    ~PianoRollPanel() override = default;

    /**
     * @brief Advance panel playback state and sync the playhead/minimap.
     * @param deltaTime Frame delta in seconds.
     */
    void onUpdate(double deltaTime) override;
    /**
     * @brief Relayout the panel after a size change.
     * @param width New width in logical pixels.
     * @param height New height in logical pixels.
     */
    void onResize(int width, int height) override;
    
    /**
     * @brief Load a pattern into the piano-roll editor.
     * @param patternId Pattern identifier to edit.
     */
    void loadPattern(PatternID patternId);
    /**
     * @brief Persist the currently edited notes back to the pattern manager.
     */
    void savePattern();
    std::pair<ClipInstanceID, double> clipEndAfter(const NoteDiffResult& diff, double newLengthBeats);
    /**
     * @brief Set the default unit assigned to newly created notes.
     * @param unitId Unit identifier used for new note creation.
     */
    void setEditingUnit(UnitID unitId);
    /** @brief Unit currently bound for editing (0 = none) — musical typing target. */
    UnitID getEditingUnitId() const { return m_editingUnitId; }
    /// Join the one selection (Selection System Spec slice 4, decision 7): selected notes are the active selection,
    /// so picking notes clears the Arsenal's highlight while this panel keeps editing its unit's pattern (the editing
    /// target, shown by the unit and pattern chips, is not a selection). Another surface's selection clears the notes.
    void setSelectionModel(Aestra::SelectionModel* model);
    /// A note's model id: its pitch, start (in 1/960 beat) and unit. A move gives a new id, and the move re-pushes.
    static uint64_t noteSelectionKey(const AestraUI::MidiNote& note);
    /// Push the notes' selection when it changed since the last push (called every update; public for tests).
    void syncNoteSelection();
    /**
     * @brief Set the callback fired after the current pattern is edited.
     * @param callback Pattern-edited callback.
     */
    void setOnPatternEdited(std::function<void(PatternID)> callback) { m_onPatternEdited = std::move(callback); }
    /**
     * @brief Set the callback fired when the editing unit is switched from the
     *        Piano Roll's own unit dropdown (so the rest of the app can follow).
     */
    void setOnEditingUnitChanged(std::function<void(UnitID)> callback) { m_onEditingUnitChanged = std::move(callback); }
    /// Switch to another pattern, as this panel's own pattern menu does: saves this one, shows that one, and reports it.
    void choosePattern(PatternID patternId);
    /// Edit another unit's notes in this pattern, and have the Arsenal follow.
    void chooseUnit(UnitID unitId);
    /// Hear only the unit being edited, or everything again: one undo step. While it is on from here, the solo goes with
    /// this panel to another unit (Alt+click, the unit menu, the Arsenal's selection), which is not an undo step.
    void toggleSolo();
    /// Whether the unit being edited is the only one heard.
    bool isUnitSoloed() const;
    /// Fired after choosePattern() switched, so the Arsenal and playback follow. loadPattern() never fires it.
    void setOnPatternChosen(std::function<void(PatternID)> callback) { m_onPatternChosen = std::move(callback); }
    /**
     * @brief Get the currently loaded pattern.
     * @return Active pattern identifier.
     */
    PatternID getCurrentPatternId() const { return m_currentPatternId; }
    
    /**
     * @brief Set the horizontal zoom level in pixels per beat.
     * @param ppb Horizontal scale used by the piano roll.
     */
    void setPixelsPerBeat(float ppb);
    /**
     * @brief Set the bar signature used by the ruler.
     * @param bpb Beats per bar.
     */
    void setBeatsPerBar(int bpb);
    /** @brief A fixed snap (Smart Snap steps aside, FD-66). */
    void setSnap(AestraUI::SnapGrid snap) { if (m_pianoRoll) m_pianoRoll->setSnap(snap); }
    /** @brief The chords the ruler shows (V83-HS1). */
    const std::vector<AestraUI::PianoRollChord>& getChords() const { return m_pianoRoll->getChords(); }
    /** @brief Muse's waiting ideas (V83-MU1), and the mode switch, for tests and the host. */
    const Aestra::Audio::Harmony::HarmonyTimeline& getHarmony() const { return m_harmony; }
    const std::vector<AestraUI::PianoRollIdea>& getMuseIdeas() const { return m_pianoRoll->getMuseIdeas(); }
    /** @brief What the producer has kept and passed over so far, and word when it grows. It stays on this computer. */
    void setMuseTaste(const Aestra::Audio::Muse::IdeaTaste& taste, std::function<void(const Aestra::Audio::Muse::IdeaTaste&)> onLearned) {
        m_museTaste = taste;
        m_onTasteLearned = std::move(onLearned);
    }
    void setMuseMode(AestraUI::MuseMode mode) { m_pianoRoll->setMuseMode(mode); }
    /** @brief A pattern that has no scale of its own yet starts with Snap to scale on (SPEC-021, newcomers). */
    void setSnapNewPatternsToScale(bool snap) { m_snapNewPatternsToScale = snap; }
    /** @brief Apply one complete harmony edit through the editor view. */
    void applyHarmonyContextEdit(int rootKey, AestraUI::ScaleType scaleType, bool snapToScale);
    /** @brief Return the complete harmony context currently shown by the editor. */
    ScaleContext getHarmonyContext() const;
    /** @brief Current notes as shown by the editor view (including selection state). */
    const std::vector<AestraUI::MidiNote>& getNotes() const { return m_pianoRoll->getNotes(); }
    /** @brief The playhead the editor shows, in pattern-local beats. */
    double getPlayheadBeat() const { return m_pianoRoll->getPlayheadBeat(); }
    /** @brief Whether Escape is this panel's first: it has a highlight or its loop to clear, or the key is only being held
     *  (@p repeat), which is still the press that cleared one and must not go on to the next panel. */
    bool wantsEscape(bool repeat) const { return isVisible() && (repeat || m_pianoRoll->getLoopZone().has_value()); }
    AestraUI::PianoRollView& view() { return *m_pianoRoll; }
    /**
     * @brief Bind the live audio engine used for transport/playhead sync.
     * @param engine Audio engine pointer, or nullptr to disable engine sync.
     */
    void setAudioEngine(AudioEngine* engine) { m_audioEngine = engine; }
    /** @brief The playback-mode authority; the piano roll resizes the pattern loop only through it. */
    void setPlaybackContext(PlaybackContextController* context) { m_playbackContext = context; }
    /** @brief The app's toast (its one wait time for every toast); a song-mode scrub with no clip to land in says so.
     */
    void setOnShowToast(std::function<void(const std::string&)> callback) { m_onShowToast = std::move(callback); }
    /**
     * @brief Song beat of the timeline clip this editor was opened from (<0 = not from a clip).
     * Song-mode scrub/loop mapping falls back to it when the playhead is in none of this
     * pattern's clips, so the landing clip is the one being edited.
     */
    void setOpenedFromArrangementBeat(double beat) {
        m_openedFromArrangementBeat = beat >= 0.0 ? std::optional<double>(beat) : std::nullopt;
    }
    void setPlatformBridge(AestraUI::NUIPlatformBridge* bridge);
    bool handleKeyEvent(const AestraUI::NUIKeyEvent& event);
    
    /// The - and + beside the length. Shorter always works: notes past the end are kept, unheard, until it is long enough again.
    void adjustPatternLengthBars(int barsDelta);

private:
    void rebuildPatternSwitcher();
    void rebuildUnitSwitcher();
    void moveSoloTo(UnitID unitId);
    void updateGhostChannels();
    void rebuildTimelineMinimap();
    void refreshHarmony(); ///< V83-HS1: chords and key for the ruler, grid, Key box and status line (FD-63)
    void refreshMuseIdeas(); ///< V83-MU1: Quiet mode's ideas for the editing unit (these four: PianoRollMuse.cpp)
    void connectMuse();
    void onClosed() override { hearIdea(-1); } ///< a hidden panel gets no updates, so it stops here
    void hearIdea(int index);            ///< the bar before and the idea, on the real sounds; -1 stops it
    void learnFromIdeas(int kept);
    void followHeardIdea();              ///< the line over the idea while it plays
    std::vector<Aestra::Audio::Muse::IdeaKind> m_ideaKinds; ///< of the ideas on show
    std::vector<bool> m_ideasHeard;      ///< which of them the producer looked at
    Aestra::Audio::Muse::IdeaTaste m_museTaste;
    std::function<void(const Aestra::Audio::Muse::IdeaTaste&)> m_onTasteLearned;
    double m_heardFrom = -1.0;           ///< the beat the phrase began on, -1 when none plays
    double m_heardFramesPerBeat = 1.0;
    Aestra::Audio::Harmony::HarmonyTimeline m_harmony; ///< the last analysis, for Muse
    double m_museIdle = 0.0;     ///< seconds since the last committed edit
    bool m_museWanted = false;   ///< an edit or load has not been answered with ideas yet
    void layoutTimelineMinimap();
    /** @brief Clip instances the song-mode mapping resolves against: the scheduler's set while the song plays, else the
     * model's. */
    std::optional<double> openedClipBeat(const std::vector<MidiClipPlaybackInstance>& instances) const;
    bool onPatternClock() const; ///< this pattern's beats, or the song's
    std::vector<MidiClipPlaybackInstance> mappingInstances() const;
    /** @brief Where a pattern-local beat lands in song beats (clip being edited), or nothing when no clip takes it. */
    std::optional<double> arrangementBeatForLocal(double localBeat) const;
    /** @brief The previous timeline loop, restored when a song-mode ruler zone clears (only while a zone holds it). */
    void restoreSavedTimelineLoop();
    /** @brief True while the current timeline loop still is the range the editor zone installed. */
    bool timelineLoopIsInstalledZone() const;
    /** @brief Snapshot the current timeline loop as the one to hand back when the zone clears. */
    void saveCurrentTimelineLoop();

    std::shared_ptr<TrackManager> m_trackManager;
    AudioEngine* m_audioEngine{nullptr};
    PlaybackContextController* m_playbackContext{nullptr};
    std::shared_ptr<AestraUI::PianoRollView> m_pianoRoll;
    std::shared_ptr<AestraUI::TimelineMinimapBar> m_timelineMinimap;
    AestraUI::TimelineSummaryCache m_timelineSummaryCache;
    AestraUI::TimelineSummarySnapshot m_timelineSummarySnapshot;
    PatternID m_currentPatternId;
    bool m_snapNewPatternsToScale = false;
    UnitID m_editingUnitId{0};
    Aestra::SelectionModel* m_selectionModel{nullptr};
    Aestra::Subscription m_selectionSub;
    std::vector<uint64_t> m_syncedNoteIds;  // the selected notes as last pushed
    bool m_pushingSelection{false};
    void onSelectionModelChanged();
    int beatsPerBar() const; // Time-signature numerator from the timeline clock
    std::function<void(PatternID)> m_onPatternEdited;
    std::function<void(UnitID)> m_onEditingUnitChanged;
    std::function<void(PatternID)> m_onPatternChosen;
    double m_patternDurationBeats{8.0};
    /// For each clip a note made longer: the ends the roll gave it, and where it ended before. An end stays known, so an
    /// undo that brings one back, or work on another clip in between, does not make the clip look untouched.
    struct GrownEnd {
        double to = 0.0, from = 0.0;
    };
    std::unordered_map<ClipInstanceID, std::vector<GrownEnd>> m_grownClips;

    // Undo/redo support
    std::vector<MidiNote> m_notesBeforeEdit; // Captured state before user edits
    // Current pattern's notes owned by other units: hidden from editing,
    // rendered as unit-colored ghosts, merged back verbatim on save.
    std::vector<MidiNote> m_otherUnitNotes;
    bool m_applyingUndoRedo{false};           // Guard flag to prevent re-entry
    // The history entry recorded for the last edit, so a continuing edit (Alt+wheel
    // velocity scrub) can fold into it instead of adding one entry per notch.
    std::shared_ptr<CommandTransaction> m_lastEditTransaction;
    bool m_switchingUnit{false};              // Guards setEditingUnit against save-echo recursion
    bool m_wasVisible{false};
    bool m_followPlayhead{false}; // Opt-in viewport tracking (0.7.0 triage)
    double m_lastPlayheadBeat{-1.0}; // Gates idle repaint; only redraw when the playhead actually moves
    std::optional<double> m_heldScrubBeat; ///< Where the ruler is pressed: two clips of one pattern can overlap there.
    double m_lastArrangementBeatInPattern{
        -1.0}; // Last song beat inside this pattern's clips (<0 = never); scrub fallback hint
    std::optional<double> m_openedFromArrangementBeat; // Clip the editor was opened from (song-mode mapping fallback)
    // The timeline loop held while a song-mode ruler zone owns it (restored when the zone clears,
    // unless another writer replaced the loop meanwhile — the installed range is how we tell).
    bool m_hasSavedTimelineLoop{false};
    double m_installedSongLoopStart{0.0};
    double m_installedSongLoopEnd{0.0};
    double m_savedTimelineLoopStart{0.0};
    double m_savedTimelineLoopEnd{0.0};
    bool m_savedTimelineLoopEnabled{false};
    std::function<void(const std::string&)> m_onShowToast;
};

} // namespace Audio
} // namespace Aestra
