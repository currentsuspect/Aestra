// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
/**
 * @file TransportBar.cpp
 * @brief Transport bar implementation
 */

#include "TransportBar.h"

#include "../AestraCore/include/AestraLog.h"
#include "../AestraCore/include/AestraUnifiedProfiler.h"
#include "../AestraUI/Layout/NUILayoutAlgorithms.h"
#include "../AestraUI/Platform/NUIPlatformBridge.h"
#include "../Components/TransportModuleStyle.h"
#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Core/GuessInk.h"
#include "DspLoadReadout.h"
#include "TransportPillLook.h"
#include "Commands/SetProjectKeyCommand.h"
#include "Music/KeyPillText.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {

namespace {

namespace TM = TransportModule;

// Primary transport buttons: real controls with a plate, not bare glyphs.
constexpr float TRANSPORT_BUTTON_W = 34.0f;
constexpr float TRANSPORT_BUTTON_H = 30.0f;
constexpr float TRANSPORT_BUTTON_GAP = 6.0f;
constexpr float TRANSPORT_EDGE_PAD = 10.0f;
constexpr float TRANSPORT_PRIMARY_ICON = 18.0f;

// Record aids are lamp chips: a lamp that shows what's on, then the word. The
// vocabulary is deliberately terse. "Loop record" is never shortened to
// "Loop": that would collide with playback looping.
constexpr const char* TRANSPORT_LABEL_COUNT_IN = "Count-in";
// Wait for Input: hidden until recording can wait for the first MIDI note (owner decision).
constexpr const char* TRANSPORT_LABEL_LOOP_REC = "Loop record";
constexpr const char* TRANSPORT_LABEL_PUNCH = "Punch"; // keeps only what is played inside the loop region (FD-114)
constexpr float CHIP_H = TransportPill::kHeight; // one height for every pill
constexpr float CHIP_FONT = 11.0f;
constexpr float CHIP_PAD_X = 10.0f; // bed edge to lamp: the 3 px inset plus 7, as on both sides of the label
constexpr float CHIP_LAMP = 6.0f;
constexpr float CHIP_LAMP_GAP = 6.0f;
constexpr float CHIP_GAP = 4.0f;
constexpr float CHIP_ICON = 13.0f;
// The metronome chip carries its pendulum instead of a word: a metronome is
// universally legible, and the swinging arm is its own state readout.
constexpr float CHIP_METRONOME_W = CHIP_PAD_X * 2.0f + CHIP_LAMP + CHIP_LAMP_GAP + CHIP_ICON;

// Panel switches (mixer / Arsenal / piano roll): icon keys with tooltips.
constexpr float PANEL_BTN_W = 28.0f;
constexpr float PANEL_BTN_H = TransportPill::kHeight;
constexpr float PANEL_GAP = 4.0f;
constexpr float PANEL_ICON = 15.0f;


// Song key module (FD-98): [-] key name (+n) [+]
constexpr float KEY_MODULE_W = 214.0f; // song key + the typing keyboard's root, one module
constexpr float KEY_TYPING_W = 40.0f;
constexpr float KEY_STEP_W = 22.0f;
constexpr float KEY_VALUE_SIZE = 13.0f;

// layoutComponents runs without a renderer, so chip label widths are
// estimated rather than measured. Estimate high: the word is left-aligned
// after the lamp, so overshooting only adds trailing padding, while
// undershooting would clip the word, and a clipped label defeats the point.
inline float chipTextWidth(const char* text) {
    float w = 0.0f;
    for (const char* p = text; *p != '\0'; ++p) {
        w += (*p == ' ') ? CHIP_FONT * 0.30f : CHIP_FONT * 0.54f;
    }
    return w;
}

inline float chipWidth(const char* label) {
    return CHIP_PAD_X * 2.0f + CHIP_LAMP + CHIP_LAMP_GAP + chipTextWidth(label);
}

inline float transportModuleWidth() {
    return TRANSPORT_EDGE_PAD + TRANSPORT_BUTTON_W * 3.0f + TRANSPORT_BUTTON_GAP * 2.0f + TM::kPadX;
}

inline float recordModuleWidth() {
    return TM::kPadX * 2.0f + chipWidth(TRANSPORT_LABEL_COUNT_IN) + chipWidth(TRANSPORT_LABEL_LOOP_REC) +
           chipWidth(TRANSPORT_LABEL_PUNCH) + CHIP_METRONOME_W + CHIP_GAP * 3.0f;
}

inline float panelsModuleWidth() {
    return TM::kPadX * 2.0f + PANEL_BTN_W * 3.0f + PANEL_GAP * 2.0f;
}

// Progressive collapse. The row holds modules in a fixed order; when the
// window can't hold them all, optional modules hide whole: keys first, then
// the panel switches, then the record aids. (The output scope and meter are
// shed before and between these by AestraContent, using requiredWidth.)
// Collapse must preserve MEANING, not merely save width: a control appears
// with its word intact or not at all. Transport, position and tempo never hide.
struct TransportLayoutTier {
    bool showRecord = true;
    bool showPanels = true;
    bool showKey = true; ///< the key module (song key + typing keyboard root); goes after the panel switches
};

inline float tierWidth(const TransportLayoutTier& t) {
    return transportModuleWidth() + TransportInfoContainer::kPreferredWidth
         + (t.showRecord ? recordModuleWidth() : 0.0f)
         + (t.showPanels ? panelsModuleWidth() : 0.0f)
         + (t.showKey ? KEY_MODULE_W : 0.0f);
}

inline TransportLayoutTier transportTierFor(float availWidth) {
    const TransportLayoutTier ladder[] = {
        {true, true, true},
        {true, false, true},
        {true, false, false},
        {false, false, false},
    };
    for (const auto& tier : ladder) {
        if (availWidth >= tierWidth(tier)) return tier;
    }
    return ladder[3];
}

} // namespace

// =============================================================================
// SECTION: Construction & Setup
// =============================================================================


