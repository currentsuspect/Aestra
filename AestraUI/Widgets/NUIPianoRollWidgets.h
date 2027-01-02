// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "NUIComponent.h"
#include "NUISlidingIndicator.h"
#include "NUIScrollbar.h" // Include Scrollbar
#include "../Platform/NUICursorStyle.h"
#include "../Core/NUIHoverCursorClaim.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <string>
#include <vector>

#include "MusicHelpers.h"
#include "SpanTool.h"

namespace AestraUI {

class NUIPlatformBridge; // forward decl (platform bridge for cursor styling)

using PianoRollTool = GlobalTool;

// -----------------------------------------------------------------------------
// PianoRollKeyLane: The vertical keyboard on the left
// -----------------------------------------------------------------------------
/// One chord the harmony service found (FD-63, V83-HS1), as the piano roll draws it. AestraUI does not depend on the
/// audio library, so the panel converts its timeline into these.
struct PianoRollChord {
    double startBeat = 0.0;
    double endBeat = 0.0;
    std::string name;     ///< "Dm", "F/A"
    std::string roman;    ///< "i", "VI"; empty without a key
    int root = -1;        ///< pitch class
    uint16_t toneMask = 0; ///< bit n set when pitch class n is a chord tone
    bool userSet = false;
};

/// The key the harmony service detected, shown when the producer has not set one.
struct PianoRollKeyGuess {
    bool valid = false;
    int tonic = 0;
    bool minor = false;
};

/// Muse in the piano roll (FD-63). v0.8.3 ships Quiet and Off; On (ideas drawn without asking) comes with learning.
enum class MuseMode : uint8_t { Off, Quiet };

/// One next-bar idea from Muse, as notes to preview and keep.
struct PianoRollIdea {
    std::string label;          ///< "Answer bar 2, a step up"
    std::vector<MidiNote> notes; ///< absolute beats, inside the idea's bars
    double lengthBeats = 0.0;    ///< how long it is; 0 = one bar
};

/// "A4 = 3rd of F": what a pitch is in a chord, or empty when it is not one of its tones.
std::string chordToneRole(int pitch, const PianoRollChord& chord);

class PianoRollKeyLane : public NUIComponent {
public:
    /** @brief Create the vertical piano-key lane. */
    PianoRollKeyLane();

    void onRender(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;

    /** @brief Set the rendered key height in pixels. */
    void setKeyHeight(float height);
    /** @brief Get the rendered key height in pixels. */
    float getKeyHeight() const { return keyHeight_; }
    /** @brief Design Spec, Piano keys: the "Name every note" switch (hardware rows, every row named) over the default keys. */
    void setNameEveryNote(bool on) { if (nameEveryNote_ == on) return; nameEveryNote_ = on; repaint(); }
    bool nameEveryNote() const { return nameEveryNote_; }

    /** @brief Set the vertical scroll offset applied to the lane. */
    void setScrollOffsetY(float offset);
    void setHoveredKey(int pitch) { const auto next = pitch; if (hoveredKey_ == next) return; hoveredKey_ = next; repaint(); }

    /** @brief Set callback for note preview (pitch, velocity). Called when user clicks a key. */
    void setOnPreviewNote(std::function<void(int pitch, int velocity)> cb);
    void setOnHoveredKeyChanged(std::function<void(int pitch)> cb) {
        onHoveredKeyChanged_ = std::move(cb);
    }

    /** @brief Set callback to check if transport is playing (suppress preview when playing). */
    void setIsPlayingCallback(std::function<bool()> cb);

    /** @brief Forward isPlaying callback from PianoRollView. */
    void setIsPlayingFromParent(std::function<bool()> cb) { m_isPlayingCallback = std::move(cb); }

    /**
     * @brief Show a key as pressed (SPEC 3 §5.1): lit, sunk, glowing toward the grid.
     *
     * A key is pressed while it is held, by a click on the key itself or by a note pressed
     * in the grid (PianoRollNoteLayer's key-press callback), and eases back out over
     * kKeyReleaseSeconds after release, so a quick tap still reads. Visual only: whether
     * it sounds is the audition path's business.
     */
    void pressKey(int pitch);
    /** @brief Release a held key; it fades back out rather than snapping off. */
    void releaseKey(int pitch);
    /** @brief Release every held key. */
    void releaseAllKeys();
    /** @brief True while @p pitch is held down. */
    bool isKeyHeld(int pitch) const { return pitch >= 0 && pitch < 128 && keyHeld_[pitch]; }
    /** @brief How pressed @p pitch looks: 1 held, easing to 0 after release. */
    float keyPressLevel(int pitch) const { return pitch >= 0 && pitch < 128 ? pressLevel_[pitch] : 0.0f; }

    /** Seconds a released key takes to ease back to rest. */
    static constexpr float kKeyReleaseSeconds = 0.16f;

    /**
     * @brief The keys whose notes are under the playhead while this pattern plays (SPEC 3 §5.1).
     *
     * Drawn as a soft accent overlay with a lit tip, deliberately quieter than a key the user
     * presses. A key that stops playing eases out over kPlayReleaseSeconds, so fast passages
     * glide instead of strobing. An all-false set lets every key ease back to rest.
     */
    void setPlayingPitches(const std::array<bool, 128>& playing);
    /** @brief True while @p pitch has a note under the playhead. */
    bool isKeyPlaying(int pitch) const { return pitch >= 0 && pitch < 128 && playing_[pitch]; }
    /** @brief How lit @p pitch is for playback: 1 while playing, easing to 0 after. */
    float keyPlayLevel(int pitch) const { return pitch >= 0 && pitch < 128 ? playLevel_[pitch] : 0.0f; }

    void onUpdate(double deltaTime) override;

    /** Seconds a key takes to ease back to rest after its note stops playing. */
    static constexpr float kPlayReleaseSeconds = 0.16f;
    /** @brief The key and scale, so each key in it shows its scale degree (FD-63). */
    void setScale(int rootKey, ScaleType scaleType) {
        if (rootKey_ == rootKey && scaleType_ == scaleType) return;
        rootKey_ = rootKey;
        scaleType_ = scaleType;
        repaint();
    }

private:
    int rootKey_ = 0;
    ScaleType scaleType_ = ScaleType::Chromatic;
    float keyHeight_;
    float scrollY_;
    int hoveredKey_; // -1 if none
    bool nameEveryNote_ = false;
    int previewPitch_; // Currently playing preview note (-1 if none)
    std::array<bool, 128> keyHeld_{};    // held by a key click or a pressed note
    std::array<float, 128> pressLevel_{}; // 1 while held, eases to 0 after release
    bool pressAnimating_ = false;        // some key is still easing out
    std::array<bool, 128> playing_{};    // a note of this pattern is under the playhead
    std::array<float, 128> playLevel_{}; // 1 while playing, eases to 0 after
    bool playAnimating_ = false;         // some key is still easing out
    std::function<void(int pitch, int velocity)> onPreviewNote_;
    std::function<void(int pitch)> onHoveredKeyChanged_;
    std::function<bool()> m_isPlayingCallback;
};

// -----------------------------------------------------------------------------
// PianoRollMinimap: Top bar navigator (Playlist Style)
// -----------------------------------------------------------------------------
class PianoRollMinimap : public NUIComponent {
public:
    /** @brief Create the legacy piano-roll minimap widget. */
    PianoRollMinimap();

