// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "ArsenalPanel.h"

#include "PluginManager.h"
#include "ArsenalEmptyNotice.h"
#include "ArsenalResponsive.h"
#include "UnitGroupMenu.h"
#include "ArsenalGridScroll.h"
#include "ArsenalScrollIntoView.h"
#include "ArsenalUnitNaming.h"
#include "ArsenalPlayhead.h"
#include "../AestraUI/Core/NUIWheel.h"
#include "ArsenalRackDraw.h"
#include "../App/ServiceLocator.h"
#include "../Core/UISurfaceStore.h"

#include "Commands/AssignUnitToFirstFreeInsertCommand.h"
#include "Commands/AddUnitCommand.h"
#include "Commands/CommandTransaction.h"
#include "Commands/DeleteUnitCommand.h"
#include "Commands/PatternMenuCommands.h"
#include "Commands/SetUnitsGroupCommand.h"
#include "Commands/SetPatternSwingCommand.h"
#include "Commands/EditPatternNotesCommand.h"
#include "Commands/SetPatternLengthCommand.h"
#include "PatternBrowserPanel.h" // For m_patternBrowser
#include "AestraPlatform.h"
#include "../AestraUI/Widgets/PluginBrowserPanel.h"
#include "NUIButton.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraCore/include/AestraLog.h"
#include <cstdio>
#include <limits>

using namespace AestraUI;