namespace {

// Metronome pendulum. The arm is knocked out of the solid body (SVG mask) so it
// reads over the trapezoid in one flat colour, and pivots at the base.
constexpr int kMetronomePoseCount = 9;
constexpr float kMetronomeSwingDegrees = 28.0f;
constexpr int kMetronomeRestPose = 6; // a gentle right lean when idle

float metronomePoseAngle(int pose) {
    const float step = (2.0f * kMetronomeSwingDegrees) / static_cast<float>(kMetronomePoseCount - 1);
    return -kMetronomeSwingDegrees + step * static_cast<float>(pose);
}

std::string metronomeSvgForAngle(float angleDegrees) {
    char rot[48];
    std::snprintf(rot, sizeof(rot), "rotate(%.1f 12 18.6)", angleDegrees);
    const std::string r(rot);
    return std::string(R"SVG(<svg viewBox="0 0 24 24" xmlns="http://www.w3.org/2000/svg">)SVG") +
           R"SVG(<defs><mask id="arm"><rect width="24" height="24" fill="#fff"/>)SVG" +
           R"SVG(<g transform=")SVG" + r + R"SVG(">)SVG" +
           R"SVG(<path d="M12 18.6 V3.4" stroke="#000" stroke-width="3" stroke-linecap="round"/>)SVG" +
           R"SVG(<rect x="9.7" y="6.9" width="4.6" height="4" rx="1" fill="#000"/></g></mask></defs>)SVG" +
           R"SVG(<g mask="url(#arm)"><path fill="currentColor" d="M9.1 4.2 H14.9 L19.4 19.4 H4.6 Z"/>)SVG" +
           R"SVG(<rect x="3.8" y="19.2" width="16.4" height="2.2" rx="1.1" fill="currentColor"/></g>)SVG" +
           R"SVG(<g transform=")SVG" + r + R"SVG(">)SVG" +
           R"SVG(<path d="M12 18.6 V3.4" stroke="currentColor" stroke-width="1.6" stroke-linecap="round"/>)SVG" +
           R"SVG(<rect x="10.4" y="7.6" width="3.2" height="2.6" rx="0.6" fill="currentColor"/></g></svg>)SVG";
}

/** Pose for a transport beat position. The click sounds on each beat, so the
 *  arm reaches a side exactly then, alternating sides, and crosses centre
 *  half-way between clicks. */
int metronomePoseForBeat(double beat) {
    constexpr double kPi = 3.14159265358979323846;
    const double swing = std::cos(kPi * beat); // +1 on even beats, -1 on odd beats
    const long pose = std::lround((swing + 1.0) * 0.5 * static_cast<double>(kMetronomePoseCount - 1));
    return static_cast<int>(std::clamp(pose, 0L, static_cast<long>(kMetronomePoseCount - 1)));
}

} // namespace

TransportBar::TransportBar()
    : AestraUI::NUIComponent()
    , m_state(TransportState::Stopped)
    , m_tempo(120.0f)
    , m_position(0.0)
{
    createIcons();

    // Create modular info container FIRST so it's behind the buttons (Z-order)
    // This fixed the issue where InfoContainer blocked clicks to Transport buttons
    m_infoContainer = std::make_shared<TransportInfoContainer>();
    addChild(m_infoContainer);
    
    createButtons();

    m_musicalTypingLabel = std::make_shared<AestraUI::NUILabel>("KEYS C3");
    m_musicalTypingLabel->setFontSize(11.0f);
    m_musicalTypingLabel->setAlignment(AestraUI::NUILabel::Alignment::Center);
    m_musicalTypingLabel->setTextColor(AestraUI::NUIThemeManager::getInstance().getColor("accentText"));
    m_musicalTypingLabel->setBackgroundVisible(true);
    m_musicalTypingLabel->setBackgroundColor(
        AestraUI::NUIThemeManager::getInstance().getColor("surfaceTertiary").withAlpha(0.72f));
    m_musicalTypingLabel->setBorderVisible(true);
    m_musicalTypingLabel->setBorderWidth(1.0f);
    m_musicalTypingLabel->setBorderColor(
        AestraUI::NUIThemeManager::getInstance().getColor("border").withAlpha(0.52f));
    m_musicalTypingLabel->setTooltip("Computer keys play notes: Caps Lock toggles, Shift+Up / Shift+Down shifts the octave");
    addChild(m_musicalTypingLabel);

    // Wire up BPM change callback from arrows
    if (m_infoContainer && m_infoContainer->getBPMDisplay()) {
        m_infoContainer->getBPMDisplay()->setOnBPMChange([this](float newBPM) {
            m_tempo = newBPM;
            // Arrow edits bypass setTempo: resync the musical face here too,
            // before anyone downstream reads the clock.
            syncClockDisplays();
            if (m_onTempoChange) {
                m_onTempoChange(m_tempo);
            }
        });
    }

    // Forward time-signature clicks to the app (this link was missing: the
    // display cycled 2/4..7/8 but nothing outside the transport ever heard).
    if (m_infoContainer && m_infoContainer->getTimeSignatureDisplay()) {
        m_infoContainer->getTimeSignatureDisplay()->setOnTimeSignatureChange([this](int beatsPerBar) {
            // A new meter re-divides the same position: refresh the paused
            // musical face before forwarding.
            syncClockDisplays();
            if (m_onTimeSignatureChange) {
                m_onTimeSignatureChange(beatsPerBar);
            }
        });
    }

    updateButtonStates();
}

void TransportBar::createIcons() {
    // Play icon (Rounded Triangle) - Electric Purple
    const char* playSvg = R"(
        <svg viewBox="0 0 24 24" fill="currentColor">
            <path d="M8 6.82v10.36c0 .79.87 1.27 1.54.84l8.14-5.18c.62-.39.62-1.29 0-1.69L9.54 5.98C8.87 5.55 8 6.03 8 6.82z"/>
        </svg>
    )";
    m_playIcon = std::make_shared<AestraUI::NUIIcon>(playSvg);
    m_playIcon->setIconSize(AestraUI::NUIIconSize::Medium);
    m_playIcon->setColorFromTheme("primary");  // Use primary theme color
    
    // Pause icon (Thicker Bars)
    const char* pauseSvg = R"(
        <svg viewBox="0 0 24 24" fill="currentColor">
            <path d="M8 19c1.1 0 2-.9 2-2V7c0-1.1-.9-2-2-2s-2 .9-2 2v10c0 1.1.9 2 2 2zm6-12v10c0 1.1.9 2 2 2s2-.9 2-2V7c0-1.1-.9-2-2-2s-2 .9-2 2z"/>
        </svg>
    )";
    m_pauseIcon = std::make_shared<AestraUI::NUIIcon>(pauseSvg);
    m_pauseIcon->setIconSize(AestraUI::NUIIconSize::Medium);
    m_pauseIcon->setColorFromTheme("primary");
    
