// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The Arsenal's selection: units, steps and patterns through the one SelectionModel (Selection System Spec, slice 1).
// Its own file because ArsenalPanel.cpp is size-pinned; the panel mirrors the model's state here.
#include "ArsenalPanel.h"

#include "PatternBrowserPanel.h"
#include "Commands/CommandTransaction.h"
#include "Commands/DeleteUnitCommand.h"
#include "Commands/DuplicateUnitCommand.h"
#include "Commands/EditPatternNotesCommand.h"
#include "Commands/PatternMenuCommands.h"
#include "../AestraCore/include/AestraLog.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <utility>

namespace Aestra {
namespace Audio {

namespace {
const std::vector<uint64_t>& noIds() {
    static const std::vector<uint64_t> empty;
    return empty;
}
bool samePads(const std::vector<MidiNote>& a, const std::vector<MidiNote>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const MidiNote& x, const MidiNote& y) {
        return x.pitch == y.pitch && x.startBeat == y.startBeat && x.durationBeats == y.durationBeats &&
               x.velocity == y.velocity && x.pan == y.pan && x.unitId == y.unitId && x.pitchOffset == y.pitchOffset &&
               x.gate == y.gate && x.slide == y.slide && x.chance == y.chance && x.ratchet == y.ratchet;
    });
}
} // namespace

uint64_t ArsenalPanel::stepSelectionId(UnitID unitId, int step) {
    return (unitId << 16) | static_cast<uint64_t>(step & 0xFFFF);
}

bool ArsenalPanel::decodeStepSelectionId(uint64_t id, UnitID& unitId, int& step) {
    unitId = id >> 16;
    step = static_cast<int>(id & 0xFFFF);
    return unitId != 0;
}

void ArsenalPanel::setSelectionModel(SelectionModel* model) {
    if (!model) model = &m_localSelection;
    if (model == m_selectionModel) return;
    std::optional<Selection> carried;
    if (m_selectionModel == &m_localSelection && m_localSelection.active()) carried = m_localSelection.active();
    m_selectionSub.reset();
    if (m_selectionModel == &m_localSelection) m_localSelection.clear(Reason::Programmatic);
    m_selectionModel = model;
    m_selectionSub = m_selectionModel->subscribe([this](const SelectionChange& change) { onSelectionChanged(change); });
    if (carried && !m_selectionModel->active()) {
        m_selectionModel->select(carried->surface, carried->ids, SelectMode::Replace, Reason::Programmatic);
    } else {
        syncFromSelection();
    }
}

bool ArsenalPanel::ownsSelectionSurface(SelectionSurface surface) const {
    return surface == SelectionSurface::ArsenalUnits || surface == SelectionSurface::ArsenalSteps ||
           surface == SelectionSurface::ArsenalPatterns;
}

const std::vector<uint64_t>& ArsenalPanel::selectedUnitIds() const {
    const auto& active = m_selectionModel->active();
    return active && active->surface == SelectionSurface::ArsenalUnits ? active->ids : noIds();
}

const std::vector<uint64_t>& ArsenalPanel::selectedPatternIds() const {
    const auto& active = m_selectionModel->active();
    return active && active->surface == SelectionSurface::ArsenalPatterns ? active->ids : noIds();
}

UnitID ArsenalPanel::stepOwner() const {
    const auto& active = m_selectionModel->active();
    if (!active || active->surface != SelectionSurface::ArsenalSteps || active->ids.empty()) return 0;
    // Every step in one selection belongs to the row that reported the gesture.
    UnitID unitId = 0;
    int step = 0;
    return decodeStepSelectionId(active->ids.back(), unitId, step) ? unitId : 0;
}

UnitID ArsenalPanel::primaryUnit() const {
    const auto& active = m_selectionModel->active();
    if (!active) return 0;
    if (active->surface == SelectionSurface::ArsenalUnits) return active->primary;
    if (active->surface == SelectionSurface::ArsenalSteps) return stepOwner();
    return 0;
}

UnitID ArsenalPanel::editingUnitId() const {
    // The editors' target outlives another surface's selection (spec decision 7): the Arsenal's own primary when it
    // owns the selection, else the unit the editors were last told about.
    const UnitID primary = primaryUnit();
    return primary != 0 ? primary : m_notifiedUnit;
}