    void onRender(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    void onMouseEnter() override;
    void onMouseLeave() override;

    /** @brief Set the platform bridge for hover cursor styling (rubberband). */
    void setPlatformBridge(NUIPlatformBridge* bridge) { m_platformBridge = bridge; }

    /** @brief Set the visible beat window represented by the viewport. */
    void setView(double startBeat, double durationBeat, bool preserveEdge = false);
    /** @brief Set the total beat span represented by the minimap. */
    void setTotalDuration(double totalBeats);
    /** @brief Set the current playhead beat displayed in the minimap. */
    void setPlayheadBeat(double beat);
    /** @brief Replace the note spans rendered inside the minimap. */
    /** @brief The unit's colour, so the overview's notes match the grid's (FD-63). */
    void setNoteColor(const NUIColor& color) { if (color == noteColor_) return; noteColor_ = color; repaint(); } // set every frame
    void setNotes(const std::vector<MidiNote>& notes);
    
    // Callbacks
    std::function<void(double start, double duration)> onViewChanged; // For Pan/Zoom

private:
    void updateHoverCursor(const NUIMouseEvent& event);

    NUIColor noteColor_ = NUIColor(0.55f, 0.6f, 0.7f, 1.0f);
    std::vector<MidiNote> notes_;
    double startBeat_ = 0.0;
    double viewDuration_ = 4.0;
    double totalDuration_ = 100.0; // Default 100 bars?
    double playheadBeat_ = 0.0;

    // Interaction
    bool isDragging_ = false;
    NUIHoverCursorClaim m_cursorClaim; // hands the cursor back once, only if this set it (SPEC 3 §3.4)
    bool isResizingL_ = false;
    bool isResizingR_ = false;
    NUIPoint dragStartPos_;
    double dragStartStart_;
    double dragStartDuration_;
    
    bool isHovered_ = false;

    NUIPlatformBridge* m_platformBridge = nullptr;
    
    // Helpers
    float beatToX(double beat) const;
    double xToBeat(float x) const;
};

// -----------------------------------------------------------------------------
// PianoRollRuler: The timeline ruler at the top
// -----------------------------------------------------------------------------
class PianoRollRuler : public NUIComponent {
public:
    /** @brief Create the piano-roll ruler. */
    PianoRollRuler();

    void onRender(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override; // ADDED

    /** @brief Set the horizontal scroll offset in pixels. */
    void setScrollX(float scrollX); // MODIFIED from setScrollOffsetX
    /** @brief Set the horizontal zoom level in pixels per beat. */
    void setPixelsPerBeat(float ppb); // REORDERED
    /** @brief Set the current bar signature in beats per bar. */
    void setBeatsPerBar(int bpb) { const auto next = bpb; if (beatsPerBar_ == next) return; beatsPerBar_ = next; repaint(); }
    /// Name every beat ("1.2", "1.3"...) with a short tick when there is room (Design Spec, Arsenal).
    void setShowBeatNumbers(bool on) { if (showBeatNumbers_ == on) return; showBeatNumbers_ = on; repaint(); }
    /** @brief Set the playhead beat for ruler rendering. */
    void setPlayheadBeat(double beat) { const auto next = beat; if (playheadBeat_ == next) return; playheadBeat_ = next; repaint(); }

    // Callback: delta (wheel), mouseX (local)
    std::function<void(float delta, float mouseX)> onZoomRequested; // ADDED
    /** @brief Called while the user clicks or drags the ruler playhead. */
    std::function<void(double beat, bool active)> onPlayheadScrubbed;

    /** @brief Snaps a ruler beat (the view supplies the editor's grid). Identity if unset. */
    std::function<double(double beat)> snapBeat;
    /**
     * @brief A right-drag (or Ctrl+left-drag) on the ruler made a loop zone (SPEC 3 §5.2),
     *        called once on release with the snapped [start, end). A drag that spans nothing
     *        makes no zone and does not call.
     */
    std::function<void(double startBeat, double endBeat)> onLoopZoneDrawn;
    /** @brief A zone gesture (right-click, Ctrl+click) that ended without dragging out a range: the owner clears the zone. */
    std::function<void()> onLoopZoneCleared;
    /** @brief A Ctrl+left drag came back to where it began: drop its previews. */
    std::function<void()> onLoopZoneAbandoned;
    /** @brief The zone while it is being drawn, moved or resized, so the grid can follow it. */
    std::function<void(double startBeat, double endBeat)> onLoopZonePreview;
    /** @brief The last beat a zone may reach (the pattern's end); unset = no limit. */
    std::function<double()> zoneLimitBeat;
    /** @brief The height of the zone's own lane above the numbers; 0 for a host without zones. */
    /// The last change to the zone came from dragging its bar, not from drawing a new one.
    bool movedByItsBar() const { return movedByBar_; }
    float loopLaneHeight() const { return allowLoopZone_ ? SpanTool::kLaneHeight : 0.0f; }
    /** @brief Whether a right-drag (or Ctrl+left-drag) draws a loop zone; off for hosts that only want numbers, ticks and scrub. */
    void setLoopZoneEnabled(bool enabled) { allowLoopZone_ = enabled; }
    /** @brief The zone to draw (the view owns it). */
    void setLoopZone(bool active, double startBeat, double endBeat) {
        loopZoneActive_ = active;
        loopZoneStart_ = startBeat;
        loopZoneEnd_ = endBeat;
        repaint();
    }

    /** @brief Quiet mode's mark (FD-63): a violet dot on the bar an idea is ready for; a negative beat hides it. */
    void setMuseMark(double barStartBeat) { if (museMarkBeat_ == barStartBeat) return; museMarkBeat_ = barStartBeat; repaint(); }
    /** @brief The chords to name under the bar numbers (FD-63 harmony ruler). */
    void setChords(const std::vector<PianoRollChord>* chords) { chords_ = chords; repaint(); }
private:
    double museMarkBeat_ = -1.0;
    const std::vector<PianoRollChord>* chords_ = nullptr; ///< owned by the view
    float scrollX_; // REORDERED
    float pixelsPerBeat_; // REORDERED
    int beatsPerBar_;
    bool showBeatNumbers_ = false;
    double playheadBeat_ = 0.0;
    bool isScrubbing_ = false;
    bool isDrawingZone_ = false;
    NUIMouseButton zoneButton_ = NUIMouseButton::None;
    double zoneAnchorBeat_ = 0.0;
    double zoneDragBeat_ = 0.0;
    bool allowLoopZone_ = true;
    bool movedByBar_ = false;
    bool loopZoneActive_ = false;
    double loopZoneStart_ = 0.0;
    double loopZoneEnd_ = 0.0;
    // Taken hold of by its bar: the part, where the press was and the zone it had then.
    SpanTool::Part zoneHover_ = SpanTool::Part::None;
    SpanTool::Part zoneGrab_ = SpanTool::Part::None;
    double grabBeat_ = 0.0, grabStart_ = 0.0, grabEnd_ = 0.0;
};

// -----------------------------------------------------------------------------
// Forward Declarations
// -----------------------------------------------------------------------------
class PianoRollGrid;
class PianoRollNoteLayer;
class NUIDropdown;
class NUIButton;
class NUIIcon;
class NUILabel;
class NUIContextMenu; // Forward declaration

// -----------------------------------------------------------------------------
// PianoRollToolbar: Internal Toolbar (Tools + Scale)
// -----------------------------------------------------------------------------
class PianoRollToolbar : public NUIComponent {
public:

    /**
     * @brief Draw as a bare control strip, sized for a title-bar row.
     *
     * Suppresses the strip's own surface fill and divider rules (the host bar is
     * already a surface) and tightens button and dropdown metrics so everything
     * fits on one row beside a title and the window buttons.
     */
    void setHostedInTitleBar(bool hosted) { m_hostedInTitleBar = hosted; setDirty(true); }
    bool isHostedInTitleBar() const { return m_hostedInTitleBar; }

    void onUpdate(double deltaTime) override;

    struct PatternChoice {
        int value = 0;
        std::string label;
        bool operator==(const PatternChoice& o) const { return value == o.value && label == o.label; }
    };

    /** @brief Create the internal piano-roll toolbar. */
    PianoRollToolbar();
    
