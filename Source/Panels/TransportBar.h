// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
/**
 * @file TransportBar.h
 * @brief Transport bar component for Aestra
 * 
 * Provides playback controls, tempo display, and position tracking.
 * 
 * @version 1.0.0
 * @license Proprietary
 */

#pragma once

#include <chrono>
#include <vector>
#include "NUIComponent.h"
#include "NUIButton.h"
#include "NUIDropdown.h"
#include "MusicHelpers.h"
#include "NUILabel.h"
#include "NUIIcon.h"
#include "NUIContextMenu.h"
#include "NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "ViewTypes.h"
#include "../Core/WorkspaceFocus.h"
#include "TransportInfoContainer.h"
#include "Music/ProjectHarmony.h"

#include <memory>
#include <functional>
#include <string>

namespace AestraUI { class NUIPlatformBridge; }

namespace Aestra {

/**
 * @brief Transport state
 */
enum class TransportState {
    Stopped,
    Playing,
    Paused,
    Recording
};

/**
 * @brief Transport bar component
 * 
 * Provides playback controls and displays transport information.
 */
class TransportBar : public AestraUI::NUIComponent {
public:
    TransportBar();
    ~TransportBar() = default;

    // Transport control
    void play();
    void pause();
    void stop();
    void togglePlayPause();
    /// Press the Record button as a click would: arm or disarm, and tell the owner. False when it cannot be pressed.
    bool toggleRecord();
    /// The transport's own keys: R is Record. Plain only, and never on a key repeat.
    bool handleShortcutKey(const AestraUI::NUIKeyEvent& event);
    
    TransportState getState() const { return m_state; }
    
    // Tempo control
    void setTempo(float bpm);
    /// Show a tempo set elsewhere (Muse, a loaded project) without announcing it back as a user change.
    void showTempo(float bpm);
    float getTempo() const { return m_tempo; }
    
    // Position control
    void setPosition(double seconds);
    double getPosition() const { return m_position; }
    
    // Callbacks
    void setOnRecord(std::function<void(bool)> callback) { m_onRecord = callback; }
    void setOnPlay(std::function<void()> callback) { m_onPlay = callback; }
    void setOnPause(std::function<void()> callback) { m_onPause = callback; }
    void setOnStop(std::function<void(bool)> callback) { m_onStop = callback; }
    void setOnTempoChange(std::function<void(float)> callback) { m_onTempoChange = callback; }
    void setOnMetronomeToggle(std::function<void(bool)> callback) { m_onMetronomeToggle = callback; }
    void setOnTimeSignatureChange(std::function<void(int)> callback) { m_onTimeSignatureChange = callback; }
    void setMetronomeActive(bool active) {
        m_metronomeActive = active;
        updateMetronomePose();
        setDirty(true);
    }
    void setTimeSignature(int beatsPerBar) { m_beatsPerBar = beatsPerBar; setDirty(true); }
    int getTimeSignature() const { return m_beatsPerBar; }
    
    // View Toggle Callbacks
    void setOnToggleView(std::function<void(Audio::ViewType)> callback) { m_onToggleView = callback; }
    void setOnCountInToggle(std::function<void(bool)> callback) { m_onCountInToggle = callback; }
    /// Automation: a knob held while the song plays writes its own curve (SPEC-033 KA-2).
    bool isAutomationArmed() const { return m_automationArmed; }
    /// Is @p point on play, stop, record or a record aid? Those are used while an effect window is open.
    bool runsTheSong(const AestraUI::NUIPoint& point) const {
        for (const auto* button : {&m_playButton, &m_stopButton, &m_recordButton, &m_countInButton, &m_loopRecordButton,
                                   &m_automationButton, &m_metronomeButton})
            if (*button && (*button)->isVisible() && (*button)->getBounds().contains(point)) return true;
        return false;
    }
    void setOnLoopRecordToggle(std::function<void(bool)> callback) { m_onLoopRecordToggle = callback; }
    
    // Access to info container for time signature callback wiring
    TransportInfoContainer* getInfoContainer() const { return m_infoContainer.get(); }
    