std::vector<int> ArsenalPanel::selectedSteps(UnitID unitId) const {
    std::vector<int> steps;
    const auto& active = m_selectionModel->active();
    if (!active || active->surface != SelectionSurface::ArsenalSteps || unitId == 0) return steps;
    for (const uint64_t id : active->ids) {
        UnitID owner = 0;
        int step = 0;
        if (decodeStepSelectionId(id, owner, step) && owner == unitId) steps.push_back(step);
    }
    std::sort(steps.begin(), steps.end());
    return steps;
}

ArsenalPanel::SelectionKind ArsenalPanel::selectionKind() const {
    const auto& active = m_selectionModel->active();
    if (!active) return SelectionKind::None;
    if (active->surface == SelectionSurface::ArsenalUnits || active->surface == SelectionSurface::ArsenalSteps)
        return SelectionKind::Units;
    if (active->surface == SelectionSurface::ArsenalPatterns) return SelectionKind::Patterns;
    return SelectionKind::None;
}

UnitID ArsenalPanel::getSelectedUnitId() const {
    return editingUnitId();
}

std::vector<UnitID> ArsenalPanel::selectionContextUnits() const {
    std::vector<UnitID> units;
    const auto& selected = selectedUnitIds();
    if (!selected.empty()) {
        units.reserve(selected.size());
        for (const uint64_t id : selected) units.push_back(id);
        return units;
    }
    if (const UnitID owner = stepOwner(); owner != 0) units.push_back(owner);
    return units;
}

void ArsenalPanel::selectUnits(const std::vector<uint64_t>& ids, Reason reason) {
    if (ids.empty()) {
        if (m_selectionModel->active()) m_selectionModel->clear(reason);
        return;
    }
    m_selectionModel->select(SelectionSurface::ArsenalUnits, ids, SelectMode::Replace, reason);
}

void ArsenalPanel::selectPatterns(const std::vector<uint64_t>& ids, Reason reason) {
    if (ids.empty()) {
        if (m_selectionModel->active()) m_selectionModel->clear(reason);
        return;
    }
    m_selectionModel->select(SelectionSurface::ArsenalPatterns, ids, SelectMode::Replace, reason);
}

void ArsenalPanel::recordStepSelection(UnitID unitId, const std::vector<int>& steps) {
    if (unitId == 0) return;
    const auto& active = m_selectionModel->active();
    if (steps.empty()) {
        // The row's own steps are dismissed: the row stays the selected unit, as it did when steps were a side state.
        if (active && active->surface == SelectionSurface::ArsenalSteps && stepOwner() == unitId)
            selectUnits({unitId}, Reason::Click);
        return;
    }
    std::vector<uint64_t> ids;
    ids.reserve(steps.size());
    for (const int step : steps)
        if (step >= 0) ids.push_back(stepSelectionId(unitId, step));
    if (ids.empty()) return;
    m_selectionModel->select(SelectionSurface::ArsenalSteps, ids, SelectMode::Replace, Reason::Click);
}