    /** @brief Set the visible pattern name displayed in the toolbar. */
    void setPatternName(const std::string& name);
    void onRender(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    
    /** @brief Bind the grid widget controlled by the toolbar. */
    void setGrid(std::shared_ptr<PianoRollGrid> grid);
    /** @brief Bind the note layer controlled by the toolbar tools. */
    void setNoteLayer(std::shared_ptr<PianoRollNoteLayer> notes); // To set tools directly
    /** @brief Bind the key lane, which labels the scale's keys with their degrees. */
    void setKeyLane(std::shared_ptr<PianoRollKeyLane> keys) { keys_ = std::move(keys); }
    void setPatternLengthBeats(double beats);
    /** @brief The editing unit's colour, shown as a chip beside the unit name. */
    void setUnitColor(const NUIColor& color) { if (color == m_unitColor) return; m_unitColor = color; repaint(); } // set every frame
    /** @brief The S key beside the unit: only this unit is heard. The owner solos; the key shows what is so. */
    void setSoloed(bool soloed) { if (soloed == m_soloed) return; m_soloed = soloed; repaint(); } // set every frame
    bool isSoloed() const { return m_soloed; }
    void setOnSoloToggled(std::function<void()> cb) { onSoloToggled_ = std::move(cb); }
    void setPatternChoices(const std::vector<PatternChoice>& choices, int selectedValue);
    /** @brief Populate the unit switcher (reuses the PatternChoice value/label shape). */
    void setUnitChoices(const std::vector<PatternChoice>& choices, int selectedValue);
    void setOnAdjustPatternLength(std::function<void(int barsDelta)> cb) { onAdjustPatternLength_ = std::move(cb); }
    /** @brief Ask the owner to change the pattern length by whole bars, as the toolbar buttons do. */
    void requestPatternBars(int barsDelta) { if (onAdjustPatternLength_) onAdjustPatternLength_(barsDelta); }
    void setOnPatternChoiceSelected(std::function<void(int patternValue)> cb) {
        onPatternChoiceSelected_ = std::move(cb);
    }
    void setOnUnitChoiceSelected(std::function<void(int unitValue)> cb) {
        onUnitChoiceSelected_ = std::move(cb);
    }
    /** @brief Set the harmony context without treating the update as a user edit. */
    void setHarmonyContext(int rootKey, ScaleType scaleType, bool snapToScale);
    /** @brief Apply a user-originated harmony edit and notify the owning panel. */
    void applyHarmonyContextEdit(int rootKey, ScaleType scaleType, bool snapToScale);
    int getRootKey() const { return m_rootKey; }
    ScaleType getScaleType() const { return m_scaleType; }
    bool getSnapToScale() const { return m_snapToScale; }
    /** @brief Set callback fired when the user edits root, scale, or scale snapping. */
    void setOnHarmonyContextChanged(std::function<void(int, ScaleType, bool)> cb) {
        onHarmonyContextChanged_ = std::move(cb);
    }
    /** @brief Set callback fired by the menu's "Keyboard Shortcuts" item. */
    void setOnShowShortcutHelp(std::function<void()> cb) { onShowShortcutHelp_ = std::move(cb); }
    /** @brief Get the currently open context menu, if any. */
    std::shared_ptr<NUIComponent> getActiveContextMenu() const { return m_activeContextMenu; }
    /** @brief Close and remove the currently open context menu, if any. */
    void dismissActiveContextMenu() { closeActiveContextMenu(); }
    /** @brief Set whether the viewport follows the playhead during playback. */
    void setFollowPlayhead(bool on) {
        m_followPlayhead = on;
        repaint();
    }
    /** @brief Current follow-playhead state (default off — playhead moves, viewport does not). */
    bool getFollowPlayhead() const { return m_followPlayhead; }
    /** @brief Set callback fired when the user toggles follow-playhead. */
    void setOnFollowPlayheadChanged(std::function<void(bool)> cb) { onFollowPlayheadChanged_ = std::move(cb); }
    /** @brief Set callback fired when the user requests "center on playhead". */
    void setOnCenterOnPlayhead(std::function<void()> cb) { onCenterOnPlayhead_ = std::move(cb); }
    
    // Callbacks provided by view or used internally
    // void setOnToolChanged... -> Now we might just call NoteLayer directly
    
private:
    std::shared_ptr<NUIButton> m_menuBtn;
    
    // Tool Buttons
    std::shared_ptr<NUIButton> m_ptrBtn;
    std::shared_ptr<NUIButton> m_pencilBtn;
    std::shared_ptr<NUIButton> m_eraserBtn;
    std::shared_ptr<NUIButton> m_lengthDownBtn;
    std::shared_ptr<NUIButton> m_lengthUpBtn;
    std::shared_ptr<NUIButton> m_followBtn;
    std::shared_ptr<NUIButton> m_centerBtn;
    std::shared_ptr<NUIButton> m_scaleBtn;   // Key value: opens the root/scale/snap-to-scale menu
    // FD-63 header (board A + C): the pattern and unit as a breadcrumb; each opens a menu.
    std::shared_ptr<NUIButton> m_patternCrumbBtn;
    std::shared_ptr<NUIButton> m_unitCrumbBtn;
    std::shared_ptr<NUIButton> m_soloBtn; // S, right after the unit; in More when the header has no room
    bool m_soloed = false;
    std::function<void()> onSoloToggled_;
    std::string m_chord;         // the chord at the playhead ("Dadd9"), empty between chords
    bool m_chordSet = false;     // the producer named it, so it is not a guess
    void openChoiceMenu(const NUIRect& anchor, const std::vector<PatternChoice>& choices, int selected,
                        const std::string& group, std::function<void(int)> onPick);
    // FD-66 Smart Snap: on by default; the view reports every zoom, and the snap follows it until the producer picks
    // a fixed snap from the menu. Picking Smart again hands it back to the zoom.
    bool m_smartSnap = true;
    PianoRollKeyGuess m_detectedKey;
    MuseMode m_museMode = MuseMode::Quiet; // FD-68: experienced producers start Quiet, never Off
    std::shared_ptr<NUIButton> m_museQuietBtn;
    std::shared_ptr<NUIButton> m_museOffBtn;
    std::function<void(MuseMode)> onMuseModeChanged_;
    void pushDisplayScale(); ///< grid and keys show the set key, or the detected one when none is set
    float m_smartPixelsPerBeat = 66.0f;
    int m_smartBeatsPerBar = 4;
    void setSnapNow(SnapGrid snap); ///< grid, notes and display, without changing who chose it
public:
    void setZoomForSmartSnap(float pixelsPerBeat, int beatsPerBar);
    bool isSmartSnap() const { return m_smartSnap; }
    void setSmartSnap(bool on);
    SnapGrid getSnap() const { return m_currentSnap; }
    /** @brief Muse's mode in the header switch (FD-63); the callback fires on the producer's change. */
    void setMuseMode(MuseMode mode) { if (m_museMode == mode) return; m_museMode = mode; repaint(); }
    MuseMode getMuseMode() const { return m_museMode; }
    void setOnMuseModeChanged(std::function<void(MuseMode)> cb) { onMuseModeChanged_ = std::move(cb); }
    /** @brief The key the notes suggest; shown, and used for the rows and degrees, while no key is set (FD-67). */
    void setDetectedKey(const PianoRollKeyGuess& key);
    /** @brief The chord at the playhead; @p set when the producer named it. Empty = none. Takes Snap's old place (owner, 22 Dec 2026). */
    void setChord(const std::string& name, bool set);
    /** @brief What the header shows for the chord: "Dadd9?" while it is Aestra's reading, "Dadd9" once named. */
    std::string chordText() const { return m_chord.empty() ? "None" : m_chordSet ? m_chord : m_chord + "?"; }
    /** @brief A fixed snap, as if picked from the menu: Smart Snap steps aside. */
    void chooseSnap(SnapGrid snap) { applySnap(snap); }
private:
    NUIColor m_unitColor = NUIColor(0.55f, 0.6f, 0.7f, 1.0f);
    std::shared_ptr<NUIDropdown> m_patternDropdown;
    std::shared_ptr<NUIDropdown> m_unitDropdown;
    std::shared_ptr<NUIDropdown> m_snapDropdown;

    GlobalTool activeTool_ = GlobalTool::Pencil;
    bool m_followPlayhead = false;
    void applySnap(SnapGrid snap);
    void openScaleMenu();
    
    // Icons
    std::shared_ptr<AestraUI::NUIIcon> m_menuIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_ptrIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_pencilIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_eraserIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_lengthDownIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_lengthUpIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_followIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_centerIcon;

    std::weak_ptr<PianoRollGrid> grid_;
    std::weak_ptr<PianoRollNoteLayer> notes_;
    std::weak_ptr<PianoRollKeyLane> keys_;
    
    std::shared_ptr<NUIComponent> m_activeContextMenu;
    std::function<void(int barsDelta)> onAdjustPatternLength_;
    std::function<void(int patternValue)> onPatternChoiceSelected_;
    std::function<void(int unitValue)> onUnitChoiceSelected_;
    std::function<void(int rootKey, ScaleType scaleType, bool snapToScale)> onHarmonyContextChanged_;
    std::function<void()> onShowShortcutHelp_;
    std::function<void(bool)> onFollowPlayheadChanged_;
    std::function<void()> onCenterOnPlayhead_;
    bool m_updatingPatternDropdown = false;
    bool m_updatingUnitDropdown = false;
    // Last applied switcher contents: re-applying the same list every frame cleared and
    // re-added every item and kept the UI redrawing at idle (SPEC 3 §4).
    std::vector<PatternChoice> m_appliedPatternChoices;
    int m_appliedPatternSelection = -2;
    std::vector<PatternChoice> m_appliedUnitChoices;
    int m_appliedUnitSelection = -2;
    bool m_updatingSnapDropdown = false;
    SnapGrid m_currentSnap = SnapGrid::Beat;
    int m_rootKey = 0;
    ScaleType m_scaleType = ScaleType::Chromatic;
    bool m_snapToScale = false;

    void closeActiveContextMenu();
    
    void setupUI();
    void setActiveTool(GlobalTool tool);
    
    std::string m_patternName = "New Pattern";
    double m_patternLengthBeats = 8.0;
    std::shared_ptr<NUILabel> m_patternLabel;

private:
    NUISlidingIndicator m_toolIndicator;
    bool m_hostedInTitleBar = false;
};

// -----------------------------------------------------------------------------
// PianoRollGrid: The background grid (static visual)
// -----------------------------------------------------------------------------
class PianoRollGrid : public NUIComponent { // ...
public:
    /** @brief Create the static piano-roll grid. */
    PianoRollGrid();