    // Stop icon (Rounded Square)
    const char* stopSvg = R"(
        <svg viewBox="0 0 24 24" fill="currentColor">
            <path d="M8 6h8c1.1 0 2 .9 2 2v8c0 1.1-.9 2-2 2H8c-1.1 0-2-.9-2-2V8c0-1.1.9-2 2-2z"/>
        </svg>
    )";
    m_stopIcon = std::make_shared<AestraUI::NUIIcon>(stopSvg);
    m_stopIcon->setIconSize(AestraUI::NUIIconSize::Medium);
    m_stopIcon->setColorFromTheme("primary");
    
    // Record icon (Solid Circle) - Vibrant Red
    // Shrunk from r=9 (18px, ~4× the visual area of Play/Stop) to a 12px
    // footprint that matches the Stop square, so the transport controls read
    // as one intentionally-weighted set rather than a dominant red dot.
    const char* recordSvg = R"(
        <svg viewBox="0 0 24 24" fill="currentColor">
            <circle cx="12" cy="12" r="6"/>
        </svg>
    )";
    m_recordIcon = std::make_shared<AestraUI::NUIIcon>(recordSvg);
    m_recordIcon->setIconSize(AestraUI::NUIIconSize::Medium);
    m_recordIcon->setColorFromTheme("recording");  // capture colour; the glyph is repainted each frame

    // Mixer icon (Stylized Sliders)
    const char* mixerSvg = R"(
        <svg viewBox="0 0 24 24" fill="currentColor">
            <path d="M5 15h2v4H5v-4zm0-10h2v8H5V5zm6 12h2v2h-2v-2zm0-12h2v10h-2V5zm6 8h2v6h-2v-6zm0-8h2v6h-2V5z"/>
        </svg>
    )";
    m_mixerIcon = std::make_shared<AestraUI::NUIIcon>(mixerSvg);
    m_mixerIcon->setIconSize(AestraUI::NUIIconSize::Medium);
    m_mixerIcon->setColorFromTheme("textSecondary");

    // Arsenal step sequencer icon.
    //
    // The previous glyph was three "channel strips" — a pad plus a long lane bar
    // per row — which reads as a list or a set of sliders, not as steps (spec 2
    // §10). A step sequencer is steps: equal cells in a grid, some lit, some not.
    //
    // Drawn as ONE solid card with the unlit steps punched out of it
    // (fill-rule="evenodd"), per the icon house rules: loose cells read as
    // confetti at 16px, whereas a solid silhouette with holes keeps its outline.
    // The holes are a deliberately uneven 4x3 pattern so it reads as a rhythm
    // rather than as a checkerboard or an "apps" grid, and no two holes touch, so
    // none of them cancel back to fill.
    const char* sequencerSvg = R"(
        <svg viewBox="0 0 24 24" fill="currentColor">
            <rect x="2.4" y="6.0" width="3.6" height="5.1" rx="1.2"/>
            <rect x="7.6" y="6.0" width="3.6" height="5.1" rx="1.2"/>
            <rect x="12.8" y="6.0" width="3.6" height="5.1" rx="1.2"/>
            <rect x="18.0" y="6.0" width="3.6" height="5.1" rx="1.2"/>
            <rect x="2.4" y="12.9" width="3.6" height="5.1" rx="1.2"/>
            <rect x="7.6" y="12.9" width="3.6" height="5.1" rx="1.2"/>
            <rect x="12.8" y="12.9" width="3.6" height="5.1" rx="1.2"/>
            <rect x="18.0" y="12.9" width="3.6" height="5.1" rx="1.2"/>        </svg>
    )";
    m_sequencerIcon = std::make_shared<AestraUI::NUIIcon>(sequencerSvg);
    m_sequencerIcon->setIconSize(AestraUI::NUIIconSize::Medium);
    m_sequencerIcon->setColorFromTheme("textSecondary");

    // Piano Roll icon (MIDI Grid + Vertical Keys)
    // A literal piano keyboard. This control carries no label, so the glyph has
    // to be self-evident — the old version was an abstract pane with note
    // blocks, which at 16px read as a generic panel. Kept to three white keys
    // and two chunky black keys: a full octave turns into a barcode at this
    // size, and the black keys need to out-weigh the key dividers to register
    // as black keys rather than more lines.
    const char* pianoRollSvg = R"(
        <svg viewBox="0 0 24 24" xmlns="http://www.w3.org/2000/svg">
            <path fill="currentColor" fill-rule="evenodd" d="M3 6 H21 V18 H3 Z M7.7 6 H10.3 V13 H7.7 Z M13.7 6 H16.3 V13 H13.7 Z M8.55 13 H9.45 V18 H8.55 Z M14.55 13 H15.45 V18 H14.55 Z"/>
        </svg>
    )";
    m_pianoRollIcon = std::make_shared<AestraUI::NUIIcon>(pianoRollSvg);
    m_pianoRollIcon->setIconSize(AestraUI::NUIIconSize::Medium);
    m_pianoRollIcon->setColorFromTheme("textSecondary");

    // Metronome — one pendulum pose per NUIIcon (the icon cannot rotate), built
    // once. At rest the arm leans gently right; updateMetronomePose() swings it
    // while the metronome is on and the transport plays.
    m_metronomePoses.clear();
    for (int pose = 0; pose < kMetronomePoseCount; ++pose) {
        auto icon = std::make_shared<AestraUI::NUIIcon>(metronomeSvgForAngle(metronomePoseAngle(pose)));
        icon->setIconSize(AestraUI::NUIIconSize::Medium);
        icon->setColorFromTheme("textSecondary");
        m_metronomePoses.push_back(std::move(icon));
    }
    m_metronomePose = kMetronomeRestPose;
    m_metronomeIcon = m_metronomePoses[static_cast<size_t>(kMetronomeRestPose)];

    // Count-In icon (3-2-1 dots style)
    // Three swelling beats — a count-in building to the downbeat. Shapes only:
    // the SVG renderer ignores <text>, so the previous version's "3" never drew
    // and all that survived was a row of dots stuck at the top of the viewBox.
    const char* countInSvg = R"(
        <svg viewBox="0 0 24 24" fill="currentColor">
            <circle cx="5" cy="12" r="1.3"/>
            <circle cx="12" cy="12" r="1.9"/>
            <circle cx="19" cy="12" r="2.6"/>
        </svg>
    )";
    m_countInIcon = std::make_shared<AestraUI::NUIIcon>(countInSvg);
    m_countInIcon->setIconSize(AestraUI::NUIIconSize::Medium);
    m_countInIcon->setColorFromTheme("textSecondary");

    // Loop Record icon (Ouroboros / Cycle arrow with Dot)
    const char* loopRecordSvg = R"(
        <svg viewBox="0 0 24 24" fill="currentColor">
             <path d="M12 4V1L8 5l4 4V6c3.31 0 6 2.69 6 6 0 1.01-.25 1.97-.7 2.8l1.46 1.46C19.54 15.03 20 13.57 20 12c0-4.42-3.58-8-8-8zm0 14c-3.31 0-6-2.69-6-6 0-1.01.25-1.97.7-2.8L5.24 7.74C4.46 8.97 4 10.43 4 12c0 4.42 3.58 8 8 8v3l4-4-4-4v3z"/>
             <circle cx="12" cy="12" r="3"/>
        </svg>
    )";
    m_loopRecordIcon = std::make_shared<AestraUI::NUIIcon>(loopRecordSvg);
    m_loopRecordIcon->setIconSize(AestraUI::NUIIconSize::Medium);
    m_loopRecordIcon->setColorFromTheme("textSecondary");

}

void TransportBar::createButtons() {
    // Play/Pause/Stop/Record...
    // Play/Pause/Stop/Record...
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    auto createBtn = [&](std::shared_ptr<AestraUI::NUIButton>& btn, std::function<void()> cb) {
        btn = std::make_shared<AestraUI::NUIButton>();
        btn->setText("");
        btn->setStyle(AestraUI::NUIButton::Style::Icon);
        btn->setSize(TRANSPORT_BUTTON_W, TRANSPORT_BUTTON_H);
        
        btn->setBackgroundColor(AestraUI::NUIColor::transparent());
        // The bar paints every key's face itself (keyFace / pillFace below): the button's own hover and press fills
        // stay clear, or their violet shows round the face's corners as a halo (polish pass).
        btn->setHoverColor(AestraUI::NUIColor::transparent());
        btn->setPressedColor(AestraUI::NUIColor::transparent());
        btn->setBorderEnabled(false);
        btn->setGlowEnabled(false);
        
        btn->setOnClick(cb);
        addChild(btn);
    };

    createBtn(m_playButton, [this]() { togglePlayPause(); });
    m_playButton->setTooltip("Play (Space)");

    createBtn(m_stopButton, [this]() { stop(); });
    m_stopButton->setTooltip("Stop (Space)");

    createBtn(m_recordButton, [](){});
    m_recordButton->setTooltip("Record (R)");
    m_recordButton->setToggleable(true); // Enable toggle behavior so setOnToggle works
    m_recordButton->setEnabled(false);
    
    // Metronome toggle button
    createBtn(m_metronomeButton, [this]() {
        m_metronomeActive = !m_metronomeActive;
        updateMetronomePose();
        if (m_onMetronomeToggle) {
            m_onMetronomeToggle(m_metronomeActive);
        }
        setDirty(true);
    });
    m_metronomeButton->setTooltip("Metronome");

    // Transport Extras
    createBtn(m_countInButton, [this]() {
        m_countInActive = !m_countInActive;
        if (m_onCountInToggle) m_onCountInToggle(m_countInActive);
        setDirty(true);
    });
    m_countInButton->setTooltip("Count in");
    
    createBtn(m_loopRecordButton, [this]() {
        m_loopRecordActive = !m_loopRecordActive;
        if (m_onLoopRecordToggle) m_onLoopRecordToggle(m_loopRecordActive);
        setDirty(true);
    });
    m_loopRecordButton->setTooltip("Loop record");

    createBtn(m_punchButton, [this]() {
        m_punchActive = !m_punchActive;
        if (m_onPunchToggle) m_onPunchToggle(m_punchActive);
        setDirty(true);
    });
    m_punchButton->setTooltip("Punch: record only inside the loop region");

    // View Toggles
    auto createViewButton = [&](std::shared_ptr<AestraUI::NUIButton>& btn, std::function<void()> onClick) {
        createBtn(btn, onClick);
    };

    createViewButton(m_mixerButton, [this]() { if (m_onToggleView) m_onToggleView(Audio::ViewType::Mixer); });
    if(m_mixerButton) m_mixerButton->setTooltip("Mixer (F3)");

    createViewButton(m_sequencerButton, [this]() { if (m_onToggleView) m_onToggleView(Audio::ViewType::Sequencer); });
    if(m_sequencerButton) m_sequencerButton->setTooltip("Arsenal (F6)");
    
    // Wire Record button
    if (m_recordButton) {
        m_recordButton->setOnToggle([this](bool armed) {
            Aestra::Log::info("Transport: Record Button Toggled: " + std::string(armed ? "ON" : "OFF"));
            if (m_onRecord) m_onRecord(armed);
        });
    }

    createViewButton(m_pianoRollButton, [this]() { if (m_onToggleView) m_onToggleView(Audio::ViewType::PianoRoll); });
    if(m_pianoRollButton) m_pianoRollButton->setTooltip("Piano roll (F7)");

    // No Playlist button: it only toggled the same Timeline workspace the
    // title-bar Timeline tab already owns. Duplicate navigation is worse than
    // an ambiguous icon, so the control is gone rather than renamed. The
    // ViewType::Playlist route itself (F5, menus) is untouched.

    // Add Dropdowns LAST to ensure Z-ordering

}

// =============================================================================
// SECTION: Transport Controls
// =============================================================================

