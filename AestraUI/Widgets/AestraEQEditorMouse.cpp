// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "AestraEQEditor.h"
#include "AestraEQEditorInternal.h"

#include "NUIIcon.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "Plugin/AestraEQ.h"

#include <algorithm>
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <string>
#include <vector>

namespace AestraUI {

namespace {
/// Inspector knobs are not all parameters (an added slot's values live in the plugin's state), so handleKnobDrag()
/// sees them under ids of their own: this base plus the Knob.
constexpr uint32_t kInspectorKnobBase = 0x4000u;
} // namespace

void AestraEQEditor::collectHints(std::vector<Hint>& hints) const {
    if (m_lookMenu != LookMenu::None || m_typeMenuBand >= 0 || m_stereoMenuBand >= 0 || bandMenuOpen()) return;
    const auto what = [](Knob knob) -> const char* {
        switch (knob) {
        case Knob::Freq: return "Frequency\nWhere this band works; double-click the number to type";
        case Knob::Gain: return "Gain\nLouder or quieter here";
        case Knob::Q: return "Width\nNarrow for one spot, wide for a gentle change";
        case Knob::Type: return "Shape\nBell, shelf, cut and more";
        case Knob::Stereo: return "Stereo\nBoth sides, only the middle, or only the sides";
        case Knob::Enable: return "On or off\nThis band only";
        case Knob::DynamicEnable: return "Dynamic\nThe band moves with the sound";
        case Knob::Threshold: return "Threshold\nHow loud the sound must be before the band moves";
        case Knob::Attack: return "Attack\nHow fast the band moves";
        case Knob::Release: return "Release\nHow fast it moves back";
        case Knob::Knee: return "Knee\nHow gently it starts";
        case Knob::Range: return "Range\nHow far the band may move";
        case Knob::Slope: return "Slope\nHow steep the cut is";
        case Knob::SidechainLink: return "Link\nListens at the band's own frequency";
        case Knob::None: break;
        }
        return nullptr;
    };
    if (m_selectedBand >= 0)
        for (const auto& item : m_inspectorItems)
            if (const char* text = what(item.knob)) hints.push_back({item.rect, text});
    hints.push_back({m_analyzerSegRect, "Analyzer\nOff, or draw the sound before or after the EQ"});
    hints.push_back({m_curveScaleRect, "Range\nHow many dB the graph shows"});
    hints.push_back({m_polarityRect, "Polarity\nTurns the wave upside down"});
    hints.push_back({m_outputSlider.rect, "Output\nThe level after the EQ"});
    const auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
    if (eq && eq->findNextAvailableDynamicBandSlot() >= 0) // full: the button is not drawn
        hints.push_back({m_addBandRect, "Add a band\nOr click an empty spot on the graph"});
    if (m_selectedBand >= 0) hints.push_back({m_viewSegRect, "Static or Dynamic\nShow the settings of this band, or how it reacts to the sound"});
    for (size_t i = 0; i < m_tabRects.size() && i < m_bands.size(); ++i)
        hints.push_back({m_tabRects[i], "Band\nClick to pick it, double-click to turn it on or off"});
}

bool AestraEQEditor::onMouseEvent(const NUIMouseEvent& event) {
    if (!isVisible())
        return false;
    const auto b = getBounds();
    if (event.pressed && b.contains(event.position)) {
        setFocused(true);
    }
    // An Output drag in progress takes its own release first, even over the header (which would otherwise swallow it
    // and leave the slider following the pointer with no button held).
    if (m_instance && m_outputSlider.dragging && !event.pressed && m_outputSlider.onMouse(event, *m_instance)) {
        setDirty(true);
        return true;
    }
    if (AestraPanelWindow::onMouseEvent(event)) {
        if (event.pressed) { // the header's browser owns the screen now: no EQ list stays drawn over it
            m_lookMenu = LookMenu::None;
            m_typeMenuBand = m_stereoMenuBand = -1;
            closeBandContextMenu();
        }
        return true;
    }
    layoutControls();

    const bool contains = b.contains(event.position);
    const bool dragging = m_draggingGraphBand >= 0 || m_draggingDetectorBand >= 0 || knobDragParam() >= 0 ||
                          m_outputSlider.dragging;
    if (!contains && !isDraggingWindow() && !dragging)
        return false;

    if (event.pressed && event.button == NUIMouseButton::Left && m_numericEditActive &&
        !numericEditBounds().contains(event.position)) {
        commitNumericEdit();
    }

    if (handleRightClickActions(event))
        return true;
    if (handleOpenMenusClick(event))
        return true;
    if (handleTopRowAndTabsClick(event))
        return true;
    if (handleInspectorMouse(event))
        return true;
    if (handleWheel(event))
        return true;
    if (handlePress(event))
        return true;
    if (handleDragUpdate(event))
        return true;
    handleHoverUpdate(event);
    return contains;
}

bool AestraEQEditor::handleRightClickActions(const NUIMouseEvent& event) {
    if (!event.pressed || event.button != NUIMouseButton::Right)
        return false;
    using EQ = Aestra::Audio::Plugins::AestraEQ;
    closeBandContextMenu();
    m_typeMenuBand = -1;
    m_hoveredTypeOption = -1;
    m_stereoMenuBand = -1;
    m_hoveredStereoOption = -1;
    m_lookMenu = LookMenu::None;
    m_slopeMenuSlot = -1;
    m_graphCursorVisible = false; // a menu is opening; the add preview would sit under it
    setDirty(true);

    if (knobMenuAt(event, m_outputSlider.rect, EQ::kParamOutputGain)) return true;
    if (m_outputSlider.rect.contains(event.position)) {
        resetParameterToDefault(EQ::kParamOutputGain);
        return true;
    }
    if (m_polarityRect.contains(event.position)) {
        resetParameterToDefault(EQ::kParamPolarityInvert);
        return true;
    }
    for (size_t i = 0; i < m_tabRects.size() && i < m_bands.size(); ++i) {
        if (m_tabRects[i].contains(event.position)) {
            m_selectedBand = static_cast<int>(i);
            openBandContextMenu(static_cast<int>(i), event.position);
            return true;
        }
    }
    for (const auto& item : m_inspectorItems) {
        if (item.rect.contains(event.position) && m_selectedBand >= 0) {
            // The first bands' knobs are parameters; an added band's live in the plugin's state, with nothing to automate.
            const auto& band = m_bands[static_cast<size_t>(m_selectedBand)];
            const int id = !band.legacySlot            ? -1
                           : item.knob == Knob::Freq   ? static_cast<int>(band.freqId)
                           : item.knob == Knob::Gain   ? static_cast<int>(band.gainId)
                           : item.knob == Knob::Q      ? static_cast<int>(band.qId)
                                                       : -1;
            if (id >= 0 && knobMenuAt(event, item.rect, static_cast<uint32_t>(id))) return true;
            openBandContextMenu(m_selectedBand, event.position);
            return true;
        }
    }
    const int graphIdx = hitTestGraphNode(event.position.x, event.position.y);
    if (graphIdx >= 0) {
        openBandContextMenu(graphIdx, event.position);
        return true;
    }
    // Right-click on the empty graph: the analyzer's finer settings (tilt, channels, decay, freeze, masking).
    if (graphInnerBounds(m_graphBounds).contains(event.position)) {
        m_lookMenu = LookMenu::Analyzer;
        const float w = 200.0f, h = 6.0f * EditorKit::kMenuRowHeight + 2.0f;
        const auto win = getBounds();
        m_lookMenuRect = {std::clamp(event.position.x, win.x + 4.0f, win.right() - w - 4.0f),
                          std::clamp(event.position.y, win.y + 4.0f, win.bottom() - h - 4.0f), w, h};
        return true;
    }
    return false;
}

bool AestraEQEditor::handleOpenMenusClick(const NUIMouseEvent& event) {
    const auto onInspectorDropdown = [this](const NUIPoint& p) {
        for (const auto& item : m_inspectorItems)
            if (item.kind == InspectorItem::Kind::Dropdown && item.rect.contains(p)) return true;
        return false;
    };
    if (m_lookMenu != LookMenu::None && event.pressed && event.button == NUIMouseButton::Left) {
        const int row = EditorKit::menuRowAt(m_lookMenuRect, lookMenuLabels().size(), event.position);
        if (row >= 0) pickLookMenu(row);
        m_lookMenu = LookMenu::None;
        m_slopeMenuSlot = -1;
        setDirty(true);
        return true; // a press outside an open list only closes it
    }
    if (m_typeMenuBand >= 0 && event.pressed && event.button == NUIMouseButton::Left) {
        for (size_t i = 0; i < m_typeOptionRects.size(); ++i) {
            if (m_typeOptionRects[i].contains(event.position)) {
                setBandType(m_typeMenuBand, static_cast<uint32_t>(i));
                return true;
            }
        }
        if (!m_typeMenuRect.contains(event.position)) {
            m_typeMenuBand = -1;
            m_hoveredTypeOption = -1;
            setDirty(true);
            if (onInspectorDropdown(event.position)) return true; // a press on its own field closes it
        }
    }

    if (m_stereoMenuBand >= 0 && event.pressed && event.button == NUIMouseButton::Left) {
        for (size_t i = 0; i < m_stereoOptionRects.size(); ++i) {
            if (m_stereoOptionRects[i].contains(event.position)) {
                setBandStereoMode(m_stereoMenuBand, static_cast<uint32_t>(i));
                return true;
            }
        }
        if (!m_stereoMenuRect.contains(event.position)) {
            m_stereoMenuBand = -1;
            m_hoveredStereoOption = -1;
            setDirty(true);
            if (onInspectorDropdown(event.position)) return true; // a press on its own field closes it
        }
    }
    return false;
}

bool AestraEQEditor::handleTopRowAndTabsClick(const NUIMouseEvent& event) {
    if (m_instance && m_outputSlider.onMouse(event, *m_instance)) {
        setDirty(true);
        return true;
    }
    if (!event.pressed || event.button != NUIMouseButton::Left)
        return false;
    const NUIPoint p = event.position;
    if (m_analyzerSegRect.contains(p)) {
        const int cell = std::clamp(static_cast<int>((p.x - m_analyzerSegRect.x) / (m_analyzerSegRect.width / 3.0f)), 0, 2);
        m_analyzerOff = cell == 0;
        if (cell > 0 && m_analyzerSourceIndex != static_cast<uint32_t>(cell - 1)) cycleAnalyzerSource();
        setDirty(true);
        return true;
    }
    if (m_curveScaleRect.contains(p)) {
        m_lookMenu = m_lookMenu == LookMenu::Range ? LookMenu::None : LookMenu::Range;
        layoutControls();
        setDirty(true);
        return true;
    }
    if (m_polarityRect.contains(p)) {
        setPolarityInverted(!polarityInverted());
        return true;
    }
    for (size_t i = 0; i < m_tabRects.size() && i < m_bands.size(); ++i) {
        if (!m_tabRects[i].contains(p)) continue;
        m_selectedBand = static_cast<int>(i);
        if (event.doubleClick) setBandValue(static_cast<int>(i), Knob::Enable, m_bands[i].enabled ? 0.0f : 1.0f);
        m_typeMenuBand = -1;
        m_stereoMenuBand = -1;
        closeBandContextMenu();
        setDirty(true);
        return true;
    }
    if (m_addBandRect.contains(p)) {
        // A new slot in the next free place (7 to 24), a bell at 1 kHz and 0 dB, selected.
        auto eq = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraEQ>(m_instance);
        const int32_t slot = eq ? eq->createDynamicBandAtGraphPoint(std::log10(1000.0f / 20.0f) / std::log10(1000.0f) /* 1 kHz on the 20 Hz to 20 kHz axis */, 0.5f) : -1;
        if (slot >= 0) {
            appendDynamicBand(static_cast<uint32_t>(slot));
            m_selectedBand = static_cast<int>(m_bands.size()) - 1;
            m_dynamicView = false;
            setDirty(true);
        }
        return true;
    }
    if (m_viewSegRect.contains(p)) {
        if (m_selectedBand >= 0 && m_selectedBand < static_cast<int>(m_bands.size()) &&
            !m_bands[static_cast<size_t>(m_selectedBand)].legacySlot && m_bands[static_cast<size_t>(m_selectedBand)].usesGain) {
            m_dynamicView = p.x >= m_viewSegRect.x + m_viewSegRect.width * 0.5f;
            setDirty(true);
        }
        return true;
    }
    return false;
}

bool AestraEQEditor::handleInspectorMouse(const NUIMouseEvent& event) {
    const int sel = m_selectedBand;
    if (sel < 0 || sel >= static_cast<int>(m_bands.size()))
        return false;
    const bool press = event.pressed && event.button == NUIMouseButton::Left;
    if (press) {
        for (const auto& item : m_inspectorItems) {
            if (!item.rect.contains(event.position)) continue;
            if (item.kind == InspectorItem::Kind::Toggle) {
                setBandValue(sel, item.knob, inspectorValue(sel, item.knob) > 0.5f ? 0.0f : 1.0f);
                return true;
            }
            if (item.kind == InspectorItem::Kind::Dropdown) {
                m_typeMenuBand = item.knob == Knob::Type && m_typeMenuBand != sel ? sel : -1;
                m_stereoMenuBand = item.knob == Knob::Stereo && m_stereoMenuBand != sel ? sel : -1;
                const bool slope = item.knob == Knob::Slope && m_lookMenu != LookMenu::Slope;
                m_lookMenu = slope ? LookMenu::Slope : LookMenu::None;
                m_slopeMenuSlot = slope ? static_cast<int>(m_bands[static_cast<size_t>(sel)].slotIndex) : -1;
                m_hoveredTypeOption = -1;
                m_hoveredStereoOption = -1;
                layoutControls();
                setDirty(true);
                return true;
            }
            if (event.doubleClick) {
                // On the value text: type an exact value (Freq, Gain, Q). On the knob: the kit's reset to default.
                const float discBottom = item.rect.y + EditorKit::emberKnobDiscSize(EditorKit::KnobSize::Medium);
                const bool onValue = event.position.y > discBottom + 14.0f;
                if (onValue && (item.knob == Knob::Freq || item.knob == Knob::Gain || item.knob == Knob::Q))
                    beginNumericEdit(sel, item.knob);
                else
                    resetBandControlToDefault(sel, item.knob);
                setDirty(true);
                return true;
            }
        }
    }
    std::vector<KnobTarget> knobs;
    for (const auto& item : m_inspectorItems)
        if (item.kind == InspectorItem::Kind::Knob)
            knobs.push_back({item.rect, kInspectorKnobBase + static_cast<uint32_t>(item.knob)});
    // A drag stays on the band it started on, whatever the selection does meanwhile (Tab mid-drag).
    const int dragBand = knobDragParam() >= 0 && bandIndexOfSlot(m_inspectorDragSlot) >= 0 ? bandIndexOfSlot(m_inspectorDragSlot) : sel;
    const auto get = [this, dragBand](uint32_t id) { return inspectorValue(dragBand, static_cast<Knob>(id - kInspectorKnobBase)); };
    const auto set = [this, dragBand](uint32_t id, float v) { setBandValue(dragBand, static_cast<Knob>(id - kInspectorKnobBase), v); };
    const bool taken = handleKnobDrag(event, knobs.data(), knobs.size(), 160.0f, get, set);
    if (knobDragParam() < 0) m_inspectorDragSlot = -1;
    else if (m_inspectorDragSlot < 0) m_inspectorDragSlot = static_cast<int>(m_bands[static_cast<size_t>(dragBand)].slotIndex);
    return taken;
}

bool AestraEQEditor::handleWheel(const NUIMouseEvent& event) {
    if (event.wheelDelta != 0.0f && m_outputSlider.rect.contains(event.position)) {
        const float stepDb = (event.modifiers & NUIModifiers::Shift) ? 0.1f : 1.0f;
        setOutputGain(outputGain() + (event.wheelDelta > 0 ? stepDb : -stepDb) / 36.0f);
        return true;
    }

    // Wheel on graph nodes adjusts Q/slope
    if (event.wheelDelta != 0.0f) {
        int idx = hitTestGraphNode(event.position.x, event.position.y);
        if (idx >= 0) {
            auto& bd = m_bands[idx];
            m_selectedBand = idx;
            if (bd.usesSlope) {
                const float cur = std::round(quantizeSlopeNorm(bd.q) * 6.0f);
                const float nx = std::clamp(cur + (event.wheelDelta > 0 ? 1.0f : -1.0f), 0.0f, 6.0f);
                bd.q = nx / 6.0f;
            } else {
                const float step = (event.modifiers & NUIModifiers::Shift) ? 0.01f : 0.04f;
                bd.q = std::clamp(bd.q + (event.wheelDelta > 0 ? step : -step), 0.0f, 1.0f);
            }
            if (bd.legacySlot && m_instance)
                m_instance->setParameter(bd.qId, bd.q);
            else
                writeDynamicBandSnapshot(idx);
            setDirty(true);
            return true;
        }
    }
    return false;
}

bool AestraEQEditor::handlePress(const NUIMouseEvent& event) {
    if (!event.pressed || event.button != NUIMouseButton::Left)
        return false;
    m_graphCursorVisible = false; // a press grabs or adds a node; the add preview is done
        int detectorIdx = hitTestDynamicDetectorHandle(event.position.x, event.position.y);
        if (detectorIdx >= 0) {
            m_selectedBand = detectorIdx;
            m_draggingDetectorBand = detectorIdx;
            auto& bd = m_bands[static_cast<size_t>(detectorIdx)];
            m_graphDragStartPosition = event.position;
            m_detectorDragStartFreq = bd.sidechainFreq;
            m_detectorDragStartQ = bd.sidechainQ;
            updateDynamicDetectorFromGraphPosition(detectorIdx, event.position, event.modifiers);
            return true;
        }
        int idx = hitTestGraphNode(event.position.x, event.position.y);
        if (idx >= 0) {
            m_selectedBand = idx;
            auto& bd = m_bands[static_cast<size_t>(idx)];
            if (event.doubleClick) {
                beginNumericEdit(idx, bd.usesGain ? Knob::Gain : Knob::Q);
                return true;
            }
            if (!bd.enabled) {
                setBandValue(idx, Knob::Enable, 1.0f);
            }
            m_draggingGraphBand = idx;
            m_graphDragStartPosition = event.position;
            m_graphDragStartFreq = bd.freq;
            m_graphDragStartGain = bd.gain;
            updateBandFromGraphPosition(idx, event.position, event.modifiers);
            return true;
        }
        if (graphInnerBounds(m_graphBounds).contains(event.position) && createBandAtGraphPoint(event.position)) {
            m_draggingGraphBand = m_selectedBand;
            m_graphDragStartPosition = event.position;
            m_graphDragStartFreq = m_selectedBand >= 0 ? m_bands[static_cast<size_t>(m_selectedBand)].freq : 0.5f;
            m_graphDragStartGain = m_selectedBand >= 0 ? m_bands[static_cast<size_t>(m_selectedBand)].gain : 0.5f;
            return true;
        }
    return false;
}

bool AestraEQEditor::handleDragUpdate(const NUIMouseEvent& event) {
    if (m_draggingGraphBand >= 0) {
        updateBandFromGraphPosition(m_draggingGraphBand, event.position, event.modifiers);
        if (!event.pressed && event.button == NUIMouseButton::Left)
            m_draggingGraphBand = -1;
        return true;
    }
    if (m_draggingDetectorBand >= 0) {
        updateDynamicDetectorFromGraphPosition(m_draggingDetectorBand, event.position, event.modifiers);
        if (!event.pressed && event.button == NUIMouseButton::Left)
            m_draggingDetectorBand = -1;
        return true;
    }
    return false;
}

void AestraEQEditor::handleHoverUpdate(const NUIMouseEvent& event) {
    if (event.pressed || event.released)
        return;
    // The Ember controls read hoverPoint() as they draw; a move only has to ask for a frame.
    setDirty(true);
    const int detectorIdx = hitTestDynamicDetectorHandle(event.position.x, event.position.y);
    const int graphIdx = detectorIdx >= 0 ? -1 : hitTestGraphNode(event.position.x, event.position.y);
    const auto inner = graphInnerBounds(m_graphBounds);
    const bool menuOpen = m_lookMenu != LookMenu::None || m_typeMenuBand >= 0 || m_stereoMenuBand >= 0 ||
                          bandMenuOpen();
    m_graphCursorVisible = !menuOpen && inner.contains(event.position) && graphIdx < 0 && detectorIdx < 0;
    m_graphCursorPoint = event.position;
    m_hoveredBand = graphIdx;
    m_hoveredBandFromGraph = graphIdx >= 0;
    auto rowUnder = [&](const auto& rects) {
        for (size_t i = 0; i < rects.size(); ++i)
            if (rects[i].contains(event.position)) return static_cast<int>(i);
        return -1;
    };
    m_hoveredTypeOption = m_typeMenuBand >= 0 ? rowUnder(m_typeOptionRects) : -1;
    m_hoveredStereoOption = m_stereoMenuBand >= 0 ? rowUnder(m_stereoOptionRects) : -1;
}

} // namespace AestraUI