    void onRender(NUIRenderer& renderer) override;

    /** @brief Set the horizontal zoom level in pixels per beat. */
    void setPixelsPerBeat(float ppb);
    /** @brief Set the vertical pitch-row height. */
    void setKeyHeight(float height);
    /** @brief Set the horizontal scroll offset. */
    void setScrollOffsetX(float offset);
    /** @brief Set the vertical scroll offset. */
    void setScrollOffsetY(float offset);
    /** @brief Set the playhead beat rendered on the grid. */
    void setPlayheadBeat(double beat) { const auto next = beat; if (playheadBeat_ == next) return; playheadBeat_ = next; repaint(); }
    void setTotalDurationBeats(double beats) { const auto next = std::max(0.0, beats); if (totalDurationBeats_ == next) return; totalDurationBeats_ = next; repaint(); }
    /// The row of the note being placed, moved or resized is lit, and only then (owner, 5 Dec 2026): at rest the keys
    /// name the pitch, so a strip following the pointer everywhere was noise. -1 lights nothing.
    void setGuideRow(int pitch) { if (guideRow_ == pitch) return; guideRow_ = pitch; repaint(); }
    /** @brief The ruler loop zone, drawn as a band across the grid (SPEC 3 §5.2). */
    void setLoopZone(bool active, double startBeat, double endBeat) {
        loopZoneActive_ = active;
        loopZoneStart_ = startBeat;
        loopZoneEnd_ = endBeat;
        repaint();
    }
    
    /** @brief Set the bar signature in beats per bar. */
    void setBeatsPerBar(int bpb) { const auto next = bpb; if (beatsPerBar_ == next) return; beatsPerBar_ = next; repaint(); }

    /** @brief Set the musical root key used for scale highlighting. */
    void setRootKey(int root) { const auto next = root; if (rootKey_ == next) return; rootKey_ = next; repaint(); }
    /** @brief Set the active scale type used for scale highlighting. */
    void setScaleType(ScaleType type) { const auto next = type; if (scaleType_ == next) return; scaleType_ = next; repaint(); }
    
    /** @brief Set the active snap grid. */
    void setSnap(SnapGrid snap) { const auto next = snap; if (snap_ == next) return; snap_ = next; repaint(); }

    /** @brief Beat span the grid renders subdivisions at for the active snap. */
    double getSnapSubdivisionBeats() const { return MusicTheory::getSnapDuration(snap_); }

    /** @brief The chords whose tones are banded across their span (FD-63 chord-tone rows). */
    void setChords(const std::vector<PianoRollChord>* chords) { chords_ = chords; repaint(); }
private:
    const std::vector<PianoRollChord>* chords_ = nullptr; ///< owned by the view
    float pixelsPerBeat_;
    float keyHeight_;
    float scrollX_;
    float scrollY_; // Added implementation
    int beatsPerBar_ = 4;
    bool loopZoneActive_ = false;
    double loopZoneStart_ = 0.0;
    double loopZoneEnd_ = 0.0;
    double playheadBeat_ = 0.0;
    double totalDurationBeats_ = 8.0;
    int guideRow_ = -1;
    
    // Scale State
    int rootKey_ = 0; // 0=C, 1=C#, etc.
    ScaleType scaleType_ = ScaleType::Chromatic;
    
    // Snap State
    SnapGrid snap_ = SnapGrid::Beat; // Default to Beat
};



class NUIPlatformBridge;

/// The per-note values the lane under the piano roll edits (FD-63 adds Chance and Ratchet).
enum class NoteLaneField : uint8_t { Velocity, Chance, Ratchet, Pan };

// -----------------------------------------------------------------------------
// PianoRollNoteLayer: Handles Rendering and Editing of Notes
// Contains Logic for: Placing, Selecting, Moving, Resizing
// -----------------------------------------------------------------------------
class PianoRollNoteLayer : public NUIComponent {
public:
    /// The unit being edited gives its notes their colour (flat and opaque, FD-48).
    void setNoteColor(const NUIColor& color) { if (noteColor_.r == color.r && noteColor_.g == color.g && noteColor_.b == color.b) return; noteColor_ = color; repaint(); }
    const NUIColor& getNoteColor() const { return noteColor_; }

    struct GhostPattern {
        /** @brief Notes rendered as a ghost overlay. */
        std::vector<MidiNote> notes;
        /** @brief Ghost overlay color. */
        AestraUI::NUIColor color;
        /** @brief Fill alpha — same-pattern unit ghosts read stronger than cross-pattern ghosts. */
        float fillAlpha{0.1f};
        /** @brief Stroke alpha. */
        float strokeAlpha{0.2f};
        /** @brief Another pattern's notes (not another unit in this one): hidden until "Show Other Patterns" is on. */
        bool otherPattern{false};
        /** @brief The pattern these notes are in (each note carries its unit): Alt+click opens it. */
        uint64_t patternId{0};
    };

    /** @brief Create the editable piano-roll note layer. */
    PianoRollNoteLayer();

    void onRender(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    bool onKeyEvent(const NUIKeyEvent& event) override;

    /** @brief Replace the currently edited note list. */
    void setNotes(const std::vector<MidiNote>& notes);
    /// One note's lane value (velocity, chance, ratchet or pan), edited in place: no copy of the list and no re-sort, so
    /// a lane drag costs the same on a thousand notes as on ten, and notes that start together (a chord) keep their order
    /// under the dragged index.
    bool setLaneValue(int index, NoteLaneField field, float value) {
        if (index < 0 || static_cast<size_t>(index) >= notes_.size()) return false;
        auto& n = notes_[static_cast<size_t>(index)];
        switch (field) {
        case NoteLaneField::Velocity: n.velocity = value; break;
        case NoteLaneField::Chance: n.chance = std::clamp(value, 0.0f, 1.0f); break;
        case NoteLaneField::Ratchet: n.ratchet = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(value)), 1, 4)); break;
        case NoteLaneField::Pan: n.pan = value; break;
        }
        lastCommitWasVelocityScrub_ = false;
        repaint();
        return true;
    }
    /** @brief Get the currently edited note list. */
    const std::vector<MidiNote>& getNotes() const { return notes_; }
    /// Another surface took the one selection (Selection System Spec slice 4): no note stays selected. Not an edit.
    bool deselectAllNotes() {
        bool any = false;
        for (auto& n : notes_) if (n.selected) { n.selected = false; any = true; }
        // an open Note Properties popup's Escape/Reset must not restore the expired selection
        for (auto& n : propUndoSnapshot_) n.selected = false;
        propOriginalNote_.selected = false;
        if (any) repaint();
        return any;
    }
    /// Add notes as one committed edit, selected, the rest deselected (a kept Muse idea is one undo step, FD-63).
    void appendNotes(const std::vector<MidiNote>& added) {
        if (added.empty()) return;
        for (auto& n : notes_) n.selected = false;
        for (MidiNote n : added) {
            n.selected = true;
            n.isDeleted = false;
            notes_.push_back(n);
        }
        commitNotes();
        repaint();
    }
    
