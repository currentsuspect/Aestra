// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "NUIPianoRollWidgets.h"
#include "NUIAppIcons.h"
#include "../Helpers/TextFit.h"
#include "../Graphics/NUIDepth.h"
#include "GuessInk.h"
#include "UnitRowLook.h"
#include "../Helpers/PianoRollInteraction.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "PianoRollWidgetShared.h"
#include <algorithm>
#include <cmath>
#include "NUIButton.h"
#include "NUIContextMenu.h"
#include "NUISegmentedControl.h"
#include "NUIDropdown.h"
#include "NUIIcon.h"

namespace AestraUI {

// =============================================================================
// PianoRollToolbar (split from NUIPianoRollWidgets.cpp)
// =============================================================================
PianoRollToolbar::PianoRollToolbar() {
    setupUI();
}

void PianoRollToolbar::onUpdate(double deltaTime) {
    const int seg = activeTool_ == GlobalTool::Pencil ? 0
                    : activeTool_ == GlobalTool::Pointer ? 1
                    : activeTool_ == GlobalTool::Eraser ? 2 : 0;
    if (m_toolIndicator.sync(static_cast<float>(seg), deltaTime, NUISegmentedControl::kIndicatorSpeed)) setDirty(true);
    NUIComponent::onUpdate(deltaTime);
}

void PianoRollToolbar::closeActiveContextMenu() {
    if (!m_activeContextMenu) {
        return;
    }

    if (auto* parent = m_activeContextMenu->getParent()) {
        parent->removeChild(m_activeContextMenu);
    } else {
        removeChild(m_activeContextMenu);
    }

    m_activeContextMenu = nullptr;
}

void PianoRollToolbar::setupUI() {
    // 0. Menu Button (Scale, Snap, etc.)
    m_menuBtn = std::make_shared<NUIButton>("");
    m_menuBtn->setTooltip("More");
    
    const char* menuSvg = Icons::kMore;
    m_menuIcon = std::make_shared<NUIIcon>(menuSvg);
    
    m_menuBtn->setOnClick([this]() {
        if (m_activeContextMenu) {
            if (!m_activeContextMenu->isVisible()) {
                closeActiveContextMenu();
            } else {
                closeActiveContextMenu();
                return;
            }
        }

        auto menu = std::make_shared<NUIContextMenu>();
        m_activeContextMenu = std::static_pointer_cast<NUIComponent>(menu);
        
        // --- SNAP SUBMENU ---
        // The header shows the chord in Snap's old place, so the row says the snap in use.
        menu->addHeader("GRID");
        auto snapMenu = std::make_shared<NUIContextMenu>();
        snapMenu->addRadioItem("Smart (follows the zoom)", "piano-roll-snap", m_smartSnap, [this]() { setSmartSnap(true); });
        for (auto snap : MusicTheory::getSnapOptions())
            snapMenu->addRadioItem(MusicTheory::getSnapName(snap), "piano-roll-snap", !m_smartSnap && snap == m_currentSnap,
                                   [this, snap]() { applySnap(snap); });
        menu->addSubmenu("Snap: " + (m_smartSnap ? std::string("Smart") : MusicTheory::getSnapName(m_currentSnap)), snapMenu);
        {
            const int bars = std::max(1, static_cast<int>(std::lround(m_patternLengthBeats / 4.0)));
            auto lengthMenu = std::make_shared<NUIContextMenu>();
            lengthMenu->addItem("Extend by 2 bars", [this]() { if (onAdjustPatternLength_) onAdjustPatternLength_(2); });
            lengthMenu->addItem("Shorten by 2 bars", [this]() { if (onAdjustPatternLength_) onAdjustPatternLength_(-2); });
            menu->addSubmenu("Length: " + std::to_string(bars) + (bars == 1 ? " bar" : " bars"), lengthMenu);
        }
        
        // The Key field has these; they are repeated here only while a narrow panel hides it.
        if (m_scaleBtn->getBounds().width <= 0.0f) {
            menu->addHeader("KEY");
            auto rootMenu = std::make_shared<NUIContextMenu>();
            auto roots = MusicTheory::getRootNames();
            for (size_t i = 0; i < roots.size(); ++i) {
                rootMenu->addRadioItem(roots[i], "piano-roll-root", m_rootKey == static_cast<int>(i), [this, i]() {
                    applyHarmonyContextEdit(static_cast<int>(i), m_scaleType, m_snapToScale);
                });
            }
            menu->addSubmenu("Root key", rootMenu);
        
            // --- SCALE SUBMENU ---
            auto scaleMenu = std::make_shared<NUIContextMenu>();
            auto scales = MusicTheory::getScales();
            for (size_t i = 0; i < scales.size(); ++i) {
                scaleMenu->addRadioItem(scales[i].name, "piano-roll-scale",
                                        m_scaleType == static_cast<ScaleType>(i), [this, i]() {
                    applyHarmonyContextEdit(m_rootKey, static_cast<ScaleType>(i), m_snapToScale);
                });
            }
            menu->addSubmenu("Scale type", scaleMenu);

            // --- SNAP TO SCALE TOGGLE ---
            menu->addCheckbox("Snap to scale", m_snapToScale, [this](bool enabled) {
                applyHarmonyContextEdit(m_rootKey, m_scaleType, enabled);
            });
        }

        menu->addHeader("NOTES");

        // --- CHORD MODE TOGGLE (pencil stamps a diatonic triad) ---
        bool chordModeActive = false;
        if (auto n = notes_.lock()) {
            chordModeActive = n->getChordMode();
        }
        menu->addCheckbox("Draw chords (triads)", chordModeActive, [this](bool) {
            if (auto n = notes_.lock()) {
                n->setChordMode(!n->getChordMode());
            }
        });

        // --- STRUM SUBMENU (staggers the selected chord low → high) ---
        auto strumMenu = std::make_shared<NUIContextMenu>();
        const struct { const char* name; double beats; } kStrumSpreads[] = {
            {"Tight (1/64)", 0.0625}, {"1/32", 0.125}, {"1/16", 0.25}, {"Wide (1/8)", 0.5},
        };
        for (const auto& spread : kStrumSpreads) {
            const double beats = spread.beats;
            strumMenu->addItem(spread.name, [this, beats]() {
                if (auto n = notes_.lock()) n->strumSelectedNotes(beats);
            });
        }
        menu->addSubmenu("Strum selection", strumMenu);

        // --- SUBDIVIDE ---
        menu->addItem("Subdivide selection", [this]() {
            if (auto n = notes_.lock()) n->subdivideSelectedNotes();
        });

        // --- HUMANIZE ---
        menu->addItem("Humanize velocity", [this]() {
            if (auto n = notes_.lock()) n->humanizeSelectedVelocities();
        });

        if (m_soloBtn->getBounds().width <= 0.0f) // no room for the key in the header: it is here instead
            menu->addCheckbox("Solo this sound", m_soloed, [this](bool) { if (onSoloToggled_) onSoloToggled_(); });
        menu->addHeader("VIEW");
        menu->addCheckbox("Follow playhead", m_followPlayhead, [this](bool on) {
            m_followPlayhead = on;
            if (onFollowPlayheadChanged_) onFollowPlayheadChanged_(m_followPlayhead);
            repaint();
        });

        if (auto keys = keys_.lock())
            menu->addCheckbox("Name every note", keys->nameEveryNote(), [keys](bool on) { keys->setNameEveryNote(on); });
        if (auto notes = notes_.lock())
            menu->addCheckbox("Show other patterns", notes->showOtherPatterns(),
                              [notes](bool on) { notes->setShowOtherPatterns(on); });
        if (m_museQuietBtn->getBounds().width <= 0.0f) { // no room for the switch in the header: it is here instead
            auto museMenu = std::make_shared<NUIContextMenu>();
            for (const MuseMode mode : {MuseMode::Quiet, MuseMode::Off})
                museMenu->addRadioItem(mode == MuseMode::Off ? "Off" : "Quiet", "piano-roll-muse", m_museMode == mode, [this, mode]() {
                    if (m_museMode == mode) return;
                    m_museMode = mode;
                    if (onMuseModeChanged_) onMuseModeChanged_(mode);
                    repaint();
                });
            menu->addSubmenu(std::string("Muse: ") + (m_museMode == MuseMode::Off ? "Off" : "Quiet"), museMenu);
        }
        menu->addItem("Center on playhead", [this]() {
            if (onCenterOnPlayhead_) onCenterOnPlayhead_();
        });

        // --- SHORTCUT CHEAT SHEET ---
        menu->addItem("Keyboard shortcuts", [this]() {
            if (onShowShortcutHelp_) onShowShortcutHelp_();
        });

        auto b = m_menuBtn->getBounds();
        if (auto* parent = getParent()) {
            parent->addChild(m_activeContextMenu);
            menu->showAt(static_cast<int>(b.x),
                         static_cast<int>(b.y + b.height + 2.0f));
        } else {
            addChild(m_activeContextMenu);
            menu->showAt(static_cast<int>(b.x), static_cast<int>(b.y + b.height + 2.0f));
        }
    });

    // 1. Tool Buttons
    m_ptrBtn = std::make_shared<NUIButton>("");
    m_ptrBtn->setTooltip("Select");
    m_ptrBtn->setOnClick([this](){ setActiveTool(GlobalTool::Pointer); });

    m_pencilBtn = std::make_shared<NUIButton>("");
    m_pencilBtn->setTooltip("Draw");
    m_pencilBtn->setOnClick([this](){ setActiveTool(GlobalTool::Pencil); });

    m_eraserBtn = std::make_shared<NUIButton>("");
    m_eraserBtn->setTooltip("Erase");
    m_eraserBtn->setOnClick([this](){ setActiveTool(GlobalTool::Eraser); });

    m_patternDropdown = std::make_shared<NUIDropdown>();
    m_patternDropdown->setPlaceholderText("Pattern");
    m_patternDropdown->setMaxVisibleItems(8);
    m_patternDropdown->setItemHeight(24.0f);
    m_patternDropdown->setOnSelectionChanged([this](int, int value, const std::string&) {
        if (!m_updatingPatternDropdown && onPatternChoiceSelected_) {
            onPatternChoiceSelected_(value);
        }
    });

    m_unitDropdown = std::make_shared<NUIDropdown>();
    m_unitDropdown->setPlaceholderText("Unit");
    m_unitDropdown->setMaxVisibleItems(8);
    m_unitDropdown->setItemHeight(24.0f);
    m_unitDropdown->setOnSelectionChanged([this](int, int value, const std::string&) {
        if (!m_updatingUnitDropdown && onUnitChoiceSelected_) {
            onUnitChoiceSelected_(value);
        }
    });

    m_snapDropdown = std::make_shared<NUIDropdown>();
    m_snapDropdown->setPlaceholderText("Snap");
    m_snapDropdown->setMaxVisibleItems(8);
    m_snapDropdown->setItemHeight(24.0f);
    for (auto snap : MusicTheory::getSnapOptions()) {
        m_snapDropdown->addItem(MusicTheory::getSnapName(snap), static_cast<int>(snap));
    }
    m_snapDropdown->setSelectedByValue(static_cast<int>(m_currentSnap));
    m_snapDropdown->setOnSelectionChanged([this](int, int value, const std::string&) {
        if (!m_updatingSnapDropdown) {
            applySnap(static_cast<SnapGrid>(value));
        }
    });

    m_scaleBtn = std::make_shared<NUIButton>("");
    m_scaleBtn->setTooltip("Scale: root key, scale type and snap to scale");
    m_scaleBtn->setOnClick([this]() { openScaleMenu(); });

    m_lengthDownBtn = std::make_shared<NUIButton>("");
    m_lengthDownBtn->setTooltip("Shorten pattern by 2 bars");
    m_lengthDownBtn->setOnClick([this]() {
        if (onAdjustPatternLength_) onAdjustPatternLength_(-2);
    });

    m_lengthUpBtn = std::make_shared<NUIButton>("");
    m_lengthUpBtn->setTooltip("Extend pattern by 2 bars");
    m_lengthUpBtn->setOnClick([this]() {
        if (onAdjustPatternLength_) onAdjustPatternLength_(2);
    });
    
    // Icons
    const char* ptrSvg = Icons::kSelect;
    m_ptrIcon = std::make_shared<NUIIcon>(ptrSvg);
    
    const char* penSvg = Icons::kDraw;
    m_pencilIcon = std::make_shared<NUIIcon>(penSvg);
    
    const char* eraserSvg = Icons::kErase;
    m_eraserIcon = std::make_shared<NUIIcon>(eraserSvg);

    const char* minusSvg = Icons::kMinus;
    const char* plusSvg = Icons::kPlus;
    m_lengthDownIcon = std::make_shared<NUIIcon>(minusSvg);
    m_lengthUpIcon = std::make_shared<NUIIcon>(plusSvg);

    // Follow-playhead toggle (default OFF: the playhead always moves, the
    // viewport only follows when explicitly enabled) + one-shot "center on
    // playhead" jump. 0.7.0 triage: editing must not yank the viewport.
    m_followBtn = std::make_shared<NUIButton>("");
    m_followBtn->setToggleable(true);
    m_followBtn->setTooltip("Follow playhead");
    m_followBtn->setOnClick([this]() {
        m_followPlayhead = !m_followPlayhead;
        if (onFollowPlayheadChanged_) onFollowPlayheadChanged_(m_followPlayhead);
        repaint();
    });
    const char* followSvg = R"(<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="7"/><circle cx="12" cy="12" r="2.4" fill="currentColor" stroke="none"/></svg>)";
    m_followIcon = std::make_shared<NUIIcon>(followSvg);

    m_centerBtn = std::make_shared<NUIButton>("");
    m_centerBtn->setTooltip("Center on playhead");
    m_centerBtn->setOnClick([this]() {
        if (onCenterOnPlayhead_) onCenterOnPlayhead_();
    });
    const char* centerSvg = R"(<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="3"/><path d="M12 2v4M12 18v4M2 12h4M18 12h4"/></svg>)";
    m_centerIcon = std::make_shared<NUIIcon>(centerSvg);

    // FD-63 header: the breadcrumb and Snap open menus. The dropdowns stay as the choice lists' state but are no
    // longer shown; Length and Follow moved under More.
    m_patternCrumbBtn = std::make_shared<NUIButton>("");
    m_patternCrumbBtn->setOpensMenu(true); // menu rule 8: switching between these menus takes one click
    m_patternCrumbBtn->setTooltip("Pattern");
    m_patternCrumbBtn->setOnClick([this]() {
        openChoiceMenu(m_patternCrumbBtn->getBounds(), m_appliedPatternChoices, m_appliedPatternSelection,
                       "piano-roll-pattern", [this](int v) { if (onPatternChoiceSelected_) onPatternChoiceSelected_(v); });
    });
    m_unitCrumbBtn = std::make_shared<NUIButton>("");
    m_unitCrumbBtn->setOpensMenu(true); // menu rule 8: switching between these menus takes one click
    m_unitCrumbBtn->setTooltip("Unit");
    m_unitCrumbBtn->setOnClick([this]() {
        openChoiceMenu(m_unitCrumbBtn->getBounds(), m_appliedUnitChoices, m_appliedUnitSelection, "piano-roll-unit",
                       [this](int v) { if (onUnitChoiceSelected_) onUnitChoiceSelected_(v); });
    });

    m_soloBtn = std::make_shared<NUIButton>("");
    m_soloBtn->setTooltip("Solo: hear only this sound");
    m_soloBtn->setOnClick([this]() { if (onSoloToggled_) onSoloToggled_(); });

    // FD-63 Muse switch. v0.8.3 has Quiet and Off; On joins when it ships (FD-68: first-timers move to it then).
    m_museQuietBtn = std::make_shared<NUIButton>("");
    m_museQuietBtn->setTooltip("Muse listens and puts a dot on the ruler when an idea is ready; Tab shows it");
    m_museQuietBtn->setOnClick([this]() {
        if (m_museMode == MuseMode::Quiet) return;
        m_museMode = MuseMode::Quiet;
        if (onMuseModeChanged_) onMuseModeChanged_(m_museMode);
        repaint();
    });
    m_museOffBtn = std::make_shared<NUIButton>("");
    m_museOffBtn->setTooltip("Muse off: nothing drawn, nothing computed");
    m_museOffBtn->setOnClick([this]() {
        if (m_museMode == MuseMode::Off) return;
        m_museMode = MuseMode::Off;
        if (onMuseModeChanged_) onMuseModeChanged_(m_museMode);
        repaint();
    });
    addChild(m_museQuietBtn);
    addChild(m_museOffBtn);

    addChild(m_menuBtn);
    addChild(m_patternCrumbBtn);
    addChild(m_unitCrumbBtn);
    addChild(m_soloBtn);
    addChild(m_ptrBtn);
    addChild(m_pencilBtn);
    addChild(m_eraserBtn);
    addChild(m_scaleBtn);

    // The row draws its own chrome (outline, active fill, glyphs) over these; the buttons only take input, so their own
    // fills must not show through as purple blocks.
    for (const auto& btn : {m_menuBtn, m_patternCrumbBtn, m_unitCrumbBtn, m_soloBtn, m_ptrBtn, m_pencilBtn, m_eraserBtn,
                            m_scaleBtn, m_lengthDownBtn, m_lengthUpBtn, m_followBtn, m_centerBtn, m_museQuietBtn,
                            m_museOffBtn}) {
        if (!btn) continue;
        const NUIColor clear(0.0f, 0.0f, 0.0f, 0.0f);
        btn->setBackgroundColor(clear);
        btn->setHoverColor(clear);
        btn->setPressedColor(clear);
        btn->setBorderWidth(0.0f);
    }
}

void PianoRollToolbar::openScaleMenu() {
    if (m_activeContextMenu) {
        const bool wasOpen = m_activeContextMenu->isVisible();
        closeActiveContextMenu();
        if (wasOpen) return;
    }
    auto menu = std::make_shared<NUIContextMenu>();
    m_activeContextMenu = std::static_pointer_cast<NUIComponent>(menu);
    auto rootMenu = std::make_shared<NUIContextMenu>();
    const auto roots = MusicTheory::getRootNames();
    for (size_t i = 0; i < roots.size(); ++i) {
        rootMenu->addRadioItem(roots[i], "piano-roll-root", m_rootKey == static_cast<int>(i), [this, i]() {
            applyHarmonyContextEdit(static_cast<int>(i), m_scaleType, m_snapToScale);
        });
    }
    menu->addSubmenu("Root key", rootMenu);
    auto scaleMenu = std::make_shared<NUIContextMenu>();
    const auto scales = MusicTheory::getScales();
    for (size_t i = 0; i < scales.size(); ++i) {
        scaleMenu->addRadioItem(scales[i].name, "piano-roll-scale", m_scaleType == static_cast<ScaleType>(i), [this, i]() {
            applyHarmonyContextEdit(m_rootKey, static_cast<ScaleType>(i), m_snapToScale);
        });
    }
    menu->addSubmenu("Scale type", scaleMenu);
    menu->addCheckbox("Snap to scale", m_snapToScale, [this](bool enabled) { applyHarmonyContextEdit(m_rootKey, m_scaleType, enabled); });
    const auto at = m_scaleBtn->getBounds();
    if (auto* parent = getParent()) parent->addChild(m_activeContextMenu);
    else addChild(m_activeContextMenu);
    menu->showAt(static_cast<int>(at.x), static_cast<int>(at.y + at.height + 2.0f));
}

void PianoRollToolbar::openChoiceMenu(const NUIRect& anchor, const std::vector<PatternChoice>& choices, int selected,
                                      const std::string& group, std::function<void(int)> onPick) {
    if (m_activeContextMenu) {
        const bool wasOpen = m_activeContextMenu->isVisible();
        closeActiveContextMenu();
        if (wasOpen) return;
    }
    auto menu = std::make_shared<NUIContextMenu>();
    m_activeContextMenu = std::static_pointer_cast<NUIComponent>(menu);
    for (const auto& choice : choices) {
        const int value = choice.value;
        menu->addRadioItem(choice.label, group, value == selected, [onPick, value]() { onPick(value); });
    }
    if (auto* parent = getParent()) parent->addChild(m_activeContextMenu);
    else addChild(m_activeContextMenu);
    menu->showAt(static_cast<int>(anchor.x), static_cast<int>(anchor.y + anchor.height + 2.0f));
}

void PianoRollToolbar::setZoomForSmartSnap(float pixelsPerBeat, int beatsPerBar) {
    m_smartPixelsPerBeat = pixelsPerBeat;
    m_smartBeatsPerBar = beatsPerBar;
    if (!m_smartSnap) return;
    const SnapGrid wanted = smartSnapFor(pixelsPerBeat, beatsPerBar);
    if (wanted != m_currentSnap) setSnapNow(wanted);
}

void PianoRollToolbar::setSmartSnap(bool on) {
    m_smartSnap = on;
    if (on) setSnapNow(smartSnapFor(m_smartPixelsPerBeat, m_smartBeatsPerBar));
    repaint();
}

// A snap the producer picked: Smart Snap steps aside until they pick Smart again.
void PianoRollToolbar::applySnap(SnapGrid snap) {
    m_smartSnap = false;
    setSnapNow(snap);
}

void PianoRollToolbar::setSnapNow(SnapGrid snap) {
    m_currentSnap = snap;
    if (auto g = grid_.lock()) g->setSnap(snap);
    if (auto n = notes_.lock()) n->setSnap(snap);
    if (m_snapDropdown) {
        m_updatingSnapDropdown = true;
        m_snapDropdown->setSelectedByValue(static_cast<int>(snap));
        m_updatingSnapDropdown = false;
    }
    repaint();
}

void PianoRollToolbar::setPatternName(const std::string& name) {
    m_patternName = name;
    repaint();
}

void PianoRollToolbar::setPatternLengthBeats(double beats) {
    m_patternLengthBeats = std::max(8.0, beats);
    repaint();
}

void PianoRollToolbar::setPatternChoices(const std::vector<PatternChoice>& choices, int selectedValue) {
    if (!m_patternDropdown) {
        return;
    }
    if (choices == m_appliedPatternChoices && selectedValue == m_appliedPatternSelection) {
        return;
    }
    m_appliedPatternChoices = choices;
    m_appliedPatternSelection = selectedValue;

    m_updatingPatternDropdown = true;
    m_patternDropdown->clearItems();
    for (const auto& choice : choices) {
        m_patternDropdown->addItem(choice.label, choice.value);
    }
    m_patternDropdown->setSelectedByValue(selectedValue);
    m_updatingPatternDropdown = false;
    repaint();
}

void PianoRollToolbar::setUnitChoices(const std::vector<PatternChoice>& choices, int selectedValue) {
    if (!m_unitDropdown) {
        return;
    }
    if (choices == m_appliedUnitChoices && selectedValue == m_appliedUnitSelection) {
        return;
    }
    m_appliedUnitChoices = choices;
    m_appliedUnitSelection = selectedValue;

    m_updatingUnitDropdown = true;
    m_unitDropdown->clearItems();
    for (const auto& choice : choices) {
        m_unitDropdown->addItem(choice.label, choice.value);
    }
    m_unitDropdown->setSelectedByValue(selectedValue);
    m_updatingUnitDropdown = false;
    repaint();
}

void PianoRollToolbar::setHarmonyContext(int rootKey, ScaleType scaleType, bool snapToScale) {
    const int scaleIndex = std::clamp(static_cast<int>(scaleType), 0, static_cast<int>(ScaleType::Count) - 1);
    m_rootKey = std::clamp(rootKey, 0, 11);
    m_scaleType = static_cast<ScaleType>(scaleIndex);
    m_snapToScale = snapToScale;

    if (auto notes = notes_.lock()) {
        notes->setRootKey(m_rootKey);
        notes->setScaleType(m_scaleType);
        notes->setSnapToScale(m_snapToScale);
    }
    pushDisplayScale();
    repaint();
}

void PianoRollToolbar::setChord(const std::string& name, bool set) {
    if (name == m_chord && set == m_chordSet) return;
    m_chord = name;
    m_chordSet = set;
    repaint();
}

void PianoRollToolbar::setDetectedKey(const PianoRollKeyGuess& key) {
    if (key.valid == m_detectedKey.valid && key.tonic == m_detectedKey.tonic && key.minor == m_detectedKey.minor) return;
    m_detectedKey = key;
    pushDisplayScale();
    repaint();
}

// The rows and the degrees follow the key the producer set; with none set they follow the detected key, so the notes
// already say what they would have been asked (FD-67). Snapping only ever follows a key the producer set.
void PianoRollToolbar::pushDisplayScale() {
    int root = m_rootKey;
    ScaleType scale = m_scaleType;
    if (scale == ScaleType::Chromatic && m_detectedKey.valid) {
        root = m_detectedKey.tonic;
        scale = m_detectedKey.minor ? ScaleType::Minor : ScaleType::Major;
    }
    if (auto grid = grid_.lock()) {
        grid->setRootKey(root);
        grid->setScaleType(scale);
    }
    if (auto keys = keys_.lock()) keys->setScale(root, scale);
}

void PianoRollToolbar::applyHarmonyContextEdit(int rootKey, ScaleType scaleType, bool snapToScale) {
    setHarmonyContext(rootKey, scaleType, snapToScale);
    if (onHarmonyContextChanged_) {
        onHarmonyContextChanged_(m_rootKey, m_scaleType, m_snapToScale);
    }
}


namespace {
// Truncate @p text with an ellipsis so its measured width fits @p maxWidth. Nothing is drawn past its slot.
constexpr float kChordSlot = 66.0f; // "Csus2?": a steady width, so the Key beside it stays put as chords change
constexpr float kSoloKey = 26.0f;    // the S key: as tall as the chips it follows
constexpr float kSegmentPad = 16.0f; // a segment's text plus this is its width (24 starved the names beside it)
std::string truncateToWidth(AestraUI::NUIRenderer& renderer, const std::string& text, float fontSize, float maxWidth) {
    if (maxWidth <= 0.0f) return std::string();
    if (renderer.measureText(text, fontSize).width <= maxWidth) return text;
    return AestraUI::TextFit::fitToWidth(
        text, maxWidth, [&](const std::string& t) { return renderer.measureText(t, fontSize).width; }); // cut names say so: "Ess" read as the name
}
} // namespace

void PianoRollToolbar::onRender(NUIRenderer& renderer) {
    auto b = getBounds();
    auto& themeManager = NUIThemeManager::getInstance();

    const auto toolbarBg = themeManager.getColor("backgroundSecondary"); // exactly the card, not a shade of it
    const auto border = themeManager.getColor("border");
    const auto text = themeManager.getColor("textPrimary");

    // Hosted in a title bar, the strip draws no surface of its own: the bar already is one.
    if (!m_hostedInTitleBar) {
        renderer.fillRect(b, toolbarBg);
        renderer.drawLine(NUIPoint(b.x, b.y + 0.5f), NUIPoint(b.right(), b.y + 0.5f), 1.0f, themeManager.getColor("divider"));
        renderer.drawLine(NUIPoint(b.x, b.bottom() - 0.5f), NUIPoint(b.right(), b.bottom() - 0.5f), 1.0f, border.withAlpha(0.52f));
    }

    // NOTE: deliberately NOT clipped to bounds: the dropdowns draw their open list below the strip.
    // Children keep input and hit-testing; the chrome and glyphs below are drawn over them.
    renderChildren(renderer);

    // FD-63, board "A + C": a 40 px header. Left to right: the unit's colour, the pattern / the unit (each opens its
    // list), a Draw | Select | Erase segment, "Snap" and "Key" each with a boxed value. More sits at the right; the
    // panel draws the close box after it. Length, Follow and the rest live under More.
    const auto raised = themeManager.getColor("surfaceRaised");
    const auto secondary = themeManager.getColor("textSecondary");
    const auto muted = themeManager.getColor("textMuted");
    const float fs = 12.0f;
    const float y = b.y;
    const float hRow = b.height;
    const auto park = [](const std::shared_ptr<NUIComponent>& w) {
        if (w) w->setBounds(NUIRect(0.0f, 0.0f, 0.0f, 0.0f));
    };
    for (const auto& w : {std::static_pointer_cast<NUIComponent>(m_lengthDownBtn), std::static_pointer_cast<NUIComponent>(m_lengthUpBtn),
                          std::static_pointer_cast<NUIComponent>(m_followBtn), std::static_pointer_cast<NUIComponent>(m_centerBtn)})
        park(w);
    const auto textY = [&](const NUIRect& r, float size) { return renderer.calculateTextY(r, size); };
    const auto labelOf = [](const std::vector<PatternChoice>& choices, int selected, const std::string& fallback) {
        for (const auto& c : choices)
            if (c.value == selected) return c.label;
        return fallback;
    };

    float x = b.x + 14.0f;
    float rightLimit = b.right(); // where the right-aligned Muse switch and More begin (set below)
    // A narrow window gives things up in order, so nothing is ever drawn over anything else (owner, 22 Dec 2026: "Draw"
    // sat on top of "Muse"): first the word "Muse", then its switch (it moves into More), then the tools' padding.
    bool showMuseWord = true, showMuseSwitch = true;
    float toolPad = kSegmentPad;
    // ---- Breadcrumb: [colour] Pattern / Unit ----
    renderer.fillRoundedRect(NUIRect(x, std::round(y + (hRow - 10.0f) * 0.5f), 10.0f, 10.0f), 5.0f, m_unitColor);
    x += 18.0f;
    {
        // Reserve the right-aligned controls (Muse switch + More) so left items never overflow into them.
        const float fsm = fs;
        const float moreReserve = 28.0f + 8.0f; // m_menuBtn + gap
        float museSegW = 6.0f + kSegmentPad * 2.0f + renderer.measureText("Quiet", fsm).width + renderer.measureText("Off", fsm).width;
        const float museLabelW = renderer.measureText("Muse", fsm).width + 10.0f;
        float toolNames = 0.0f;
        for (const char* toolName : {"Draw", "Select", "Erase"}) toolNames += renderer.measureText(toolName, fs).width;
        const float chipsAtLeast = 2.0f * (24.0f + 34.0f + 8.0f) + 12.0f;
        float leftAtLeast = (x - b.x) + chipsAtLeast + 6.0f + toolNames + 3.0f * kSegmentPad + 14.0f;
        // The S key goes into More only where even the tools' narrowest would not leave it a place.
        const bool showSolo = leftAtLeast - 1.5f * kSegmentPad + kSoloKey + 8.0f + moreReserve <= b.width;
        if (showSolo) leftAtLeast += kSoloKey + 8.0f;
        const float museSwitchW = 28.0f + 10.0f + museSegW + 8.0f;
        showMuseWord = leftAtLeast + moreReserve + museSwitchW + museLabelW <= b.width;
        showMuseSwitch = leftAtLeast + moreReserve + museSwitchW <= b.width;
        if (leftAtLeast + moreReserve > b.width) toolPad = kSegmentPad * 0.5f;
        const float museReserve = showMuseSwitch ? museSwitchW + (showMuseWord ? museLabelW : 0.0f) : 0.0f;
        rightLimit = b.right() - (moreReserve + museReserve);
        // The chips also leave room for the Draw | Select | Erase switch that follows them (12 px gap, the switch,
        // 14 px after it). Reserving only Muse and More let long names push the switch under the Muse switch: "Muse"
        // was drawn over "Select" and "Erase" was hidden (QA, 19 Dec 2026). Long names shorten instead.
        float toolsReserve = 12.0f + 6.0f + 14.0f + kChordSlot; // and the chord after it: names shorten before it goes
        for (const char* toolName : {"Draw", "Select", "Erase"}) toolsReserve += renderer.measureText(toolName, fs).width + toolPad;
        if (showSolo) toolsReserve += kSoloKey + 8.0f;
        const float rightReserve = rightLimit - toolsReserve;
        // Each name is a chip with a chevron, so it reads as the dropdown it is (both open their list).
        // The chip's text is truncated to fit its own slot; nothing overflows into the next control.
        const auto crumbChip = [&](const std::string& label, float labelSize, float maxTextW, const std::shared_ptr<NUIButton>& button,
                                   const NUIColor& ink, float leaveAfter = 0.0f) {
            const float cap = std::min(maxTextW, std::max(24.0f, rightReserve - leaveAfter - x - 34.0f));
            const std::string shown = truncateToWidth(renderer, label, labelSize, cap);
            const float tw = std::min(renderer.measureText(shown, labelSize).width, cap);
            const float w = tw + 34.0f;
            const NUIRect r(x, std::round(y + (hRow - 26.0f) * 0.5f), w, 26.0f);
            button->setBounds(r);
            if (Skin::dark()) Depth::key(renderer, r, 6.0f);
            else Depth::bed(renderer, r, Depth::Radius::button(r.height), Depth::Cut::Shallow);
            if (button->isHovered()) renderer.fillRoundedRect(r, Depth::Radius::button(r.height), themeManager.getColor("hover"));
            renderer.drawText(shown, NUIPoint(r.x + 11.0f, textY(r, labelSize)), labelSize, ink);
            const float cx = r.right() - 13.0f, cy = r.y + r.height * 0.5f;
            renderer.drawLine({cx - 3.5f, cy - 1.5f}, {cx, cy + 2.0f}, 1.5f, muted);
            renderer.drawLine({cx, cy + 2.0f}, {cx + 3.5f, cy - 1.5f}, 1.5f, muted);
            x += w + 8.0f;
        };
        // With no unit resolved the chip said nothing at all (an empty pill with a chevron): it names what it picks.
        const std::string unitLabel = labelOf(m_appliedUnitChoices, m_appliedUnitSelection, "");
        // The pattern chip leaves room for the unit chip after it: each chip was capped against the reserved edge on
        // its own, so a long pattern name took it all and the unit chip pushed the tool switch into "Muse".
        const float unitChipW =
            std::min(renderer.measureText(unitLabel.empty() ? std::string("Unit") : unitLabel, fs).width, 180.0f) + 34.0f + 8.0f;
        crumbChip(labelOf(m_appliedPatternChoices, m_appliedPatternSelection, m_patternName), Skin::dark() ? fs : 13.0f, 220.0f, m_patternCrumbBtn, text,
                  unitChipW);
        crumbChip(unitLabel.empty() ? std::string("Unit") : unitLabel, fs, 180.0f, m_unitCrumbBtn,
                  unitLabel.empty() ? muted : Skin::dark() ? text : secondary);
        if (showSolo) { // the Arsenal's S key: the same letter and the same colour when on
            const NUIRect r(x, std::round(y + (hRow - kSoloKey) * 0.5f), kSoloKey, kSoloKey);
            const auto look = UnitRowLook::row(themeManager.getCurrentTheme(), {}, m_unitColor);
            m_soloBtn->setBounds(r);
            if (Skin::dark() && !m_soloed) Depth::key(renderer, r, 5.0f);
            else renderer.fillRoundedRect(r, Depth::Radius::button(r.height), m_soloed ? look.soloFill : look.keyFill);
            if (m_soloBtn->isHovered() && !m_soloed) renderer.fillRoundedRect(r, Depth::Radius::button(r.height), themeManager.getColor("hover"));
            renderer.drawTextCentered("S", r, fs, m_soloed ? look.soloLabel : look.keyLabel);
            x += kSoloKey + 8.0f;
        } else park(m_soloBtn);
        x += 12.0f;
    }

    // Design Spec, Segment switch (locked): a sunk pill track with 3px padding, the choice on a lit thumb (the accent
    // thumb where the choice changes what Aestra does on its own: Muse). Unchosen labels muted; hover quiet.
    const auto segTrack = [&](const NUIRect& seg) { Depth::bed(renderer, seg, Depth::Radius::button(seg.height), Depth::Cut::Shallow); };
    const auto segThumb = [&](const NUIRect& r, bool acc) {
        Depth::ObjectLook look;
        look.base = acc ? themeManager.getColor("primary") : raised;
        Depth::object(renderer, r, Depth::Radius::button(r.height), look);
    };

    // ---- Tools: Draw | Select | Erase on the segment switch ----
    {
        struct Tool { std::shared_ptr<NUIButton> button; GlobalTool tool; const char* name; };
        const Tool tools[] = {{m_pencilBtn, GlobalTool::Pencil, "Draw"},
                              {m_ptrBtn, GlobalTool::Pointer, "Select"},
                              {m_eraserBtn, GlobalTool::Eraser, "Erase"}};
        const float segH = 28.0f;
        const float sy = std::round(y + (hRow - segH) * 0.5f);
        float segW = 6.0f;
        float widths[3];
        for (int i = 0; i < 3; ++i) {
            widths[i] = renderer.measureText(tools[i].name, fs).width + toolPad;
            segW += widths[i];
        }
        const NUIRect seg(x, sy, segW, segH);
        segTrack(seg);
        // Sliding thumb (same NUISlidingIndicator + speed as every segmented switch); track rects each frame.
        NUIRect cells[3];
        float tx = x + 3.0f;
        for (int i = 0; i < 3; ++i) {
            const NUIRect r(tx, sy + 3.0f, widths[i], segH - 6.0f);
            cells[i] = r;
            tools[i].button->setBounds(r);
            tools[i].button->setText("");
            tx += widths[i];
        }
        const float tpos = std::clamp(m_toolIndicator.position(), 0.0f, 2.0f);
        const int ti0 = std::min(2, static_cast<int>(tpos));
        const int ti1 = std::min(2, ti0 + 1);
        const float tfrac = tpos - static_cast<float>(ti0);
        const NUIRect& c0 = cells[ti0];
        const NUIRect& c1 = cells[ti1];
        const NUIRect thumb(c0.x + (c1.x - c0.x) * tfrac, c0.y, c0.width + (c1.width - c0.width) * tfrac, c0.height);
        segThumb(thumb, false);
        for (int i = 0; i < 3; ++i) {
            const bool active = activeTool_ == tools[i].tool;
            renderer.drawText(tools[i].name, NUIPoint(cells[i].x + toolPad * 0.5f, textY(cells[i], fs)), fs,
                              active || tools[i].button->isHovered() ? text : muted);
        }
        x += segW + 14.0f;
    }

    // ---- "Chord" and "Key": the chord at the playhead as a plain reading, then the key in a field dropdown (sunk pill,
    // chevron; Design Spec). Both stop short of the Muse switch: when tight the words go first, then the Key field (it is
    // in More); the chord stays. What Aestra worked out by itself is orange with a question mark.
    bool showFieldLabels = true;
    float valueCap = 160.0f;
    bool showKeyField = true;
    const NUIColor guess = guessInk(themeManager.getCurrentTheme());
    const auto valueBox = [&](const char* label, const std::string& value, const std::shared_ptr<NUIButton>& button,
                              const NUIColor& valueColor) {
        if (showFieldLabels) {
            renderer.drawText(label, NUIPoint(x, textY(NUIRect(x, y, 1.0f, hRow), fs)), fs, secondary);
            x += renderer.measureText(label, fs).width + 6.0f;
        }
        // Keep each field inside its own slot: truncate the value, cap the width.
        const std::string shownValue = truncateToWidth(renderer, value, fs, valueCap);
        const float w = std::min(renderer.measureText(shownValue, fs).width, valueCap) + 34.0f;
        const NUIRect r(x, std::round(y + (hRow - 26.0f) * 0.5f), w, 26.0f);
        button->setBounds(r);
        Depth::bed(renderer, r, Depth::Radius::button(r.height), Depth::Cut::Shallow);
        if (button->isHovered()) renderer.fillRoundedRect(r, Depth::Radius::button(r.height), themeManager.getColor("hover"));
        renderer.drawText(shownValue, NUIPoint(r.x + 11.0f, textY(r, fs)), fs, valueColor);
        const float cx = r.right() - 13.0f, cy = r.y + r.height * 0.5f;
        renderer.drawLine({cx - 3.5f, cy - 1.5f}, {cx, cy + 2.0f}, 1.5f, muted);
        renderer.drawLine({cx, cy + 2.0f}, {cx + 3.5f, cy - 1.5f}, 1.5f, muted);
        x += w + 14.0f;
    };
    const bool keyed = m_scaleType != ScaleType::Chromatic;
    const bool detected = !keyed && m_detectedKey.valid;
    const std::string key = keyed ? MusicTheory::getRootNames()[std::clamp(m_rootKey, 0, 11)] + " " +
                                        MusicTheory::getScales()[static_cast<size_t>(m_scaleType)].name
                            : detected ? MusicTheory::getRootNames()[std::clamp(m_detectedKey.tonic, 0, 11)] +
                                             (m_detectedKey.minor ? " minor?" : " major?")
                                       : std::string("None");
    const std::string chord = chordText();
    const float chordSize = Skin::dark() ? fs : 13.0f; // one size along the row in the new look
    const float chordLabelW = renderer.measureText("Chord", fs).width + 6.0f, keyLabelW = renderer.measureText("Key", fs).width + 6.0f;
    const float chordW = std::max(kChordSlot, renderer.measureText(chord, chordSize).width + 14.0f);
    {
        const float room = rightLimit - x;
        const float keyW = std::min(renderer.measureText(key, fs).width, valueCap) + 34.0f + 14.0f;
        if (chordLabelW + chordW + keyLabelW + keyW > room) showFieldLabels = false;
        if (chordW + keyW > room) valueCap = room - chordW - (34.0f + 14.0f);
        showKeyField = valueCap >= 48.0f;
        if (!showKeyField && chordLabelW + chordW <= room) showFieldLabels = true; // room again for the word, without Key
    }
    if (showFieldLabels) {
        renderer.drawText("Chord", NUIPoint(x, textY(NUIRect(x, y, 1.0f, hRow), fs)), fs, secondary);
        x += chordLabelW;
    }
    if (x + chordW <= rightLimit + 14.0f)
        renderer.drawText(chord, NUIPoint(x, textY(NUIRect(x, y, 1.0f, hRow), chordSize)), chordSize,
                          m_chord.empty() ? muted : m_chordSet ? text : guess);
    x += chordW;
    if (showKeyField) valueBox("Key", key, m_scaleBtn, keyed ? text : detected ? guess : muted);
    else park(m_scaleBtn);

    // ---- Muse switch, left of More (board A + C): "Muse" in violet, then the modes, the active one filled ----
    if (!showMuseSwitch) {
        park(m_museQuietBtn);
        park(m_museOffBtn);
    } else {
        const float segH = 28.0f;
        const float sy = std::round(y + (hRow - segH) * 0.5f);
        const char* const names[2] = {"Quiet", "Off"};
        const std::shared_ptr<NUIButton> buttons[2] = {m_museQuietBtn, m_museOffBtn};
        const MuseMode modes[2] = {MuseMode::Quiet, MuseMode::Off};
        const float labelW = renderer.measureText("Muse", fs).width + 10.0f;
        float widths[2];
        float segW = 6.0f;
        for (int i = 0; i < 2; ++i) {
            widths[i] = renderer.measureText(names[i], fs).width + kSegmentPad;
            segW += widths[i];
        }
        // "Muse" names the switch; the switch is the accent kind, so the chosen mode sits on the primary thumb.
        const NUIRect seg(b.right() - 28.0f - 10.0f - segW, sy, segW, segH);
        if (showMuseWord) renderer.drawText("Muse", NUIPoint(seg.x - labelW, textY(seg, fs)), fs, themeManager.getColor("accentText"));
        segTrack(seg);
        float mx = seg.x + 3.0f;
        for (int i = 0; i < 2; ++i) {
            const NUIRect r(mx, sy + 3.0f, widths[i], segH - 6.0f);
            buttons[i]->setBounds(r);
            buttons[i]->setText("");
            const bool active = m_museMode == modes[i];
            if (active) segThumb(r, !Skin::dark());
            renderer.drawText(names[i], NUIPoint(r.x + kSegmentPad * 0.5f, textY(r, fs)), fs,
                              active ? (Skin::dark() ? text : themeManager.getColor("textOnPrimary")) : (buttons[i]->isHovered() ? text : muted));
            mx += widths[i];
        }
    }

    // ---- More, at the right edge (the panel's close box is beyond it) ----
    {
        const float s = 28.0f;
        const NUIRect r(b.right() - s, std::round(y + (hRow - s) * 0.5f), s, s);
        m_menuBtn->setBounds(r);
        m_menuBtn->setText("");
        // A quiet icon button: no outline, one step lighter under the pointer (Design Spec, Icon button).
        if (m_menuBtn->isHovered()) renderer.fillRoundedRect(r, 8.0f, themeManager.getColor("surfaceTertiary"));
        if (m_menuIcon) {
            m_menuIcon->setIconSize(14.0f, 14.0f);
            m_menuIcon->setBounds(NUIRect(std::round(r.x + 7.0f), std::round(r.y + 7.0f), 14.0f, 14.0f));
            m_menuIcon->setColor(m_menuBtn->isHovered() ? text : secondary);
            m_menuIcon->onRender(renderer);
        }
    }
}

void PianoRollToolbar::setGrid(std::shared_ptr<PianoRollGrid> grid) {
    grid_ = grid;
    if (grid) {
        // Sync initial default state if needed
    }
}

void PianoRollToolbar::setNoteLayer(std::shared_ptr<PianoRollNoteLayer> notes) {
    notes_ = notes;
    if (notes) {
        notes->setTool(activeTool_);
    }
}

void PianoRollToolbar::setActiveTool(GlobalTool tool) {
    activeTool_ = tool;
    if (auto n = notes_.lock()) n->setTool(tool);
    repaint();
}


bool PianoRollToolbar::onMouseEvent(const NUIMouseEvent& event) {
    // Dropdowns first — an open one's popup list extends below the toolbar strip,
    // so it must get first crack at clicks (and this override otherwise never
    // forwards events to the dropdown children at all, which is why the Pattern /
    // Unit / Snap dropdowns did nothing).
    if (m_patternDropdown && m_patternDropdown->onMouseEvent(event)) return true;
    if (m_unitDropdown && m_unitDropdown->onMouseEvent(event)) return true;
    if (m_snapDropdown && m_snapDropdown->onMouseEvent(event)) return true;

    if (m_menuBtn->onMouseEvent(event)) return true;
    if (m_scaleBtn && m_scaleBtn->onMouseEvent(event)) return true;
    if (m_followBtn && m_followBtn->onMouseEvent(event)) return true;
    if (m_ptrBtn->onMouseEvent(event)) return true;
    if (m_pencilBtn->onMouseEvent(event)) return true;
    if (m_eraserBtn->onMouseEvent(event)) return true;
    if (m_lengthDownBtn->onMouseEvent(event)) return true;
    if (m_lengthUpBtn->onMouseEvent(event)) return true;

    // The title-bar controls (Pattern / Unit crumb chips, Snap, Muse) are plain
    // children; forward to them too. Returning false without this left the piano
    // roll's Pattern / Sample / Snap controls unable to open.
    if (m_patternCrumbBtn && m_patternCrumbBtn->onMouseEvent(event)) return true;
    if (m_unitCrumbBtn && m_unitCrumbBtn->onMouseEvent(event)) return true;
    if (m_soloBtn && m_soloBtn->onMouseEvent(event)) return true;
    if (m_museQuietBtn && m_museQuietBtn->onMouseEvent(event)) return true;
    if (m_museOffBtn && m_museOffBtn->onMouseEvent(event)) return true;

    return false;
}

} // namespace AestraUI
