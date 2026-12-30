// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Picking pads with the mouse (split out of UnitRow.cpp to keep it under the file-size ratchet).
#include "UnitRow.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace AestraUI {

void UnitRow::setPickedPads(std::vector<int> steps) {
    std::sort(steps.begin(), steps.end());
    steps.erase(std::unique(steps.begin(), steps.end()), steps.end());
    if (steps == m_selectedSteps) return;
    m_selectedSteps = std::move(steps);
    notifyStepSelectionChanged();
    invalidateVisuals();
}

void UnitRow::applyClickSelection(int step) {
    if (step >= 0 && step < m_stepCount) setPickedPads({step});
}

bool UnitRow::beginPadPick(int step, NUIModifiers modifiers) {
    using Aestra::Audio::UnitType;
    const bool shift = (modifiers & NUIModifiers::Shift) != 0, ctrl = (modifiers & NUIModifiers::Ctrl) != 0;
    if ((!shift && !ctrl) || step < 0 || step >= m_stepCount || (m_type != UnitType::Sampler && m_type != UnitType::PitchedSampler) ||
        shouldUseNoteRoll() || !m_patternId.isValid() || !m_trackManager)
        return false;
    m_lastClipClickTimeMs = 0; // a pick ends a double-click: the click after it is a first one, on a pad or a gap
    m_velEditStep = step;
    m_stepGestureLastStep = step;
    m_stepGestureMode = StepGestureMode::Pick;
    m_stepGestureChanged = false;
    m_pickBase = m_selectedSteps;
    float velocity = kDefaultStepVelocity;
    if (!stepHasNote(step, velocity)) return true; // only notes can be picked, and picking never places one
    std::vector<int> next = m_selectedSteps;
    const auto at = std::find(next.begin(), next.end(), step);
    if (at == next.end()) next.push_back(step);
    else if (ctrl) next.erase(at);
    setPickedPads(std::move(next));
    return true;
}

void UnitRow::dragPadPick(int step) {
    if (step < 0 || step >= m_stepCount || step == m_stepGestureLastStep) return;
    m_stepGestureLastStep = step;
    std::vector<int> next = m_pickBase;
    float velocity = kDefaultStepVelocity;
    for (int s = std::min(m_velEditStep, step); s <= std::max(m_velEditStep, step); ++s)
        if (stepHasNote(s, velocity)) next.push_back(s);
    setPickedPads(std::move(next));
}

} // namespace AestraUI