    /** @brief Set ghost patterns rendered behind the active notes. */
    void setGhostPatterns(const std::vector<GhostPattern>& ghosts);
    /** @brief Alt+click on a ghost note: its pattern and its unit. */
    void setOnGhostNoteOpened(std::function<void(uint64_t patternId, uint64_t unitId)> cb) { onGhostNoteOpened_ = std::move(cb); }
    /// Other patterns' notes are off by default (owner, 5 Dec 2026): your notes are the bright thing; turn this on to
    /// write against another pattern. Other units in this pattern always show.
    void setShowOtherPatterns(bool on) { if (showOtherPatterns_ == on) return; showOtherPatterns_ = on; repaint(); }
    bool showOtherPatterns() const { return showOtherPatterns_; }
    /// The pitch of the note being placed, moved or resized, or -1: the grid lights that row, and only then.
    int guideRow() const {
        const bool editing = state_ == State::Moving || state_ == State::CopyDragging || state_ == State::Resizing ||
                             state_ == State::ResizingLeft;
        if (!editing || dragAnchorIndex_ < 0 || dragAnchorIndex_ >= static_cast<int>(notes_.size())) return -1;
        return notes_[static_cast<size_t>(dragAnchorIndex_)].pitch;
    }
    
    /** @brief Set the active editing tool. */
    void setTool(PianoRollTool tool);
    /** @brief Get the active editing tool. */
    PianoRollTool getTool() const { return tool_; }
    /** @brief The hover cursor over empty grid for the active tool (pencil, eraser, arrow). */
    NUICursorStyle toolCursor() const;

    void onUpdate(double deltaTime) override;
    /// Shows what a click would do once Alt goes down or up over a pointer at rest.
    void resolveHover(bool alt);

    /** @brief Set the snap grid used for note edits. */
    void setSnap(SnapGrid snap) { snap_ = snap; }
    /** @brief Get the snap grid used for note edits. */
    SnapGrid getSnap() const { return snap_; }
    
    /** @brief Set the musical root key for scale snapping. */
    void setRootKey(int root) { rootKey_ = root; }
    /** @brief Set the active scale type for scale snapping. */
    void setScaleType(ScaleType type) { scaleType_ = type; }
    /** @brief Enable or disable snap-to-scale quantization on the Y-axis. */
    void setSnapToScale(bool enabled) { snapToScale_ = enabled; }
    /** @brief Check if snap-to-scale is currently active. */
    bool getSnapToScale() const { return snapToScale_; }
    
    /**
     * @brief True only while committing a continuation of the previous edit
     *        (an Alt+wheel velocity scrub), so the owner can fold it into the
     *        history entry it already recorded instead of adding a new one.
     */
    bool isContinuingEdit() const { return continuingEdit_; }

    /** @brief Set the horizontal zoom level in pixels per beat. */
    void setPixelsPerBeat(float ppb);
    /** @brief Set the vertical pitch-row height. */
    void setKeyHeight(float height);
    /** @brief Set the horizontal scroll offset. */
    void setScrollOffsetX(float offset);
    /** @brief Set the vertical scroll offset. */
    void setScrollOffsetY(float offset);
    void setTotalDurationBeats(double beats) { totalDurationBeats_ = beats; }
    void setLoopZone(std::optional<std::pair<double, double>> zone) { loopZone_ = zone; }
    /// Whether Esc has something to let go of here: the open note popup, a drag, or selected notes.
    bool editingProperties() const { return propNoteIndex_ >= 0; } ///< its popup is modal: every key is for it
    bool wantsEscape() const {
        return propNoteIndex_ >= 0 || state_ != State::None ||
               std::any_of(notes_.begin(), notes_.end(), [](const MidiNote& n) { return n.selected && !n.isDeleted; });
    }
    bool midGesture() const { return state_ != State::None; } ///< a drag is under way: it hears every move, also outside
    /** @brief Where the pattern ends and comes round. The view shows at least two bars, so it can end before the grid does. */
    void setPatternEnd(double beat) { patternEnd_ = beat; }
    double getTotalDurationBeats() const { return totalDurationBeats_; }

    /// A drag held near an edge keeps the view moving, pointer at rest too, as on the timeline (owner, 2 Jan 2027).
    void rememberDrag(const NUIMouseEvent& event);
    void scrollAtEdge(double deltaTime);
    
    /** @brief Set the current playhead beat used for rendering. */
    void setPlayheadBeat(double beat) { const auto next = beat; if (playheadBeat_ == next) return; playheadBeat_ = next; repaint(); }

    /** @brief Set whether transport is playing, so sounding notes can light up. */
    void setPlaying(bool playing) { isPlaying_ = playing; }

    /** @brief Set beats-per-bar, used for the bar:beat readout while editing. */
    void setBeatsPerBar(int bpb) { beatsPerBar_ = std::max(1, bpb); }

    /** @brief Set callback used to audition a pitch (velocity 0 = note-off). */
    void setOnPreviewNote(std::function<void(int pitch, int velocity)> cb) {
        onPreviewNote_ = std::move(cb);
    }
    /**
     * @brief Called as notes are pressed and released in the grid, so the key lane can show
     * those keys pressed (SPEC 3 §5.1). A drag onto a new pitch releases the old one; a
     * chord press holds all of its pitches. Fired whether or not the audition sounds.
     */
    void setOnKeyPressChanged(std::function<void(int pitch, bool down)> cb) { onKeyPressChanged_ = std::move(cb); }
    /** @brief Set callback to check if transport is playing (suppresses audition). */
    void setIsPlayingCallback(std::function<bool()> cb) { isPlayingCallback_ = std::move(cb); }

    /** @brief Set the callback fired whenever notes change. */
    void setOnNotesChanged(std::function<void(const std::vector<MidiNote>&)> cb);
    /** @brief A plain Select-tool press on empty grid (the editor's selection "exit"). */
    void setOnHoveredPitchChanged(std::function<void(int pitch)> cb) {
        onHoveredPitchChanged_ = std::move(cb);
    }
    /** @brief Set the default unit assigned to newly created notes. */
    void setDefaultUnitId(uint64_t unitId) { defaultUnitId_ = unitId; }

    /** @brief Toggle chord mode: the pencil stamps a diatonic triad, not one note. */
    void setChordMode(bool enabled) { chordMode_ = enabled; }
    bool getChordMode() const { return chordMode_; }

    /**
     * @brief Stagger the selected notes into an upward strum.
     *
     * Notes are anchored at the earliest selected start and cascaded low-to-high
     * pitch by @p spreadBeats each. No-op for fewer than two selected notes.
     */
    void strumSelectedNotes(double spreadBeats);

    /**
     * @brief Elongate selected notes to connect to the following note (legato).
     *
     * Each selected note's end is extended forward to meet the start of the next
     * note in time; when nothing follows, it extends to where the music loops
     * (setLoopZone, or the pattern's end). Only ever lengthens — never shortens.
     */
    void connectSelectedNotes();

    /** @brief Snap the starts of the selected notes to the current snap grid. */
    void quantizeSelectedNotes();

    /**
     * @brief Duplicate like FL Studio (V82-PR1, FD-52; rules in PianoRollDuplicate.h): copy into the next block and
     * select the copies, as one undo step.
     *
     * With a ruler range that holds the selection (or nothing is selected) the range's notes are copied into the next
     * block of the same length and the new range is returned, for the caller to move the highlight there. Otherwise
     * the selection moves one whole-bar-rounded step on, and nothing is returned. The pattern is grown first when the
     * copies would run past its end.
     */
    std::optional<std::pair<double, double>> duplicateLikeFl(const std::optional<std::pair<double, double>>& ruler);
    /** @brief Select exactly the notes that start in [startBeat, endBeat) (what a ruler drag leaves selected). */
    void selectStartingIn(double startBeat, double endBeat);
    /** @brief Asked to make the pattern at least this long (in beats) before notes past its end are added. */
    void setOnNeedPatternEnd(std::function<void(double endBeat)> cb) { onNeedPatternEnd_ = std::move(cb); }

    /**
     * @brief Commit an edit applied externally (e.g. the velocity lane) as one step.
     *
     * The layer keeps no undo history (the owner's CommandHistory is the only
     * one); @p before and @p description are retained for call-site clarity.
     */
    void pushExternalEdit(const std::vector<MidiNote>& before, const std::string& description) {
        (void)before;
        (void)description;
        // External edits must reach the model like every other gesture: without
        // commitNotes() the onNotesChanged_ chain never runs, so PatternManager
        // keeps the old value until an unrelated committing event flushes it.
        commitNotes();
    }

    /** @brief Merge overlapping/touching selected notes on the same pitch into one. */
    void glueSelectedNotes();

