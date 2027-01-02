// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// V82-T1 (FD-50 board 8): automation as a lane of its own under its track. "Automate Volume" opens one row under
// that track; other tracks and their clips stay as they are. The row is a TrackUIComponent for the same playlist
// lane in automation mode: it draws no clips, its curve is the track's colour with small square points, and its
// header names the parameter (▾ switches it), shows the value at the playhead, and × hides the row without
// deleting the curve. A track whose automation row is hidden but holds points shows a small curve mark next to
// its name; clicking it brings the row back. Kept out of TrackUIComponent.cpp, which is at its size pin.
#include "TrackUIComponent.h"

#include "AutomationLaneEditing.h"
#include "Models/AutomationPlaces.h"
#include "Models/KnobAutomation.h"
#include "TextFit.h"
#include "NUIContextMenu.h"
#include "../AestraUI/Core/NUICanvasBed.h"
#include "TimelineClipPaint.h"
#include "TimelineCurvePaint.h"
#include "TrackManager.h"
#include "TrackManagerUI.h"
#include "TrackManagerUIMath.h"
#include "../AestraUI/Platform/NUIPlatformBridge.h"
#include "../AestraUI/Core/NUISkin.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Graphics/NUIRenderer.h"

#include <algorithm>
#include <cmath>

namespace Aestra {
namespace Audio {

namespace {

constexpr float kHideBoxSize = 16.0f;

AestraUI::NUIComponent* rootOf(AestraUI::NUIComponent* component) {
    while (component && component->getParent()) component = component->getParent();
    return component;
}

} // namespace

void TrackUIComponent::setAutomationRow(const AutomationRef& target, std::function<void(const AutomationRef&)> onSwitch,
                                        std::function<void()> onHide) {
    m_isAutomationRow = true;
    m_playlistMode = PlaylistMode::Automation;
    m_onAutomationRowSwitch = std::move(onSwitch);
    m_onAutomationRowHide = std::move(onHide);
    setEditedAutomationTarget(target);
    hideTrackControlsForAutomationRow();
}

void TrackUIComponent::hideTrackControlsForAutomationRow() {
    for (const auto& widget : {std::static_pointer_cast<AestraUI::NUIComponent>(m_muteButton),
                               std::static_pointer_cast<AestraUI::NUIComponent>(m_soloButton),
                               std::static_pointer_cast<AestraUI::NUIComponent>(m_recordButton),
                               std::static_pointer_cast<AestraUI::NUIComponent>(m_nameLabel),
                               std::static_pointer_cast<AestraUI::NUIComponent>(m_expandButton),
                               std::static_pointer_cast<AestraUI::NUIComponent>(m_laneCountLabel),
                               std::static_pointer_cast<AestraUI::NUIComponent>(m_laneCountIcon)}) {
        if (widget) widget->setVisible(false);
    }
}

void TrackUIComponent::renderAutomationRowHeader(AestraUI::NUIRenderer& renderer,
                                                 const AestraUI::NUIRect& controlArea) {
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const PlaylistLane* lane = m_trackManager ? m_trackManager->getPlaylistModel().getLane(m_laneId) : nullptr;
    if (!lane) return;
    const AestraUI::NUIColor ink = ClipPaint::laneIdentity(m_trackManager, *lane);

    // One step lighter than the track's chrome, with the track's colour bar, so it reads as part of the track.
    if (AestraUI::Skin::on()) { // a card like the track's own, hung under it by the same colour strip
        const auto card = headerCard(controlArea);
        renderer.fillRect(controlArea, theme.getColor("backgroundPrimary"));
        AestraUI::Depth::card(renderer, card, 8.0f);
        renderer.fillRoundedRect({card.x + 5.0f, card.y + 6.0f, 3.0f, std::max(4.0f, card.height - 12.0f)}, 1.5f, ink);
    } else {
        renderer.fillRect(controlArea, theme.getColor("trackChrome"));
        renderer.fillRect(controlArea, AestraUI::NUIColor::white().withAlpha(0.03f));
        renderer.fillRect({controlArea.x, controlArea.y, 3.0f, controlArea.height}, ink);
        renderer.drawLine({controlArea.right(), controlArea.y}, {controlArea.right(), controlArea.bottom()}, 1.0f,
                          theme.getColor("borderSubtle").withAlpha(0.24f));
    }

    // "↳ Volume ▾" — the parameter, and the switch. Arrow and caret are drawn: the UI font has neither glyph.
    const float labelSize = theme.getFontSize("s");
    // A knob's name is as long as its effect makes it, and gives way to the value at the right: first the effect's name goes
    // (the ▾ menu still says it), then the end of the knob's.
    const float labelRoom = std::max(40.0f, controlArea.width - 134.0f);
    std::string label = automationLabel(*m_trackManager, m_laneId, m_editedAutomationTarget);
    if (const size_t knobAt = label.find(": ");
        knobAt != std::string::npos && renderer.measureText(label, labelSize).width > labelRoom)
        label.erase(0, knobAt + 2);
    if (const size_t word = label.rfind(' '); !m_editedAutomationTarget.isKnob() && word != std::string::npos) // "Night A.. volume"
        label = AestraUI::ellipsizeEnd(renderer, label.substr(0, word), labelSize,
                                       std::max(20.0f, labelRoom - renderer.measureText(label.substr(word), labelSize).width)) +
                label.substr(word);
    label = AestraUI::ellipsizeEnd(renderer, label, labelSize, labelRoom);
    const AestraUI::NUIColor text = theme.getColor("textPrimary").withAlpha(0.86f);
    const float cy = std::round(controlArea.y + controlArea.height * 0.5f);
    const float arrowX = controlArea.x + 18.0f;
    renderer.fillRect({arrowX, cy - 6.0f, 1.0f, 6.0f}, text.withAlpha(0.5f)); // ↳: down, then right to an arrowhead
    renderer.fillRect({arrowX, cy, 7.0f, 1.0f}, text.withAlpha(0.5f));
    renderer.fillRect({arrowX + 5.0f, cy - 2.0f, 1.0f, 5.0f}, text.withAlpha(0.5f));
    const float labelX = arrowX + 12.0f;
    const float labelWidth = renderer.measureText(label, labelSize).width;
    renderer.drawText(label, {labelX, std::round(renderer.calculateTextY(controlArea, labelSize))}, labelSize, text);
    const float caretX = labelX + labelWidth + 7.0f;
    for (int i = 0; i < 3; ++i) { // ▾, as the toolbar's SNAP caret
        renderer.fillRect({caretX - 2.0f + static_cast<float>(i), cy - 1.0f + static_cast<float>(i),
                           5.0f - 2.0f * static_cast<float>(i), 1.0f},
                          text.withAlpha(0.6f));
    }
    m_automationTargetRect = {arrowX - 4.0f, controlArea.y + 4.0f, caretX + 7.0f - (arrowX - 4.0f), controlArea.height - 8.0f};

    // × at the right edge, then the value at the playhead to its left, in the track's colour.
    m_automationHideRect = {controlArea.right() - kHideBoxSize - 6.0f,
                            std::round(controlArea.y + (controlArea.height - kHideBoxSize) * 0.5f), kHideBoxSize,
                            kHideBoxSize};
    renderer.drawTextCentered("\xC3\x97", m_automationHideRect, labelSize, theme.getColor("textSecondary").withAlpha(0.6f));

    const int curveIndex = automationCurveIndexFor(lane->automationCurves, m_editedAutomationTarget);
    const double beat = m_trackManager->getUIPosition() * std::max(1.0, m_trackManager->getPlaylistModel().getBPM()) / 60.0;
    // A selected node's level when one is picked (a click says "where is THIS one"), else the level at the playhead.
    AutomationHeaderReadout readout = automationHeaderReadout(
        curveIndex >= 0 ? &lane->automationCurves[static_cast<size_t>(curveIndex)] : nullptr,
        knobValueNow(*m_trackManager, m_editedAutomationTarget) // with no points the knob is free: say where it stands
            .value_or(makeAutomationCurve(m_editedAutomationTarget).getDefaultValue()),
        beat);
    std::string valueText = automationValueLabel(m_editedAutomationTarget.target, readout.value);
    AutomationRef knob = m_editedAutomationTarget;
    if (curveIndex >= 0) knob = AutomationRef::of(lane->automationCurves[static_cast<size_t>(curveIndex)]);
    if (const auto unit = knobText(*m_trackManager, knob)) { // a knob reads in its own unit, as its window writes it
        valueText = knobValueLabel(*unit, readout.value);
        const size_t versus = readout.delta.find(" vs ");
        const std::string delta = knobDeltaLabel(*unit, readout.value, readout.neighbour);
        if (versus != std::string::npos) readout.delta = delta.empty() ? "" : delta + readout.delta.substr(versus);
    }
    const float valueSize = theme.getFontSize("xs");
    const float room = m_automationHideRect.x - 6.0f - (m_automationTargetRect.right() + 6.0f);
    if (!readout.delta.empty() && renderer.measureText(readout.delta, valueSize).width > room)
        readout.delta.clear(); // no room beside a long name: the value matters more than the comparison
    const float markerWidth = readout.isNode ? 9.0f : 0.0f; // a node's value wears the node's dot
    // With a neighbour to compare against, the node's level sits above and how far it is from that neighbour below;
    // otherwise the single readout stays centred, as at the playhead.
    const bool twoLines = readout.isNode && !readout.delta.empty();
    const float deltaWidth = twoLines ? renderer.measureText(readout.delta, valueSize).width : 0.0f;
    const float valueWidth = std::max(renderer.measureText(valueText, valueSize).width + markerWidth, deltaWidth);
    const float valueX = std::max(m_automationTargetRect.right() + 6.0f, m_automationHideRect.x - 6.0f - valueWidth);
    const float lineShift = twoLines ? 6.0f : 0.0f;
    const float valueY = std::round(renderer.calculateTextY(controlArea, valueSize)) - lineShift;
    if (readout.isNode) {
        renderer.fillCircle({valueX + 2.5f, std::round(cy - lineShift)}, 2.5f, theme.getColor("textPrimary"));
    }
    renderer.drawText(valueText, {valueX + markerWidth, valueY}, valueSize, ink);
    if (twoLines) renderer.drawText(readout.delta, {valueX, valueY + 13.0f}, valueSize, ink.withAlpha(0.62f));
}

bool TrackUIComponent::handleAutomationRowHeaderMouse(const AestraUI::NUIMouseEvent& event) {
    const bool leftPress = event.pressed && event.button == AestraUI::NUIMouseButton::Left;
    if (!m_isAutomationRow) {
        // A track row's mark for hidden automation brings its row back.
        if (leftPress && m_hasHiddenAutomation && m_onShowAutomation &&
            m_hiddenAutomationMarkRect.contains(event.position)) {
            m_onShowAutomation();
            return true;
        }
        return false;
    }
    const auto& layout = AestraUI::NUIThemeManager::getInstance().getLayoutDimensions();
    const AestraUI::NUIRect bounds = getBounds();
    // The header ends kAutomationEdgeSlop short of the lane: a point at beat 0 sits ON the lane's left edge, and its
    // left half belongs to the lane (it used to be swallowed here, so the first point could not be picked up).
    const AestraUI::NUIRect controlArea(bounds.x, bounds.y,
                                        std::max(0.0f, std::min(layout.trackControlsWidth, bounds.width) - kAutomationEdgeSlop),
                                        bounds.height);
    if (!controlArea.contains(event.position)) return false;
    if (leftPress && m_automationHideRect.contains(event.position)) {
        if (m_onAutomationRowHide) m_onAutomationRowHide();
        return true;
    }
    if (leftPress && m_automationTargetRect.contains(event.position)) {
        showAutomationTargetMenu({m_automationTargetRect.x, m_automationTargetRect.bottom()});
        return true;
    }
    return event.pressed || event.released; // the header is the row's own: no track selection or M/S/R under it
}

void TrackUIComponent::showAutomationTargetMenu(const AestraUI::NUIPoint& anchor) {
    if (!m_trackManager) return;
    if (m_automationTargetMenu) {
        if (auto* parent = m_automationTargetMenu->getParent()) parent->removeChild(m_automationTargetMenu);
    }
    m_automationTargetMenu = std::make_shared<AestraUI::NUIContextMenu>();
    auto& tm = *m_trackManager;
    const auto pick = [this, weakSelf = weak_from_this()](const AutomationPlace& place, AutomationTarget target, bool all) {
        if (weakSelf.expired() || !m_onAutomationPlacePicked) return;
        const auto picked = m_onAutomationPlacePicked; // the row can be rebuilt while it runs
        picked(place, target, all);
    };
    const auto fill = [&](AestraUI::NUIContextMenu& menu, AutomationTarget target) {
        const auto places = automationPlaces(tm, m_laneId);
        std::vector<AutomationRef> listed;
        for (const auto& place : places) {
            const AutomationRef ref = automationRefFor(place, target);
            const std::string word = target == AutomationTarget::Pan ? " pan" : " volume";
            const std::string label = place.unit != 0 || !place.name.empty() ? place.name + word : automationTargetLabel(ref);
            const bool current = place.unit == 0 && m_editedAutomationTarget.target == target && m_editedAutomationTarget.channel == ref.channel;
            if (place.unit == 0) listed.push_back(ref);
            menu.addRadioItem(label, "automationRowTarget", current, [pick, place, target]() { pick(place, target, false); });
        }
        // Curves this track already has for something else: a bus, or a sound that is no longer in its patterns.
        const auto offer = [&](const AutomationRef& ref) {
            if (ref.target != target || ref.channel == 0 || std::find(listed.begin(), listed.end(), ref) != listed.end() || !tm.getChannelById(ref.channel)) return;
            listed.push_back(ref);
            menu.addRadioItem(automationLabel(tm, m_laneId, ref), "automationRowTarget", m_editedAutomationTarget == ref,
                              [pick, ref]() { pick({ref.channel, "", 0}, ref.target, false); });
        };
        if (const auto* lane = tm.getPlaylistModel().getLane(m_laneId))
            for (const auto& curve : lane->automationCurves) offer(AutomationRef::of(curve));
        offer(m_editedAutomationTarget);
        if (places.size() < 2) return;
        const auto all = planAutomateAll(tm, m_laneId);
        auto item = std::make_shared<AestraUI::NUIContextMenuItem>(target == AutomationTarget::Pan ? "All sounds' pan" : "All sounds' volume");
        item->setNote(!all.possible ? "They go to different buses" : all.bus != 0 ? "Uses their bus" : "Makes a bus");
        item->setEnabled(all.possible);
        item->setOnClick([pick, target]() { pick({}, target, true); });
        menu.addItem(item);
    };
    fill(*m_automationTargetMenu, AutomationTarget::Volume);
    if (automationPlaces(tm, m_laneId).size() < 2) {
        fill(*m_automationTargetMenu, AutomationTarget::Pan);
    } else {
        auto pans = std::make_shared<AestraUI::NUIContextMenu>();
        fill(*pans, AutomationTarget::Pan);
        m_automationTargetMenu->addSubmenu("Pan", pans);
    }
    // Then every knob automated on this track, and the one just chosen from an effect's window.
    std::vector<AutomationRef> refs;
    const auto offer = [&refs](const AutomationRef& ref) {
        if (ref.isKnob() && std::find(refs.begin(), refs.end(), ref) == refs.end()) refs.push_back(ref);
    };
    if (const auto* lane = tm.getPlaylistModel().getLane(m_laneId))
        for (const auto& curve : lane->automationCurves) offer(AutomationRef::of(curve));
    offer(m_editedAutomationTarget);
    if (!refs.empty()) m_automationTargetMenu->addSeparator();
    for (const AutomationRef& target : refs) {
        m_automationTargetMenu->addRadioItem(automationTargetLabel(target), "automationRowTarget",
                                             target == m_editedAutomationTarget,
                                             [this, weakSelf = weak_from_this(), target]() {
                                                 if (weakSelf.expired()) return;
                                                 setEditedAutomationTarget(target);
                                                 if (m_onAutomationRowSwitch) m_onAutomationRowSwitch(target);
                                             });
    }
    AestraUI::NUIComponent* root = rootOf(this);
    if (!root) return;
    root->addChild(m_automationTargetMenu);
    m_automationTargetMenu->setOwner(weak_from_this());
    m_automationTargetMenu->showAt(anchor);
    root->repaint();
}

void TrackUIComponent::renderAutomationLayer(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& bounds, float gridStartX) {
    auto& playlist = m_trackManager->getPlaylistModel();
    auto lane = playlist.getLane(m_laneId);
    if (!lane) return;

    auto& theme = AestraUI::NUIThemeManager::getInstance();
    // FD-50 board 8: the curve is the track's colour.
    const AestraUI::NUIColor ink = ClipPaint::laneIdentity(m_trackManager, *lane);
    
    // Automation Area bounds (exclude controls)
    AestraUI::NUIRect gridArea(gridStartX, bounds.y, bounds.width - (gridStartX - bounds.x), bounds.height);

    // V8-A2: the edited curve draws at full strength, the others recede, so the
    // lane shows which curve a click edits while keeping every curve visible.
    int editedIndex = automationCurveIndexFor(lane->automationCurves, m_editedAutomationTarget);
    if (editedIndex < 0 && !m_automationTargetChosen && !lane->automationCurves.empty()) editedIndex = 0;
    renderAutomationClips(renderer, bounds, gridStartX, editedIndex);
    if (editedIndex < 0) { // no curve until the first point: a faint line where the control stands, as the header says
        const double now = knobValueNow(*m_trackManager, m_editedAutomationTarget)
                               .value_or(makeAutomationCurve(m_editedAutomationTarget).getDefaultValue());
        const float y = automationYOfValue(m_editedAutomationTarget.target, now, gridArea.y, gridArea.height);
        renderer.drawLine({gridArea.x, y}, {gridArea.right(), y}, 1.5f, ink.withAlpha(0.55f));
    }
    for (size_t ci = 0; ci < lane->automationCurves.size(); ++ci) {
        const auto& curve = lane->automationCurves[ci];
        if (!curve.isVisible()) continue;
        const bool edited = static_cast<int>(ci) == editedIndex;
        const AutomationTarget target = curve.getAutomationTarget();
        auto yOf = [&](double v) {
            return automationYOfValue(target, v, gridArea.y, gridArea.height);
        };

        const auto& points = curve.getPoints();
        if (points.empty()) {
            // Draw a flat line at default value if no points
            float y = yOf(curve.getDefaultValue());
            renderer.drawLine(AestraUI::NUIPoint(gridArea.x, y),
                              AestraUI::NUIPoint(gridArea.right(), y),
                              1.5f, ink.withAlpha(edited ? 0.55f : 0.2f));
            continue;
        }

        double bpm = m_trackManager ? m_trackManager->getPlaylistModel().getBPM() : 120.0;
        double sampleRate = m_trackManager ? m_trackManager->getPlaylistModel().getProjectSampleRate() : 48000.0;
        double samplesPerBeat = (sampleRate * 60.0) / std::max(bpm, 1.0);

        AestraUI::NUIColor curveColor = ink.withAlpha(edited ? 1.0f : 0.35f);

        // Draw lines between points
        std::vector<AestraUI::NUIPoint> polyPoints;
        polyPoints.reserve(1024);

        for (size_t i = 1; i < points.size(); ++i) {
            const auto& p1 = points[i-1];
            const auto& p2 = points[i];
            
            const float sx1 = gridStartX + (static_cast<float>(p1.beat) * m_pixelsPerBeat) - m_timelineScrollOffset;
            const float sy1 = yOf(p1.value);
            const float sx2 = gridStartX + (static_cast<float>(p2.beat) * m_pixelsPerBeat) - m_timelineScrollOffset;
            const float sy2 = yOf(p2.value);

            // Only the part of the segment inside the lane is drawn, sampled at full density (visibleSegmentSpan).
            const SegmentSpan span = visibleSegmentSpan(sx1, sx2, gridArea.x, gridArea.right());
            if (span.empty()) continue; // wholly left or right of the lane
            const float t0 = span.t0, t1 = span.t1;

            // A straight segment inside the row's range is its two ends. A bent one, or one that runs into the top or
            // bottom of the range, gets a vertex every two pixels.
            const auto inRange = [&](double v) { return automationValueAtHeight(target, automationHeightOfValue(target, v)) == v; };
            const bool straight = p1.curve == 0.0f && inRange(p1.value) && inRange(p2.value);
            const float dist = std::hypot((sx2 - sx1) * (t1 - t0), (sy2 - sy1) * (t1 - t0));
            const int steps = straight ? 1 : std::clamp(static_cast<int>(dist * 0.5f), 8, 512);

            for (int s = 0; s <= steps; ++s) {
                 const double t = static_cast<double>(t0) + static_cast<double>(t1 - t0) * (static_cast<double>(s) / static_cast<double>(steps));
                 const double beat = p1.beat + (p2.beat - p1.beat) * t;
                 const double val = curve.getValueAtBeat(beat, samplesPerBeat);

                 const float x = gridStartX + (static_cast<float>(beat) * m_pixelsPerBeat) - m_timelineScrollOffset;
                 const float y = yOf(val);

                 polyPoints.emplace_back(x, y);
            }
        }
        
        // The level held before the first point and after the last, quieter than the curve you drew.
        const auto xOf = [&](double beat) { return gridStartX + static_cast<float>(beat) * m_pixelsPerBeat - m_timelineScrollOffset; };
        const float fx = xOf(points.front().beat), fy = yOf(points.front().value);
        const float lx = xOf(points.back().beat), ly = yOf(points.back().value);
        const auto held = [&](const HeldLevel& h, float y) {
            if (!h.empty()) renderer.drawLine({h.from, y}, {h.to, y}, CurvePaint::kLine, curveColor.withAlpha(curveColor.a * 0.45f));
        };
        held(heldBefore(fx, gridArea.x, gridArea.right()), fy);
        held(heldAfter(lx, gridArea.x, gridArea.right()), ly);

        if (edited) CurvePaint::fillBelow(renderer, polyPoints, gridArea.bottom(), ink);
        if (polyPoints.size() >= 2)
            renderer.drawPolyline(polyPoints.data(), static_cast<int>(polyPoints.size()), CurvePaint::kLine, curveColor);

        // Points: round, like every other grip. A selected one is larger and white with a violet ring.
        const AestraUI::NUIColor ground = AestraUI::canvasBed();
        for (const auto& p : points) {
            const AestraUI::NUIPoint at(xOf(p.beat), yOf(p.value));
            if (at.x < gridArea.x || at.x > gridArea.right()) continue;
            if (p.selected) {
                CurvePaint::grip(renderer, at, kAutomationSelectedPointRadius, theme.getColor("primary"), ground);
                renderer.fillCircle(at, kAutomationSelectedPointRadius - 1.5f, AestraUI::NUIColor::white());
            } else {
                CurvePaint::grip(renderer, at, kAutomationPointRadius, curveColor, ground);
            }
        }
    }

    // Prompt 1 C/G: the Ctrl+drag marquee, drawn with the piano roll's
    // rubber-band look (PianoRollNoteLayer.cpp: an outline only, so the
    // points it selects stay visible inside it).
    if (m_isMarqueeSelecting && m_marqueeRect.width > 0.0f && m_marqueeRect.height > 0.0f) {
        renderer.strokeRoundedRect(m_marqueeRect, 2.0f, 1.0f, theme.getColor("selectionEdge"));
    }
}

// Prompt 1 C: Ctrl+drag on empty lane space draws a marquee (the piano
// roll's rule); Ctrl+Shift adds to the selection it found at press. A plain
// press still adds a point. The selection is recomputed from the press-time
// flags on every move, so shrinking the box deselects again.
bool TrackUIComponent::handleAutomationMarqueeMouse(const AestraUI::NUIMouseEvent& event, PlaylistLane& lane,
                                                     const AestraUI::NUIRect& bounds, float gridStartX, bool pointHit) {
    auto applyMarquee = [&]() {
        if (m_automationCurvesBefore.size() == lane.automationCurves.size()) {
            for (size_t c = 0; c < lane.automationCurves.size(); ++c) {
                auto& now = lane.automationCurves[c].getPoints();
                const auto& before = m_automationCurvesBefore[c].getPoints();
                if (now.size() == before.size()) {
                    for (size_t i = 0; i < now.size(); ++i) now[i].selected = before[i].selected;
                }
            }
        }
        if (!m_marqueeExtend)
            clearAutomationPointSelection(lane.automationCurves);
        const double beatA =
            timelineGridOffsetToBeat(m_marqueeRect.x - gridStartX, m_timelineScrollOffset, m_pixelsPerBeat);
        const double beatB =
            timelineGridOffsetToBeat(m_marqueeRect.right() - gridStartX, m_timelineScrollOffset, m_pixelsPerBeat);
        const double fracBottom = automationFractionAtY(m_marqueeRect.bottom(), bounds.y, bounds.height);
        const double fracTop = automationFractionAtY(m_marqueeRect.y, bounds.y, bounds.height);
        for (auto& targetCurve : lane.automationCurves) {
            const auto target = targetCurve.getAutomationTarget();
            const auto rect = makeAutomationMarqueeRect(beatA, automationValueAtHeight(target, fracBottom), beatB,
                                                        automationValueAtHeight(target, fracTop));
            selectAutomationPointsInMarquee(targetCurve, rect, true);
        }
    };
    const auto normalizedMarquee = [&]() {
        return AestraUI::NUIRect(std::min(m_marqueeStart.x, event.position.x),
                                 std::min(m_marqueeStart.y, event.position.y),
                                 std::abs(event.position.x - m_marqueeStart.x),
                                 std::abs(event.position.y - m_marqueeStart.y));
    };
    const auto setCapture = [this](bool on) {
        if (auto* parentMgr = dynamic_cast<TrackManagerUI*>(getParent()))
            if (auto* window = parentMgr->getPlatformWindow())
                window->setMouseCapture(on);
    };
    if (m_isMarqueeSelecting) {
        if (event.released && event.button == AestraUI::NUIMouseButton::Left) {
            m_marqueeRect = normalizedMarquee();
            applyMarquee();
            m_isMarqueeSelecting = false;
            setCapture(false);
            setDirty(true);
            repaint();
            if (m_onCacheInvalidationCallback) m_onCacheInvalidationCallback();
            return true;
        }
        if (!event.pressed && !event.released) {
            m_marqueeRect = normalizedMarquee();
            applyMarquee();
            setDirty(true);
            repaint();
            if (m_onCacheInvalidationCallback) m_onCacheInvalidationCallback();
            return true;
        }
        if (event.pressed && event.button == AestraUI::NUIMouseButton::Left)
            m_isMarqueeSelecting = false; // a fresh press supersedes a stale marquee
    }
    if (event.pressed && event.button == AestraUI::NUIMouseButton::Left && bounds.contains(event.position) &&
        !pointHit && (event.modifiers & AestraUI::NUIModifiers::Ctrl)) {
        m_isMarqueeSelecting = true;
        m_marqueeExtend = (event.modifiers & AestraUI::NUIModifiers::Shift) != 0;
        m_marqueeStart = event.position;
        m_marqueeRect = {event.position.x, event.position.y, 0.0f, 0.0f};
        applyMarquee();
        // The marquee takes ownership of the selection keys: clear the
        // competing timeline clip/marker selections (CR round 1).
        if (m_onClipSelectedCallback)
            m_onClipSelectedCallback(this, ClipInstanceID{});
        setCapture(true);
        setDirty(true);
        repaint();
        if (m_onCacheInvalidationCallback) m_onCacheInvalidationCallback();
        return true;
    }
    return false;
}

// Prompt 1 D: dragging a point. With one selected point this is the original
// absolute move; with several, every selected point on the curve travels
// together by the pointer's delta from its last position, clamped by
// moveSelectedAutomationPointsBy. One undo step is pushed at release either way.
bool TrackUIComponent::resetAutomationPoint(PlaylistLane& lane, int curveIndex, int pointIndex) {
    if (m_pressAddedPoint) return false;
    auto& curve = lane.automationCurves[static_cast<size_t>(curveIndex)];
    selectAutomationPoint(lane.automationCurves, curveIndex, pointIndex, false);
    curve.getPoints()[static_cast<size_t>(pointIndex)].value =
        makeAutomationCurve(curve.getAutomationTarget()).getDefaultValue();
    pushAutomationEditCommand(std::move(m_automationCurvesBefore), "Reset Automation Point");
    m_trackManager->requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
    m_trackManager->markModified();
    setDirty(true);
    repaint();
    if (m_onCacheInvalidationCallback) m_onCacheInvalidationCallback();
    return true;
}

bool TrackUIComponent::dragAutomationPoint(AutomationCurve& curve, double snappedBeat, float value) {
    auto& pts = curve.getPoints();
    if (m_draggedPointIndex < 0 || m_draggedPointIndex >= static_cast<int>(pts.size()))
        return false;
    const double newBeat = snappedBeat;
    const double newValue = static_cast<double>(value);

    int selectedOnCurve = 0;
    for (const auto& p : pts) selectedOnCurve += p.selected ? 1 : 0;
    if (selectedOnCurve > 1 && pts[static_cast<size_t>(m_draggedPointIndex)].selected && m_dragLastBeat >= 0.0) {
        const double grabbedBeatBefore = pts[static_cast<size_t>(m_draggedPointIndex)].beat;
        const float grabbedValueBefore = pts[static_cast<size_t>(m_draggedPointIndex)].value;
        const auto [appliedBeat, appliedValue] = moveSelectedAutomationPointsBy(
            curve, newBeat - m_dragLastBeat, static_cast<float>(newValue - m_dragLastValue));
        const double grabbedBeat = grabbedBeatBefore + appliedBeat;
        const float grabbedValue = grabbedValueBefore + appliedValue;
        for (int i = 0; i < static_cast<int>(pts.size()); ++i) {
            if (pts[static_cast<size_t>(i)].beat == grabbedBeat && pts[static_cast<size_t>(i)].value == grabbedValue) {
                m_draggedPointIndex = i;
                break;
            }
        }
    } else {
        pts[static_cast<size_t>(m_draggedPointIndex)].beat = newBeat;
        pts[static_cast<size_t>(m_draggedPointIndex)].value = value;
        curve.sortPoints();
        // Re-find index after sort
        for (int i = 0; i < static_cast<int>(pts.size()); ++i) {
            if (pts[static_cast<size_t>(i)].beat == newBeat && pts[static_cast<size_t>(i)].value == value) {
                m_draggedPointIndex = i;
                break;
            }
        }
    }
    m_dragLastBeat = newBeat;
    m_dragLastValue = value;

    setDirty(true);
    repaint();
    if (m_onCacheInvalidationCallback) m_onCacheInvalidationCallback();
    return true;
}

void TrackUIComponent::cancelAutomationPointDrag() {
    if (!m_isDraggingPoint && !m_isMarqueeSelecting)
        return;
    m_isDraggingPoint = false;
    m_draggedPointIndex = -1;
    m_draggedCurveIndex = -1;
    m_dragStartBeat = -1.0;
    m_dragStartValue = -1.0f;
    m_dragLastBeat = -1.0;
    m_dragLastValue = -1.0f;
    m_isMarqueeSelecting = false;
    if (auto* parentMgr = dynamic_cast<TrackManagerUI*>(getParent()))
        if (auto* window = parentMgr->getPlatformWindow())
            window->setMouseCapture(false);
}

// Prompt 1 B/H: Delete / Escape for this lane, routed from TrackManagerUI.
bool TrackUIComponent::hasSelectedAutomationPoints() const {
    const PlaylistLane* lane = m_trackManager ? m_trackManager->getPlaylistModel().getLane(m_laneId) : nullptr;
    return lane && selectedAutomationPointCount(lane->automationCurves) > 0;
}

bool TrackUIComponent::deleteSelectedAutomation() {
    auto* lane = m_trackManager ? m_trackManager->getPlaylistModel().getLane(m_laneId) : nullptr;
    if (!lane)
        return false;
    // A Delete while the button is still held: end the drag first, or its
    // captured index would edit whichever point shifts into it (CR round 1).
    cancelAutomationPointDrag();
    // One snapshot for the whole deletion: whichever branch fires, the push
    // below is a single undo step for this lane, retightening its clips.
    auto before = lane->automationCurves;
    bool deleted = false;
    if (deleteSelectedAutomationPoints(lane->automationCurves, -1) > 0) {
        deleted = true; // selected points win over a selected clip
        pushAutomationEditCommand(std::move(before), "Delete Automation Points");
    } else if (m_clipLayer.deleteSelectedClip(*lane)) {
        deleted = true;
        pushAutomationEditCommand(std::move(before), "Delete Automation Clip");
    }
    if (deleted) {
        // The pushed command is constructed already-executed, so nothing
        // rebuilds the graph for the initial edit (CR round 1): without this
        // the deletion is inaudible until some other edit forces a rebuild.
        m_trackManager->requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
        m_trackManager->markModified();
    }
    if (!deleted)
        return false;
    setDirty(true);
    repaint();
    if (m_onCacheInvalidationCallback)
        m_onCacheInvalidationCallback();
    return true;
}

bool TrackUIComponent::clearSelectedAutomationPoints() {
    auto* lane = m_trackManager ? m_trackManager->getPlaylistModel().getLane(m_laneId) : nullptr;
    if (!lane || selectedAutomationPointCount(lane->automationCurves) == 0)
        return false;
    clearAutomationPointSelection(lane->automationCurves);
    setDirty(true);
    repaint();
    if (m_onCacheInvalidationCallback)
        m_onCacheInvalidationCallback();
    return true;
}

// Prompt 1 A: right-click on a point opens this menu; it never deletes at
// once. Each edit snapshots at click time and pushes through the same
// pushAutomationEditCommand path as a drag, so it is one undo step.
void TrackUIComponent::showAutomationPointMenu(const AestraUI::NUIPoint& at, int curveIndex) {
    if (!m_trackManager)
        return;
    auto* lane = m_trackManager->getPlaylistModel().getLane(m_laneId);
    if (!lane || curveIndex < 0 || curveIndex >= static_cast<int>(lane->automationCurves.size()))
        return;
    if (m_automationPointMenu) {
        if (auto* parent = m_automationPointMenu->getParent())
            parent->removeChild(m_automationPointMenu);
    }
    m_automationPointMenu = std::make_shared<AestraUI::NUIContextMenu>();
    TrackManager* manager = m_trackManager;
    const PlaylistLaneID laneId = m_laneId;
    const auto edit = [manager, laneId, weakSelf = weak_from_this()](const char* name, auto&& op) {
        auto self = std::static_pointer_cast<TrackUIComponent>(weakSelf.lock());
        if (!self)
            return;
        auto* targetLane = manager->getPlaylistModel().getLane(laneId);
        if (!targetLane)
            return;
        auto before = targetLane->automationCurves;
        op(targetLane->automationCurves);
        const bool changed = !automationCurvesEqual(before, targetLane->automationCurves);
        self->pushAutomationEditCommand(std::move(before), name);
        if (changed) {
            // As in deleteSelectedAutomation: the already-executed command
            // does not rebuild on push, so publish the edit here (CR round 1).
            manager->requestAudioGraphRebuild(GraphDirtyReason::TimelineChanged);
            manager->markModified();
        }
        self->setDirty(true);
        self->repaint();
        if (auto changed = self->m_onCacheInvalidationCallback)
            changed();
    };

    const int selected = selectedAutomationPointCount(lane->automationCurves);
    const std::string deleteLabel =
        selected > 1 ? "Delete " + std::to_string(selected) + " Points" : "Delete Point";
    m_automationPointMenu->addItem(deleteLabel, [edit]() {
        edit("Delete Automation Points", [](std::vector<AutomationCurve>& curves) {
            deleteSelectedAutomationPoints(curves, -1);
        });
    });
    m_automationPointMenu->addItem("Select all points", [manager, laneId, curveIndex, weakSelf = weak_from_this()]() {
        auto self = std::static_pointer_cast<TrackUIComponent>(weakSelf.lock());
        if (!self)
            return;
        auto* targetLane = manager->getPlaylistModel().getLane(laneId);
        if (!targetLane || curveIndex < 0 || curveIndex >= static_cast<int>(targetLane->automationCurves.size()))
            return;
        selectAllAutomationPoints(targetLane->automationCurves[static_cast<size_t>(curveIndex)]);
        self->setDirty(true);
        self->repaint();
        if (auto changed = self->m_onCacheInvalidationCallback)
            changed();
    });
    m_automationPointMenu->addSeparator();
    // Tension is a point field (AutomationPoint::curve), so these always apply.
    m_automationPointMenu->addItem("Straight", [edit]() {
        edit("Set Automation Point Tension", [](std::vector<AutomationCurve>& curves) {
            for (auto& curve : curves) setSelectedAutomationTension(curve, kAutomationStraightTension);
        });
    });
    m_automationPointMenu->addItem("Smooth", [edit]() {
        edit("Set Automation Point Tension", [](std::vector<AutomationCurve>& curves) {
            for (auto& curve : curves) setSelectedAutomationTension(curve, kAutomationSmoothTension);
        });
    });

    AestraUI::NUIComponent* root = rootOf(this);
    if (!root)
        return;
    root->addChild(m_automationPointMenu);
    m_automationPointMenu->setOwner(weak_from_this());
    m_automationPointMenu->showAt(at);
    root->repaint();
}

} // namespace Audio
} // namespace Aestra