void TransportBar::play() {
    if (m_state != TransportState::Playing) {
        m_state = TransportState::Playing;
        updateButtonStates();
        
        // Update timer to show playing state (green color)
        if (m_infoContainer) {
            m_infoContainer->getTimerDisplay()->setPlaying(true);
        }
        
        if (m_onPlay) {
            m_onPlay();
        }
    }
}

void TransportBar::pause() {
    if (m_state == TransportState::Playing) {
        m_state = TransportState::Paused;
        updateButtonStates();
        
        // Update timer to show stopped state (white color)
        if (m_infoContainer) {
            m_infoContainer->getTimerDisplay()->setPlaying(false);
        }
        
        if (m_onPause) {
            m_onPause();
        }
    }
}

bool TransportBar::toggleRecord() {
    if (!m_recordButton || !m_recordButton->isEnabled())
        return false;
    const bool armed = !m_recordButton->isToggled();
    m_recordButton->setToggled(armed);
    if (m_onRecord)
        m_onRecord(armed);
    return true;
}

bool TransportBar::handleShortcutKey(const AestraUI::NUIKeyEvent& event) {
    const auto kHeld = AestraUI::NUIModifiers::Ctrl | AestraUI::NUIModifiers::Alt | AestraUI::NUIModifiers::Shift |
                           AestraUI::NUIModifiers::Super;
    if (!event.pressed || event.repeat || (event.modifiers & kHeld) || event.keyCode != AestraUI::NUIKeyCode::R)
        return false;
    return toggleRecord();
}

void TransportBar::stop() {
    // Always call the callback - even when already stopped
    // This enables "hard stop" (double-stop) to kill ring-outs
    bool wasAlreadyStopped = (m_state == TransportState::Stopped);
    
    if (!wasAlreadyStopped) {
        m_state = TransportState::Stopped;
        // No local position reset: a single stop returns to the cue, which
        // only the model knows. The per-frame setPosition() sync from
        // TrackManager updates both clock faces; zeroing here flashed 0.
        updateButtonStates();

        if (m_infoContainer) {
            // Update timer to show stopped state (white color)
            m_infoContainer->getTimerDisplay()->setPlaying(false);
        }
        
        // Ensure Record button is untoggled visually when stopping
        if (m_recordButton) {
            m_recordButton->setToggled(false);
        }
    }
    
    // Always call callback (hard-stop when already stopped)
    if (m_onStop) {
        m_onStop(wasAlreadyStopped);
    }
}

void TransportBar::togglePlayPause() {
    if (m_state == TransportState::Playing) {
        pause();
    } else {
        play();
    }
}

void TransportBar::setTempo(float bpm) {
    showTempo(bpm);
    if (m_onTempoChange) {
        m_onTempoChange(m_tempo);
    }
}

void TransportBar::showTempo(float bpm) {
    m_tempo = std::max(20.0f, std::min(999.0f, bpm));
    updateMetronomePose();
    if (m_infoContainer) {
        m_infoContainer->getBPMDisplay()->setBPM(m_tempo);
    }
    // Beats derive from the tempo: refresh the musical face while paused.
    syncClockDisplays();
}

void TransportBar::setPosition(double seconds) {
    m_position = std::max(0.0, seconds);
    syncClockDisplays();
    updateMetronomePose();
}

void TransportBar::syncClockDisplays() {
    if (!m_infoContainer || !m_infoContainer->getTimerDisplay()) {
        return;
    }
    m_infoContainer->getTimerDisplay()->setTime(m_position);
    // Musical clock mode needs beats + meter alongside seconds; the
    // position itself is untouched, only its representation changes.
    const int beatsPerBar = m_infoContainer->getTimeSignatureDisplay()
                                ? m_infoContainer->getTimeSignatureDisplay()->getBeatsPerBar()
                                : 4;
    const double beats = m_position * std::max(0.0f, m_tempo) / 60.0;
    m_infoContainer->getTimerDisplay()->setMusicalPosition(beats, beatsPerBar);
}

void TransportBar::updateMetronomePose() {
    if (m_metronomePoses.empty()) {
        return;
    }
    int pose = kMetronomeRestPose;
    if (m_metronomeActive && m_state == TransportState::Playing && m_tempo > 0.0f) {
        const double beat = m_position * static_cast<double>(m_tempo) / 60.0;
        pose = metronomePoseForBeat(beat);
    }
    if (pose != m_metronomePose) {
        m_metronomePose = pose;
        m_metronomeIcon = m_metronomePoses[static_cast<size_t>(pose)];
        setDirty(true);
    }
}

void TransportBar::setViewPresence(Audio::ViewType view, WorkspaceFocusModel::PanelPresence presence) {
    WorkspaceFocusModel::PanelPresence* slot = nullptr;
    switch (view) {
        case Audio::ViewType::Mixer: slot = &m_mixerPresence; break;
        case Audio::ViewType::Sequencer: slot = &m_sequencerPresence; break;
        case Audio::ViewType::PianoRoll: slot = &m_pianoRollPresence; break;
        // Timeline has no toolbar control to light up — the title-bar tab owns it.
        case Audio::ViewType::Playlist: break;
        // Versions has no toolbar control either; Count is a sentinel.
        case Audio::ViewType::Takes:
        case Audio::ViewType::Count: break;
    }
    if (!slot || *slot == presence) return; // polled every frame: an unchanged key must not keep the app awake
    *slot = presence;
    setDirty(true);
}

void TransportBar::syncTransportState(bool playing, bool paused, bool recordArmed) {
    TransportState newState = TransportState::Stopped;
    if (playing) {
        newState = TransportState::Playing;
    } else if (paused) {
        newState = TransportState::Paused;
    }

    if (m_state != newState) {
        m_state = newState;
        updateButtonStates();
    }

    updateMetronomePose();

    if (m_infoContainer) {
        m_infoContainer->getTimerDisplay()->setPlaying(newState == TransportState::Playing);
    }

    if (m_recordButton && m_recordButton->isToggled() != recordArmed) {
        m_recordButton->setToggled(recordArmed);
    }
}

void TransportBar::setMusicalTypingStatus(bool enabled, int octave) {
    if (!m_musicalTypingLabel) {
        return;
    }
    m_musicalTypingLabel->setText(enabled ? "KEYS C" + std::to_string(octave) : "KEYS OFF");
    // The KEYS module paints the state itself; the legacy pill stays hidden.
    m_musicalTypingLabel->setVisible(false);
    m_keysEnabled = enabled;
    m_keysOctave = octave;
    setDirty(true);
}

void TransportBar::onThemeChanged(const AestraUI::NUIThemeProperties& themeProps) {
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    // The buttons' own hover and press fills stay transparent (createButtons): the faces are painted from the theme each frame,
    // so they follow a switch already, and a fill set here would show round their corners as a halo.
    if (m_musicalTypingLabel) m_musicalTypingLabel->setTextColor(theme.getColor("accentText"));
    AestraUI::NUIComponent::onThemeChanged(themeProps);
}

void TransportBar::updateButtonStates() {
    // Clear textual fallbacks (we render SVG icons instead)
    if (m_playButton) {
        m_playButton->setText("");
        m_playButton->setEnabled(true);
    }

    if (m_stopButton) {
        m_stopButton->setText("");
        // [FIX] Always enabled - allows hard-stop (double-stop) to kill ring-outs
        m_stopButton->setEnabled(true);
    }

    if (m_recordButton) {
        m_recordButton->setText("");
        // Enable record button now that backend is implemented
        m_recordButton->setEnabled(true);
    }
}

// =============================================================================
// SECTION: Rendering
// =============================================================================