void ArsenalPanel::pruneSelection() {
    if (!m_trackManager) return;
    const auto unitIDs = m_trackManager->getUnitManager().getAllUnitIDs();
    // The retained editing target can be deleted too (an undo of its creation while a clip is selected): retire it,
    // telling the editors there is no unit, without touching the other surface's selection.
    if (m_notifiedUnit != 0 && std::find(unitIDs.begin(), unitIDs.end(), m_notifiedUnit) == unitIDs.end()) {
        m_notifiedUnit = 0;
        if (m_onSelectedUnitChanged) m_onSelectedUnitChanged(0);
    }
    auto& patterns = m_trackManager->getPatternManager();
    const auto& active = m_selectionModel->active();
    if (active) {
        std::vector<uint64_t> gone;
        if (active->surface == SelectionSurface::ArsenalUnits) {
            for (const uint64_t id : active->ids)
                if (std::find(unitIDs.begin(), unitIDs.end(), id) == unitIDs.end()) gone.push_back(id);
        } else if (active->surface == SelectionSurface::ArsenalSteps) {
            for (const uint64_t id : active->ids) {
                UnitID owner = 0;
                int step = 0;
                if (!decodeStepSelectionId(id, owner, step) ||
                    std::find(unitIDs.begin(), unitIDs.end(), owner) == unitIDs.end())
                    gone.push_back(id);
            }
        } else if (active->surface == SelectionSurface::ArsenalPatterns) {
            for (const uint64_t id : active->ids)
                if (!patterns.getPattern(PatternID{id})) gone.push_back(id);
        }
        if (!gone.empty()) m_selectionModel->removeIds(active->surface, gone, Reason::Command);
    }
    const auto& selectedUnits = selectedUnitIds();
    if (m_unitSelectionAnchor != 0 &&
        std::find(selectedUnits.begin(), selectedUnits.end(), m_unitSelectionAnchor) == selectedUnits.end())
        m_unitSelectionAnchor = 0;
    if (m_unitSelectionAnchor == 0 && !selectedUnits.empty()) m_unitSelectionAnchor = selectedUnits.front();
    const auto& selectedPatterns = selectedPatternIds();
    if (m_patternSelectionAnchor != 0 &&
        std::find(selectedPatterns.begin(), selectedPatterns.end(), m_patternSelectionAnchor) == selectedPatterns.end())
        m_patternSelectionAnchor = 0;
    if (m_patternSelectionAnchor == 0 && !selectedPatterns.empty()) m_patternSelectionAnchor = selectedPatterns.front();
}

void ArsenalPanel::syncFromSelection() {
    const UnitID owner = stepOwner();
    const auto& selectedUnits = selectedUnitIds();
    for (auto& row : m_unitRows) {
        if (!row) continue;
        const UnitID id = row->getUnitId();
        const bool selected = std::find(selectedUnits.begin(), selectedUnits.end(), id) != selectedUnits.end() ||
                              (owner != 0 && id == owner);
        row->setSelected(selected);
        row->setStepSelection(owner != 0 && id == owner ? selectedSteps(owner) : std::vector<int>{});
    }
    m_scenes.setSelectedPatterns(selectedPatternIds());
}

void ArsenalPanel::syncRowSelection() {
    const UnitID owner = stepOwner();
    const auto& selectedUnits = selectedUnitIds();
    for (auto& row : m_unitRows) {
        if (!row) continue;
        const UnitID id = row->getUnitId();
        row->setSelected(std::find(selectedUnits.begin(), selectedUnits.end(), id) != selectedUnits.end() ||
                         (owner != 0 && id == owner));
    }
}

void ArsenalPanel::onSelectionChanged(const SelectionChange& change) {
    syncFromSelection();
    if (m_onSelectedUnitChanged) {
        const UnitID next = primaryUnit(); // selection-only here; the retained target is m_notifiedUnit
        // The unit the editors write to is a target, not a selection (spec decision 7): another surface's selection,
        // and that selection being cleared (Escape on a clip, a click on empty timeline), leave it as it is. Only the
        // Arsenal's own selection being cleared tells the editors there is no unit.
        const bool arsenalCleared = change.before && ownsSelectionSurface(change.before->surface);
        if (next != 0) {
            if (next != m_notifiedUnit) {
                m_notifiedUnit = next;
                m_onSelectedUnitChanged(next);
            }
        } else if (!m_selectionModel->active() && arsenalCleared && m_notifiedUnit != 0) {
            m_notifiedUnit = 0;
            m_onSelectedUnitChanged(0);
        }
    }
    repaint();
}

void ArsenalPanel::resetToDefault() {
    m_unitSelectionAnchor = 0;
    m_patternSelectionAnchor = 0;
    if (m_selectionModel->active() && ownsSelectionSurface(m_selectionModel->active()->surface))
        m_selectionModel->clear(Reason::Command);
    ensureDefaultPattern();
    if (m_trackManager) ensureDefaultUnit();
    m_scrollY = m_targetScrollY = 0.0f; // the last song's scroll is not this one's
    refreshUnits();
}