    /**
     * @brief Split selected notes into consecutive cells of the current snap duration.
     *
     * The final cell retains any remainder so the operation never changes a
     * note's start, end, pitch, expression, or unit routing.
     */
    void subdivideSelectedNotes();

    /** @brief Add slight random velocity variation to the selected notes. */
    void humanizeSelectedVelocities();

    /** @brief Set the platform bridge for cursor style changes. */
    void setPlatformBridge(NUIPlatformBridge* bridge);


private:
    std::vector<MidiNote> notes_;
    std::vector<GhostPattern> ghostPatterns_;
    std::function<void(uint64_t patternId, uint64_t unitId)> onGhostNoteOpened_;
    bool showOtherPatterns_ = false;
    NUIColor noteColor_ = NUIColor(0.40f, 0.62f, 0.95f, 1.0f); ///< the unit's colour until the panel says which
    /// One note, flat: the unit's colour (lifted by state), grips when selected or hovered at an edge, the pitch name inside.
    void paintNote(NUIRenderer& renderer, const NUIRect& r, const MidiNote& note, bool hovered, bool sounding, float rawWidth);
    float pixelsPerBeat_;
    float keyHeight_;
    float scrollX_;
    float scrollY_;
    double playheadBeat_ = 0.0;
    double totalDurationBeats_ = 400.0;
    std::optional<std::pair<double, double>> loopZone_; // the loop drawn on the ruler
    std::optional<double> patternEnd_;
    bool isPlaying_ = false;
    int beatsPerBar_ = 4;

    std::function<void(const std::vector<MidiNote>&)> onNotesChanged_;
    std::function<void(double)> onNeedPatternEnd_;
    std::function<void(int pitch)> onHoveredPitchChanged_;
    std::function<void(int pitch, int velocity)> onPreviewNote_;
    std::function<bool()> isPlayingCallback_;
    int auditionPitch_ = -1; // Pitch currently sounding from edit audition; -1 if none
    std::function<void(int pitch, bool down)> onKeyPressChanged_;
    std::vector<int> pressedPitches_; // keys shown pressed for the current gesture
    uint64_t defaultUnitId_ = 0;
    void applyCursor(NUICursorStyle style); // the one place this layer sets the cursor (popup-aware)
    std::optional<std::pair<uint64_t, uint64_t>> ghostToOpen(const NUIMouseEvent& event); // what Alt+click here opens
    void rememberHover(const NUIMouseEvent& event);
    void pointerIsHere(const NUIMouseEvent& event);
    std::array<float, 6> hoverView() const; // what decides which note is under a pointer at rest
    std::array<float, 6> hoverView_{};
    NUIPoint hoverPos_, hoverScreenPos_;
    std::optional<bool> hoverAlt_; // Alt as the hover last saw it; empty = look again
    bool pointerInside_ = false; // the pointer was last over the grid (so leaving it restores the arrow)

    // Tool
    PianoRollTool tool_ = PianoRollTool::Pencil;
    
    // No undo stack: CommandHistory (via the owning panel) is the only history.
    bool continuingEdit_ = false;
    bool lastCommitWasVelocityScrub_ = false;
    bool copyDragCommitted_ = false; // the current Alt+drag copy has recorded its history entry
    
    // Note Memory (Buffer)
    double lastNoteDuration_ = 1.0; // Default 1 beat
    MidiNote nextNote_{60, 0.0, 1.0, 0.79f}; // the expressions a new note starts with (velocity ~MIDI 100)
    /// A selected new note with the remembered length and expressions: every way of drawing one goes through here.
    MidiNote newNoteAt(int pitch, double startBeat) const;
    void rememberExpressions(int pressedIndex);

    // Interaction State
    enum class State : uint8_t {
        None,
        BrushPainting,       // Shift+pencil drag: lay one note per snap cell crossed
        Moving,              // Moving existing note(s)
        Resizing,            // Resizing existing note(s) (Right edge)
        ResizingLeft,        // Resizing from left edge (moves start, keeps end)
        StretchingSelection, // Proportionally scale selected starts and lengths
        SelectingBox,        // Dragging selection rectangle
        Erasing,             // Eraser Box/Hover
        CopyDragging         // Alt+drag copy of selection
    };
    State state_ = State::None;
    // Alt held during a move/resize/paint drag: snapToGrid passes through
    // untouched for fine positioning. Recomputed on every mouse event.
    bool fineDrag_ = false;

    // Smart Cursor hover state
    int hoveredNoteIndex_ = -1;
    int hoveredPitch_ = -1;
    double hoverBeat_ = -1.0; // Snapped cursor beat for the draw-mode preview; <0 when idle
    bool hoverOnRightEdge_ = false;
    bool hoverOnLeftEdge_ = false;
    bool m_hoverOnSelectionStretch = false;
    bool m_selectionStretchChanged = false;

    // Alt+drag copy state
    std::vector<int> copyDragIndices_;
    NUIPlatformBridge* platformBridge_ = nullptr;

    // Manual double-click detection: the platform layer never populates
    // NUIMouseEvent::doubleClick, so pair up quick same-spot left presses
    // ourselves (same approach as UnitRow / UnitNameLabel).
    long long lastClickTimeMs_ = 0;
    NUIPoint lastClickPos_;
    
    NUIPoint dragStartPos_;
    float dragStartScrollX_ = 0.0f;
    float dragStartScrollY_ = 0.0f;
    std::vector<MidiNote> dragStartNotes_; // Snapshot for move/resize logic
    
    // For Moving: pitch of the grabbed note at drag start, so audition can
    // follow the note under the cursor as it's dragged up and down.
    int moveAnchorPitch_ = 0;
    // Note being placed/dragged, so a floating pitch label can track it.
    int dragAnchorIndex_ = -1;
    // Note whose velocity was last nudged by Alt+wheel — shows a value bubble
    // while the cursor stays on it, cleared when the hover moves away.
    int velocityBubbleIndex_ = -1;

    // Note Properties popup (double-click a note). While open it captures
    // pointer + keys; rows drag (or wheel) to adjust, Reset restores the
    // opening values, Accept/outside-click commits one undo step, Escape cancels.
    int propNoteIndex_ = -1;        // notes_ index being edited; -1 = closed
    NUIRect propPanelRect_;         // fixed at open, screen coords
    std::vector<MidiNote> propUndoSnapshot_; // full notes_ at open (undo baseline)
    MidiNote propOriginalNote_{};   // target note at open (Reset target)
    MidiNote propDragStartNote_{};  // target note at row-drag start
    int propDragField_ = -1;        // row being dragged; -1 = none
    NUIPoint propDragStartPos_;

    void openNoteProperties(int noteIndex);
    void closeNoteProperties(bool accept);
    bool handleNotePropertiesMouse(const NUIMouseEvent& event);
    void renderNoteProperties(NUIRenderer& renderer);
    void applyNotePropertyDelta(int field, float dy, bool coarseStep);
    
    // For Select Box
    NUIRect selectionRect_;
    
    // Snap
    SnapGrid snap_ = SnapGrid::Beat;
    
    // Scale Snapping
    int rootKey_ = 0;
    ScaleType scaleType_ = ScaleType::Chromatic;
    bool snapToScale_ = false;

    // Chord mode: stamp a diatonic triad (root + scale third + scale fifth).
    bool chordMode_ = false;
    /** @brief Build the diatonic triad rooted at @p rootPitch under the current scale. */
    std::vector<int> buildTriad(int rootPitch) const;

    // Edge Scrolling During Drag
    static constexpr float kEdgeThreshold = 50.0f;
    static constexpr float kMaxScrollSpeed = 900.0f; ///< pixels a second, right at the edge
    std::optional<NUIMouseEvent> lastDrag_;          ///< the running gesture's last move

    // Helpers
    int findNoteAt(float localX, float localY);
    NUIRect selectionTimeBoundsRect() const;
    NUIRect selectionStretchHandleRect() const;
    void commitNotes();
    double snapToGrid(double beat);
    // Where a NEW note starts: the grid cell the pointer is in (floor), not the nearest line.
    // Rounding put a note placed in the right half of a cell on the NEXT cell, to the right of
    // the pointer, and the pencil's phantom followed it faithfully (SPEC 3 §2.5). Moves and
    // resizes keep snapToGrid(): a relative drag should land on the nearest line.
    double snapPlacementToGrid(double beat);
    int snapPitchToScale(int pitch);