void TransportBar::renderButtonIcons(AestraUI::NUIRenderer& renderer) {
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const AestraUI::NUIColor control = theme.getColor("surfaceTertiary");
    const AestraUI::NUIColor raised = theme.getColor("surfaceRaised");
    const AestraUI::NUIColor ink = theme.getColor("textPrimary");
    const AestraUI::NUIColor inkQuiet = theme.getColor("textSecondary");
    const AestraUI::NUIColor recordRed = theme.getColor("recording");
    const AestraUI::NUIColor lampOn = theme.getColor("warning");
    const AestraUI::NUIColor lampOff = theme.getColor("textDisabled");

    const auto drawIcon = [&](const std::shared_ptr<AestraUI::NUIIcon>& icon, const AestraUI::NUIRect& area,
                              float size, const AestraUI::NUIColor& color, float opticalDy = 0.0f) {
        if (!icon) return;
        icon->setBounds(AestraUI::NUIRect(std::round(area.x + (area.width - size) * 0.5f),
                                          std::round(area.y + (area.height - size) * 0.5f + opticalDy), size, size));
        icon->setColor(color);
        icon->onRender(renderer);
    };

    // Design Spec, Keys and transport (locked 12 Nov 2026). Keys are flat tiles at rest and lighten one step on
    // hover. Engaging one pushes it into the surface: play while playing, record while armed, a key held down, an
    // open panel, a lit record aid. Nothing pops out and nothing carries an outline. The record glyph is red in
    // every state, so record never reads as play.
    const AestraUI::NUIColor accentInk = theme.getColor("accentText");
    const auto keyFace = [&](const AestraUI::NUIRect& rect, float radius, bool engaged, bool hovered, bool deep) {
        if (engaged) {
            AestraUI::Depth::bed(renderer, rect, radius, deep ? AestraUI::Depth::Cut::Deep : AestraUI::Depth::Cut::Shallow);
        } else {
            renderer.fillRoundedRect(rect, radius, hovered ? raised : control);
        }
    };

    const auto primaryKey = [&](const std::shared_ptr<AestraUI::NUIButton>& btn,
                                const std::shared_ptr<AestraUI::NUIIcon>& icon, bool active, bool isRecord) {
        if (!btn || !btn->isVisible()) return;
        const AestraUI::NUIRect rect = btn->getBounds();
        const bool hovered = btn->isHovered() && btn->isEnabled();
        const bool engaged = active || btn->isPressed();
        keyFace(rect, 9.0f, engaged, hovered, true);
        // Red in every state, but dimmed until armed: sinking alone did not say whether Play would record.
        AestraUI::NUIColor glyph = isRecord ? (active ? recordRed : recordRed.withAlpha(hovered ? 0.8f : 0.55f)) : (active ? accentInk : (hovered ? ink : inkQuiet));
        if (!btn->isEnabled()) glyph = glyph.withAlpha(0.3f);
        // A held key's glyph dips with it.
        const float pose = isRecord && active ? 1.3f : engaged && !active ? 0.92f : 1.0f;
        drawIcon(icon, rect, TRANSPORT_PRIMARY_ICON * pose, glyph);
    };

    const bool isPlaying = (m_state == TransportState::Playing);
    primaryKey(m_playButton, isPlaying ? m_pauseIcon : m_playIcon, isPlaying, false);
    primaryKey(m_stopButton, m_stopIcon, false, false);
    if (m_recordButton) {
        primaryKey(m_recordButton, m_recordIcon, m_recordButton->isToggled(), true);
    }

    // One look for every pill (TransportPillLook.h): the sunk bed of the title bar's view switcher, and a raised thumb
    // inset 3 px when engaged. `lit` makes the thumb the selection colour (an open panel); otherwise it is the raised
    // surface (a record aid that is on). Hover is a quiet fill of the thumb's footprint.
    const AestraUI::NUIColor selectedFill = theme.getColor("selected");
    const auto pillFace = [&](const AestraUI::NUIRect& pill, const AestraUI::NUIRect& cell, bool engaged, bool hovered, bool lit) {
        namespace TP = Aestra::TransportPill;
        if (engaged) {
            AestraUI::Depth::ObjectLook look;
            look.base = lit ? selectedFill : raised;
            look.lightTop = 0.12f;
            look.shadeBottom = 0.14f;
            const AestraUI::NUIRect t = TP::thumb(cell);
            AestraUI::Depth::object(renderer, t, TP::radius(t), look);
        } else if (hovered) {
            const AestraUI::NUIRect t = TP::thumb(cell);
            renderer.fillRoundedRect(t, TP::radius(t), control);
        }
        (void)pill;
    };

    // Record aids: pills with a lamp. The lamp is the state; the word is the meaning. A lit aid is the raised thumb.
    const auto lampChip = [&](const std::shared_ptr<AestraUI::NUIButton>& btn, bool on, const char* label,
                              const std::shared_ptr<AestraUI::NUIIcon>& icon) {
        if (!btn || !btn->isVisible()) return;
        const AestraUI::NUIRect rect = btn->getBounds();
        const bool hovered = btn->isHovered() && btn->isEnabled();
        AestraUI::Depth::bed(renderer, rect, Aestra::TransportPill::radius(rect), AestraUI::Depth::Cut::Shallow);
        pillFace(rect, rect, on || btn->isPressed(), hovered, false);

        const float wordW = label ? renderer.measureText(label, CHIP_FONT).width : CHIP_ICON;
        const float startX = Aestra::TransportPill::groupStartX(rect, CHIP_LAMP + CHIP_LAMP_GAP + wordW); // equal space either side
        const AestraUI::NUIPoint lampCenter(startX + CHIP_LAMP * 0.5f, rect.y + rect.height * 0.5f);
        if (on) renderer.fillCircle(lampCenter, CHIP_LAMP, lampOn.withAlpha(0.22f));
        renderer.fillCircle(lampCenter, CHIP_LAMP * 0.5f, on ? lampOn : lampOff);

        const float contentX = startX + CHIP_LAMP + CHIP_LAMP_GAP;
        const AestraUI::NUIColor text = (on || hovered) ? ink : inkQuiet;
        if (label) {
            // Caps: centred by cap height, level with the lamp (SPEC 3 §3.2).
            renderer.drawText(label,
                              {contentX, std::round(renderer.calculateOpticalTextY(rect, CHIP_FONT))}, CHIP_FONT, text);
        } else {
            drawIcon(icon, AestraUI::NUIRect(contentX, rect.y, CHIP_ICON, rect.height), CHIP_ICON, text, Aestra::TransportPill::kGlyphOpticalDy);
        }
    };
    lampChip(m_countInButton, m_countInActive, TRANSPORT_LABEL_COUNT_IN, nullptr);
    lampChip(m_loopRecordButton, m_loopRecordActive, TRANSPORT_LABEL_LOOP_REC, nullptr);
    lampChip(m_punchButton, m_punchActive, TRANSPORT_LABEL_PUNCH, nullptr);
    lampChip(m_metronomeButton, m_metronomeActive, nullptr, m_metronomeIcon);

    // Panel switches: the three share one sunk bed, like the view switcher. A panel in front is a thumb in the
    // selection colour with the selected-text glyph; a panel that is open but under another one is a ring in the
    // selection colour around the same thumb, so the key says "open, press to bring it forward" (owner ruling
    // 2026-12-01: outline vs filled). Both read tokens, so a theme swap changes them. The glyph is centred in its cell.
    if (m_mixerButton && m_mixerButton->isVisible() && m_pianoRollButton) {
        const AestraUI::NUIRect bed = Aestra::TransportPill::groupBed(m_mixerButton->getBounds(), m_pianoRollButton->getBounds());
        AestraUI::Depth::bed(renderer, bed, Aestra::TransportPill::radius(bed), AestraUI::Depth::Cut::Shallow);
    }
    const AestraUI::NUIColor selectedInk = theme.getColor("selectedText");
    constexpr float kCoveredRing = 1.5f;
    const auto panelKey = [&](const std::shared_ptr<AestraUI::NUIButton>& btn,
                              const std::shared_ptr<AestraUI::NUIIcon>& icon, WorkspaceFocusModel::PanelPresence presence) {
        if (!btn || !btn->isVisible()) return;
        const AestraUI::NUIRect rect = btn->getBounds();
        const bool hovered = btn->isHovered() && btn->isEnabled();
        const bool front = presence == WorkspaceFocusModel::PanelPresence::Front;
        const bool covered = presence == WorkspaceFocusModel::PanelPresence::Covered;
        pillFace(rect, rect, front || btn->isPressed(), hovered, true);
        if (covered && !btn->isPressed()) {
            const AestraUI::NUIRect t = Aestra::TransportPill::thumb(rect);
            renderer.strokeRoundedRect(t, Aestra::TransportPill::radius(t), kCoveredRing, selectedFill);
        }
        drawIcon(icon, rect, PANEL_ICON, front ? selectedInk : ((covered || hovered) ? ink : inkQuiet),
                 Aestra::TransportPill::kGlyphOpticalDy);
    };
    panelKey(m_mixerButton, m_mixerIcon, m_mixerPresence);
    panelKey(m_sequencerButton, m_sequencerIcon, m_sequencerPresence);
    panelKey(m_pianoRollButton, m_pianoRollIcon, m_pianoRollPresence);
}