namespace Aestra {
namespace Audio {

namespace {
constexpr int kArsenalMinPatternBars = 1;
constexpr int kArsenalMaxPatternBars = 16;
constexpr int kArsenalMinPatternSteps = 16; // One bar at 1/16 resolution
constexpr int kArsenalMaxPatternSteps = 256; // 16 bars at 1/16 resolution
constexpr float kGroupGap = UnitRow::kStepGroupGap;
// Bottom padding reserved in the unit-list scroll extent so the last row never
// sits flush against the panel edge. One definition for preferred height and
// both scroll computations — they used to disagree by this amount.
constexpr float kArsenalListBottomPadding = 40.0f + 12.0f;
constexpr float kArsenalDropFloor = 72.0f; // empty space under "Add a sound", always there to drop into

std::string unitTypeContentLabel(UnitType type, int stepCount, double durationSeconds) {
    switch (type) {
    case UnitType::Sampler:
        return std::to_string(stepCount) + " Steps";
    case UnitType::PitchedSampler:
        return std::to_string(stepCount) + " Steps · Pitched";
    case UnitType::Instrument:
        return "Note Roll";
    case UnitType::Audio: {
        if (durationSeconds > 0.0) {
            const int total = static_cast<int>(std::round(durationSeconds));
            const int minutes = total / 60;
            const int seconds = total % 60;
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%d:%02d", minutes, seconds);
            return std::string(buf);
        }
        return "Audio Clip";
    }
    default:
        return std::to_string(stepCount) + " Steps";
    }
}

AestraUI::NUIRect expandHitRect(const AestraUI::NUIRect& rect, float amount) {
    return AestraUI::NUIRect(rect.x - amount, rect.y - amount, rect.width + amount * 2.0f, rect.height + amount * 2.0f);
}

bool isInstrumentPluginDrag(const AestraUI::DragData& data) {
    if (data.type != AestraUI::DragDataType::Plugin || data.sourceClipIdString.empty()) {
        return false;
    }

    if (!data.customData.has_value()) {
        return true;
    }

    if (const auto* item = std::any_cast<AestraUI::PluginListItem>(&data.customData)) {
        return item->typeName == "Instrument";
    }

    return true;
}

bool isAudioFileDrag(const AestraUI::DragData& data) {
    if (data.type != AestraUI::DragDataType::File || data.filePath.empty()) {
        return false;
    }

    const auto dot = data.filePath.find_last_of('.');
    if (dot == std::string::npos) {
        return false;
    }

    std::string ext = data.filePath.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
    return ext == "wav" || ext == "mp3" || ext == "flac" || ext == "ogg" || ext == "aiff";
}

bool patternUsesNoteRoll(const PatternSource* pattern, UnitID unitId, UnitType type, int rootPitch) {
    if (type == UnitType::Instrument) {
        return true;
    }
    if (type != UnitType::Sampler || !pattern || !pattern->isMidi()) {
        return false;
    }

    // rootPitch: the unit's sampler root note — grid steps are placed at the
    // root, so only off-root/off-grid notes indicate real note-roll content.
    const auto& midi = std::get<MidiPayload>(pattern->payload);
    return std::any_of(midi.notes.begin(), midi.notes.end(), [unitId, rootPitch](const MidiNote& note) {
        const bool belongsToUnit = note.unitId == unitId || note.unitId == 0;
        return belongsToUnit &&
               (note.pitch != rootPitch || std::abs(note.durationBeats - 0.25) > 0.01);
    });
}

float safeClampPanelScroll(float value, float upper) {
    if (!std::isfinite(value) || !std::isfinite(upper) || upper <= 0.0f) {
        return 0.0f;
    }
    if (value <= 0.0f) return 0.0f;
    if (value >= upper) return upper;
    return value;
}

void drawArsenalChip(AestraUI::NUIRenderer& renderer,
                     const AestraUI::NUIRect& rect,
                     const std::string& text,
                     const AestraUI::NUIColor& fill,
                     const AestraUI::NUIColor& stroke,
                     const AestraUI::NUIColor& textColor,
                     float fontSize = 9.0f)
{
    const float chipRadius = AestraUI::NUIThemeManager::getInstance().getCurrentTheme().radiusS + 1.0f;
    renderer.fillRoundedRect(rect, chipRadius, fill);
    renderer.strokeRoundedRect(rect, chipRadius, 1.0f, stroke);
    // Truncate long labels (e.g. "16 Steps · Pitched" in a 62px chip) instead
    // of letting the text bleed outside the chip (triage 2026-08-14).
    std::string fitted = text;
    const float maxWidth = std::max(8.0f, rect.width - 8.0f);
    if (renderer.measureText(fitted, fontSize).width > maxWidth) {
        constexpr const char* ellipsis = "...";
        while (!fitted.empty() && renderer.measureText(fitted + ellipsis, fontSize).width > maxWidth) {
            fitted.pop_back();
        }
        fitted = fitted.empty() ? ellipsis : fitted + ellipsis;
    }
    renderer.drawTextCentered(fitted, rect, fontSize, textColor);
}
} // namespace

ArsenalPanel::ArsenalPanel(std::shared_ptr<TrackManager> trackManager)
    : WindowPanel("ARSENAL")
    , m_trackManager(std::move(trackManager))
{
    // setId("ArsenalPanel"); // Handled by WindowPanel title
    setKeyOwnerRole(WorkspaceFocusModel::KeyOwner::Arsenal); // its title carries the key-owner tick while it owns the keys
    ensureDefaultPattern(); // Auto-create Pattern 1
    if (m_trackManager) {
        m_lanes.setOnSwap([this](UnitID unit, const std::string& path) { if (m_onSampleDroppedToUnit) m_onSampleDroppedToUnit(unit, path); }); // step to a neighbouring sound
        m_trackManager->getUnitManager().setDefaultColorProvider([](size_t n) { return AestraUI::paletteIndexToARGB(AestraUI::assignablePaletteIndex(n)); }); // new units rotate the Ember hues
    }
    ensureDefaultUnit(); // Sampler 1, so a fresh project plays straight away
    // Fit or Scroll is how this user works the grid, so it is remembered like the mixer's density and the
    // timeline's follow switch (it opened on Fit every launch).
    if (const auto* store = Aestra::ServiceLocator::get<Aestra::UISurfaceStoreFile>()) {
        if (const auto fit = store->boolPreference(Aestra::UISurfaceKeys::kArsenalFitToWidth)) m_fitToWidth = *fit;
    }

    // Modern list container
    m_listContainer = std::make_shared<AestraUI::NUIComponent>();
    m_listContainer->setId("ArsenalListContainer");
    
    // Set as the content of the WindowPanel
    setContent(m_listContainer);

    // Create color picker (initially hidden)
    m_ruler = std::make_shared<AestraUI::PianoRollRuler>();
    m_ruler->setLoopZoneEnabled(false); m_ruler->setShowBeatNumbers(true); // bars and every beat numbered; loop zones live in the piano roll
    m_ruler->onPlayheadScrubbed = [this](double beat, bool active) { if (m_onPositionScrubbed) m_onPositionScrubbed(std::min(beat, headerLengthBeats()), active); };
    m_colorPicker = std::make_shared<UnitColorPicker>();
    // A tree child (painted by WindowPanel's child pass, like every other
    // control): hiding this panel now hides the picker with it, for both
    // the root overlay pass and input routing. It was parentless and painted
    // by hand below, which left it ghosting over a hidden panel.
    addChild(m_colorPicker);
    m_colorPicker->setOnColorSelected([this](uint32_t color) {
        if (m_colorPickerTargetUnit > 0) {
            m_trackManager->getUnitManager().setUnitColor(m_colorPickerTargetUnit, color);
            refreshUnits();
        }
    });
}

ArsenalPanel::~ArsenalPanel() {
    unregisterDropTargets();
}

int ArsenalPanel::beatsPerBar() const {
    return m_trackManager ? m_trackManager->getTimelineClock().getBeatsPerBar() : 4;
}

int ArsenalPanel::computeLoopStepCount() const {
    // One step per 1/16 note (0.25 beat), spanning the whole loop so the grid
    // shows every bar of the pattern instead of a fixed single bar. Minimum is
    // one bar of the current time signature.
    const double barBeats = static_cast<double>(beatsPerBar());
    double lengthBeats = barBeats;
    if (m_trackManager && m_activePatternID.isValid()) {
        if (const auto* pattern = m_trackManager->getPatternManager().getPattern(m_activePatternID)) {
            lengthBeats = std::max(barBeats, pattern->lengthBeats);
        }
    }
    const int steps = static_cast<int>(std::lround(lengthBeats / 0.25));
    return std::clamp(steps, beatsPerBar() * 4, 256);
}

float ArsenalPanel::gridStepWidth() const {
    // Mirrors the UnitRow grid geometry (control block + 8px context inset + 6px lane padding + min 20px
    // pads) so the shared scroll clamps against the real content.
    const float availWidth = std::max(1.0f, gridSpan().second);
    const float groupTotal = static_cast<float>((m_stepCount + 3) / 4) * kGroupGap;
    return std::max(std::max(0.0f, availWidth - groupTotal) / static_cast<float>(std::max(1, m_stepCount)), 20.0f);
}

float ArsenalPanel::computeGridMaxScrollX() const {
    if (m_fitToWidth) return 0.0f; // Whole loop shown → nothing to scroll
    if (m_progressHeaderRect.width <= 0.0f) return 0.0f;
    const float availWidth = std::max(1.0f, gridSpan().second);
    const float groupTotal = static_cast<float>((m_stepCount + 3) / 4) * kGroupGap;
    return std::max(0.0f, gridStepWidth() * static_cast<float>(m_stepCount) + groupTotal - availWidth);
}

// Scroll mode moves a bar at a time: the wheel (or a trackpad swipe) lands on a bar line, the same place the
// playhead follow pages to, so a pattern is never left cut mid-bar by a wheel notch.
void ArsenalPanel::snapGridScrollBy(float deltaPx) {
    const auto now = std::chrono::steady_clock::now();
    if (now - m_lastGridWheel > std::chrono::milliseconds(250)) m_gridWheelAccum = 0.0f;
    m_lastGridWheel = now;
    // A wheel notch is 40 px and moves one bar; a trackpad's smaller deltas add up to one. The
    // accumulator keeps what is left over a whole bar, so equal distance moves equal bars however
    // the events are split.
    constexpr float kNotchPx = 40.0f;
    const int bars = ArsenalGridScroll::wheelBars(m_gridWheelAccum, deltaPx, kNotchPx);
    if (bars == 0) return;
    const int direction = bars > 0 ? 1 : -1;
    int barsLeft = std::abs(bars);

    const int stepsPerBar = beatsPerBar() * 4;
    const float barWidth = static_cast<float>(stepsPerBar) * gridStepWidth() +
                           static_cast<float>((stepsPerBar + 3) / 4) * kGroupGap;
    const float maxScroll = computeGridMaxScrollX();
    // The offset can sit between two bar lines (the clamp stops short of one), so the step comes from
    // ArsenalGridScroll: it leaves the line the offset is on, in the direction of travel, never skipping
    // the bar behind a clamped endpoint.
    float target = m_gridScrollX;
    while (barsLeft-- > 0) target = ArsenalGridScroll::nextBarOffset(target, barWidth, maxScroll, direction);
    scrollGridBy(target - m_gridScrollX);
}

void ArsenalPanel::scrollGridBy(float deltaPx, bool userScroll) {
    const float clamped = std::clamp(m_gridScrollX + deltaPx, 0.0f, computeGridMaxScrollX());
    m_gridScrollX = clamped;
    for (auto& row : m_unitRows) {
        if (row) row->setScrollX(clamped);
    }
    if (userScroll) {
        // Interaction-only scroll affordance: a quiet thumb fades out ~1.2s
        // after the last user scroll. Playhead follow never flashes it.
        m_lastUserGridScroll = std::chrono::steady_clock::now();
        m_scrollIndicatorAlpha = 1.0f;
    }
    repaint();
}

void ArsenalPanel::followGridPlayhead() {
    const int playStep = calculateCurrentStep();
    if (playStep < 0) {
        m_gridFollowSuspended = false; // Transport stopped: resume following next play
        return;
    }
    if (m_progressHeaderRect.width <= 0.0f) return;
    const float availWidth = std::max(1.0f, gridSpan().second);
    const float stepWidth = gridStepWidth();
    const float maxScroll = computeGridMaxScrollX();
    // The same x the rows draw a step at: its width plus the gap after every earlier group of four.
    const auto stepX = [&](int step) { return static_cast<float>(step) * stepWidth + static_cast<float>(step / 4) * kGroupGap; };
    if (maxScroll <= 0.0f) return; // Whole loop fits: nothing to follow

    const float stepLeft = stepX(playStep);
    const bool visible = stepLeft >= m_gridScrollX &&
                         stepLeft + stepWidth <= m_gridScrollX + availWidth;
    if (visible) {
        m_gridFollowSuspended = false; // Playhead in view again: re-arm following
        return;
    }
    if (m_gridFollowSuspended) return; // Don't fight a deliberate manual scroll
    // Page to the playing bar's start so a full musical bar reads at once.
    const int stepsPerBar = beatsPerBar() * 4;
    const float barLeft = stepX((playStep / stepsPerBar) * stepsPerBar);
    scrollGridBy(std::clamp(barLeft, 0.0f, maxScroll) - m_gridScrollX, false);
}

void ArsenalPanel::refreshUnits() {
    if (!m_listContainer || !m_trackManager) return;
    auto& theme = NUIThemeManager::getInstance();
    reconcilePatterns(); m_stepCount = computeLoopStepCount();
    const bool shouldRestoreDropTargets = m_dropTargetRegistered;
    if (shouldRestoreDropTargets) {
        unregisterDropTargets();
    }
    
    // Clear previous children
    m_listContainer->removeAllChildren();
    m_unitRows.clear();

    // Build unit rows
    auto& unitMgr = m_trackManager->getUnitManager();
    auto unitIDs = unitMgr.getAllUnitIDs();

    // Drop the step selection if its owning unit no longer exists.
    if (m_selectionUnitId == 0 ||
        std::find(unitIDs.begin(), unitIDs.end(), m_selectionUnitId) == unitIDs.end()) {
        m_selectionUnitId = 0;
        m_selectedSteps.clear();
    }

    m_selectedUnitIds.erase(std::remove_if(m_selectedUnitIds.begin(), m_selectedUnitIds.end(),
        [&](UnitID id) { return std::find(unitIDs.begin(), unitIDs.end(), id) == unitIDs.end(); }), m_selectedUnitIds.end());
    if (std::find(m_selectedUnitIds.begin(), m_selectedUnitIds.end(), m_selectedUnitId) == m_selectedUnitIds.end())
        m_selectedUnitId = m_selectedUnitIds.empty() ? 0 : m_selectedUnitIds.front();
    if (m_unitSelectionAnchor == 0 && !m_selectedUnitIds.empty()) m_unitSelectionAnchor = m_selectedUnitIds.front();
    if (m_onSelectedUnitChanged && m_selectedUnitId != 0) {
        m_onSelectedUnitChanged(m_selectedUnitId);
    }
    
    for (size_t i = 0; i < unitIDs.size(); ++i) {
        auto row = std::make_shared<UnitRow>(m_trackManager, unitMgr, unitIDs[i], m_activePatternID);
        row->setSelected(std::find(m_selectedUnitIds.begin(), m_selectedUnitIds.end(), unitIDs[i]) != m_selectedUnitIds.end());
        if (unitIDs[i] == m_selectionUnitId) {
            row->setStepSelection(m_selectedSteps);
        }
        
        // Set step count
        row->setStepCount(m_stepCount);
        row->setFitToWidth(m_fitToWidth);

        // Shared horizontal grid scroll: the panel owns the offset so the
        // progress header and every row stay in lockstep.
        row->setScrollX(m_gridScrollX);
        row->setOnGridScroll([this](float deltaPx) {
            m_gridFollowSuspended = true; // Manual scroll wins over playhead follow
            snapGridScrollBy(deltaPx);
        });

        // Set up callbacks for drag-drop and color picker
        row->setOnSelectUnit([this](UnitID id, NUIModifiers modifiers) {
            handleUnitSelection(id, modifiers);
        });
        row->setOnDragStart([this](UnitID id) {
            onUnitDragStart(id);
        });
        
        row->setOnRequestColorPicker([this, i, unitIDs]() {
            // Get the row bounds for positioning
            if (i < m_unitRows.size()) {
                auto bounds = m_unitRows[i]->getBounds();
                showColorPicker(unitIDs[i], NUIPoint(bounds.x + 30, bounds.y + bounds.height));
            }

        });
        
        row->setOnEditUnit([this](UnitID id) {
            if (!m_trackManager) return;
            auto& unitMgr = m_trackManager->getUnitManager();
            const auto* unit = unitMgr.getUnit(id);
            if (!unit) return;
            if (!unit->pluginId.empty() && unit->plugin) {
                // Unit has a plugin — open plugin editor
                if (m_onRequestEditor) m_onRequestEditor(id);
            } else if (unit->defaultPatternId.isValid()) {
                // Unit has a default pattern — open Piano Roll
                if (m_onRequestPatternEditor) m_onRequestPatternEditor(unit->defaultPatternId, id);
            } else if ((unit->type == UnitType::Sampler ||
                        unit->type == UnitType::PitchedSampler) &&
                       !unit->audioClipPath.empty()) {
                // Sample loaded — open sample editor
                if (m_onRequestSampleEditor) m_onRequestSampleEditor(id);
            } else if (unit->type == UnitType::Sampler ||
                       unit->type == UnitType::PitchedSampler) {
                // No sample — open file browser to load one
                if (m_onRequestLoadSample) m_onRequestLoadSample(id);
            }
        });
        row->setOnRequestSampleEditor([this](UnitID id) {
            if (m_onRequestSampleEditor) m_onRequestSampleEditor(id);
        });
        row->setOnStepGestureEnd([this](UnitID id) {
            if (m_onStepGestureEnd) m_onStepGestureEnd(id);
        });

        row->setOnLoadUnitSample([this](UnitID id) {
            if (m_onRequestLoadSample) m_onRequestLoadSample(id);
        });

        row->setOnPluginDropped([this](UnitID unitId, const std::string& pluginId) -> AestraUI::PluginLoadResult {
            if (m_onPluginDroppedToUnit) {
                return m_onPluginDroppedToUnit(unitId, pluginId);
            }
            return {false, "No Arsenal plugin drop handler bound"};
        });

        row->setInstrumentPluginProvider([]() {
            const auto plugins = PluginManager::getInstance().getPluginsByType(PluginType::Instrument);

            std::vector<std::pair<std::string, std::string>> entries;
            entries.reserve(plugins.size());

            for (const auto& plugin : plugins) {
                if (!plugin.id.empty())
                    entries.emplace_back(plugin.name, plugin.id);
            }

            return entries;
        });

        row->setOnSampleDropped([this](UnitID unitId, const std::string& samplePath) {
            if (m_trackManager) {
                m_trackManager->getUnitManager().setUnitEnabled(unitId, true);
            }
            if (m_onSampleDroppedToUnit) {
                m_onSampleDroppedToUnit(unitId, samplePath);
            }
        });
        row->setOnPatternEdited([this](PatternID patternId) {
            if (m_onPatternEdited) {
                m_onPatternEdited(patternId);
            }
        });
        row->setOnStepSelectionChanged([this](UnitID id, const std::vector<int>& steps) {
            // One step-selection context at a time: adopt the reporting row's
            // selection and clear every other row.
            m_selectionUnitId = id;
            m_selectedSteps = steps;
            for (auto& other : m_unitRows) {
                if (other) {
                    other->setStepSelection(other->getUnitId() == id ? steps : std::vector<int>{});
                }
            }
        });
        row->setOnOpenPatternEditor([this](PatternID patternId, UnitID unitId) {
            if (m_onRequestPatternEditor) {
                m_onRequestPatternEditor(patternId, unitId);
            }
        });
        row->setOnRenameUnit([this](UnitID id, const std::string& name) {
            if (!m_trackManager || m_selectedUnitIds.size() > 1) return;
            m_trackManager->getUnitManager().setUnitName(id, name); m_trackManager->markModified(); // a rename is a change to save
            refreshUnits();
        });
        row->setOnNotify([this](const std::string& message) { if (m_onNotify) m_onNotify(message); });
        row->setOnDeleteUnit([this](UnitID id) {
            m_selectedUnitId = id;
            removeSelectedUnit();
        });
        row->setOnGroupChanged([this](UnitID) { refreshUnits(); }); // moved to Synth / Drums: its new header
        row->setOnDuplicateUnit([this](UnitID id) {
            if (!m_trackManager) return;
            std::vector<UnitID> targets = m_selectedUnitIds;
            if (std::find(targets.begin(), targets.end(), id) == targets.end()) targets = {id};
            std::vector<UnitID> duplicates;
            auto& units = m_trackManager->getUnitManager();
            for (const UnitID source : targets) {
                const UnitID newId = units.duplicateUnit(source);
                if (newId == 0) continue;
                if (const auto* unit = units.getUnit(newId)) {
                    const std::string destinationName = unit->name.empty() ? "Mixer Channel" : unit->name;
                    routeUnitToFirstFreeMixerChannel(*m_trackManager, newId, destinationName, unit->color);
                }
                duplicates.push_back(newId);
            }
            if (duplicates.empty()) return;
            m_selectedUnitIds = duplicates;
            m_selectedUnitId = duplicates.back();
            m_unitSelectionAnchor = m_selectedUnitId;
            m_selectionKind = SelectionKind::Units;
            m_selectedPatternIds.clear();
            m_patternSelectionAnchor = 0;
            m_scenes.setSelectedPatterns({});
            if (m_onSelectedUnitChanged) m_onSelectedUnitChanged(m_selectedUnitId);
            refreshUnits();
        });
        row->setHasMultipleSelection([this]() { return m_selectedUnitIds.size() > 1; });
        row->setGetSelectedUnitIds([this]() { return m_selectedUnitIds; });
        row->setOnMoveSelectedToGroup([this](UnitID clicked, UnitGroup group) {
            if (!m_trackManager) return;
            std::vector<UnitID> targets = m_selectedUnitIds;
            if (std::find(targets.begin(), targets.end(), clicked) == targets.end()) targets = {clicked};
            auto command = std::make_shared<SetUnitsGroupCommand>(m_trackManager->getUnitManager(), targets, group);
            m_trackManager->getCommandHistory().pushAndExecute(command);
            refreshUnits();
        });

        m_listContainer->addChild(row);
        m_unitRows.push_back(row);
    }
    const size_t rowsBeforeThisRefresh = m_lastRowCount;
    // One or two added (not a project or kit loading): the new row is revealed below, once the rack has laid it out.
    const bool rowsAdded = rowsBeforeThisRefresh > 0 && m_unitRows.size() > rowsBeforeThisRefresh &&
                           m_unitRows.size() - rowsBeforeThisRefresh <= 2;
    m_lastRowCount = m_unitRows.size();
    // Add "Add Unit" button
    m_addUnitBtn = std::make_shared<NUIButton>("+ Add a sound");
    // The board's quiet add row: no fill or outline at rest, muted text, a surface wash under the pointer.
    m_addUnitBtn->setStyle(NUIButton::Style::Text); m_addUnitBtn->setBackgroundColor(theme.getColor("surfaceTertiary").withAlpha(0.0f));
    m_addUnitBtn->setHoverColor(theme.getColor("surfaceTertiary"));
    m_addUnitBtn->setPressedColor(theme.getColor("surfaceRaised")); m_addUnitBtn->setTextColor(theme.getColor("textMuted"));
    m_addUnitBtn->setBorderEnabled(false); m_addUnitBtn->setCornerRadius(6.0f); m_addUnitBtn->setFontSize(12.0f);
    m_addUnitBtn->setOnClick([this]() { onAddUnit(); });
    m_listContainer->addChild(m_addUnitBtn);
    
    layoutUnits();
    if (rowsAdded) revealRowsFrom(rowsBeforeThisRefresh);
    scrollGridBy(0.0f); // Re-clamp the shared scroll for the (possibly new) loop length
    syncRowSelection();
    if (m_onPreferredHeightChanged) {
        const float preferredHeight = getTitleBarHeight() + 112.0f +
                                      m_rack.contentHeight + kArsenalListBottomPadding;
        m_onPreferredHeightChanged(preferredHeight);
    }
    if (shouldRestoreDropTargets) registerDropTargets(true);
    if (auto parent = getParent()) parent->repaint();
}

void ArsenalPanel::onAddUnit() {
    m_showUnitTypePicker = !m_showUnitTypePicker;
    if (m_addUnitBtn) m_addUnitBtn->setText(m_showUnitTypePicker ? "CLOSE" : "+ Add a sound");
    repaint();
}

void ArsenalPanel::createUnitOfType(UnitType type, const std::string& nameOverride) {
    if (!m_trackManager) return;
    std::string name = nameOverride;
    if (name.empty()) {
        // The lowest free number for this kind, so a delete in the middle never causes a repeated name.
        auto& units = m_trackManager->getUnitManager();
        std::vector<std::string> existing;
        for (const UnitID id : units.getAllUnitIDs()) {
            if (const auto* unit = units.getUnit(id)) existing.push_back(unit->name);
        }
        name = ArsenalUnitNaming::nextUnitName(type == UnitType::Sampler ? "Sampler " :
                                                type == UnitType::PitchedSampler ? "808 " :
                                                type == UnitType::Instrument ? "MIDI " : "Audio ", existing);
    }

    auto& history = m_trackManager->getCommandHistory();
    auto transaction = std::make_shared<CommandTransaction>("Create Arsenal Unit");
    auto add = std::make_shared<AddUnitCommand>(m_trackManager->getUnitManager(), name, type);
    add->execute();
    const UnitID created = add->getCreatedUnitId();
    if (created == 0) return;

    auto route = std::make_shared<AssignUnitToFirstFreeMixerChannelCommand>(
        *m_trackManager, created, name.empty() ? "Mixer Channel" : name,
        m_trackManager->getUnitManager().getUnit(created)->color);
    route->execute();
    if (!route->isUndoable()) {
        add->undo();
        return;
    }

    transaction->add(add);
    transaction->add(route);
    transaction->markExecuted();
    history.pushExecuted(transaction);

    m_selectedUnitId = created;
    m_selectedUnitIds = {created};
    m_unitSelectionAnchor = created;
    m_selectionKind = SelectionKind::Units;
    m_selectedPatternIds.clear();
    m_patternSelectionAnchor = 0;
    m_scenes.setSelectedPatterns({});
    if (m_onSelectedUnitChanged) m_onSelectedUnitChanged(m_selectedUnitId);
    m_showUnitTypePicker = false;
    if (m_addUnitBtn) m_addUnitBtn->setText("+ Add a sound");
    refreshUnits();
    scrollUnitIntoView(created); // the new row, and the add line under it, in view
    if (m_onUnitAdded) m_onUnitAdded(created);
}

void ArsenalPanel::scrollUnitIntoView(UnitID id) {
    const float contentTop = m_progressHeaderRect.bottom() + 8.0f;
    const float viewH = std::max(0.0f, m_listViewportRect.bottom() - contentTop);
    for (size_t i = 0; i < m_rack.items.size(); ++i) {
        const auto& item = m_rack.items[i];
        if (item.kind != Aestra::ArsenalRackItem::Kind::Row || !m_unitRows[item.rowIndex] || m_unitRows[item.rowIndex]->getUnitId() != id) continue;
        // The last row carries the add line with it: that line is the next thing the user reaches for.
        const bool last = i + 1 == m_rack.items.size();
        const float bottom = last ? m_rack.contentHeight : item.y + item.h;
        m_targetScrollY = Aestra::ArsenalScrollIntoView::scrollToShow(m_scrollY, viewH, item.y, bottom, 6.0f, m_rack.contentHeight);
        m_scrollY = m_targetScrollY; // no glide: the row is there when the user looks
        layoutUnits();
        repaint();
        return;
    }
}

bool ArsenalPanel::isUnitEmpty(UnitID id) const {
    if (!m_trackManager) return false;
    const auto* u = m_trackManager->getUnitManager().getUnit(id);
    if (!u) return false;
    using Kind = Aestra::ArsenalEmptyNotice::Kind;
    const Kind kind = u->type == UnitType::Sampler ? Kind::Sampler : u->type == UnitType::PitchedSampler ? Kind::PitchedSampler :
                      u->type == UnitType::Instrument ? Kind::Instrument : Kind::Audio;
    return Aestra::ArsenalEmptyNotice::isEmpty({kind, !u->audioClipPath.empty(), u->plugin != nullptr});
}

std::vector<UnitID> ArsenalPanel::emptyUnits(bool withStepsOnly) const {
    std::vector<UnitID> out;
    if (!m_trackManager) return out;
    const auto* pattern = m_activePatternID.isValid() ? m_trackManager->getPatternManager().getPattern(m_activePatternID) : nullptr;
    const auto* midi = pattern && pattern->isMidi() ? &std::get<MidiPayload>(pattern->payload) : nullptr;
    for (const UnitID id : m_trackManager->getUnitManager().getAllUnitIDs()) {
        if (!isUnitEmpty(id)) continue;
        if (withStepsOnly && (!midi || std::none_of(midi->notes.begin(), midi->notes.end(), [id](const MidiNote& n) { return n.unitId == id; }))) continue;
        out.push_back(id);
    }
    return out;
}

void ArsenalPanel::openSoundTypePicker() {
    m_showUnitTypePicker = true;
    if (m_addUnitBtn) m_addUnitBtn->setText("CLOSE");
    repaint();
}

void ArsenalPanel::setKeepClear(const NUIRect& rect) {
    if (rect.x == m_keepClear.x && rect.y == m_keepClear.y && rect.width == m_keepClear.width && rect.height == m_keepClear.height) return;
    m_keepClear = rect;
    layoutUnits();
    repaint();
}

bool ArsenalPanel::removeSelectedUnit() {
    return removeSelectedUnits();
}

bool ArsenalPanel::removeSelectedUnits() {
    if (!m_trackManager) return false;

    auto& unitMgr = m_trackManager->getUnitManager();
    const auto unitIDs = unitMgr.getAllUnitIDs();
    std::vector<UnitID> targets = m_selectedUnitIds;
    if (targets.empty() && m_selectedUnitId != 0) targets.push_back(m_selectedUnitId);
    targets.erase(std::remove_if(targets.begin(), targets.end(), [&](UnitID id) {
        return std::find(unitIDs.begin(), unitIDs.end(), id) == unitIDs.end();
    }), targets.end());
    if (targets.empty()) return false;

    std::sort(targets.begin(), targets.end(), [&](UnitID a, UnitID b) {
        return std::find(unitIDs.begin(), unitIDs.end(), a) < std::find(unitIDs.begin(), unitIDs.end(), b);
    });

    size_t preferredIndex = unitIDs.size();
    for (const UnitID id : targets) {
        const auto it = std::find(unitIDs.begin(), unitIDs.end(), id);
        if (it != unitIDs.end()) preferredIndex = std::min(preferredIndex, static_cast<size_t>(std::distance(unitIDs.begin(), it)));
    }

    auto transaction = std::make_shared<CommandTransaction>("Delete Arsenal Unit(s)");
    std::vector<std::shared_ptr<DeleteUnitCommand>> commands;
    commands.reserve(targets.size());
    for (const UnitID id : targets) {
        const auto it = std::find(unitIDs.begin(), unitIDs.end(), id);
        const size_t index = static_cast<size_t>(std::distance(unitIDs.begin(), it));
        commands.push_back(std::make_shared<DeleteUnitCommand>(*m_trackManager, id, index));
    }

    for (auto& command : commands) {
        command->execute();
        if (!command->isUndoable()) {
            for (auto it = commands.rbegin(); it != commands.rend(); ++it) {
                if ((*it)->isUndoable()) (*it)->undo();
            }
            return false;
        }
        transaction->add(command);
    }
    transaction->markExecuted();
    m_trackManager->getCommandHistory().pushExecuted(transaction);

    const auto remaining = unitMgr.getAllUnitIDs();
    m_selectedUnitIds.clear();
    if (remaining.empty()) {
        m_selectedUnitId = 0;
        m_unitSelectionAnchor = 0;
    } else {
        const size_t index = std::min(preferredIndex, remaining.size() - 1);
        m_selectedUnitId = remaining[index];
        m_selectedUnitIds = {m_selectedUnitId};
        m_unitSelectionAnchor = m_selectedUnitId;
    }

    refreshUnits();
    if (m_onSelectedUnitChanged && m_selectedUnitId != 0) m_onSelectedUnitChanged(m_selectedUnitId);
    if (m_activePatternID.isValid() && m_onPatternEdited) m_onPatternEdited(m_activePatternID);
    Log::info("[Arsenal] Removed " + std::to_string(targets.size()) + " unit(s)");
    return true;
}
void ArsenalPanel::handleUnitSelection(UnitID unitId, NUIModifiers modifiers) {
    if (!m_trackManager || unitId == 0) return;
    m_selectionKind = SelectionKind::Units;
    m_selectedPatternIds.clear();
    m_patternSelectionAnchor = 0;
    m_scenes.setSelectedPatterns({});
    const auto ids = m_trackManager->getUnitManager().getAllUnitIDs();
    const auto clicked = std::find(ids.begin(), ids.end(), unitId);
    if (clicked == ids.end()) return;

    const bool shift = modifiers & NUIModifiers::Shift;
    const bool ctrl = modifiers & NUIModifiers::Ctrl;

    if (shift && m_unitSelectionAnchor != 0) {
        const auto anchor = std::find(ids.begin(), ids.end(), m_unitSelectionAnchor);
        if (anchor != ids.end()) {
            const size_t a = static_cast<size_t>(std::distance(ids.begin(), anchor));
            const size_t b = static_cast<size_t>(std::distance(ids.begin(), clicked));
            const size_t lo = std::min(a, b), hi = std::max(a, b);
            m_selectedUnitIds.assign(ids.begin() + static_cast<std::ptrdiff_t>(lo),
                                     ids.begin() + static_cast<std::ptrdiff_t>(hi + 1));
        } else {
            m_selectedUnitIds = {unitId};
        }
    } else if (ctrl) {
        const auto selected = std::find(m_selectedUnitIds.begin(), m_selectedUnitIds.end(), unitId);
        if (selected != m_selectedUnitIds.end()) {
            if (m_selectedUnitIds.size() > 1) m_selectedUnitIds.erase(selected);
        } else {
            m_selectedUnitIds.push_back(unitId);
        }
        m_unitSelectionAnchor = unitId;
    } else {
        m_selectedUnitIds = {unitId};
        m_unitSelectionAnchor = unitId;
    }

    if (std::find(m_selectedUnitIds.begin(), m_selectedUnitIds.end(), unitId) != m_selectedUnitIds.end()) {
        m_selectedUnitId = unitId;
    } else if (!m_selectedUnitIds.empty()) {
        m_selectedUnitId = m_selectedUnitIds.front();
    }
    syncRowSelection();
    if (m_onSelectedUnitChanged && m_selectedUnitId != 0) m_onSelectedUnitChanged(m_selectedUnitId);
    repaint();
}

void ArsenalPanel::syncRowSelection() {
    for (auto& row : m_unitRows) {
        if (row) {
            row->setSelected(std::find(m_selectedUnitIds.begin(), m_selectedUnitIds.end(), row->getUnitId()) !=
                             m_selectedUnitIds.end());
        }
    }
}

void ArsenalPanel::removeUnitNotes(UnitID unitId) {
    if (!m_trackManager || unitId == 0) {
        return;
    }

    auto patterns = m_trackManager->getPatternManager().getAllPatterns();
    for (const auto& pattern : patterns) {
        if (!pattern || !pattern->isMidi()) {
            continue;
        }

        auto& midi = std::get<MidiPayload>(pattern->payload);
        midi.notes.erase(
            std::remove_if(
                midi.notes.begin(),
                midi.notes.end(),
                [unitId](const MidiNote& note) { return note.unitId == unitId; }),
            midi.notes.end());
    }
}

void ArsenalPanel::handlePatternSelection(uint64_t patternId, NUIModifiers modifiers) {
    if (!m_trackManager || patternId == 0) return;
    m_selectionKind = SelectionKind::Patterns;
    m_selectedUnitIds.clear();
    m_unitSelectionAnchor = 0;
    m_selectedUnitId = 0;
    m_selectionUnitId = 0;
    m_selectedSteps.clear();
    for (const auto& row : m_unitRows) if (row) row->setStepSelection({});
    syncRowSelection();
    const auto scenes = m_scenes.scenes();
    const auto clicked = std::find_if(scenes.begin(), scenes.end(), [patternId](const auto& s) { return s.id == patternId; });
    if (clicked == scenes.end()) return;

    const bool shift = modifiers & NUIModifiers::Shift;
    const bool ctrl = modifiers & NUIModifiers::Ctrl;

    if (shift && m_patternSelectionAnchor != 0) {
        const auto anchor = std::find_if(scenes.begin(), scenes.end(), [&](const auto& s) {
            return s.id == m_patternSelectionAnchor;
        });
        if (anchor != scenes.end()) {
            const size_t a = static_cast<size_t>(std::distance(scenes.begin(), anchor));
            const size_t b = static_cast<size_t>(std::distance(scenes.begin(), clicked));
            const size_t lo = std::min(a, b), hi = std::max(a, b);
            m_selectedPatternIds.clear();
            for (size_t i = lo; i <= hi; ++i) m_selectedPatternIds.push_back(scenes[i].id);
        } else {
            m_selectedPatternIds = {patternId};
        }
    } else if (ctrl) {
        const auto it = std::find(m_selectedPatternIds.begin(), m_selectedPatternIds.end(), patternId);
        if (it != m_selectedPatternIds.end()) {
            if (m_selectedPatternIds.size() > 1) m_selectedPatternIds.erase(it);
        } else {
            m_selectedPatternIds.push_back(patternId);
        }
        m_patternSelectionAnchor = patternId;
    } else {
        m_selectedPatternIds = {patternId};
        m_patternSelectionAnchor = patternId;
    }

    m_scenes.setSelectedPatterns(m_selectedPatternIds);
    setActivePattern(PatternID{patternId});
    repaint();
}

bool ArsenalPanel::removeSelectedPatterns() {
    if (!m_trackManager || m_selectedPatternIds.empty()) return false;

    auto& patterns = m_trackManager->getPatternManager();
    const auto scenesBeforeDelete = m_scenes.scenes();
    const uint64_t activeBeforeDelete = m_activePatternID.value;
    const auto allPatterns = patterns.getAllPatterns();
    const size_t midiCount = std::count_if(allPatterns.begin(), allPatterns.end(),
        [](const auto& p) { return p && p->isMidi(); });

    std::vector<uint64_t> targets;
    for (const uint64_t id : m_selectedPatternIds) {
        const auto* pattern = patterns.getPattern(PatternID{id});
        if (!pattern || !pattern->isMidi()) continue;
        if (m_trackManager->getPlaylistModel().isPatternUsed(PatternID{id})) continue;
        targets.push_back(id);
    }
    if (targets.empty()) return false;

    const size_t keepAtLeast = 1;
    if (targets.size() >= midiCount && midiCount <= keepAtLeast) return false;
    if (midiCount - targets.size() < keepAtLeast) targets.resize(midiCount - keepAtLeast);

    auto transaction = std::make_shared<CommandTransaction>("Delete Arsenal Pattern(s)");
    std::vector<std::shared_ptr<DeletePatternCommand>> commands;
    commands.reserve(targets.size());
    for (const uint64_t id : targets)
        commands.push_back(std::make_shared<DeletePatternCommand>(patterns, PatternID{id}));

    for (auto& command : commands) {
        command->execute();
        if (!command->isUndoable()) {
            for (auto it = commands.rbegin(); it != commands.rend(); ++it)
                if ((*it)->isUndoable()) (*it)->undo();
            return false;
        }
        transaction->add(command);
    }
    transaction->markExecuted();
    m_trackManager->getCommandHistory().pushExecuted(transaction);

    const auto remaining = patterns.getAllPatterns();
    const auto isRemainingMidi = [&patterns](uint64_t id) {
        const auto* pattern = patterns.getPattern(PatternID{id});
        return pattern && pattern->isMidi();
    };
    m_selectedPatternIds.erase(
        std::remove_if(m_selectedPatternIds.begin(), m_selectedPatternIds.end(),
                       [&](uint64_t id) { return !isRemainingMidi(id); }),
        m_selectedPatternIds.end());

    PatternID next = isRemainingMidi(activeBeforeDelete) ? PatternID{activeBeforeDelete} : PatternID{};
    if (!next.isValid() && !m_selectedPatternIds.empty()) next = PatternID{m_selectedPatternIds.front()};
    if (!next.isValid()) {
        const auto oldActive = std::find_if(scenesBeforeDelete.begin(), scenesBeforeDelete.end(),
                                            [activeBeforeDelete](const auto& scene) {
                                                return scene.id == activeBeforeDelete;
                                            });
        if (oldActive != scenesBeforeDelete.end()) {
            for (auto it = std::next(oldActive); it != scenesBeforeDelete.end(); ++it) {
                if (isRemainingMidi(it->id)) { next = PatternID{it->id}; break; }
            }
            if (!next.isValid()) {
                auto it = oldActive;
                while (it != scenesBeforeDelete.begin()) {
                    --it;
                    if (isRemainingMidi(it->id)) { next = PatternID{it->id}; break; }
                }
            }
        }
    }
    if (!next.isValid()) {
        uint64_t lowestId = std::numeric_limits<uint64_t>::max();
        for (const auto& pattern : remaining)
            if (pattern && pattern->isMidi()) lowestId = std::min(lowestId, pattern->id.value);
        if (lowestId != std::numeric_limits<uint64_t>::max()) next = PatternID{lowestId};
    }
    m_activePatternID = next;
    m_patternSelectionAnchor = m_selectedPatternIds.empty() ? 0 : m_selectedPatternIds.back();
    if (m_selectedPatternIds.empty() && next.isValid()) {
        m_selectedPatternIds = {next.value};
        m_patternSelectionAnchor = next.value;
    }
    m_scenes.setSelectedPatterns(m_selectedPatternIds);
    if (next.isValid()) m_trackManager->preparePatternForArsenal(next);
    refreshUnits();
    if (m_patternBrowser) m_patternBrowser->refreshPatterns();
    if (m_onActivePatternChanged && next.isValid()) m_onActivePatternChanged(next);
    repaint();
    return true;
}

bool ArsenalPanel::confirmDeleteSelection() {
    if (!m_onConfirmDelete) return false;
    const bool patterns = m_selectionKind == SelectionKind::Patterns && !m_selectedPatternIds.empty();
    const bool units = !patterns && !m_selectedUnitIds.empty();
    if (!patterns && !units) return false;
    const size_t count = patterns ? m_selectedPatternIds.size() : m_selectedUnitIds.size();
    const std::string noun = patterns ? (count == 1 ? "pattern" : "patterns") : (count == 1 ? "unit" : "units");
    m_onConfirmDelete("Delete " + noun + "?",
        "Delete " + std::to_string(count) + " selected " + noun + "? This can be undone.", "Delete",
        [this, patterns](bool confirmed) {
            if (!confirmed) return;
            if (patterns) removeSelectedPatterns();
            else removeSelectedUnits();
        });
    return true;
}

void ArsenalPanel::setActivePattern(PatternID patternId) {
    if (m_activePatternID == patternId) return;
    m_activePatternID = patternId;
    
    // [FIX] Pre-load pattern so Global Play button works immediately
    if (m_trackManager) {
        m_trackManager->preparePatternForArsenal(m_activePatternID);
    }
    
    refreshUnits(); // Rebuild UI with new pattern context
    if (m_onActivePatternChanged) {
        m_onActivePatternChanged(m_activePatternID);
    }
}

void ArsenalPanel::setSelectedUnit(UnitID unitId) {
    if (!m_trackManager || unitId == 0 || m_selectedUnitId == unitId) {
        return;
    }

    const auto unitIDs = m_trackManager->getUnitManager().getAllUnitIDs();
    if (std::find(unitIDs.begin(), unitIDs.end(), unitId) == unitIDs.end()) {
        return;
    }

    m_selectedUnitId = unitId;
    m_selectedUnitIds = {unitId};
    m_unitSelectionAnchor = unitId;
    m_selectionKind = SelectionKind::Units;
    m_selectedPatternIds.clear();
    m_patternSelectionAnchor = 0;
    m_scenes.setSelectedPatterns({});
    syncRowSelection();
    if (m_onSelectedUnitChanged) {
        m_onSelectedUnitChanged(m_selectedUnitId);
    }
    repaint();
}

void ArsenalPanel::setStepCount(int count) {
    if (count != 16 && count != 32 && count != 64) {
        count = 16; // Default to 16 if invalid
    }
    m_stepCount = count;
    
    // Update all unit rows
    for (auto& row : m_unitRows) {
        if (row) {
            row->setStepCount(count);
        }
    }
    
    repaint();
}

void ArsenalPanel::ensureDefaultUnit() {
    auto& unitMgr = m_trackManager->getUnitManager();
    if (unitMgr.getUnitCount() != 0) return;
    const UnitID defaultUnit = unitMgr.createUnit("Sampler 1", UnitType::Sampler);
    unitMgr.setUnitEnabled(defaultUnit, true);
    if (const auto* unit = unitMgr.getUnit(defaultUnit)) // bootstrap routing belongs to the pristine project, not to edit history
        routeUnitToFirstFreeMixerChannel(*m_trackManager, defaultUnit, unit->name.empty() ? "Mixer Channel" : unit->name, unit->color, true);
}

void ArsenalPanel::ensureDefaultPattern() {
    if (!m_trackManager) return;
    auto& pm = m_trackManager->getPatternManager();
    
    // Check if Pattern 1 exists
    auto patterns = pm.getAllPatterns();
    for (const auto& p : patterns) {
        if (p->name == "Pattern 1") {
            m_activePatternID = p->id;
            // [FIX] Pre-load pattern
            if (m_trackManager) {
                m_trackManager->preparePatternForArsenal(m_activePatternID);
            }
            if (m_onActivePatternChanged) {
                m_onActivePatternChanged(m_activePatternID);
            }
            return;
        }
    }
    
    // Create Pattern 1 if it doesn't exist
    Aestra::Audio::MidiPayload empty;
    m_activePatternID = pm.createMidiPattern("Pattern 1", 8.0, empty);
    
    // [FIX] Pre-load pattern
    if (m_trackManager) {
        m_trackManager->preparePatternForArsenal(m_activePatternID);
    }
    if (m_onActivePatternChanged) {
        m_onActivePatternChanged(m_activePatternID);
    }
    
    // Refresh Pattern Browser to show Pattern 1
    if (m_patternBrowser) {
        m_patternBrowser->refreshPatterns();
    }
}

void ArsenalPanel::loadKitFromFolder(const std::string& folder) {
    if (folder.empty()) return; // picker cancelled
    // Choosing a kit is a browsing action, not a musical edit. Never manufacture units,
    // samples or patterns merely because a folder was selected.
    if (m_onKitFolderSelected) {
        m_onKitFolderSelected(folder);
    }
}

void ArsenalPanel::onRender(NUIRenderer& renderer) {
    WindowPanel::onRender(renderer);
    drawCommandHeader(renderer);
    if (m_trackManager && m_listContainer && isVisible()) {
        if (m_trackManager->getUnitManager().getAllUnitIDs().size() != m_unitRows.size()) refreshUnits(); // units added or removed elsewhere (Muse, undo)
        m_scenes.setSelectedPatterns(m_selectedPatternIds);
        m_scenes.setSwingTargets(m_selectedUnitIds);
        m_scenes.refresh(m_trackManager->getPatternManager(), m_activePatternID.value, m_sceneRect, ArsenalSceneStrip::quietDefaults(*m_trackManager));
        m_scenes.draw(renderer); m_sceneMenu.draw(renderer);
    }
    if (m_listContainer && isVisible()) drawProgressHeader(renderer, m_progressHeaderRect);
    if (m_listContainer && isVisible()) Aestra::drawArsenalRackHeaders(renderer, m_rack, m_listViewportRect, m_progressHeaderRect.bottom() + 8.0f - m_scrollY);
    if (m_listContainer && isVisible()) { if (m_trackManager) m_kitCard.refreshOffer(m_trackManager->getUnitManager(), m_unitRows); m_kitCard.draw(renderer); }
    if (m_listContainer && isVisible()) m_lanes.draw(renderer, m_rack, m_unitRows, m_trackManager.get(), m_activePatternID, m_listViewportRect);

    renderDragPreview(renderer); // the drag-hover ghost draws above the panel surfaces

    // The custom header surfaces are drawn after WindowPanel's child pass.
    if (m_addUnitBtn) m_addUnitBtn->onRender(renderer);

    if (m_showUnitTypePicker) {
        drawUnitTypePicker(renderer);
    }

    // The color picker is a tree child now: WindowPanel's child pass draws
    // it (inline off-root, via the root overlay pass on screen).
}

void ArsenalPanel::drawCommandHeader(NUIRenderer& renderer) {
    if (!m_listContainer || m_commandHeaderRect.width <= 0.0f) return;
    auto& theme = NUIThemeManager::getInstance();
    // One flat band: the scenes on the left, the view toggle on the right (the Arsenal mock).
    renderer.fillRect(m_commandHeaderRect, theme.getColor("backgroundPrimary"));
    renderer.fillRect({m_commandHeaderRect.x, m_commandHeaderRect.bottom() - 1.0f, m_commandHeaderRect.width, 1.0f}, theme.getColor("border").withAlpha(0.6f));
    Aestra::drawArsenalFitToggle(renderer, m_fitToggleRect, m_fitModeRect, m_scrollModeRect, m_fitToWidth, m_fitHover, m_fitIndicator.position());
}

void ArsenalPanel::layoutUnits() {
    if (!m_listContainer) return;
    
    NUIRect bounds = m_listContainer->getBounds();
    m_bottomInset = m_keepClear.width > 0.0f
        ? Aestra::ArsenalEmptyNotice::bottomInset(bounds.bottom() - 6.0f, m_keepClear.y,
                                                  m_keepClear.x < bounds.right() && m_keepClear.right() > bounds.x, 8.0f)
        : 0.0f;
    const float horizontalPadding = 8.0f;
    const float width = std::max(0.0f, bounds.width - horizontalPadding * 2.0f);
    const float startX = bounds.x + horizontalPadding;
    m_commandHeaderRect = {startX, bounds.y, width, COMMAND_HEADER_HEIGHT};
    const auto fit = Aestra::ArsenalResponsive::fitFor(bounds.width); // 108 wide, or the two minimum hit areas when the panel is narrow
    constexpr float buttonH = 30.0f; const float fitW = fit.width, fitHalfW = fit.fitHalf;
    const float buttonY = m_commandHeaderRect.y + (m_commandHeaderRect.height - buttonH) * 0.5f;
    m_fitToggleRect = {m_commandHeaderRect.right() - 16.0f - fitW, buttonY, fitW, buttonH};
    m_fitModeRect = {m_fitToggleRect.x, m_fitToggleRect.y, fitHalfW, m_fitToggleRect.height}; m_scrollModeRect = {m_fitModeRect.right(), m_fitToggleRect.y, fitW - fitHalfW, m_fitToggleRect.height};
    m_sceneRect = {startX + 16.0f, m_commandHeaderRect.y + 10.0f, Aestra::ArsenalResponsive::sceneStripWidth(width, bounds.width), Aestra::ArsenalSceneStrip::kHeight};
    m_progressHeaderRect = {startX, m_commandHeaderRect.bottom() + 6.0f, width, PROGRESS_HEADER_HEIGHT};
    const float rackTop = m_progressHeaderRect.bottom() + 8.0f - m_scrollY;

    // Rows may only draw / take clicks between the progress header and the
    // panel bottom; anything scrolled past that is clipped by the row itself.
    const float viewportTop = m_progressHeaderRect.bottom() + 4.0f;
    const float viewportBottom = bounds.bottom() - 6.0f - m_bottomInset; // a toast may hold the bottom of the list clear
    m_listViewportRect = {startX, viewportTop, width, std::max(0.0f, viewportBottom - viewportTop)};

    // Units sit under Drums / Synth / Audio headers (FD-27): one layout answers rows, scroll and drops.
    std::vector<Aestra::Audio::UnitGroup> groups;
    std::vector<float> extras; // an open row adds its lanes' height
    for (auto& row : m_unitRows) {
        const auto* unit = row && m_trackManager ? m_trackManager->getUnitManager().getUnit(row->getUnitId()) : nullptr;
        groups.push_back(unit ? unit->group : Aestra::Audio::UnitGroup::Unknown);
        extras.push_back(unit ? m_lanes.extraFor(*m_trackManager, row->getUnitId()) : 0.0f);
    }
    m_rack = Aestra::ArsenalRackLayout::compute(groups, extras);
    // The kit offer: the full card while the rack is empty; once any row exists it folds into one line under the last row
    // ("+ Add a sound" at the left, the kit offer at the right) and reserves only that line's height.
    if (Aestra::ArsenalKitCard::modeFor(m_unitRows.size()) == Aestra::ArsenalKitCard::Mode::Folded) {
        const NUIRect slot{startX, rackTop + m_rack.contentHeight, width, Aestra::ArsenalKitCard::kFoldedReserve};
        m_kitCard.placeFolded(slot.y + 8.0f >= m_progressHeaderRect.bottom() && slot.bottom() <= bounds.bottom() - m_bottomInset, slot, !m_trackManager || Aestra::ArsenalKit::offersKitFor(m_trackManager->getUnitManager(), m_unitRows)); // "Start with a kit" goes once any unit has a sample
        m_addUnitButtonRect = m_kitCard.addRect(); m_rack.contentHeight += Aestra::ArsenalKitCard::kFoldedReserve + kArsenalDropFloor; // then a row's worth of open floor to drop a sound into
    } else {
        m_kitCard.place(m_trackManager != nullptr, {startX, rackTop + m_rack.contentHeight, width, Aestra::ArsenalKitCard::kReserve}); if (m_kitCard.shown()) m_rack.contentHeight += Aestra::ArsenalKitCard::kReserve; // empty state: a kit card under the rows
        m_addUnitButtonRect = {startX + 16.0f, rackTop + m_rack.contentHeight + 8.0f, 112.0f, 32.0f}; m_rack.contentHeight += 48.0f + kArsenalDropFloor; // "Add unit" ends the rack (the mock), then open floor to drop into
    }
    if (m_addUnitBtn) { m_addUnitBtn->setBounds(m_addUnitButtonRect); m_addUnitBtn->setVisible(m_addUnitButtonRect.y >= m_progressHeaderRect.bottom() && m_addUnitButtonRect.bottom() <= bounds.bottom() - m_bottomInset); }
    for (const auto& item : m_rack.items) {
        if (item.kind != Aestra::ArsenalRackItem::Kind::Row || !m_unitRows[item.rowIndex]) continue;
        m_unitRows[item.rowIndex]->setBounds(NUIRect(startX, rackTop + item.y, width, item.h));
        m_unitRows[item.rowIndex]->setViewport(m_listViewportRect);
    }
}

// A row's bottom sits at (progress header bottom + 8 - scroll + item.y + item.h): the scroll that
// brings the lowest added row to the bottom of the viewport, and never less than where we are.
void ArsenalPanel::revealRowsFrom(size_t firstNewRow) {
    if (!m_listContainer) return;
    float lowestNewRowBottom = 0.0f;
    bool found = false;
    for (const auto& item : m_rack.items) {
        if (item.kind != Aestra::ArsenalRackItem::Kind::Row || item.rowIndex < firstNewRow) continue;
        lowestNewRowBottom = std::max(lowestNewRowBottom, item.y + item.h);
        found = true;
    }
    if (!found) return;
    const float roomBelowHeader = m_listViewportRect.bottom() - (m_progressHeaderRect.bottom() + 8.0f);
    m_targetScrollY = std::max(m_targetScrollY, lowestNewRowBottom - roomBelowHeader);
}

void ArsenalPanel::onResize(int width, int height) {
    // Custom resize logic is now handled by the WindowPanel base class.
    // We only need to ensure our internal content (m_listContainer) is laid out.
    WindowPanel::onResize(width, height); // Call base class first
    layoutUnits(); // Layout units within the content area
}

float ArsenalPanel::maxScrollY() const {
    const float reservedHeight = COMMAND_HEADER_HEIGHT + PROGRESS_HEADER_HEIGHT + 24.0f;
    const float viewportHeight = std::max(0.0f,
        (m_listContainer ? m_listContainer->getBounds().height : 0.0f) - reservedHeight - m_bottomInset);
    return std::max(0.0f, m_rack.contentHeight + kArsenalListBottomPadding - viewportHeight);
}

void ArsenalPanel::onUpdate(double dt) {
    WindowPanel::onUpdate(dt);
    if (m_fitIndicator.sync(m_fitToWidth ? 0.0f : 1.0f, dt, AestraUI::NUISegmentedControl::kIndicatorSpeed)) repaint();
    if (auto folder = m_kitPicker.takeResult()) loadKitFromFolder(*folder); // the kit picker closed
    const float maxScroll = maxScrollY();
    m_targetScrollY = safeClampPanelScroll(m_targetScrollY, maxScroll);
    m_scrollY = safeClampPanelScroll(m_scrollY, maxScroll);
    const float delta = m_targetScrollY - m_scrollY;
    if (std::abs(delta) > 0.1f) {
        const float ease = 1.0f - std::exp(-static_cast<float>(dt) * 18.0f);
        m_scrollY += delta * ease;
        m_scrollY = safeClampPanelScroll(m_scrollY, maxScroll);
        layoutUnits();
    } else if (std::abs(delta) > 0.0f) {
        m_scrollY = m_targetScrollY;
        layoutUnits();
    }

    // Interaction-only scroll affordance: fade the quiet thumb out ~1.2s
    // after the last user scroll (drawProgressHeader renders it).
    if (m_scrollIndicatorAlpha > 0.01f) {
        const double ageSec =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - m_lastUserGridScroll).count();
        const float next = std::max(0.0f, 1.0f - static_cast<float>(ageSec / 1.2));
        if (next != m_scrollIndicatorAlpha) {
            m_scrollIndicatorAlpha = next;
            if (auto parent = getParent()) {
                parent->repaint();
            } else {
                repaint();
            }
        }
    } else {
        m_scrollIndicatorAlpha = 0.0f;
    }

