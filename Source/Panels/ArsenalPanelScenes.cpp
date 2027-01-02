// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// V82-AR1 (FD-52): the panel's side of the pattern menu. The menu and its rules are ArsenalSceneMenu; this is what
// the panel does once a verb has changed the pattern list. Its own file because ArsenalPanel.cpp is size-pinned.
#include "ArsenalPanel.h"
#include "ArsenalPatternPick.h"

#include "PatternBrowserPanel.h"

#include <functional>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

void ArsenalPanel::showSceneMenu(uint64_t patternId, const AestraUI::NUIPoint& at) {
    if (!m_trackManager) return;
    ArsenalSceneMenu::Request request;
    request.tracks = m_trackManager.get();
    request.owner = this;
    request.id = patternId;
    request.activeId = m_activePatternID.value;
    request.at = at;
    request.chip = m_scenes.chipRectOf(patternId);
    request.scenes = m_scenes.scenes();
    request.selectedIds = selectedPatternIds();
    request.changed = [this](uint64_t active, const std::vector<uint64_t>& selected) { sceneMenuChanged(active, selected); };
    request.confirm = m_onConfirmDelete;
    m_sceneMenu.show(request);
}

bool ArsenalPanel::beginRenameSelectedPattern() {
    if (!m_trackManager || selectedPatternIds().size() != 1) return false;
    const uint64_t id = selectedPatternIds().front();
    ArsenalSceneMenu::Request request;
    request.tracks = m_trackManager.get();
    request.owner = this;
    request.id = id;
    request.activeId = m_activePatternID.value;
    request.chip = m_scenes.chipRectOf(id);
    request.scenes = m_scenes.scenes();
    request.selectedIds = selectedPatternIds();
    request.changed = [this](uint64_t active, const std::vector<uint64_t>& selected) { sceneMenuChanged(active, selected); };
    m_sceneMenu.rename(request);
    return m_sceneMenu.renaming();
}

void ArsenalPanel::followTransport() {
    if (!m_trackManager) return;
    const bool playing = m_trackManager->isPlaying();
    const double position = m_trackManager->getUIPosition();
    if (!playing && !m_drawnPlaying && position == m_drawnPosition) return;
    m_drawnPlaying = playing;
    m_drawnPosition = position;
    repaint();
}

void ArsenalPanel::reconcilePatterns() {
    if (!m_trackManager) return;
    auto& patterns = m_trackManager->getPatternManager();
    size_t signature = 0;
    std::vector<ArsenalPatternPick::Candidate> midi;
    patterns.forEachPattern([&](const PatternSource& p) {
        signature += std::hash<std::string>{}(p.name) * 31u + static_cast<size_t>(p.id.value); // order-free: the store is unordered
        if (p.isMidi()) midi.push_back({p.id.value, std::get<MidiPayload>(p.payload).notes.size()});
    });
    std::vector<uint64_t> gonePatterns;
    for (const uint64_t id : selectedPatternIds())
        if (!patterns.getPattern(PatternID{id})) gonePatterns.push_back(id);
    if (!gonePatterns.empty()) m_selectionModel->removeIds(SelectionSurface::ArsenalPatterns, gonePatterns, Reason::Command);
    if (selectedPatternIds().empty()) m_patternSelectionAnchor = 0;

    const uint64_t toShow = ArsenalPatternPick::patternToShow(midi);
    if (!patterns.getPattern(m_activePatternID) && toShow != 0) {
        // Nothing on show (a project just opened, undoing a duplicate, a delete elsewhere): show a pattern with notes
        // rather than an empty one the arrangement never uses (#999).
        m_activePatternID = PatternID{toShow};
        m_trackManager->preparePatternForArsenal(m_activePatternID);
        if (m_onActivePatternChanged) m_onActivePatternChanged(m_activePatternID);
    }
    if (signature != m_patternSignature) { // renamed, added or removed: Ctrl+Z reaches here without the browser knowing
        m_patternSignature = signature;
        if (m_patternBrowser) m_patternBrowser->refreshPatterns();
        repaint();
    }
}

void ArsenalPanel::sceneMenuChanged(uint64_t active, const std::vector<uint64_t>& selected) {
    if (m_patternBrowser) m_patternBrowser->refreshPatterns();
    m_unitSelectionAnchor = 0;
    m_patternSelectionAnchor = selected.empty() ? 0 : selected.back();
    selectPatterns(selected, Reason::Command);
    // After Duplicate the copy becomes active; deleting the active pattern picks a surviving neighbour.
    if (active != 0) setActivePattern(PatternID{active});
    refreshUnits();
    repaint();
}

void ArsenalPanel::showControlHints(const ::AestraUI::NUIMouseEvent& event) {
    ::AestraUI::NUIRect caret{};
    bool open = false;
    if (m_listViewportRect.contains(event.position))
        for (const auto& row : m_unitRows)
            if (row && m_lanes.caretRect(*row).contains(event.position)) {
                caret = m_lanes.caretRect(*row);
                open = m_lanes.isOpen(*row);
            }
    showHints(event, {{m_scenes.addRect(), "New pattern"},
                      {m_scenes.swingRect(), "Swing\nPlays every second step a little late"},
                      {m_scenes.placeRect(), "Place in timeline\nPuts this pattern in the song; its sounds keep their own channels"},
                      {m_barsDecrementRect, "Shorter pattern"},
                      {m_barsValueRect, "Pattern length"},
                      {m_barsIncrementRect, "Longer pattern"},
                      {m_stepsDecrementRect, "Fewer steps"},
                      {m_stepsValueRect, "Steps in the pattern"},
                      {m_stepsIncrementRect, "More steps"},
                      {m_zoomOutRect, "Show more bars\nCtrl and the wheel does the same"},
                      {m_zoomInRect, "Bigger steps\nCtrl and the wheel does the same"},
                      {m_zoomFitRect, "Show the whole pattern"},
                      {m_gridBarGrab < 0.0f ? gridBarRect() : ::AestraUI::NUIRect{}, "Drag to move along the pattern\nDrag an end to see more or fewer bars"},
                      {caret, open ? "Close the sound and its step settings" : "Open the sound and its step settings"}});
}

} // namespace Audio
} // namespace Aestra