void ArsenalPanel::duplicateUnits(UnitID clicked, bool withNotes) {
    if (!m_trackManager) return;
    std::vector<UnitID> targets;
    for (const uint64_t selected : selectedUnitIds()) targets.push_back(selected);
    if (std::find(targets.begin(), targets.end(), clicked) == targets.end()) targets = {clicked};
    // The copies are one undo step (#1435), on the channels of the units they came from.
    auto duplicated = duplicateUnitsAsOneStep(*m_trackManager, targets, withNotes);
    if (duplicated.copies.empty()) return;
    m_trackManager->getCommandHistory().pushExecuted(duplicated.step);
    m_unitSelectionAnchor = duplicated.copies.back();
    m_patternSelectionAnchor = 0;
    selectUnits(duplicated.copies, Reason::Command);
    refreshUnits();
    if (withNotes && m_activePatternID.isValid() && m_onPatternEdited) m_onPatternEdited(m_activePatternID); // heard at once
}

bool ArsenalPanel::duplicateSelection(const ::AestraUI::NUIKeyEvent& event) {
    // Ctrl+D: the unit's sound. Ctrl+Shift+D: its notes too (owner, 27 Dec 2026). With steps picked Ctrl+D is the steps'.
    const bool withNotes = (event.modifiers & ::AestraUI::NUIModifiers::Shift) != 0;
    if (const UnitID owner = stepOwner(); owner != 0 && !selectedSteps(owner).empty()) {
        if (withNotes) {
            if (!event.repeat) duplicateUnits(owner, true);
            return true;
        }
        for (const auto& row : m_unitRows)
            if (row && row->getUnitId() == owner) return row->onKeyEvent(event);
        return false;
    }
    if (selectedUnitIds().empty()) return false;
    if (!event.repeat) duplicateUnits(selectedUnitIds().back(), withNotes); // a held key makes one copy, not a rack full
    return true;
}

bool ArsenalPanel::removeSelectedUnit() {
    return removeSelectedUnits();
}

bool ArsenalPanel::removeSelectedUnits() {
    if (!m_trackManager) return false;

    auto& unitMgr = m_trackManager->getUnitManager();
    const auto unitIDs = unitMgr.getAllUnitIDs();
    std::vector<UnitID> targets;
    for (const uint64_t id : selectedUnitIds()) targets.push_back(id);
    if (targets.empty() && primaryUnit() != 0) targets.push_back(primaryUnit());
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
    if (remaining.empty()) {
        m_unitSelectionAnchor = 0;
        selectUnits({}, Reason::Command);
    } else {
        const size_t index = std::min(preferredIndex, remaining.size() - 1);
        m_unitSelectionAnchor = remaining[index];
        selectUnits({m_unitSelectionAnchor}, Reason::Command);
    }

    refreshUnits();
    if (m_activePatternID.isValid() && m_onPatternEdited) m_onPatternEdited(m_activePatternID);
    Log::info("[Arsenal] Removed " + std::to_string(targets.size()) + " unit(s)");
    return true;
}

void ArsenalPanel::handleUnitSelection(UnitID unitId, AestraUI::NUIModifiers modifiers) {
    if (!m_trackManager || unitId == 0) return;
    const auto ids = m_trackManager->getUnitManager().getAllUnitIDs();
    const auto clicked = std::find(ids.begin(), ids.end(), unitId);
    if (clicked == ids.end()) return;

    const bool shift = modifiers & AestraUI::NUIModifiers::Shift;
    const bool ctrl = modifiers & AestraUI::NUIModifiers::Ctrl;
    std::vector<uint64_t> next;

    if (shift && m_unitSelectionAnchor != 0) {
        const auto anchor = std::find(ids.begin(), ids.end(), m_unitSelectionAnchor);
        if (anchor != ids.end()) {
            const size_t a = static_cast<size_t>(std::distance(ids.begin(), anchor));
            const size_t b = static_cast<size_t>(std::distance(ids.begin(), clicked));
            const size_t lo = std::min(a, b), hi = std::max(a, b);
            next.assign(ids.begin() + static_cast<std::ptrdiff_t>(lo),
                        ids.begin() + static_cast<std::ptrdiff_t>(hi + 1));
        } else {
            next = {unitId};
        }
    } else if (ctrl) {
        const auto& current = selectedUnitIds();
        next.assign(current.begin(), current.end());
        const auto selected = std::find(next.begin(), next.end(), unitId);
        if (selected != next.end()) {
            if (next.size() > 1) next.erase(selected);
            else next = {unitId};
        } else {
            next.push_back(unitId);
        }
        m_unitSelectionAnchor = unitId;
    } else {
        next = {unitId};
        m_unitSelectionAnchor = unitId;
    }
    if (!next.empty() && next.back() != unitId &&
        std::find(next.begin(), next.end(), unitId) != next.end()) {
        next.erase(std::remove(next.begin(), next.end(), unitId), next.end());
        next.push_back(unitId); // the pressed unit is the primary (last in the model)
    }
    m_patternSelectionAnchor = 0;
    selectUnits(next, Reason::Click);
}