    followGridPlayhead();
}

void ArsenalPanel::registerDropTargets(bool reorder) {
    auto self = weak_from_this().lock();
    if (!self) {
        return;
    }

    auto dropTarget = std::dynamic_pointer_cast<AestraUI::IDropTarget>(self);
    if (!dropTarget) {
        return;
    }

    if (reorder || m_dropTargetRegistered) {
        AestraUI::NUIDragDropManager::getInstance().unregisterDropTarget(this);
        for (const auto& row : m_unitRows) {
            if (row) {
                AestraUI::NUIDragDropManager::getInstance().unregisterDropTarget(row.get());
            }
        }
    }

    if (!m_dropTargetRegistered || reorder) {
        AestraUI::NUIDragDropManager::getInstance().registerDropTarget(dropTarget);
        for (const auto& row : m_unitRows) {
            if (row) {
                AestraUI::NUIDragDropManager::getInstance().registerDropTarget(row);
            }
        }
        m_dropTargetRegistered = true;
    }
}

void ArsenalPanel::unregisterDropTargets() {
    AestraUI::NUIDragDropManager::getInstance().unregisterDropTarget(this);
    for (const auto& row : m_unitRows) {
        if (row) {
            AestraUI::NUIDragDropManager::getInstance().unregisterDropTarget(row.get());
        }
    }
    m_dropTargetRegistered = false;
}

// === Pattern Progress Visualization ===

// Header scrubbing (#831): the progress header maps the full pattern length
// across the strip right of the control block — the exact geometry
// drawProgressHeader uses, duplicated here so click position == playhead beat.
double ArsenalPanel::headerLengthBeats() const {
    double lengthBeats = static_cast<double>(m_stepCount) * 0.25;
    if (m_trackManager && m_activePatternID.isValid()) {
        if (const auto* pattern = m_trackManager->getPatternManager().getPattern(m_activePatternID)) {
            lengthBeats = std::max(lengthBeats, pattern->lengthBeats);
        }
    }
    return lengthBeats;
}

// Where the step pads sit, taken from the rows themselves so the ruler, the playhead and the scrub line up with them.
std::pair<float, float> ArsenalPanel::gridSpan() const {
    const NUIRect s = !m_unitRows.empty() && m_unitRows.front() ? m_unitRows.front()->stepStrip() : NUIRect{};
    const float cw = std::clamp(m_progressHeaderRect.width * 0.38f, 220.0f, 312.0f); // before any row exists
    return s.width > 0.0f ? std::pair{s.x, s.width} : std::pair{m_progressHeaderRect.x + cw + 14.0f, std::max(1.0f, m_progressHeaderRect.width - cw - 14.0f)};
}

double ArsenalPanel::calculatePlayheadBeat() {
    if (!m_trackManager) return -1.0;
    const bool patternMode = m_trackManager->isPatternMode();
    double patternModeBeat = -1.0;
    if (patternMode) {
        const double len = std::max(0.25, headerLengthBeats());
        const double pb = std::fmod(m_trackManager->getPosition() *
                                        m_trackManager->getTimelineClock().getCurrentTempo() / 60.0,
                                    len);
        patternModeBeat = pb < 0.0 ? pb + len : pb;
    }
    const double arrangementBeat =
        m_trackManager->getPlaylistModel().secondsToBeats(m_trackManager->getUIPosition());
    return arsenalPlayheadBeat(m_trackManager->getScheduledTimelineInstances(), m_activePatternID, arrangementBeat,
                               m_trackManager->isPlaying(), patternMode, patternModeBeat);
}

int ArsenalPanel::calculateCurrentStep() {
    if (!m_trackManager) return -1;

    // Use the actual pattern length instead of a hard-coded 1-bar step grid.
    const double barBeats = static_cast<double>(beatsPerBar());
    double patternLengthBeats = barBeats;
    if (m_activePatternID.isValid()) {
        if (const auto* pattern = m_trackManager->getPatternManager().getPattern(m_activePatternID)) {
            patternLengthBeats = std::max(barBeats, pattern->lengthBeats);
        }
    }
    const double beatsPerVisualStep = patternLengthBeats / std::max(1, m_stepCount);

    // Pattern mode keeps its existing looped transport beat (visualisation
    // while paused too). Timeline mode stays Timeline — opening the Arsenal
    // never switches it — but while the timeline plays a clip of this pattern
    // the grid shows the pattern-local beat, like the Piano Roll playhead.
    const bool patternMode = m_trackManager->isPatternMode();
    double patternModeBeat = -1.0;
    if (patternMode) {
        TimelineClock& clock = m_trackManager->getTimelineClock();
        const double currentBeat = m_trackManager->getPosition() * clock.getCurrentTempo() / 60.0;
        patternModeBeat = std::fmod(currentBeat, patternLengthBeats);
        if (patternModeBeat < 0) patternModeBeat += patternLengthBeats;
    }
    const double arrangementBeat =
        m_trackManager->getPlaylistModel().secondsToBeats(m_trackManager->getUIPosition());
    const double patternBeat =
        arsenalPlayheadBeat(m_trackManager->getScheduledTimelineInstances(), m_activePatternID, arrangementBeat,
                            m_trackManager->isPlaying(), patternMode, patternModeBeat);
    if (patternBeat < 0.0) return -1;

    // Convert to step index
    int step = static_cast<int>(patternBeat / std::max(1e-6, beatsPerVisualStep));
    return std::clamp(step, 0, m_stepCount - 1);
}

void ArsenalPanel::adjustPatternBars(int deltaBars) {
    if (!m_trackManager || !m_activePatternID.isValid() || deltaBars == 0) {
        return;
    }

    auto& patternManager = m_trackManager->getPatternManager();
    auto* pattern = patternManager.getPattern(m_activePatternID);
    if (!pattern) {
        return;
    }

    const double barBeats = static_cast<double>(beatsPerBar());
    const int currentBars = std::clamp(
        static_cast<int>(std::round(std::max(barBeats, pattern->lengthBeats) / barBeats)),
        kArsenalMinPatternBars,
        kArsenalMaxPatternBars);
    const int nextBars = std::clamp(currentBars + deltaBars, kArsenalMinPatternBars, kArsenalMaxPatternBars);
    const double nextLengthBeats = static_cast<double>(nextBars) * barBeats;
    if (std::abs(nextLengthBeats - pattern->lengthBeats) < 0.001) {
        return;
    }

    auto lengthCommand = std::make_shared<SetPatternLengthCommand>(patternManager, m_activePatternID,
                                                                   nextLengthBeats, true);
    m_trackManager->getCommandHistory().pushAndExecute(lengthCommand);
    m_trackManager->preparePatternForArsenal(m_activePatternID);
    refreshUnits();
    repaint();
    if (m_onPatternEdited) {
        m_onPatternEdited(m_activePatternID);
    }
}

void ArsenalPanel::adjustPatternSteps(int deltaBars) {
    if (!m_trackManager || !m_activePatternID.isValid() || deltaBars == 0) {
        return;
    }

    auto& patternManager = m_trackManager->getPatternManager();
    auto* pattern = patternManager.getPattern(m_activePatternID);
    if (!pattern) {
        return;
    }

    const int currentSteps = std::clamp(
        static_cast<int>(std::lround(std::max(0.25, pattern->lengthBeats) / 0.25)),
        kArsenalMinPatternSteps,
        kArsenalMaxPatternSteps);
    // Snap to the nearest bar so Bars and Steps can never contradict each
    // other (e.g. a 63-step pattern would read as "4 Bars / 63 Steps") and
    // "+" never skips past the next bar (a 20-step pattern used to jump
    // straight to 48). The bar size follows the pattern's time signature,
    // like the ruler hairlines — fixed 16-step bars would disagree with Bars
    // display outside 4/4.
    const int stepsPerBar = beatsPerBar() * 4;
    const int barAlignedSteps =
        std::max(stepsPerBar, ((currentSteps + stepsPerBar / 2) / stepsPerBar) * stepsPerBar);
    const int nextSteps = std::clamp(barAlignedSteps + deltaBars * stepsPerBar, kArsenalMinPatternSteps,
                                     kArsenalMaxPatternSteps);
    const double nextLengthBeats = static_cast<double>(nextSteps) * 0.25;
    if (std::abs(nextLengthBeats - pattern->lengthBeats) < 0.001) {
        return;
    }

    auto lengthCommand = std::make_shared<SetPatternLengthCommand>(patternManager, m_activePatternID,
                                                                   nextLengthBeats, true);
    m_trackManager->getCommandHistory().pushAndExecute(lengthCommand);
    m_trackManager->preparePatternForArsenal(m_activePatternID);
    refreshUnits();
    repaint();
    if (m_onPatternEdited) {
        m_onPatternEdited(m_activePatternID);
    }
}

void ArsenalPanel::drawProgressHeader(NUIRenderer& renderer, const NUIRect& bounds) {
    auto& theme = NUIThemeManager::getInstance();
    
    // Calculate current step from clock
    
    // Step layout (matches UnitRow grid layout: control block + 8px context
    // inset + 6px lane padding, so header pads line up with row pads exactly)
    const float gridStartX = gridSpan().first;
    const float availWidth = gridSpan().second;
    const float controlWidth = gridStartX - bounds.x - 14.0f; // the head's width

    double lengthBeats = static_cast<double>(m_stepCount) * 0.25;
    UnitType selectedType = UnitType::Sampler;
    double selectedDurationSeconds = 0.0;
    if (m_trackManager && m_activePatternID.isValid()) {
        if (const auto* pattern = m_trackManager->getPatternManager().getPattern(m_activePatternID)) {
            lengthBeats = std::max(lengthBeats, pattern->lengthBeats);
        }
    }
    if (m_trackManager && m_selectedUnitId != 0) {
        if (const auto* unit = m_trackManager->getUnitManager().getUnit(m_selectedUnitId)) {
            selectedType = unit->type;
            selectedDurationSeconds = unit->audioDurationSeconds;
        }
    }
    std::string contentLabel = unitTypeContentLabel(selectedType, m_stepCount, selectedDurationSeconds);
    if (m_trackManager && m_activePatternID.isValid()) {
        const auto* pattern = m_trackManager->getPatternManager().getPattern(m_activePatternID);
        if (patternUsesNoteRoll(pattern, m_selectedUnitId, selectedType,
                                m_trackManager->getUnitManager().getUnitRootMidiNote(m_selectedUnitId))) {
            contentLabel = "Note Roll";
        }
    }

    const int bars = std::clamp(static_cast<int>(std::round(lengthBeats / static_cast<double>(beatsPerBar()))),
                                kArsenalMinPatternBars, kArsenalMaxPatternBars);
    // Read the pattern length for the stepper itself. m_stepCount is also the
    // grid's layout cache, and can lag when a length edit happens before rows
    // have been rebuilt (for example while the list is not mounted).
    const int displayedSteps = std::clamp(static_cast<int>(std::lround(std::max(0.25, lengthBeats) / 0.25)),
                                          kArsenalMinPatternSteps, kArsenalMaxPatternSteps);
    const bool decEnabled = bars > kArsenalMinPatternBars;
    const bool incEnabled = bars < kArsenalMaxPatternBars;

    const auto& themeProps = theme.getCurrentTheme();

    const NUIRect leftCard(bounds.x + 4.0f, bounds.y + 1.0f, std::max(0.0f, controlWidth - 10.0f), bounds.height - 2.0f); // never wider than the head: it overlapped the ruler
    const auto st = Aestra::ArsenalResponsive::steppersFor(controlWidth);

    const float compactHitArea = themeProps.layout.minimumHitArea;
    m_barsDecrementRect = NUIRect(leftCard.x + 10.0f, leftCard.y + 4.0f, compactHitArea, leftCard.height - 8.0f);
    m_barsValueRect = NUIRect(m_barsDecrementRect.right() + st.gapInner, leftCard.y + 4.0f, st.barsValueW, leftCard.height - 8.0f);
    m_barsIncrementRect = NUIRect(m_barsValueRect.right() + st.gapInner, leftCard.y + 4.0f, compactHitArea, leftCard.height - 8.0f);

    Aestra::drawArsenalStepper(renderer, m_barsDecrementRect, m_barsValueRect, m_barsIncrementRect,
                               std::to_string(bars) + (!st.words ? "" : bars == 1 ? " bar" : " bars"), decEnabled, incEnabled);

    const bool stepType = selectedType == UnitType::Sampler || selectedType == UnitType::PitchedSampler;
    if (stepType) {
        m_stepsDecrementRect = NUIRect(m_barsIncrementRect.right() + st.gapBetween, leftCard.y + 4.0f, compactHitArea,
                                       leftCard.height - 8.0f);
        m_stepsValueRect = NUIRect(m_stepsDecrementRect.right() + st.gapInner, leftCard.y + 4.0f, st.stepsValueW,
                                   leftCard.height - 8.0f);
        m_stepsIncrementRect = NUIRect(m_stepsValueRect.right() + st.gapInner, leftCard.y + 4.0f, compactHitArea,
                                       leftCard.height - 8.0f);
        Aestra::drawArsenalStepper(renderer, m_stepsDecrementRect, m_stepsValueRect, m_stepsIncrementRect,
                                   std::to_string(displayedSteps) + (st.words ? " steps" : ""),
                                   displayedSteps > kArsenalMinPatternSteps,
                                   displayedSteps < kArsenalMaxPatternSteps);
    } else {
        // Clear the step hit rects: the mouse handler gates on width > 0, so
        // stale rects from a previously selected step unit would stay
        // clickable and adjust the pattern length behind a MIDI/Audio unit.
        m_stepsDecrementRect = NUIRect{};
        m_stepsValueRect = NUIRect{};
        m_stepsIncrementRect = NUIRect{};
        const float contentBadgeWidth = contentLabel == "Note Roll" ? 74.0f : 62.0f;
        const NUIRect contentBadge(m_barsIncrementRect.right() + 8.0f, leftCard.y + 4.0f, contentBadgeWidth,
                                   leftCard.height - 8.0f);
        drawArsenalChip(renderer,
                        contentBadge,
                        contentLabel,
                        theme.getColor("surfaceTertiary").withAlpha(0.78f),
                        theme.getColor("borderSubtle").withAlpha(0.5f),
                        theme.getColor("textSecondary").withAlpha(0.9f),
                        themeProps.fontSizeMicro);
    }
    const NUIRect gridCard(gridStartX - 2.0f, bounds.y + 1.0f, std::max(0.0f, availWidth + 4.0f), bounds.height - 2.0f);

    // Same step width formula as the rows + the shared scroll offset, so the
    // header ruler and every row grid stay in lockstep. Fit mode shrinks pads
    // to show the whole loop; scroll mode keeps a readable 20px minimum.
    const float groupTotal = static_cast<float>((m_stepCount + 3) / 4) * kGroupGap;
    const float fitStepWidth =
        std::max(0.0f, availWidth - groupTotal) / static_cast<float>(std::max(1, m_stepCount));
    float stepWidth = m_fitToWidth ? std::max(fitStepWidth, 4.0f) : std::max(fitStepWidth, 20.0f);
    const float totalWidth = stepWidth * static_cast<float>(m_stepCount) + groupTotal;
    const float maxScrollX = std::max(0.0f, totalWidth - availWidth);
    m_gridScrollX = std::clamp(m_gridScrollX, 0.0f, maxScrollX);

    // Clip to the grid card so scrolled steps never paint over the bars pills.
    renderer.setClipRect(gridCard);

    // The bar ruler the piano roll uses, over the pads' columns: a beat is four steps and one group gap wide.
    if (m_ruler) {
        m_ruler->setBounds(NUIRect(gridStartX, bounds.y + 1.0f, availWidth, bounds.height - 2.0f));
        m_ruler->setPixelsPerBeat(4.0f * stepWidth + kGroupGap);
        m_ruler->setScrollX(m_gridScrollX);
        m_ruler->setBeatsPerBar(beatsPerBar());
        const double playheadBeat = calculatePlayheadBeat();
        m_ruler->setPlayheadBeat(playheadBeat);
        m_ruler->onRender(renderer);
    }

    // Interaction-only scroll position affordance. No rail, no scroll-specific
    // decoration: a low-contrast thumb appears while the user is scrolling and
    // fades out shortly after, keeping the ruler and rows one surface.
    if (maxScrollX > 0.0f && m_scrollIndicatorAlpha > 0.01f) {
        const float trackX = gridCard.x + 3.0f;
        const float trackWidth = std::max(0.0f, gridCard.width - 6.0f);
        const float thumbY = gridCard.bottom() - 3.5f;
        const float thumbWidth = std::max(16.0f, trackWidth * (availWidth / totalWidth));
        const float thumbX = trackX + (trackWidth - thumbWidth) * (m_gridScrollX / maxScrollX);
        renderer.fillRoundedRect({thumbX, thumbY, thumbWidth, 2.0f}, 1.0f,
                                 theme.getColor("textSecondary").withAlpha(0.30f * m_scrollIndicatorAlpha));
    }

    renderer.clearClipRect();
}

void ArsenalPanel::drawUnitTypePicker(NUIRenderer& renderer) {
    auto& theme = NUIThemeManager::getInstance();
    const auto& themeProps = theme.getCurrentTheme();
    if (m_addUnitButtonRect.width <= 0.0f || m_addUnitButtonRect.height <= 0.0f) {
        return;
    }

    const float cardWidth = 332.0f;
    const float cardHeight = 156.0f;
    const float pickerX = m_listContainer
                              ? std::max(m_listContainer->getBounds().x + 8.0f,
                                         m_addUnitButtonRect.right() - cardWidth)
                              : m_addUnitButtonRect.x;
    m_unitTypePickerRect = NUIRect(pickerX, m_addUnitButtonRect.bottom() + 8.0f + cardHeight <= getBounds().bottom() ? m_addUnitButtonRect.bottom() + 8.0f : m_addUnitButtonRect.y - cardHeight - 8.0f, cardWidth, cardHeight); // below the button, above when there is no room

    Aestra::drawArsenalUnitTypePicker(renderer, m_unitTypePickerRect);
}

// === Drag-Drop Callbacks ===

AestraUI::DropFeedback ArsenalPanel::onDragEnter(const AestraUI::DragData& data, const AestraUI::NUIPoint& position) {
    return onDragOver(data, position);
}

AestraUI::DropFeedback ArsenalPanel::onDragOver(const AestraUI::DragData& data, const AestraUI::NUIPoint& position) {
    // Drag-hover ghost state: a sample over empty Arsenal space previews the
    // new unit it would create.
    m_dragPreviewActive = isAudioFileDrag(data);
    m_dragPreviewPos = position;
    if (isAudioFileDrag(data)) {
        const auto lastSlash = data.filePath.find_last_of("/\\");
        std::string filename = data.filePath.substr(lastSlash + 1);
        const auto lastDot = filename.find_last_of('.');
        if (lastDot != std::string::npos) {
            filename = filename.substr(0, lastDot);
        }
        m_dragPreviewName = filename;
    }
    repaint();
    if (isInstrumentPluginDrag(data) || isAudioFileDrag(data)) {
        return AestraUI::DropFeedback::Copy;
    }
    return AestraUI::DropFeedback::None;
}

void ArsenalPanel::onDragLeave() {
    m_dragPreviewActive = false;
    repaint();
}

void ArsenalPanel::renderDragPreview(AestraUI::NUIRenderer& renderer) {
    if (!m_dragPreviewActive) {
        return;
    }
    // Suppress the ghost where an existing unit row would receive the drop
    // (replacement target — rows show their own feedback).
    for (const auto& row : m_unitRows) {
        if (row && row->isVisible() && row->getBounds().contains(m_dragPreviewPos)) {
            return;
        }
    }

    const float ghostW = std::max(160.0f, getBounds().width - 48.0f);
    Aestra::drawArsenalDropGhost(renderer, NUIRect(m_dragPreviewPos.x - 8.0f, m_dragPreviewPos.y - 24.0f, ghostW, 52.0f),
                                 "+ New Sampler Unit — " + m_dragPreviewName);
}

AestraUI::DropResult ArsenalPanel::onDrop(const AestraUI::DragData& data, const AestraUI::NUIPoint& position) {
    (void)position;
    AestraUI::DropResult result;

    UnitID targetUnit = 0;
    if (m_trackManager) {
        targetUnit = m_selectedUnitId;
        if (targetUnit == 0) {
            auto unitIDs = m_trackManager->getUnitManager().getAllUnitIDs();
            if (!unitIDs.empty()) {
                targetUnit = unitIDs.front();
            }
        }
    }

    if (isAudioFileDrag(data)) {
        if (!m_trackManager) {
            result.accepted = false;
            result.message = "No TrackManager bound";
            return result;
        }

        std::string filename = data.filePath.substr(data.filePath.find_last_of("/\\") + 1);
        const auto lastDot = filename.find_last_of('.');
        if (lastDot != std::string::npos) {
            filename = filename.substr(0, lastDot);
        }

        // Drop resolution by POSITION: over a unit row → replace that unit's
        // sound (new sound, old unit). Over empty space → create a new sampler
        // unit for the sample (new sound, new unit).
        targetUnit = 0;
        const bool pointerInListViewport = m_listViewportRect.contains(position);
        for (const auto& row : m_unitRows) {
            // Visibility alone isn't enough: a scrolled-out row's bounds can
            // still contain the pointer. Require the row inside the visible
            // list viewport so drops on empty space never replace an
            // off-screen unit.
            if (row && row->isVisible() && pointerInListViewport && row->getBounds().contains(position)) {
                targetUnit = row->getUnitId();
                break;
            }
        }
        if (targetUnit == 0) {
            // Dropping onto empty Arsenal is still an explicit unit creation, so it
            // must use the same undoable creation path as "+ Add unit".
            createUnitOfType(UnitType::Sampler, filename);
            targetUnit = m_selectedUnitId;
            if (targetUnit == 0) {
                result.accepted = false;
                result.message = "Could not create an Arsenal unit";
                return result;
            }
        } else {
            m_selectedUnitId = targetUnit;
            m_selectedUnitIds = {targetUnit};
            m_unitSelectionAnchor = targetUnit;
        }
        if (m_onSampleDroppedToUnit) {
            m_onSampleDroppedToUnit(targetUnit, data.filePath);
        }
        if (m_onSelectedUnitChanged) {
            m_onSelectedUnitChanged(targetUnit);
        }
        refreshUnits();

        result.accepted = true;
        result.message = "Sample loaded into Arsenal";
        Log::info("[Arsenal] File dropped into Arsenal: " + data.filePath);
        return result;
    }

    if (!isInstrumentPluginDrag(data)) {
        result.accepted = false;
        result.message = "Arsenal accepts instrument plugins and audio files";
        return result;
    }

    if (targetUnit != 0 && m_onPluginDroppedToUnit) {
        if (m_onSelectedUnitChanged) {
            m_onSelectedUnitChanged(targetUnit);
        }
        const AestraUI::PluginLoadResult loaded = m_onPluginDroppedToUnit(targetUnit, data.sourceClipIdString);
        refreshUnits();
        result.accepted = loaded.ok;
        result.message = loaded.ok ? "Loaded instrument into Arsenal unit" : loaded.message;
        Log::info("[Arsenal] Plugin dropped into unit " + std::to_string(targetUnit) + ": " + data.sourceClipIdString +
                  (loaded.ok ? "" : " (refused: " + loaded.message + ")"));
        return result;
    }

    if (!m_onPluginDropped) {
        result.accepted = false;
        result.message = "No Arsenal plugin drop handler bound";
        return result;
    }

    const AestraUI::PluginLoadResult loaded = m_onPluginDropped(data.sourceClipIdString);
    result.accepted = loaded.ok;
    result.message = loaded.ok ? "Loaded instrument into Arsenal" : loaded.message;
    Log::info("[Arsenal] Plugin dropped into Arsenal: " + data.sourceClipIdString +
              (loaded.ok ? "" : " (refused: " + loaded.message + ")"));
    return result;
}

AestraUI::NUIRect ArsenalPanel::getDropBounds() const {
    return getBounds();
}

void ArsenalPanel::onUnitDragStart(UnitID unitId) {
    m_isDragging = true;
    m_draggedUnitId = unitId;
    m_dropTargetIndex = -1;
    Log::info("[Arsenal] Started dragging Unit " + std::to_string(unitId));
}

void ArsenalPanel::onUnitDrop(UnitID unitId, int dropIndex) {
    if (!m_trackManager) return;
    m_trackManager->getUnitManager().reorderUnit(unitId, Aestra::ArsenalRackLayout::finalIndexAfterMove(m_trackManager->getUnitManager().getAllUnitIDs(), unitId, static_cast<size_t>(dropIndex)));
    AestraUI::moveUnitToDroppedGroup(*m_trackManager, unitId, m_dropGroup); // dropped under another header (#1400)
    m_isDragging = false; m_draggedUnitId = 0; m_dropTargetIndex = -1;
    refreshUnits();
    Log::info("[Arsenal] Dropped Unit " + std::to_string(unitId) + " at index " + std::to_string(dropIndex));
}

void ArsenalPanel::showColorPicker(UnitID unitId, NUIPoint position) {
    m_colorPickerTargetUnit = unitId;
    if (m_colorPicker) {
        m_colorPicker->showAt(position);
        repaint();
    }
}

// === Copy/Paste Operations ===

void ArsenalPanel::copySelectedPattern() {
    if (!m_trackManager || m_selectedUnitId == 0 || !m_activePatternID.isValid()) return;
    
    auto* pattern = m_trackManager->getPatternManager().getPattern(m_activePatternID);
    if (!pattern || !pattern->isMidi()) return;
    
    auto& midi = std::get<MidiPayload>(pattern->payload);
    
    PatternClipboard clip;
    clip.sourceUnitId = m_selectedUnitId;
    
    // Copy notes belonging to selected unit
    for (const auto& note : midi.notes) {
        if (note.unitId == m_selectedUnitId || note.unitId == 0) {
            clip.notes.push_back(note);
        }
    }
    
    m_clipboard = clip;
    Log::info("[Arsenal] Copied " + std::to_string(clip.notes.size()) + " notes from Unit " + std::to_string(m_selectedUnitId));
}

void ArsenalPanel::pastePattern() {
    if (!m_trackManager || !m_clipboard.has_value() || m_selectedUnitId == 0 || !m_activePatternID.isValid()) return;
    
    auto& pm = m_trackManager->getPatternManager();
    
    std::vector<MidiNote> notesBefore;
    if (const auto* pattern = pm.getPattern(m_activePatternID)) {
        if (pattern->isMidi())
            notesBefore = std::get<MidiPayload>(pattern->payload).notes;
    }

    pm.applyPatch(m_activePatternID, [this](PatternSource& p) {
        if (!p.isMidi()) return;
        auto& midi = std::get<MidiPayload>(p.payload);
        
        // Paste notes with remapped unitId
        for (auto note : m_clipboard->notes) {
            note.unitId = m_selectedUnitId;
            midi.notes.push_back(note);
        }
    });

    std::vector<MidiNote> notesAfter;
    if (const auto* pattern = pm.getPattern(m_activePatternID)) {
        if (pattern->isMidi())
            notesAfter = std::get<MidiPayload>(pattern->payload).notes;
    }
    auto command = std::make_shared<EditPatternNotesCommand>(pm, m_activePatternID, std::move(notesBefore),
                                                             std::move(notesAfter), "Paste Notes");
    m_trackManager->getCommandHistory().pushExecuted(command);

    refreshUnits();
    if (m_onPatternEdited) {
        m_onPatternEdited(m_activePatternID);
    }
    Log::info("[Arsenal] Pasted " + std::to_string(m_clipboard->notes.size()) + " notes to Unit " + std::to_string(m_selectedUnitId));
}

// === Event Handlers ===

bool ArsenalPanel::onMouseEvent(const NUIMouseEvent& event) {
    {
        const int fitHover = !m_fitToggleRect.contains(event.position) ? -1 : (m_fitModeRect.contains(event.position) ? 0 : 1);
        if (fitHover != m_fitHover) { m_fitHover = fitHover; repaint(); }
    }
    // Handle color picker first if visible
    if (m_colorPicker && m_colorPicker->isShowing()) {
        if (m_colorPicker->onMouseEvent(event)) {
            repaint();
            return true;
        }
        // Click outside closes picker
        if (event.pressed && !m_colorPicker->getBounds().contains(event.position)) {
            m_colorPicker->hide();
            repaint();
        }
    }

    if (m_showUnitTypePicker && event.pressed && event.button == NUIMouseButton::Left) {
        const float padding = 10.0f;
        const float gap = 8.0f;
        const float cellWidth = (m_unitTypePickerRect.width - padding * 2.0f - gap) * 0.5f;
        const float cellHeight = (m_unitTypePickerRect.height - padding * 2.0f - gap) * 0.5f;
        const UnitType types[4] = {UnitType::Sampler, UnitType::PitchedSampler, UnitType::Instrument, UnitType::Audio};

        if (m_unitTypePickerRect.contains(event.position)) {
            for (int i = 0; i < 4; ++i) {
                const int col = i % 2;
                const int row = i / 2;
                const NUIRect cell(m_unitTypePickerRect.x + padding + col * (cellWidth + gap),
                                   m_unitTypePickerRect.y + padding + row * (cellHeight + gap),
                                   cellWidth,
                                   cellHeight);
                if (cell.contains(event.position)) {
                    createUnitOfType(types[i]);
                    return true;
                }
            }
        } else if (!m_addUnitButtonRect.contains(event.position)) {
            m_showUnitTypePicker = false;
            if (m_addUnitBtn) m_addUnitBtn->setText("+ Add a sound");
            repaint();
            return true;
        }
    }

    if (m_sceneMenu.mouse(event) || (m_ruler && m_ruler->onMouseEvent(event))) { repaint(); return true; } // rename box first; then a click or drag on the bar ruler cues the playhead // click or drag on the bar ruler cues the playhead
    using SceneKind = Aestra::ArsenalSceneStrip::Action::Kind;
    Aestra::ArsenalSceneStrip::Action scene;
    const bool sceneTook = m_trackManager && m_scenes.onMouse(event, m_trackManager->getPatternManager(), m_activePatternID.value, scene);
    if (m_scenes.takeHoverDirty()) repaint(); // hover moved on or off a pattern, the "+" or Place
    if (sceneTook) {
        if (scene.kind == SceneKind::Select) {
            handlePatternSelection(scene.id, scene.modifiers);
        } else if (scene.kind == SceneKind::PatternAdded) {
            m_selectionKind = SelectionKind::Patterns;
            m_selectedUnitIds.clear();
            m_selectedUnitId = 0;
            syncRowSelection();
            m_selectedPatternIds = {scene.id};
            m_patternSelectionAnchor = scene.id;
            setActivePattern(PatternID{scene.id});
            if (m_patternBrowser) m_patternBrowser->refreshPatterns();
        }
        if (scene.kind == SceneKind::SwingEdited) {
            if (scene.swingCommit) {
                auto command = std::make_shared<SetPatternSwingCommand>(
                    m_trackManager->getPatternManager(), m_activePatternID, m_selectedUnitIds, scene.newSwing);
                command->markExecuted(scene.oldSwing, scene.oldUnitSwing);
                m_trackManager->getCommandHistory().pushExecuted(command);
            }
            if (m_onPatternEdited) m_onPatternEdited(m_activePatternID);
        }
        if (scene.kind == SceneKind::PlaceInTimeline && m_onPlaceInTimeline) m_onPlaceInTimeline(m_activePatternID);
        if (scene.kind == SceneKind::Menu) {
            if (std::find(m_selectedPatternIds.begin(), m_selectedPatternIds.end(), scene.id) == m_selectedPatternIds.end()) {
                m_selectionKind = SelectionKind::Patterns;
                m_selectedUnitIds.clear();
                m_selectedUnitId = 0;
                m_unitSelectionAnchor = 0;
                syncRowSelection();
                m_selectedPatternIds = {scene.id};
                m_patternSelectionAnchor = scene.id;
                m_scenes.setSelectedPatterns(m_selectedPatternIds);
                setActivePattern(PatternID{scene.id});
            }
            showSceneMenu(scene.id, scene.at);
        }
        repaint();
        return true;
    }
    if (event.pressed && event.button == NUIMouseButton::Left && m_fitToggleRect.contains(event.position)) {
        const bool wantFit = m_fitModeRect.contains(event.position);
        m_fitToWidth = wantFit;        m_gridScrollX = 0.0f;
        if (auto* store = Aestra::ServiceLocator::get<Aestra::UISurfaceStoreFile>())
            store->setBoolPreference(Aestra::UISurfaceKeys::kArsenalFitToWidth, m_fitToWidth);
        for (auto& row : m_unitRows) {
            if (row) row->setFitToWidth(m_fitToWidth);
        }
        scrollGridBy(0.0f); // Re-clamp shared scroll for the new mode
        repaint();
        return true;
    }

    if (event.pressed && event.button == NUIMouseButton::Left) {
        int bars = 4;
        if (m_trackManager && m_activePatternID.isValid()) {
            if (const auto* pattern = m_trackManager->getPatternManager().getPattern(m_activePatternID)) {
                const double barBeats = static_cast<double>(beatsPerBar());
                bars = std::clamp(static_cast<int>(std::round(std::max(barBeats, pattern->lengthBeats) / barBeats)),
                                  kArsenalMinPatternBars,
                                  kArsenalMaxPatternBars);
            }
        }

        const auto decHitRect = expandHitRect(m_barsDecrementRect, 4.0f);
        const auto incHitRect = expandHitRect(m_barsIncrementRect, 4.0f);

        if (decHitRect.contains(event.position) && bars > kArsenalMinPatternBars) {
            adjustPatternBars(-1);
            return true;
        }
        if (incHitRect.contains(event.position) && bars < kArsenalMaxPatternBars) {
            adjustPatternBars(1);
            return true;
        }

        const auto stepsDecHit = expandHitRect(m_stepsDecrementRect, 4.0f);
        const auto stepsIncHit = expandHitRect(m_stepsIncrementRect, 4.0f);
        if (m_stepsDecrementRect.width > 0.0f && stepsDecHit.contains(event.position) &&
            m_stepCount > kArsenalMinPatternSteps) {
            adjustPatternSteps(-1);
            return true;
        }
        if (m_stepsIncrementRect.width > 0.0f && stepsIncHit.contains(event.position) &&
            m_stepCount < kArsenalMaxPatternSteps) {
            adjustPatternSteps(1);
            return true;
        }
    }

    if (event.pressed && event.button == NUIMouseButton::Left && m_kitCard.hitButton(event.position)) {
        m_kitPicker.start([](Aestra::IPlatformUtils& u) { return u.selectFolderDialog("Choose a folder of sounds"); }); // off the UI thread
        return true;
    }
    bool relayout = false, edited = false;
    if (m_lanes.onMouse(event, m_rack, m_unitRows, m_trackManager.get(), m_activePatternID, m_listViewportRect, relayout, edited)) {
        if (relayout) { layoutUnits(); if (m_lanes.drawerOpen()) setFocused(true); } // typed characters reach the focused component
        if (edited && m_onPatternEdited) m_onPatternEdited(m_activePatternID);
        repaint();
        return true;
    }

    // Handle drag-drop logic for reordering units
    if (m_isDragging) {
        // The drop lands before the row under the pointer, in the grouped display order.
        const float rackTop = m_progressHeaderRect.bottom() + 8.0f - m_scrollY;
        const int dropIndex = static_cast<int>(m_rack.insertIndexForSlot(m_rack.dropSlotForY(event.position.y - rackTop), m_unitRows.size()));
        m_dropGroup = m_rack.groupAtY(event.position.y - rackTop); // under another group's header: it joins that group

        if (dropIndex != m_dropTargetIndex) {
            m_dropTargetIndex = dropIndex;
            repaint();
        }
        
        // Release to drop
        if (!event.pressed && event.button == NUIMouseButton::Left) {
            onUnitDrop(m_draggedUnitId, m_dropTargetIndex);
            return true;
        }
    }
    
    // Scroll handling — delegate to UnitRow first (pitch viewport), then list scroll
    if (std::abs(event.wheelDelta) > 0.001f && getBounds().contains(event.position)) {
        // Check if mouse is over a UnitRow — let it handle pitch scrolling
        for (auto& row : m_unitRows) {
            if (row && row->getBounds().contains(event.position)) {
                if (row->onMouseEvent(event)) {
                    repaint();
                    return true;
                }
            }
        }
        
        // Fallback: scroll the unit list
        // The same limit as onUpdate: the wheel used to clamp against the whole list height (header included), so the
        // last ~150 px of the list, the add line with it, could not be reached.
        m_targetScrollY -= event.wheelDelta * AestraUI::kWheelNotchPx;
        m_targetScrollY = safeClampPanelScroll(m_targetScrollY, maxScrollY());
        return true;
    }
    
    // Track which unit is selected (for copy/paste). Only rows inside the
    // list viewport are clickable — scrolled-out rows are not rendered.
    if (event.pressed && event.button == NUIMouseButton::Left &&
        (m_listViewportRect.height <= 0.0f || m_listViewportRect.contains(event.position))) {
        for (size_t i = 0; i < m_unitRows.size(); ++i) {
            if (m_unitRows[i] && m_unitRows[i]->getBounds().contains(event.position)) {
                m_selectedUnitId = m_unitRows[i]->getUnitId();
                m_selectionKind = SelectionKind::Units;
                syncRowSelection();
                if (m_onSelectedUnitChanged) {
                    m_onSelectedUnitChanged(m_selectedUnitId);
                }
                repaint();
                break;
            }
        }
    }
    
    return WindowPanel::onMouseEvent(event);
}

bool ArsenalPanel::onKeyEvent(const NUIKeyEvent& event) {
    if (!event.pressed) return false;
    if (m_sceneMenu.key(event)) return true;
    if (bool relayout = false; m_lanes.onKey(event, m_trackManager.get(), relayout)) { if (relayout) layoutUnits(); repaint(); return true; } // the sound drawer owns the keyboard while open

    bool isCtrl = (event.modifiers & NUIModifiers::Ctrl);

    if (isCtrl && event.keyCode == NUIKeyCode::A) {
        if (!m_trackManager) return false;
        if (m_selectionKind == SelectionKind::Patterns) {
            m_selectedPatternIds.clear();
            for (const auto& scene : m_scenes.scenes()) m_selectedPatternIds.push_back(scene.id);
            m_patternSelectionAnchor = m_selectedPatternIds.empty() ? 0 : m_selectedPatternIds.front();
            m_scenes.setSelectedPatterns(m_selectedPatternIds);
        } else {
            m_selectedUnitIds = m_trackManager->getUnitManager().getAllUnitIDs();
            m_selectedUnitId = m_selectedUnitIds.empty() ? 0 : m_selectedUnitIds.front();
            m_unitSelectionAnchor = m_selectedUnitId;
            m_selectionKind = SelectionKind::Units;
            syncRowSelection();
        }
        repaint();
        return true;
    }

    if (event.keyCode == NUIKeyCode::F2) {
        if (m_selectionKind == SelectionKind::Units && m_selectedUnitIds.size() == 1) {
            for (const auto& row : m_unitRows)
                if (row && row->getUnitId() == m_selectedUnitIds.front()) { row->beginRename(); return true; }
        }
        if (m_selectionKind == SelectionKind::Patterns && m_selectedPatternIds.size() == 1)
            return beginRenameSelectedPattern();
        return false;
    }
    
    // Ctrl+C: Copy
    if (isCtrl && (event.keyCode == NUIKeyCode::C)) {
        copySelectedPattern();
        return true;
    }
    
    // Ctrl+V: Paste
    if (isCtrl && (event.keyCode == NUIKeyCode::V)) {
        pastePattern();
        return true;
    }

    // Assign the selected unit to the first unused mixer destination.
    if (isCtrl && event.keyCode == NUIKeyCode::L) {
        if (!m_trackManager || m_selectedUnitId == 0)
            return false;
        const auto* unit = m_trackManager->getUnitManager().getUnit(m_selectedUnitId);
        if (!unit)
            return false;
        const std::string destinationName = unit->name.empty() ? "Mixer Channel" : unit->name;
        assignUnitToFirstFreeInsert(*m_trackManager, m_selectedUnitId, destinationName, unit->color);
        return true;
    }

    if (event.keyCode == NUIKeyCode::Escape) {
        m_selectedUnitId = 0;
        m_selectedUnitIds.clear();
        m_unitSelectionAnchor = 0;
        m_selectedPatternIds.clear();
        m_patternSelectionAnchor = 0;
        m_selectionKind = SelectionKind::None;
        m_scenes.setSelectedPatterns({});
        m_selectionUnitId = 0;
        m_selectedSteps.clear();
        syncRowSelection();
        for (const auto& row : m_unitRows) if (row) row->setStepSelection({});
        if (m_onSelectedUnitChanged) m_onSelectedUnitChanged(0);
        repaint();
        return true;
    }

    if (event.keyCode == NUIKeyCode::Delete || event.keyCode == NUIKeyCode::Backspace) {
        if (m_selectionUnitId != 0 && !m_selectedSteps.empty()) {
            for (const auto& row : m_unitRows) {
                if (row && row->getUnitId() == m_selectionUnitId && row->onKeyEvent(event)) return true;
            }
        }
        if (!m_selectedPatternIds.empty() || !m_selectedUnitIds.empty()) return confirmDeleteSelection();
        return false;
    }

    return false;
}

} // namespace Audio
} // namespace Aestra