    // Edit audition — play the note under the cursor while placing/dragging it,
    // so pitch is audible before commit. Suppressed while the transport plays.
    void auditionPitch(int pitch, bool addToPress = false); // addToPress: chord members stay pressed together
    void auditionStop();
    void showKeyPressed(int pitch, bool addToPress);
    void releasePressedKeys();

    // Paint-brush: stamp one snapped note at the cursor cell if empty, used for
    // Shift+pencil drag strokes. Chord mode stamps the active triad. Returns
    // true if at least one note was added.
    bool paintBrushAt(float localX, float localY);
    bool eraseStrokeChanged_ = false;
};

// -----------------------------------------------------------------------------
// PianoRollControlPanel: Bottom panel for Velocity/Control changes
// -----------------------------------------------------------------------------
class PianoRollControlPanel : public NUIComponent {
public:
    /** @brief Which per-note property the lane draws and edits. */
    using LaneMode = NoteLaneField;

    PianoRollControlPanel();

    void onRender(NUIRenderer& renderer) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;

    void setNoteLayer(std::shared_ptr<PianoRollNoteLayer> layer);
    void setGrid(std::shared_ptr<PianoRollGrid> grid); // Added logic to link Grid

    void setPixelsPerBeat(float ppb);
    void setScrollX(float scrollX);
    /** @brief Set the bar signature so the lane grid matches the ruler/note grid. */
    void setBeatsPerBar(int bpb) { const auto next = std::max(1, bpb); if (beatsPerBar_ == next) return; beatsPerBar_ = next; repaint(); }
    /**
     * @brief The width of the label sidebar, which must equal the view's key lane.
     *
     * The lane's beat 0 sits at the sidebar's right edge, so this is what lines
     * its stems and grid up with the notes above. It was a hard-coded 76 after the
     * key lane shrank to 58 (spec 2 §6), which drew every stem 18 px right of its
     * note and turned a click on a beat-0 stem into a Velocity/Pan flip.
     */
    void setSidebarWidth(float width) { sidebarWidth_ = std::max(0.0f, width); repaint(); }
    /// Asked while the Pan lane draws: does this unit's synth pan all its notes together? Then the lane says so.
    void setPansNotesTogether(std::function<bool()> ask) { pansNotesTogether_ = std::move(ask); }

private:
    std::weak_ptr<PianoRollNoteLayer> noteLayer_;
    std::weak_ptr<PianoRollGrid> grid_; // Grid link
    std::function<bool()> pansNotesTogether_;

    float pixelsPerBeat_;
    float scrollX_;
    int beatsPerBar_ = 4;
    float sidebarWidth_ = 58.0f; // PianoRollView keeps it equal to its key lane
    LaneMode laneMode_ = LaneMode::Velocity; // Toggled by clicking the lane's sidebar

    // Interaction
    int hoveringNoteIndex_ = -1;
    bool isDragging_ = false;
    NUIPoint dragStartPos_;
    std::vector<MidiNote> dragUndoSnapshot_; // notes at lane-drag start, for one undo step
};

// -----------------------------------------------------------------------------
// PianoRollView: Main Container
// Orchestrates Layout and Scroll Sync
// -----------------------------------------------------------------------------
class PianoRollView : public NUIComponent {
public:
    /**
     * @brief Hand the tool strip to a host that will place it in its title bar.
     *
     * The view keeps its pointer — every callback and state sync still goes
     * through m_toolbar — but stops owning its position: the toolbar is removed
     * as a child, so the host lays it out, renders it and clips it. The view's
     * vertical stack then starts at the minimap instead of the toolbar, which
     * is the whole point (spec 2 §6 follow-up, owner direction 2026-09-19).
     */
    std::shared_ptr<PianoRollToolbar> detachToolbarForHost();

    /**
     * @brief The grid's current bounds, in window coordinates.
     *
     * Exposed so tests can anchor on the grid's REAL geometry instead of
     * restating the key-lane width and scrollbar gutter as literals — those are
     * layout values that get retuned, and a test that copies them fails on the
     * retune rather than on the behaviour it is guarding.
     */
    NUIRect getGridBounds() const;
    /** @brief The ruler's window-absolute bounds (tests draw loop zones on it). */
    NUIRect getRulerBounds() const;

    /**
     * @brief The ruler loop zone (SPEC 3 §5.2): pattern playback loops only [start, end).
     * Drawn on the ruler and across the grid. Made by a right-drag (or Ctrl+left-drag) on the
     * ruler; cleared by Esc or a Select-tool click on empty grid, like the timeline's zone.
     */
    void setLoopZone(std::optional<std::pair<double, double>> zone);
    std::optional<std::pair<double, double>> getLoopZone() const { return m_loopZone; }
    /** @brief Whether the zone is also a highlight (stripes on the grid). The first Esc takes the stripes; the loop stays. */
    bool isLoopZoneHighlighted() const { return m_zoneStriped; }
    /** @brief The user made or cleared the zone (not called for setLoopZone). */
    void setOnLoopZoneChanged(std::function<void(std::optional<std::pair<double, double>>)> cb) {
        m_onLoopZoneChanged = std::move(cb);
    }
    /** @brief The overview minimap's window-absolute bounds (tests drive its viewport bar). */
    NUIRect getMinimapBounds() const;

    PianoRollView();

    void onRender(NUIRenderer& renderer) override;
    void onResize(int width, int height) override;
    void onUpdate(double deltaTime) override;
    bool onMouseEvent(const NUIMouseEvent& event) override;
    bool onKeyEvent(const NUIKeyEvent& event) override;

    // API
    void setNotes(const std::vector<MidiNote>& notes);
    /// Spec slice 4: clears the note selection when another surface takes the one selection.
    bool deselectAllNotes();
    const std::vector<MidiNote>& getNotes() const;
    /** @brief True while the note layer commits a continuation of the previous edit. */
    bool isContinuingEdit() const { return m_notes && m_notes->isContinuingEdit(); }
    void setPatternName(const std::string& name);
    void setPatternChoices(const std::vector<PianoRollToolbar::PatternChoice>& choices, int selectedValue);
    void setUnitChoices(const std::vector<PianoRollToolbar::PatternChoice>& choices, int selectedValue);
    void setPatternLengthBeats(double beats);
    void setPlayheadBeat(double beat, bool follow = false);
    double getPlayheadBeat() const { return m_playheadBeat; }
    /**
     * @brief Whether this editor's pattern is the one playing (the panel decides, per frame).
     *
     * While true, setPlayheadBeat() lights the keys of the notes under the playhead; while
     * false every key eases back to rest. Set it before setPlayheadBeat() each frame.
     */
    void setPlaybackKeysActive(bool active) { m_playbackKeysActive = active; }
    /** @brief True while @p pitch's key shows a note under the playhead. */
    bool isKeyPlaying(int pitch) const;
    void setTotalDurationBeats(double beats);
    void setLocalMinimapVisible(bool visible);
    void applyEdgeAutoScroll(float scrollX, float scrollY);
    void forgetScrollRoom() { m_scrollDomainEndBeats = 0.0; } ///< another pattern: only its own length counts
    double getViewStartBeat() const;
    double getViewDurationBeats() const;
    void setViewWindow(double startBeat, double durationBeats);
    void setOnNotesChanged(std::function<void(const std::vector<MidiNote>&)> cb);
    void setDefaultUnitId(uint64_t unitId);
    void setPansNotesTogether(std::function<bool()> ask) { if (m_controls) m_controls->setPansNotesTogether(std::move(ask)); }
    
    void setGhostPatterns(const std::vector<PianoRollNoteLayer::GhostPattern>& ghosts);
    void setOnGhostNoteOpened(std::function<void(uint64_t patternId, uint64_t unitId)> cb) { m_notes->setOnGhostNoteOpened(std::move(cb)); }
    /** @brief The editing unit's colour: its notes are drawn flat in it (FD-48). */
    void setNoteColor(const NUIColor& color);
    bool showsOtherPatterns() const { return m_notes && m_notes->showOtherPatterns(); }

    /** @brief Set callback to check transport playback state (suppress preview when playing). */
    void setIsPlayingCallback(std::function<bool()> cb);