    // Push state from authority
    /** @brief A panel key's look: closed, open under another panel, or open in front. Redraws only on a change. */
    void setViewPresence(Audio::ViewType view, WorkspaceFocusModel::PanelPresence presence);
    void syncTransportState(bool playing, bool paused, bool recordArmed);
    /** @brief Show computer-keyboard note-input state and base octave. */
    void setMusicalTypingStatus(bool enabled, int octave);

    // Global Tool & Scale Callbacks


    // Component overrides
    void onRender(AestraUI::NUIRenderer& renderer) override;
    void onResize(int width, int height) override;
    /// Re-reads the buttons' hover and pressed fills and the key label colour (set once when the buttons are built).
    void onThemeChanged(const AestraUI::NUIThemeProperties& theme) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;

    /** Width at the bar's right edge occupied by overlay siblings (the
        output scope / meter laid out by AestraContent). The bar paints the
        OUTPUT module label and divider over that region and keeps every other
        module clear of it. */
    void setRightReservedWidth(float width);
    /** DSP load beside the OUTPUT label, in percent of the callback budget (DspLoadReadout); < 0 hides it. */
    void setDspLoad(float percent);

    /** Width the module row needs with the given optional modules shown.
        AestraContent uses it to decide which output visualizers still fit:
        the scope goes first, then the bar sheds keys, panels, the meter and
        finally the record aids. Transport, position and tempo never hide. */
    static float requiredWidth(bool record, bool panels, bool keys);

    /** @brief The song key module (V83-KEY3, FD-98): the key as heard, a semitone stepper, and a menu to name or move it. */
    void showKey(const Audio::ProjectHarmony& harmony);
    /** @brief The key the song seems to be in, shown as "F min?" while it has none; hasKey() false = no guess. */
    void showKeyGuess(const Audio::ProjectHarmony& guess);
    const Audio::ProjectHarmony& shownKey() const { return m_harmony; }
    /** @brief The user changed the key: the new harmony and the history name. The owner runs it as ONE undoable command. */
    /** @brief The user chose the computer keyboard's root octave, or turned it on/off (right-click the key module). */
    void setOnTypingChange(std::function<void(bool enabled, int octave)> callback) { m_onTypingChange = std::move(callback); }
    void setOnKeyChange(std::function<void(const Audio::ProjectHarmony&, const std::string&)> callback) {
        m_onKeyChange = std::move(callback);
    }

    /** @brief Set the platform bridge for hover cursor styling (hand on buttons). */
    void setPlatformBridge(AestraUI::NUIPlatformBridge* bridge) { m_platformBridge = bridge; }
    /** @brief Release hover cursor + tooltip when the pointer leaves the bar. */
    void onMouseLeave() override;

private:
    // UI Components
    std::shared_ptr<AestraUI::NUIButton> m_playButton;
    std::shared_ptr<AestraUI::NUIButton> m_stopButton;
    std::shared_ptr<AestraUI::NUIButton> m_recordButton;
    std::shared_ptr<AestraUI::NUIButton> m_metronomeButton;
    
    // Transport Extras
    std::shared_ptr<AestraUI::NUIButton> m_countInButton;
    std::shared_ptr<AestraUI::NUIButton> m_loopRecordButton;
    std::shared_ptr<AestraUI::NUIButton> m_automationButton;
    


    // View Toggle Buttons
    std::shared_ptr<AestraUI::NUIButton> m_mixerButton;
    std::shared_ptr<AestraUI::NUIButton> m_sequencerButton;
    std::shared_ptr<AestraUI::NUIButton> m_pianoRollButton;

    std::shared_ptr<TransportInfoContainer> m_infoContainer;  // Modular info container
    std::shared_ptr<AestraUI::NUILabel> m_musicalTypingLabel;
    
    // Icons
    std::shared_ptr<AestraUI::NUIIcon> m_playIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_pauseIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_stopIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_recordIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_metronomeIcon; // Current pendulum pose (one of m_metronomePoses)
    // Pre-built pendulum poses. While the metronome is on and the transport plays,
    // updateMetronomePose() swings the arm so it reaches a side on every beat.
    std::vector<std::shared_ptr<AestraUI::NUIIcon>> m_metronomePoses;
    int m_metronomePose = -1;