void ArsenalPanel::handlePatternSelection(uint64_t patternId, AestraUI::NUIModifiers modifiers) {
    if (!m_trackManager || patternId == 0) return;
    const auto scenes = m_scenes.scenes();
    const auto clicked = std::find_if(scenes.begin(), scenes.end(), [patternId](const auto& s) { return s.id == patternId; });
    if (clicked == scenes.end()) return;

    const bool shift = modifiers & AestraUI::NUIModifiers::Shift;
    const bool ctrl = modifiers & AestraUI::NUIModifiers::Ctrl;
    std::vector<uint64_t> next;

    if (shift && m_patternSelectionAnchor != 0) {
        const auto anchor = std::find_if(scenes.begin(), scenes.end(), [&](const auto& s) {
            return s.id == m_patternSelectionAnchor;
        });
        if (anchor != scenes.end()) {
            const size_t a = static_cast<size_t>(std::distance(scenes.begin(), anchor));
            const size_t b = static_cast<size_t>(std::distance(scenes.begin(), clicked));
            const size_t lo = std::min(a, b), hi = std::max(a, b);
            for (size_t i = lo; i <= hi; ++i) next.push_back(scenes[i].id);
        } else {
            next = {patternId};
        }
    } else if (ctrl) {
        const auto& current = selectedPatternIds();
        next.assign(current.begin(), current.end());
        const auto it = std::find(next.begin(), next.end(), patternId);
        if (it != next.end()) {
            if (next.size() > 1) next.erase(it);
            else next = {patternId};
        } else {
            next.push_back(patternId);
        }
        m_patternSelectionAnchor = patternId;
        if (!next.empty() && next.back() != patternId &&
            std::find(next.begin(), next.end(), patternId) != next.end()) {
            next.erase(std::remove(next.begin(), next.end(), patternId), next.end());
            next.push_back(patternId);
        }
    } else {
        next = {patternId};
        m_patternSelectionAnchor = patternId;
    }

    m_unitSelectionAnchor = 0;
    selectPatterns(next, Reason::Click);
    setActivePattern(PatternID{patternId});
    repaint();
}