    /** @brief Forward preview note callback to key lane. */
    void setOnPreviewNote(std::function<void(int pitch, int velocity)> cb);
    void setOnAdjustPatternLength(std::function<void(int barsDelta)> cb);
    void setOnPatternChoiceSelected(std::function<void(int patternValue)> cb);
    void setOnUnitChoiceSelected(std::function<void(int unitValue)> cb);
    void setUnitSoloed(bool soloed) { if (m_toolbar) m_toolbar->setSoloed(soloed); }
    void setOnSoloToggled(std::function<void()> cb) { if (m_toolbar) m_toolbar->setOnSoloToggled(std::move(cb)); }
    void setOnHarmonyContextChanged(std::function<void(int, ScaleType, bool)> cb);
    void setOnPlayheadScrubbed(std::function<void(double beat, bool active)> cb);
    /** @brief Forward follow-playhead state/toggle to the toolbar. */
    void setFollowPlayhead(bool on);
    bool getFollowPlayhead() const;
    void setOnFollowPlayheadChanged(std::function<void(bool)> cb);
    /** @brief One-shot "center on playhead" (no continuous following). */
    void setOnCenterOnPlayhead(std::function<void()> cb);
    void centerOnPlayhead();
    /** @brief Scroll so the highest note sits just under the top (FD-63: done when a pattern opens). */
    void frameNotesVertically();

    void setPixelsPerBeat(float ppb);
    /** @brief Muse's next-bar ideas (FD-63 Quiet): a dot on the ruler; Tab previews, Tab keeps, ⇧Tab next, Esc drops. */
    void setMuseIdeas(double barStartBeat, std::vector<PianoRollIdea> ideas);
    void syncChordReadout(); ///< the header's chord follows the playhead
    void clearMuseIdeas();
    const std::vector<PianoRollIdea>& getMuseIdeas() const { return m_ideas; }
    int getPreviewedIdea() const { return m_previewIdea; }
    void previewIdea(int index);
    bool keepPreviewedIdea();
    double getIdeaBar() const { return m_ideaBar; }
    /** @brief The highest pitch in view, for tests: an idea must be seen, not only heard. */
    int topPitchInView() const { return 127 - static_cast<int>(m_scrollY / m_keyHeight); }
    double firstBeatInView() const { return m_scrollX / m_pixelsPerBeat; }
    /** @brief The idea now shown, so the host can play it; -1 when none is any more. */
    void setOnIdeaPreviewed(std::function<void(int)> cb) { m_onIdeaPreviewed = std::move(cb); }
    /** @brief The producer decided: the idea they kept, or -1 when they closed the ideas without one. */
    void setOnIdeasDecided(std::function<void(int)> cb) { m_onIdeasDecided = std::move(cb); }
    /** @brief Where the idea being heard has got to, in pattern beats; negative hides the line. */
    void setIdeaPlayhead(double beat); ///< -1 when no idea sounds; the view turns the page for one wider than it
    void setMuseMode(MuseMode mode);
    MuseMode getMuseMode() const;
    void setOnMuseModeChanged(std::function<void(MuseMode)> cb) { m_onMuseModeChanged = std::move(cb); }
    /** @brief What the harmony service found in this pattern: chords for the ruler and the grid, and the key. */
    void setHarmony(std::vector<PianoRollChord> chords, const PianoRollKeyGuess& key);
    const std::vector<PianoRollChord>& getChords() const { return m_chords; }
    int getBeatsPerBar() const { return m_beatsPerBar; }
    /** @brief A fixed snap, as if picked from the menu (Smart Snap steps aside); see FD-66. */
    void setSnap(SnapGrid snap);
    /** @brief Hand the snap back to the zoom (FD-66 Smart Snap, the default). */
    void setSmartSnap(bool on);
    SnapGrid getSnap() const;
    bool isSmartSnap() const;
    void setBeatsPerBar(int bpb);
    /** @brief Scrollable domain end in beats (16-bar empty floor, dynamic with
     *  content — Track Manager parity). */
    double getScrollDomainEndBeats() const { return m_scrollDomainEndBeats; }

    // Global Control API
    void setTool(GlobalTool tool);
    void setScale(int root, ScaleType type);
    void setSnapToScale(bool enabled);
    void applyHarmonyContextEdit(int root, ScaleType type, bool snapToScale);
    int getRootKey() const;
    ScaleType getScaleType() const;
    bool getSnapToScale() const;

    /** @brief Set platform bridge for cursor style changes (forwarded to note layer). */
    void setPlatformBridge(NUIPlatformBridge* bridge);
    
private:
    std::shared_ptr<PianoRollKeyLane> m_keys;
    std::shared_ptr<PianoRollRuler> m_ruler; 
    std::shared_ptr<PianoRollGrid> m_grid;
    std::shared_ptr<PianoRollNoteLayer> m_notes;
    std::shared_ptr<PianoRollControlPanel> m_controls;
    std::shared_ptr<class PianoRollInspector> m_inspector; // FD-63: the selection column at the right
    int m_statusPitch = -1; ///< the key under the pointer, for the status line
    std::vector<PianoRollChord> m_chords; ///< the ruler and grid point at this
    std::vector<PianoRollIdea> m_ideas;   ///< Muse's ideas for the bar at m_ideaBar
    double m_ideaBar = -1.0;
    int m_previewIdea = -1;               ///< the idea drawn dashed in the grid, or -1
    std::function<void(MuseMode)> m_onMuseModeChanged;
    std::function<void(int)> m_onIdeaPreviewed, m_onIdeasDecided;
    double m_ideaPlayhead = -1.0;
    double ideaLength(const PianoRollIdea& idea) const { return idea.lengthBeats > 0.0 ? idea.lengthBeats : m_beatsPerBar; }
    void renderMusePreview(NUIRenderer& renderer);
    void syncMuseSurfaces();              ///< ruler dot, inspector list
    void renderStatusLine(NUIRenderer& renderer);
    std::shared_ptr<PianoRollMinimap> m_minimap;
    std::optional<std::pair<double, double>> m_loopZone;
    bool m_zoneStriped = false;
    struct ZoneLook {
        std::optional<std::pair<double, double>> zone;
        bool striped;
    };
    std::optional<ZoneLook> m_zoneBeforeDraw; ///< what a drag on the ruler is previewing over
    std::function<void(std::optional<std::pair<double, double>>)> m_onLoopZoneChanged;
    void applyLoopZone(std::optional<std::pair<double, double>> zone, bool notify);
    std::shared_ptr<PianoRollToolbar> m_toolbar;
    /// Set once a host panel has taken the toolbar into its title bar; the view
    /// then stops reserving a band for it and stops laying it out.
    bool m_toolbarHosted = false;
    
    std::shared_ptr<NUIScrollbar> m_vScroll; // Vertical Scrollbar still standard
    std::shared_ptr<NUIScrollbar> m_hScroll; // Horizontal Scrollbar (timeline parity)

    float m_keyLaneWidth;
    float m_rulerHeight;
    // Spec 2 §6: the velocity/pan lane was 116px of mostly empty space under the
    // grid. Still splitter-resizable; this is only where it starts.
    float m_controlPanelHeight = 132.0f; // FD-63 board A + C: Velocity, Chance, Ratchet and Pan
    
    float m_pixelsPerBeat;
    float m_keyHeight;
    
    float m_scrollX;
    float m_scrollY;
    float m_targetScrollX;
    float m_targetScrollY;
    double m_playheadBeat = 0.0;
    bool m_playbackKeysActive = false; // this pattern is playing: keys follow the playhead
    double m_totalDurationBeats = 400.0;
    double m_patternLengthBeats = 8.0;
    // Scrollable domain (bars the user can traverse), mirroring the Track
    // Manager's smart domain: 16 bars when empty, growing with content.
    double m_scrollDomainEndBeats = 0.0;
    int m_beatsPerBar = 4;
    bool m_showLocalMinimap = true;
    bool m_showShortcutHelp = false;

    std::function<bool()> m_isPlayingCallback;
    std::function<void(double beat, bool active)> m_onPlayheadScrubbed;

    bool m_isResizingPanel = false; // Added for splitter dragging
    bool m_splitterHovered = false;
    float m_dragStartPanelHeight = 0.0f;
    NUIPoint m_dragStartPos;

    void syncChildren();
    void layoutChildren();

    void updateScrollbars(); // Renamed to updateNavigation?
    void updateScrollbarDomain();
    float horizontalScrollMax() const;
    void renderShortcutHelp(NUIRenderer& renderer);
    void applyZoom(float factor, float anchorX);
};

} // namespace AestraUI