// =============================================================================
// SECTION: Layout
// =============================================================================

// ... (Previous code)

float TransportBar::requiredWidth(bool record, bool panels, bool keys) {
    return tierWidth(TransportLayoutTier{record, panels, true});
}

void TransportBar::setRightReservedWidth(float width) {
    if (m_rightReservedWidth == width) {
        return;
    }
    m_rightReservedWidth = width;
    layoutComponents();
}

void TransportBar::layoutComponents() {
    using namespace AestraUI::Layout;
    const AestraUI::NUIRect bounds = getBounds();
    m_moduleMarks.clear();
    m_dividers.clear();

    // The output visualizers overlay the right of this row; the modules only
    // own the width left of them.
    const float availWidth = std::max(0.0f, bounds.width - m_rightReservedWidth);
    const TransportLayoutTier tier = transportTierFor(availWidth);

    // V8-X2b: the modules are one leading row across the bar, and each module's
    // controls a row inside it. All of it in this bar's Local space; our bounds
    // are window-absolute, so localToWindow() against our origin is the one
    // conversion. AESTRA_LAYOUT_TRACE=transport explains any of it.
    const NUIWindowPoint origin(bounds.x, bounds.y);
    const auto toWindow = [&](const NUILocalRect& r) { return localToWindow(r, origin).raw(); };
    auto* trace = layoutRecorderFor("transport");
    if (trace) {
        trace->beginPass(origin);
        trace->scope("modules");
    }
    std::vector<float> moduleWidths{transportModuleWidth(), TransportInfoContainer::kPreferredWidth};
    if (tier.showKey) moduleWidths.push_back(KEY_MODULE_W);
    if (tier.showRecord) moduleWidths.push_back(recordModuleWidth());
    if (tier.showPanels) moduleWidths.push_back(panelsModuleWidth());
    const auto modules =
        arrangeLeadingRow(NUILocalRect(0.0f, 0.0f, bounds.width, bounds.height), moduleWidths, bounds.height, 0.0f,
                          0.0f, trace);
    // A hairline between modules only: after the last one comes open space and then the output region's own
    // hairline, and a second line there fenced the space off as an empty module.
    for (std::size_t m = 0; m + 1 < modules.size(); ++m) {
        m_dividers.push_back(modules[m].right());
    }
    std::size_t next = 2; // modules[0] transport, [1] position | tempo, then the optional ones in order

    // A row of controls inside `module`, at a y already snapped to whole pixels.
    const auto rowIn = [&](const NUILocalRect& module, const char* scope, float y, float height,
                           const std::vector<float>& widths, float gap, float pad) {
        if (trace) trace->scope(scope, std::string("modules[") + std::to_string(&module - modules.data()) + "]");
        return arrangeLeadingRow(NUILocalRect(module.x, y, module.width, height), widths, height, gap, pad, trace);
    };

    // ── Transport: play · stop · record, centred on the row ──
    const float buttonY = std::round((bounds.height - TRANSPORT_BUTTON_H) * 0.5f);
    const auto transport = rowIn(modules[0], "transport", buttonY, TRANSPORT_BUTTON_H,
                                 {TRANSPORT_BUTTON_W, TRANSPORT_BUTTON_W, TRANSPORT_BUTTON_W}, TRANSPORT_BUTTON_GAP,
                                 TRANSPORT_EDGE_PAD);
    std::size_t i = 0;
    for (const auto* button : {&m_playButton, &m_stopButton, &m_recordButton}) {
        if (*button) {
            (*button)->setBounds(toWindow(transport[i]));
        }
        ++i;
    }

    // ── Position | Tempo ──
    if (m_infoContainer) {
        m_infoContainer->setBounds(toWindow(modules[1]));
    }

    // ── Song key ──
    m_showKey = tier.showKey;
    if (tier.showKey) {
        const auto& module = modules[next++];
        m_moduleMarks.push_back({"KEY", module.x, module.width});
        const float x = module.x + TM::kPadX;
        const float w = module.width - TM::kPadX * 2.0f;
        const float y = TM::kContentTop + std::round((TM::kContentHeight - 24.0f) * 0.5f);
        m_keyMinusRect = AestraUI::NUIRect(x, y, KEY_STEP_W, 24.0f);
        m_keyNameRect = AestraUI::NUIRect(x + KEY_STEP_W, y, w - KEY_STEP_W * 2.0f - KEY_TYPING_W, 24.0f);
        m_keyPlusRect = AestraUI::NUIRect(m_keyNameRect.right(), y, KEY_STEP_W, 24.0f);
        m_keyTypingRect = AestraUI::NUIRect(m_keyPlusRect.right(), y, KEY_TYPING_W, 24.0f);
    }

    // ── Record aids ── (a missing chip takes no slot, as before)
    const std::pair<std::shared_ptr<AestraUI::NUIButton>, float> chipSpecs[] = {
        {m_countInButton, chipWidth(TRANSPORT_LABEL_COUNT_IN)},
        {m_loopRecordButton, chipWidth(TRANSPORT_LABEL_LOOP_REC)},
        {m_punchButton, chipWidth(TRANSPORT_LABEL_PUNCH)},
        {m_metronomeButton, CHIP_METRONOME_W}};
    std::vector<std::shared_ptr<AestraUI::NUIButton>> chips;
    std::vector<float> chipWidths;
    for (const auto& spec : chipSpecs) {
        if (!spec.first) continue;
        spec.first->setVisible(tier.showRecord);
        chips.push_back(spec.first);
        chipWidths.push_back(spec.second);
    }
    if (tier.showRecord) {
        const auto& module = modules[next++];
        const float chipY = TM::kContentTop + std::round((TM::kContentHeight - CHIP_H) * 0.5f);
        const auto row = rowIn(module, "record", chipY, CHIP_H, chipWidths, CHIP_GAP, TM::kPadX);
        for (std::size_t c = 0; c < row.size(); ++c) {
            chips[c]->setBounds(toWindow(row[c]));
        }
        m_moduleMarks.push_back({"RECORD", module.x, module.width});
    }

    // ── Panels ──
    std::vector<std::shared_ptr<AestraUI::NUIButton>> panelButtons;
    for (const auto* button : {&m_mixerButton, &m_sequencerButton, &m_pianoRollButton}) {
        if (!*button) continue;
        (*button)->setVisible(tier.showPanels);
        panelButtons.push_back(*button);
    }
    if (tier.showPanels) {
        const auto& module = modules[next++];
        const float panelY = TM::kContentTop + std::round((TM::kContentHeight - PANEL_BTN_H) * 0.5f);
        const auto row = rowIn(module, "panels", panelY, PANEL_BTN_H,
                               std::vector<float>(panelButtons.size(), PANEL_BTN_W), PANEL_GAP, TM::kPadX);
        for (std::size_t b = 0; b < row.size(); ++b) {
            panelButtons[b]->setBounds(toWindow(row[b]));
        }
        m_moduleMarks.push_back({"PANELS", module.x, module.width});
    }

    finishLayoutPass(trace);

    if (m_musicalTypingLabel) {
        m_musicalTypingLabel->setVisible(false);
    }
}