bool ArsenalPanel::removeSelectedPatterns() {
    if (!m_trackManager || selectedPatternIds().empty()) return false;

    auto& patterns = m_trackManager->getPatternManager();
    const auto scenesBeforeDelete = m_scenes.scenes();
    const uint64_t activeBeforeDelete = m_activePatternID.value;
    const auto allPatterns = patterns.getAllPatterns();
    const size_t midiCount = std::count_if(allPatterns.begin(), allPatterns.end(),
        [](const auto& p) { return p && p->isMidi(); });

    std::vector<uint64_t> targets;
    for (const uint64_t id : selectedPatternIds()) {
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
    std::vector<uint64_t> nextSelected;
    for (const uint64_t id : selectedPatternIds())
        if (isRemainingMidi(id)) nextSelected.push_back(id);

    PatternID next = isRemainingMidi(activeBeforeDelete) ? PatternID{activeBeforeDelete} : PatternID{};
    if (!next.isValid() && !nextSelected.empty()) next = PatternID{nextSelected.front()};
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
    if (nextSelected.empty() && next.isValid()) nextSelected = {next.value};
    m_patternSelectionAnchor = nextSelected.empty() ? 0 : nextSelected.back();
    selectPatterns(nextSelected, Reason::Command);
    if (next.isValid()) m_trackManager->preparePatternForArsenal(next);
    refreshUnits();
    if (m_patternBrowser) m_patternBrowser->refreshPatterns();
    if (m_onActivePatternChanged && next.isValid()) m_onActivePatternChanged(next);
    repaint();
    return true;
}

bool ArsenalPanel::confirmDeleteSelection() {
    if (!m_onConfirmDelete) return false;
    const bool patterns = selectionKind() == SelectionKind::Patterns && !selectedPatternIds().empty();
    const bool units = !patterns && !selectedUnitIds().empty();
    if (!patterns && !units) return false;
    const size_t count = patterns ? selectedPatternIds().size() : selectedUnitIds().size();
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

void ArsenalPanel::setSelectedUnit(UnitID unitId) {
    if (!m_trackManager || unitId == 0 || primaryUnit() == unitId) {
        return;
    }

    const auto unitIDs = m_trackManager->getUnitManager().getAllUnitIDs();
    if (std::find(unitIDs.begin(), unitIDs.end(), unitId) == unitIDs.end()) {
        return;
    }

    m_unitSelectionAnchor = unitId;
    m_patternSelectionAnchor = 0;
    selectUnits({unitId}, Reason::Programmatic);
    repaint();
}

void ArsenalPanel::copySelectedPattern() {
    const UnitID unitId = primaryUnit();
    if (!m_trackManager || unitId == 0 || !m_activePatternID.isValid()) return;
    const auto* pattern = m_trackManager->getPatternManager().getPattern(m_activePatternID);
    if (!pattern || !pattern->isMidi()) return;

    PatternClipboard clip;
    clip.sourceUnitId = unitId;
    for (const auto& note : std::get<MidiPayload>(pattern->payload).notes)
        if (note.unitId == unitId || note.unitId == 0) clip.notes.push_back(note);
    m_clipboard = std::move(clip);
}

void ArsenalPanel::pastePattern() {
    const UnitID unitId = primaryUnit();
    // Copying a unit with no pads leaves nothing to paste; it never empties the unit pasted onto.
    if (!m_trackManager || !m_clipboard || m_clipboard->notes.empty() || unitId == 0 || !m_activePatternID.isValid())
        return;
    const auto* unit = m_trackManager->getUnitManager().getUnit(unitId);
    const auto* pattern = m_trackManager->getPatternManager().getPattern(m_activePatternID);
    if (!unit || !pattern || !pattern->isMidi()) return;

    std::vector<MidiNote> incoming = m_clipboard->notes;
    for (auto& note : incoming) note.unitId = unitId;
    std::vector<MidiNote> present;
    for (const auto& note : std::get<MidiPayload>(pattern->payload).notes)
        if (note.unitId == unitId) present.push_back(note);
    if (samePads(present, incoming)) return; // already has exactly these pads

    const PatternID patternId = m_activePatternID;
    if (present.empty()) {
        replaceUnitNotes(patternId, unitId, incoming);
        return;
    }
    if (!m_onConfirmPaste) return; // nobody to ask: keep what is there
    m_onConfirmPaste("Replace " + unit->name + "'s pads?",
                     unit->name + " already has something in this pattern. Pasting replaces it. This can be undone.",
                     "OK", [this, patternId, unitId, incoming = std::move(incoming)](bool confirmed) {
                         if (confirmed) replaceUnitNotes(patternId, unitId, incoming);
                     });
}

void ArsenalPanel::replaceUnitNotes(PatternID patternId, UnitID unitId, const std::vector<MidiNote>& notes) {
    // The answer can come after the unit or the pattern went away.
    if (!m_trackManager || !m_trackManager->getUnitManager().getUnit(unitId)) return;
    auto& pm = m_trackManager->getPatternManager();
    const auto* pattern = pm.getPattern(patternId);
    if (!pattern || !pattern->isMidi()) return;
    const std::vector<MidiNote> before = std::get<MidiPayload>(pattern->payload).notes;
    std::vector<MidiNote> after;
    for (const auto& note : before)
        if (note.unitId != unitId) after.push_back(note);
    after.insert(after.end(), notes.begin(), notes.end());
    // This command records an edit that is already made, so make it first.
    pm.applyPatch(patternId, [&after](PatternSource& p) { std::get<MidiPayload>(p.payload).notes = after; });
    m_trackManager->getCommandHistory().pushAndExecute(
        std::make_shared<EditPatternNotesCommand>(pm, patternId, before, std::move(after), "Paste Pads"));
    refreshUnits();
    if (m_onPatternEdited) m_onPatternEdited(patternId);
}

} // namespace Audio
} // namespace Aestra