    // Transport Extras Icons
    std::shared_ptr<AestraUI::NUIIcon> m_countInIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_loopRecordIcon;


    
    // View Icons
    std::shared_ptr<AestraUI::NUIIcon> m_mixerIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_sequencerIcon;
    std::shared_ptr<AestraUI::NUIIcon> m_pianoRollIcon;
    
    std::function<void()> m_onPlay;
    std::function<void(bool)> m_onRecord;
    std::function<void()> m_onPause;
    std::function<void(bool)> m_onStop;
    std::function<void(float)> m_onTempoChange;
    std::function<void(const Audio::ProjectHarmony&, const std::string&)> m_onKeyChange;
    std::function<void(bool, int)> m_onTypingChange;
    std::function<void(bool)> m_onMetronomeToggle;
    std::function<void(int)> m_onTimeSignatureChange;
    AestraUI::NUIPlatformBridge* m_platformBridge = nullptr;
    
    // Tool/Scale Callbacks
    std::function<void(AestraUI::GlobalTool)> m_onToolChanged;
    std::function<void(int, AestraUI::ScaleType)> m_onScaleChanged;
    
    // View Toggle Callbacks
    std::function<void(Audio::ViewType)> m_onToggleView;
    
    // Extra Transport Callbacks
    std::function<void(bool)> m_onCountInToggle;
    std::function<void(bool)> m_onLoopRecordToggle;
    
    // Internal state
    TransportState m_state;
    float m_tempo;
    double m_position;
    float m_rightReservedWidth = 0.0f;
    int m_dspLoadShown = -1; ///< whole percent drawn; -1: hidden
    std::chrono::steady_clock::time_point m_dspLoadShownAt{}; ///< when it last changed (the idle wobble settles)

    // View Toggles state
    WorkspaceFocusModel::PanelPresence m_mixerPresence{WorkspaceFocusModel::PanelPresence::Closed};
    WorkspaceFocusModel::PanelPresence m_sequencerPresence{WorkspaceFocusModel::PanelPresence::Closed};
    WorkspaceFocusModel::PanelPresence m_pianoRollPresence{WorkspaceFocusModel::PanelPresence::Closed};
    bool m_metronomeActive{false};
    
    // Transport Extras
    bool m_countInActive{false};
    bool m_loopRecordActive{false};
    bool m_automationArmed{false};

    int m_beatsPerBar{4};  // Time signature numerator (4 for 4/4)

    // Computer-keyboard note input, shown by the KEYS module.
    bool m_keysEnabled{true};
    int m_keysOctave{3};

    // Module geometry from the last layout, in bar-local coordinates, so
    // onRender paints labels and dividers exactly where layout put things.
    struct ModuleMark { const char* label; float x; float width; };
    std::vector<ModuleMark> m_moduleMarks;
    std::vector<float> m_dividers;

    // Song key module: what is shown, where its three hit areas are (bar-local), and the open menu.
    Audio::ProjectHarmony m_harmony;
    bool m_showKey{true};
    Audio::ProjectHarmony m_keyGuess;
    AestraUI::NUIRect m_keyMinusRect, m_keyNameRect, m_keyPlusRect, m_keyTypingRect;
    std::shared_ptr<AestraUI::NUIContextMenu> m_keyMenu;
    void openKeyMenu();
    void openTypingMenu();
    void changeKey(const Audio::ProjectHarmony& next, const char* name);
    
    void createIcons();
    void createButtons();
    /** @brief Pick the pendulum pose for the current beat; repaints only on change. */
    void updateMetronomePose();
    void updateButtonStates();
    // One writer for both clock faces: time seconds plus the musical
    // beats/meter pair, derived from the current position, tempo and meter.
    // Every path that changes a musical-position input (position, tempo,
    // meter, stop-reset) funnels through here so a paused clock never shows
    // one stale face.
    void syncClockDisplays();
    void layoutComponents();
    void renderButtonIcons(AestraUI::NUIRenderer& renderer);
};

} // namespace Aestra