void TransportBar::onRender(AestraUI::NUIRenderer& renderer) {
    AESTRA_ZONE("Transport_Render");
    const AestraUI::NUIRect bounds = getBounds();
    auto& theme = AestraUI::NUIThemeManager::getInstance();

    renderer.fillRect(bounds, theme.getColor("timelineBed"));
    renderer.drawLine({bounds.x, bounds.bottom() - 1.0f}, {bounds.right(), bounds.bottom() - 1.0f}, 1.0f,
                      theme.getColor("border"));

    // One row of labelled modules, set apart by hairlines.
    for (const float dx : m_dividers) {
        TM::drawDivider(renderer, bounds.x + dx, bounds.y, bounds.height);
    }
    for (const auto& mark : m_moduleMarks) {
        TM::drawLabel(renderer, mark.label, bounds.x + mark.x + TM::kPadX, bounds.y);
    }

    if (m_showKey) {
        const auto abs = [&](const AestraUI::NUIRect& r) { return AestraUI::NUIRect(bounds.x + r.x, bounds.y + r.y, r.width, r.height); };
        const bool keyed = m_harmony.hasKey();
        const std::string name = Audio::keyPillText(m_harmony, m_keyGuess);
        const std::string moved = Audio::transposeText(m_harmony);
        const AestraUI::NUIRect nameRect = abs(m_keyNameRect);
        const AestraUI::NUIColor ink = keyed || !m_keyGuess.hasKey() ? theme.getColor(keyed ? "textPrimary" : "textMuted")
                                                                       : AestraUI::guessInk(theme.getCurrentTheme()); // "F min?"
        const float nameW = renderer.measureText(name, KEY_VALUE_SIZE).width;
        // The key and the typing root stand on the row's shared value baseline (like position and tempo), and the
        // key is centred between its − and + so the two steps sit evenly around it; left-aligned, "No key" hugged
        // the − and left a wide gap before the +.
        const float valueTop = TM::readingTop(renderer, TM::contentRect(nameRect.x, nameRect.width, bounds.y), KEY_VALUE_SIZE);
        const float movedW = moved.empty() ? 0.0f : 6.0f + renderer.measureText(moved, KEY_VALUE_SIZE).width;
        const float nameX = std::round(nameRect.x + std::max(0.0f, (nameRect.width - nameW - movedW) * 0.5f));
        renderer.drawText(name, {nameX, valueTop}, KEY_VALUE_SIZE, ink);
        if (!moved.empty())
            renderer.drawText(moved, {nameX + nameW + 6.0f, valueTop}, KEY_VALUE_SIZE, theme.getColor("accentText"));
        // The typing keyboard's root (right-click this module to change it): C3, or Off.
        const AestraUI::NUIRect typing = abs(m_keyTypingRect);
        const std::string root = m_keysEnabled ? "C" + std::to_string(m_keysOctave) : "Off";
        renderer.drawText(root, {typing.x + 8.0f, valueTop}, KEY_VALUE_SIZE,
                          theme.getColor(m_keysEnabled ? "textPrimary" : "textMuted")); // a reading, not a selection: never violet
        const AestraUI::NUIColor stepInk = theme.getColor("textSecondary");
        // A true minus (U+2212), the same width as "+", as the Arsenal steppers draw it; a hyphen sat narrow and low.
        const std::pair<AestraUI::NUIRect, const char*> steps[] = {{m_keyMinusRect, "\xE2\x88\x92"}, {m_keyPlusRect, "+"}};
        for (const auto& [rect, glyph] : steps) {
            const AestraUI::NUIRect r = abs(rect);
            const float gw = renderer.measureText(glyph, KEY_VALUE_SIZE + 2.0f).width;
            renderer.drawText(glyph, {r.x + (r.width - gw) * 0.5f, renderer.calculateTextY(r, KEY_VALUE_SIZE + 2.0f)},
                              KEY_VALUE_SIZE + 2.0f, stepInk);
        }
    }

    // The output scope and meter are siblings drawn over the reserved region;
    // the bar names that region like any other module.
    if (m_rightReservedWidth > 0.0f) {
        const float outX = bounds.right() - m_rightReservedWidth;
        TM::drawDivider(renderer, outX, bounds.y, bounds.height);
        // How much of each callback's time the engine used: a producer's early warning before dropouts.
        const std::string text = m_dspLoadShown >= 0 ? "DSP " + std::to_string(m_dspLoadShown) + "%" : std::string();
        const float readoutW = text.empty() ? 0.0f : renderer.measureText(text, TM::kLabelFontSize).width;
        // The name and the number share the label row; in a narrow region the name gives way instead of running into it.
        const auto name = DspLoadReadout::regionName(m_rightReservedWidth - 2.0f * TM::kPadX,
                                                     renderer.measureText("OUTPUT", TM::kLabelFontSize).width,
                                                     renderer.measureText("OUT", TM::kLabelFontSize).width, readoutW);
        if (name != DspLoadReadout::RegionName::None)
            TM::drawLabel(renderer, name == DspLoadReadout::RegionName::Full ? "OUTPUT" : "OUT", outX + TM::kPadX, bounds.y);
        if (!text.empty()) {
            const auto level = DspLoadReadout::levelFor(static_cast<float>(m_dspLoadShown));
            const auto color = level == DspLoadReadout::Level::Overload ? theme.getColor("error")
                               : level == DspLoadReadout::Level::Busy   ? theme.getColor("warning")
                                                                        : theme.getColor("textMuted");
            const float w = readoutW;
            const AestraUI::NUIRect labelRect(bounds.right() - TM::kPadX - w, bounds.y + TM::kLabelTop, w,
                                              TM::kLabelHeight);
            renderer.drawText(text, {labelRect.x, renderer.calculateTextY(labelRect, TM::kLabelFontSize)},
                              TM::kLabelFontSize, color);
        }
    }

    renderChildren(renderer);
    renderButtonIcons(renderer);
}

void TransportBar::setDspLoad(float percent) {
    const int shown = percent < 0.0f ? -1 : static_cast<int>(percent + 0.5f);
    if (shown == m_dspLoadShown)
        return; // repaint only when the number changes
    // At idle the figure wobbles a point or two several times a second, and each change repainted the whole window
    // (the profiler's DirtyWho at rest was this, 2-4 frames a second). A wobble under 3 points waits a second; a
    // real jump, an overload, or showing / hiding the readout updates at once.
    const auto now = std::chrono::steady_clock::now();
    const bool wobble = shown >= 0 && m_dspLoadShown >= 0 && std::abs(shown - m_dspLoadShown) < 3 &&
                        DspLoadReadout::levelFor(static_cast<float>(shown)) ==
                            DspLoadReadout::levelFor(static_cast<float>(m_dspLoadShown));
    if (wobble && now - m_dspLoadShownAt < std::chrono::seconds(1)) return;
    m_dspLoadShownAt = now;
    m_dspLoadShown = shown;
    repaint();
}

void TransportBar::onResize(int width, int height) {
    // Don't reset bounds here - parent has already set the correct position
    // Just update the size while preserving x,y position
    AestraUI::NUIRect currentBounds = getBounds();
    setBounds(AestraUI::NUIRect(currentBounds.x, currentBounds.y, width, height));
    layoutComponents();
    AestraUI::NUIComponent::onResize(width, height);
}

void TransportBar::showKey(const Audio::ProjectHarmony& harmony) {
    if (m_harmony == harmony) return;
    m_harmony = harmony;
    repaint();
}

void TransportBar::showKeyGuess(const Audio::ProjectHarmony& guess) {
    if (m_keyGuess == guess) return;
    m_keyGuess = guess;
    if (!m_harmony.hasKey()) repaint();
}

void TransportBar::changeKey(const Audio::ProjectHarmony& next, const char* name) {
    if (next == m_harmony) return;
    m_harmony = next; // the owner's command re-confirms it on the next update; undo moves it back
    if (m_onKeyChange) m_onKeyChange(next, name);
    repaint();
}

void TransportBar::openTypingMenu() {
    using Menu = AestraUI::NUIContextMenu;
    if (m_keyMenu)
        if (auto* parent = m_keyMenu->getParent()) parent->removeChild(m_keyMenu);
    m_keyMenu = std::make_shared<Menu>();
    AestraUI::NUIComponent::hideRemoteTooltip(this); // the hover tip would sit over the first item
    const bool on = m_keysEnabled;
    m_keyMenu->addItem(on ? "Computer keyboard: turn off" : "Computer keyboard: turn on", [this, on]() {
        if (m_onTypingChange) m_onTypingChange(!on, m_keysOctave);
    });
    m_keyMenu->addSeparator();
    for (int octave = 6; octave >= 0; --octave) {
        auto item = std::make_shared<AestraUI::NUIContextMenuItem>("Root C" + std::to_string(octave));
        item->setChecked(on && octave == m_keysOctave);
        item->setOnClick([this, octave]() {
            if (m_onTypingChange) m_onTypingChange(true, octave);
        });
        m_keyMenu->addItem(item);
    }
    m_keyMenu->setOnHide([this]() {
        if (m_keyMenu)
            if (auto* parent = m_keyMenu->getParent()) parent->removeChild(m_keyMenu);
    });
    AestraUI::NUIComponent* root = this;
    while (root->getParent()) root = root->getParent();
    root->addChild(m_keyMenu);
    m_keyMenu->setOwner(weak_from_this());
    const AestraUI::NUIRect bounds = getBounds();
    m_keyMenu->showAt(AestraUI::NUIPoint(bounds.x + m_keyNameRect.x, bounds.y + m_keyNameRect.bottom() + 2.0f));
    root->repaint();
}

void TransportBar::openKeyMenu() {
    using Menu = AestraUI::NUIContextMenu;
    if (m_keyMenu)
        if (auto* parent = m_keyMenu->getParent()) parent->removeChild(m_keyMenu);
    m_keyMenu = std::make_shared<Menu>();
    AestraUI::NUIComponent::hideRemoteTooltip(this); // the hover tip would sit over the first item
    const Audio::ProjectHarmony now = m_harmony;
    // Two ways to the same key. Move them there turns the parts that follow the key; Just call it that only renames.
    const auto keyList = [&](bool move) {
        auto list = std::make_shared<Menu>();
        for (const bool minor : {false, true}) {
            for (int tonic = 0; tonic < 12; ++tonic) {
                const std::string label = std::string(Audio::tonicName(tonic)) + (minor ? " min" : " maj");
                list->addItem(label, [this, now, tonic, minor, move]() {
                    changeKey(move ? Audio::movedToKey(now, tonic, minor) : Audio::calledKey(now, tonic, minor),
                              move ? "Move to Key" : "Set Key");
                });
            }
            if (!minor) list->addSeparator();
        }
        return list;
    };
    if (!now.hasKey() && m_keyGuess.hasKey()) {
        const Audio::ProjectHarmony guess = Audio::calledKey(now, m_keyGuess.soundingTonic(), m_keyGuess.minor);
        m_keyMenu->addItem("Set key to " + Audio::keyName(guess), [this, guess]() { changeKey(guess, "Set Key"); });
        m_keyMenu->addSeparator();
    }
    m_keyMenu->addSubmenu("Just call it that", keyList(false));
    m_keyMenu->addSubmenu("Move them there", keyList(true));
    if (now.transposeSemitones != 0)
        m_keyMenu->addItem("Back to as written", [this, now]() {
            Audio::ProjectHarmony back = now;
            back.transposeSemitones = 0;
            changeKey(back, "Reset Transpose");
        });
    m_keyMenu->setOnHide([this]() {
        if (m_keyMenu)
            if (auto* parent = m_keyMenu->getParent()) parent->removeChild(m_keyMenu);
    });
    AestraUI::NUIComponent* root = this;
    while (root->getParent()) root = root->getParent();
    root->addChild(m_keyMenu);
    m_keyMenu->setOwner(weak_from_this());
    const AestraUI::NUIRect bounds = getBounds();
    m_keyMenu->showAt(AestraUI::NUIPoint(bounds.x + m_keyNameRect.x, bounds.y + m_keyNameRect.bottom() + 2.0f));
    root->repaint();
}

bool TransportBar::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    if (m_showKey) {
        const AestraUI::NUIRect bounds = getBounds();
        const AestraUI::NUIPoint local(event.position.x - bounds.x, event.position.y - bounds.y);
        const bool onMinus = m_keyMinusRect.contains(local), onPlus = m_keyPlusRect.contains(local),
                   onName = m_keyNameRect.contains(local);
        const AestraUI::NUIRect moduleRect(m_keyMinusRect.x, m_keyMinusRect.y, m_keyTypingRect.right() - m_keyMinusRect.x,
                                           m_keyMinusRect.height);
        if (event.pressed && event.button == AestraUI::NUIMouseButton::Right && moduleRect.contains(local)) {
            openTypingMenu();
            return true;
        }
        const bool onTyping = m_keyTypingRect.contains(local);
        if (onTyping && event.pressed && event.button == AestraUI::NUIMouseButton::Left) {
            openTypingMenu();
            return true;
        }
        if (onTyping) {
            if (m_platformBridge) m_platformBridge->setCursorStyle(AestraUI::NUICursorStyle::Hand);
            AestraUI::NUIComponent::showRemoteTooltip("Computer keyboard root: click to change it, or Shift+Up / Shift+Down", event.position, this);
            return true;
        }
        if (onMinus || onPlus || onName) {
            if (event.pressed && event.button == AestraUI::NUIMouseButton::Left) {
                if (onName) openKeyMenu();
                else changeKey(Audio::steppedTranspose(m_harmony, onPlus ? 1 : -1), "Transpose");
                return true;
            }
            if (m_platformBridge) m_platformBridge->setCursorStyle(AestraUI::NUICursorStyle::Hand);
            const bool guessed = !m_harmony.hasKey() && m_keyGuess.hasKey();
            AestraUI::NUIComponent::showRemoteTooltip(onName ? (guessed ? "Aestra's guess from the music: click to confirm or change it"
                                                                        : "Song key: name it, or move the music there")
                                                              : (onPlus ? "Up a semitone" : "Down a semitone"),
                                                      event.position, this);
            return true;
        }
    }
    // Standard event dispatch to children (respects Z-order: Buttons are on Top)
    const bool handled = AestraUI::NUIComponent::onMouseEvent(event);
    if (!getBounds().contains(event.position)) {
        return handled;
    }

    const auto updateTooltipForButton = [&](const std::shared_ptr<AestraUI::NUIButton>& button,
                                            const char* text) -> bool {
        return button && button->isVisible() && button->getBounds().contains(event.position)
            && button->isEnabled() && text && text[0] != '\0';
    };

    std::string recordText = "Record (R)";
    if (m_recordHint && updateTooltipForButton(m_recordButton, "Record")) {
        recordText = m_recordHint();
        m_recordButton->setTooltip(recordText); // the button shows its own first; the two must agree
    }

    const std::pair<std::shared_ptr<AestraUI::NUIButton>, const char*> tooltipButtons[] = {
        {m_playButton, "Play (Space)"},
        {m_stopButton, "Stop (Space)"},
        {m_recordButton, recordText.c_str()},
        {m_metronomeButton, "Metronome"},
        // Labelled controls: the word on the button already says what it is, so
        // the tooltip confirms and adds the shortcut instead of translating.
        {m_countInButton, "Count in"},
        {m_loopRecordButton, "Loop record"},
        {m_punchButton, "Punch: record only inside the loop region"},
        {m_mixerButton, "Mixer (F3)"},
        {m_sequencerButton, "Arsenal (F6)"},
        {m_pianoRollButton, "Piano roll (F7)"}
    };

    for (const auto& [button, text] : tooltipButtons) {
        if (updateTooltipForButton(button, text)) {
            AestraUI::NUIComponent::showRemoteTooltip(text, event.position, this);
            // Hand tool on clickable transport controls (consistent with the
            // grab-affordance sweep across draggable surfaces).
            if (m_platformBridge) m_platformBridge->setCursorStyle(AestraUI::NUICursorStyle::Hand);
            return handled;
        }
    }

    if (m_platformBridge) m_platformBridge->setCursorStyle(AestraUI::NUICursorStyle::Arrow);
    AestraUI::NUIComponent::hideRemoteTooltip(this);
    return handled;
}

void TransportBar::onMouseLeave() {
    // Release the hand cursor when the pointer leaves the bar, so it cannot
    // linger app-wide (the window-manager bridge override otherwise keeps the
    // last style until another component claims it).
    if (m_platformBridge) {
        m_platformBridge->setCursorStyle(AestraUI::NUICursorStyle::Arrow);
    }
    AestraUI::NUIComponent::hideRemoteTooltip(this);
    AestraUI::NUIComponent::onMouseLeave();
}

} // namespace Aestra
