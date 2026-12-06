// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UnitRow.h"

#include "../../AestraCore/include/AestraLog.h"
#include "AudioEngine.h"
#include "Commands/AssignUnitToFirstFreeInsertCommand.h"
#include "Commands/CommandTransaction.h"
#include "Commands/EditPatternNotesCommand.h"
#include "Commands/CreateRoleBusCommand.h"
#include "Commands/SetRoleCommand.h"
#include "Commands/SetUnitMixerChannelCommand.h"
#include "Commands/SetUnitMuteCommand.h"
#include "Commands/SetUnitSoloCommand.h"
#include "UnitGroupMenu.h"
#include "NUIRenderer.h"
#include "NUIThemeSystem.h"
#include "PluginBrowserPanel.h"
#include "TrackColorPalette.h"
#include "TrackManager.h"

#include <algorithm>
#include <chrono>
#include <cmath>
namespace AestraUI {

namespace {
bool usesStepSequencerForType(Aestra::Audio::UnitType type) {
    return type == Aestra::Audio::UnitType::Sampler || type == Aestra::Audio::UnitType::PitchedSampler;
}

bool usesPianoRollForType(Aestra::Audio::UnitType type) {
    return type == Aestra::Audio::UnitType::Instrument;
}

NUIColor colorFromUnitValue(uint32_t value) {
    constexpr float scale = 1.0f / 255.0f;
    return NUIColor(static_cast<float>((value >> 16) & 0xff) * scale, static_cast<float>((value >> 8) & 0xff) * scale,
                    static_cast<float>(value & 0xff) * scale, 1.0f);
}

AestraUI::NUIComponent* getRootComponent(AestraUI::NUIComponent* component) {
    AestraUI::NUIComponent* root = component;
    while (root && root->getParent()) {
        root = root->getParent();
    }
    return root;
}

void detachContextMenu(const std::shared_ptr<AestraUI::NUIContextMenu>& menu) {
    if (!menu)
        return;
    if (auto* parent = menu->getParent()) {
        parent->removeChild(menu);
    }
}

void attachAndShowContextMenu(AestraUI::NUIComponent* owner, const std::shared_ptr<AestraUI::NUIContextMenu>& menu,
                              const AestraUI::NUIPoint& position) {
    if (!owner || !menu)
        return;
    AestraUI::NUIComponent* root = getRootComponent(owner);
    if (!root)
        root = owner;
    root->addChild(menu);
    // The menu lives on the root, so it outlives `owner`; bind the owner so the
    // menu drops its (owner-capturing) callbacks if the owner is destroyed
    // while the menu is still up.
    menu->setOwner(owner->weak_from_this());
    menu->showAt(position);
    root->repaint();
}
} // namespace

UnitRow::UnitRow(std::shared_ptr<Aestra::Audio::TrackManager> trackManager, Aestra::Audio::UnitManager& manager,
                 Aestra::Audio::UnitID unitId, Aestra::Audio::PatternID patternId)
    : m_trackManager(trackManager), m_manager(manager), m_unitId(unitId), m_patternId(patternId) {
    this->updateState();
}

void UnitRow::updateState() {
    m_rootMidiNote = m_manager.getUnitRootMidiNote(m_unitId);
    auto* unit = m_manager.getUnit(m_unitId);
    if (unit) {
        m_name = unit->name;
        m_color = unit->color;
        m_group = unit->group;
        m_type = unit->type;
        m_isEnabled = unit->isEnabled;
        m_isArmed = unit->isArmed;
        m_isMuted = unit->isMuted;
        m_isSolo = unit->isSolo;
        m_audioClip =
            unit->audioClipPath.empty() ? "" : unit->audioClipPath.substr(unit->audioClipPath.find_last_of("/\\") + 1);
        m_pluginId = unit->pluginId;
        m_mixerChannelId = unit->targetMixerChannelId;
        m_mixerRouteShortLabel = "M";
        m_mixerRouteName = "Master";
        m_mixerRouteColorIndex = -1;
        if (m_mixerChannelId != Aestra::Audio::MASTER_MIXER_CHANNEL_ID && m_trackManager) {
            bool resolved = false;
            for (size_t i = 0; i < m_trackManager->getChannelCount(); ++i) {
                const auto* channel = m_trackManager->getChannel(i);
                if (channel && channel->getChannelId() == m_mixerChannelId) {
                    m_mixerRouteShortLabel = std::to_string(i + 1);
                    m_mixerRouteName = channel->getName().empty() ? "Channel " + std::to_string(i + 1) : channel->getName();
                    m_mixerRouteColorIndex = resolveTrackColorIndex(channel->getTrackColorIndex(), channel->getColor(), i);
                    resolved = true;
                    break;
                }
            }
            if (!resolved) {
                m_mixerRouteShortLabel = "!";
                m_mixerRouteName = "Missing channel";
            }
        }
        m_audioDurationSeconds = unit->audioDurationSeconds;
        m_audioPreviewWaveform = unit->audioPreviewWaveform;

        switch (m_type) {
        case Aestra::Audio::UnitType::Sampler:
            m_groupLabel = "Sampler";
            break;
        case Aestra::Audio::UnitType::PitchedSampler:
            m_groupLabel = "808";
            break;
        case Aestra::Audio::UnitType::Instrument:
            m_groupLabel = "MIDI";
            break;
        case Aestra::Audio::UnitType::Audio:
            m_groupLabel = "Audio";
            break;
        default:
            m_groupLabel = "Sampler";
            break;
        }

        if (!m_pluginId.empty()) {
            m_sourceSummary = "Plugin";
        } else if (!m_audioClip.empty()) {
            m_sourceSummary = "Sample";
        } else {
            m_sourceSummary = "Empty";
        }
    }

    const auto displayType = shouldUseNoteRoll() ? Aestra::Audio::UnitType::Instrument : m_type;

    // Ensure name label exists and stays in sync
    if (!m_nameLabel) {
        m_nameLabel = std::make_shared<UnitNameLabel>(m_name, displayType);
        addChild(m_nameLabel);
        layoutNameLabel();

        m_nameLabel->m_onOpenEditor = [this]() {
            if ((m_type == Aestra::Audio::UnitType::Sampler ||
                 m_type == Aestra::Audio::UnitType::PitchedSampler) && m_onRequestSampleEditor) {
                m_onRequestSampleEditor(m_unitId);
            } else if (m_onEditUnit) {
                m_onEditUnit(m_unitId);
            }
        };
        m_nameLabel->m_onRename = [this](const std::string& name) {
            if (m_onRenameUnit)
                m_onRenameUnit(m_unitId, name);
        };
    } else {
        m_nameLabel->setUnitName(m_name);
        m_nameLabel->setUnitType(displayType);
    }

    invalidateVisuals();
}

void UnitRow::setStepCount(int count) {
    m_stepCount = count;
    invalidateVisuals();
}

void UnitRow::setFitToWidth(bool fit) {
    if (fit == m_fitToWidth)
        return;
    m_fitToWidth = fit;
    if (fit)
        m_scrollX = 0.0f; // Nothing to page when the whole loop is shown
    invalidateVisuals();
}

void UnitRow::onRender(NUIRenderer& renderer) {
    if (m_nameLabel) {
        m_nameLabel->setUnitType(shouldUseNoteRoll() ? Aestra::Audio::UnitType::Instrument : m_type);
        m_nameLabel->setRole(m_manager.unitRole(m_unitId));
    }

    // Invalidate cache if flagged (e.g. state change or hover)
    if (m_needsCacheUpdate) {
        renderer.invalidateCache(reinterpret_cast<uint64_t>(this));
        m_needsCacheUpdate = false;
    }

    auto bounds = getBounds();

    // Stay inside the panel's list viewport: fully scrolled-out rows draw
    // nothing, partially visible ones are clipped in drawContent.
    const bool hasViewport = m_viewport.width > 0.0f && m_viewport.height > 0.0f;
    if (hasViewport && !bounds.intersects(m_viewport)) {
        return;
    }

    // Render live for now. The widget cache path is currently producing
    // duplicate/local-space ghosts for Arsenal rows on Linux.
    drawContent(renderer);

    // Render dynamic children (Input Widget, Context Menu) on top
    // Push UnitRow position so children (relative coords) draw correctly
    if (hasViewport)
        renderer.setClipRect(m_viewport);
    renderer.pushTransform(bounds.x, bounds.y);
    renderChildren(renderer);
    renderer.popTransform();
    if (hasViewport)
        renderer.clearClipRect();
}

// A unit reads as its output channel's colour (chip, pads and stripe agree); its own colour is the unrouted fallback.
NUIColor UnitRow::identityColor() const {
    return m_mixerRouteColorIndex >= 0 ? colorFromUnitValue(paletteIndexToARGB(m_mixerRouteColorIndex)) : colorFromUnitValue(m_color);
}

void UnitRow::drawContent(NUIRenderer& renderer) {
    auto bounds = getBounds();
    auto& theme = NUIThemeManager::getInstance();

    NUIRect cardBounds = bounds; // the panel sizes the row (44 px in the grouped rack)

    // Clip all painting to the card, further trimmed to the panel's list
    // viewport so rows scrolled past the panel edge don't spill over it.
    NUIRect paintClip = cardBounds;
    if (m_viewport.width > 0.0f && m_viewport.height > 0.0f) {
        const float clipTop = std::max(paintClip.y, m_viewport.y);
        const float clipBottom = std::min(paintClip.bottom(), m_viewport.bottom());
        paintClip.y = clipTop;
        paintClip.height = clipBottom - clipTop;
        if (paintClip.height <= 0.0f)
            return;
    }
    renderer.setClipRect(paintClip);

    const auto& themeProps = theme.getCurrentTheme();
    const float radius = 6.0f; // the board's row radius
    const NUIColor unitAccent = identityColor();
    // Ink, variant B: a selected row is the solid lit primary with ink on it (UnitRowLook.h owns every colour here).
    m_look = UnitRowLook::row(themeProps, {m_isSelected, m_isHovered, m_isDropHighlighted, m_isEnabled}, unitAccent);
    if (m_nameLabel) m_nameLabel->setInk(m_look.name, m_look.kind, m_look.kindGuess);
    renderer.fillRoundedRect(cardBounds, radius, m_look.fill);
    // The unit's colour strip: a short, rounded bar centred on the card's left edge (the mock and the owner's
    // sketch). It is drawn after the outline and starts at the outline itself, so the two conjoin: the bar reads
    // as a thick stretch of the edge, not a pill floating inside the card and not a line running across it.
    if (m_look.edge.a > 0.0f) renderer.strokeRoundedRect(cardBounds, radius, m_look.edgeWidth, m_look.edge);
    constexpr float kStripW = 5.0f, kStripInset = 8.0f;
    const NUIRect strip{cardBounds.x, cardBounds.y + kStripInset, kStripW, cardBounds.height - kStripInset * 2.0f};
    renderer.fillRoundedRect(strip, kStripW * 0.5f, unitAccent.withAlpha(m_isEnabled ? 0.95f : 0.35f));
    if (m_look.stripRingWidth > 0.0f) renderer.strokeRoundedRect(strip, kStripW * 0.5f, m_look.stripRingWidth, m_look.stripRing); // the colour strip stays findable on the lit card

    // Density-derived control floor (responsive contract): narrow rows give
    // the grid the width back instead of clipping it against a fixed 220.
    m_controlWidth = controlFloorForDensity(cardBounds.width); // the head is fixed width (the mock: 208 + handle)

    NUIRect dragRect(cardBounds.x + 6.0f, cardBounds.y + 6.0f, 32.0f, cardBounds.height - 12.0f);
    drawDragHandle(renderer, dragRect);

    NUIRect controlRect(cardBounds.x + 42.0f, cardBounds.y, std::max(0.0f, m_controlWidth - 48.0f), cardBounds.height);
    drawControlBlock(renderer, controlRect);

    float separatorX = cardBounds.x + m_controlWidth;
    renderer.drawLine(NUIPoint(separatorX, cardBounds.y + 8.0f), NUIPoint(separatorX, cardBounds.bottom() - 8.0f), 1.0f,
                      theme.getColor("borderSubtle").withAlpha(0.55f));

    NUIRect contextRect(separatorX + 8.0f, cardBounds.y + 6.0f, cardBounds.right() - separatorX - 2.0f - routeColumn(),
                        cardBounds.height - 12.0f);
    renderer.setClipRect(intersectRects(paintClip, contextRect)); // scrolled pads and notes stop at the lane, not on the output pill
    drawContextBlock(renderer, contextRect);
    renderer.clearClipRect();
}

void UnitRow::drawDragHandle(NUIRenderer& renderer, const NUIRect& bounds) {
    auto& theme = NUIThemeManager::getInstance();
    const NUIColor gripColor = m_look.grip;
    const float clusterX = bounds.x + bounds.width * 0.5f - 3.0f;
    const float clusterY = bounds.y + bounds.height * 0.5f - 6.0f;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 2; ++col) {
            renderer.fillCircle({clusterX + static_cast<float>(col) * 6.0f, clusterY + static_cast<float>(row) * 6.0f},
                                1.35f, gripColor);
        }
    }
}

// A lettered key as the board draws it: a filled surfaceTertiary key, no outline, solid in its colour when on.
static void drawKey(NUIRenderer& renderer, const NUIRect& bounds, const char* label, bool active, const UnitRowLook::Row& look, const char* activeToken) {
    auto& theme = NUIThemeManager::getInstance();
    const NUIColor on = theme.getColor(activeToken);
    const float radius = theme.getRadius("xs");
    if (active) renderer.fillRoundedRect(bounds, radius, on);
    else renderer.fillRoundedRect(bounds, radius, look.keyFill);
    renderer.drawTextCentered(label, bounds, 10.0f, active ? theme.getContrastColor(on) : look.keyLabel);
}

void UnitRow::drawMuteIcon(NUIRenderer& renderer, const NUIRect& bounds, bool active, bool engaged) { drawKey(renderer, bounds, "M", active, m_look, "warning"); }

void UnitRow::drawSoloIcon(NUIRenderer& renderer, const NUIRect& bounds, bool active, bool engaged) { drawKey(renderer, bounds, "S", active, m_look, "success"); }

std::array<NUIRect, 3> UnitRow::controlPillRects(const NUIRect& controlBounds) const {
    // The mock: M and S close the row's head; the output chip ends the row. The control rect starts 42 px in, in
    // whichever frame the caller works, so the row's own left edge and width place the chip.
    const bool minimal = m_density == Density::Minimal;
    const float routeW = minimal ? 24.0f : (m_density == Density::Compact) ? 64.0f : 96.0f;
    const float keyW = minimal ? 16.0f : 20.0f;
    const float pillY = controlBounds.y + controlBounds.height * 0.5f - 10.0f;
    const float bandRight = controlBounds.right() - 8.0f - (minimal ? 19.0f : 23.0f); // the open-lanes key sits after S
    const float rowRight = controlBounds.x - 42.0f + getBounds().width;
    return {
        NUIRect(UnitRowLook::routeChipX(rowRight, routeW), pillY, routeW, 20.0f), // output chip: as far from the lane as from the card edge
        NUIRect(bandRight - keyW - 3.0f - keyW, pillY, keyW, 20.0f), // mute
        NUIRect(bandRight - keyW, pillY, keyW, 20.0f),               // solo
    };
}

void UnitRow::drawControlBlock(NUIRenderer& renderer, const NUIRect& bounds) {
    auto& theme = NUIThemeManager::getInstance();
    const float nameX = bounds.x + 12.0f;
    const bool engaged = m_isHovered || m_isSelected;

    // Center the status dot on the primary name line ("Sampler 2"), using the
    // same line-height metric the renderer uses for vertical text centering,
    // so it reads as part of the label, not a top-attached status indicator.
    const float nameTopY = m_nameLabel ? m_nameLabel->getBounds().y + 3.0f : bounds.y + 11.0f;
    const float nameLineCenterY = nameTopY + renderer.getFontMetrics(12.0f).lineHeight * 0.5f;
    renderer.fillCircle(NUIPoint(nameX, nameLineCenterY), 3.0f,
                        m_look.dot);

    // Name + type label are rendered by the UnitNameLabel child component.

    const auto pills = controlPillRects(bounds);
    const NUIRect& routeRect = pills[0];
    const NUIRect& muteRect = pills[1];
    const NUIRect& soloRect = pills[2];
    // The output chip: a flat 1 px outline with the channel's colour square and its name (the mock).
    renderer.fillRoundedRect(routeRect, routeRect.height * 0.5f, theme.getColor("backgroundPrimary")); // the board's pill, not an outline
    if (m_mixerRouteShortLabel == "!") renderer.strokeRoundedRect(routeRect, routeRect.height * 0.5f, 1.0f, theme.getColor("error").withAlpha(0.75f));
    const NUIColor routeText = theme.getColor("textSecondary");
    if (m_density == Density::Minimal) {
        renderer.drawTextCentered(m_mixerRouteShortLabel, routeRect, 7.5f, routeText);
    } else {
        // A colour dot for the destination, then its name, cut with an ellipsis to fit.
        NUIColor dot = theme.getColor("textMuted"); // no channel colour yet: neutral, never the selection violet
        if (m_mixerRouteColorIndex >= 0) dot = colorFromUnitValue(paletteIndexToARGB(m_mixerRouteColorIndex));
        std::string label = m_mixerRouteName;
        const float room = UnitRowLook::routeChipTextRoom(routeRect.width);
        const bool cut = renderer.measureText(label, 10.5f).width > room;
        while (cut && label.size() > 1 && renderer.measureText(label + "\xE2\x80\xA6", 10.5f).width > room) label.pop_back(); // the ellipsis counts against the room
        if (cut) label += "\xE2\x80\xA6";
        const auto chip = UnitRowLook::routeChip(routeRect.x, routeRect.width, renderer.measureText(label, 10.5f).width); // dot, name and chevron as one centred group
        const float cy = routeRect.y + routeRect.height * 0.5f;
        renderer.fillRect(NUIRect{chip.dotX, cy - UnitRowLook::kRouteDot * 0.5f, UnitRowLook::kRouteDot, UnitRowLook::kRouteDot}, dot);
        renderer.drawText(label, {chip.textX, cy - 6.0f}, 10.5f, routeText);
        for (float side : {-UnitRowLook::kRouteChevHalf, UnitRowLook::kRouteChevHalf}) renderer.drawLine({chip.chevX + side, cy - 1.5f}, {chip.chevX, cy + 1.5f}, 1.4f, theme.getColor("textMuted")); // the board's trailing chevron
    }
    drawMuteIcon(renderer, muteRect, m_isMuted, engaged);
    drawSoloIcon(renderer, soloRect, m_isSolo, engaged);
}

void UnitRow::drawContextBlock(NUIRenderer& renderer, const NUIRect& bounds) {
    auto& theme = NUIThemeManager::getInstance();
    struct NoteSpan {
        int startStep{0};
        int endStep{0};
        double startBeat{0.0};
        double endBeat{0.0};
        int pitch{48};
        float velocity{1.0f};
    };

    const auto& themeProps = theme.getCurrentTheme();
    const NUIRect contentCard(bounds.x, bounds.y, std::max(0.0f, bounds.width), std::max(0.0f, bounds.height));
    renderer.fillRoundedRect(contentCard, 5.0f, theme.getColor("backgroundPrimary")); // the board's lane well

    const float lanePadding = 6.0f;
    const NUIRect timelineStrip(contentCard.x + lanePadding, contentCard.y + lanePadding,
                                std::max(0.0f, contentCard.width - lanePadding * 2.0f),
                                std::max(0.0f, contentCard.height - lanePadding * 2.0f));

    // === Step Grid Layout ===
    float availWidth = timelineStrip.width;
    float stepWidth = gridStepWidth(availWidth);
    float totalWidth = stepWidth * m_stepCount + static_cast<float>((m_stepCount + 3) / 4) * kStepGroupGap;

    // Clamp scroll
    float maxScroll = std::max(0.0f, totalWidth - availWidth);
    m_scrollX = std::max(0.0f, std::min(m_scrollX, maxScroll));

    // === Fetch Active Steps ===
    std::vector<int> activeSteps;
    std::vector<NoteSpan> noteSpans;
    std::vector<int> stepPitch(m_stepCount, -1);
    std::vector<float> stepLength(m_stepCount, 0.0f);
    std::vector<float> stepVelocity(m_stepCount, kDefaultStepVelocity);
    bool unitHasContent = !m_pluginId.empty() || !m_audioClip.empty();
    bool noteRollMode = usesPianoRollForType(m_type);
    double visibleLengthBeats = static_cast<double>(m_stepCount) * 0.25;
    if (m_patternId.isValid()) {
        auto* pattern = m_trackManager->getPatternManager().getPattern(m_patternId);
        if (pattern && pattern->isMidi()) {
            visibleLengthBeats = std::max(0.25, pattern->lengthBeats);
            auto& midi = std::get<Aestra::Audio::MidiPayload>(pattern->payload);
            for (const auto& note : midi.notes) {
                if (note.unitId != m_unitId && note.unitId != 0)
                    continue;
                unitHasContent = true;
                if (m_type == Aestra::Audio::UnitType::Sampler &&
                    (note.pitch != m_rootMidiNote || std::abs(note.durationBeats - 0.25) > 0.01)) {
                    noteRollMode = true;
                }
                const int startStep =
                    std::clamp(static_cast<int>(std::floor(note.startBeat / 0.25 + 0.0001)), 0, m_stepCount - 1);
                const double endBeat = std::max(note.startBeat + 0.25, note.startBeat + note.durationBeats);
                const int endExclusive =
                    std::clamp(static_cast<int>(std::ceil(endBeat / 0.25 - 0.0001)), startStep + 1, m_stepCount);

                for (int step = startStep; step < endExclusive; ++step) {
                    activeSteps.push_back(step);
                }
                noteSpans.push_back(
                    NoteSpan{startStep, endExclusive, note.startBeat, endBeat, note.pitch, note.velocity});
                stepPitch[startStep] = note.pitch;
                stepLength[startStep] = static_cast<float>(note.durationBeats);
                stepVelocity[startStep] = note.velocity;
            }
        }
    }
    std::sort(activeSteps.begin(), activeSteps.end());
    activeSteps.erase(std::unique(activeSteps.begin(), activeSteps.end()), activeSteps.end());

    // Live playhead within the pattern — used to light up the step / note the
    // transport is currently over so the user can track it and time their edits.
    const double playBeat = playheadBeatInPattern();
    const int playStep = (playBeat >= 0.0) ? static_cast<int>(std::floor(playBeat / 0.25)) : -1;
    const auto pads = UnitRowLook::pads(themeProps); // neutral pads: violet is only ever the selection and the playhead

    // Design Spec, Arsenal (locked 13 Nov): resting pads come in beat groups of four that alternate shade (beats 1, 3
    // surfaceTertiary; 2, 4 surfaceRaised), so "the 2" is a place you see, not count to. No pad outlines.
    const NUIColor restEven = pads.restEven, restOdd = pads.restOdd;
    const auto restFill = [&](int step) { return ((step / 4) & 1) != 0 ? restOdd : restEven; };

    if (m_type == Aestra::Audio::UnitType::Sampler && !noteRollMode) {
        const NUIColor activeFill = pads.active;
        const float cellGap = padGap(stepWidth);
        const float cellRadius = 2.0f; // flat pads (the Arsenal mock: sharp, opaque)
        const float cellHeight = std::max(10.0f, timelineStrip.height - 6.0f);
        const float cellY = timelineStrip.y + (timelineStrip.height - cellHeight) * 0.5f;

        for (int step = 0; step < m_stepCount; ++step) {
            const float cellX = timelineStrip.x + (step * stepWidth) + static_cast<float>(step / 4) * kStepGroupGap - m_scrollX +
                        (cellGap * 0.5f);
            // Do not exceed the step advance in narrow layouts (triage 2026-08-14).
            const float cellWidth = std::min(stepWidth, std::max(2.0f, stepWidth - cellGap));
            if (cellX + cellWidth < timelineStrip.x || cellX > timelineStrip.right()) {
                continue;
            }

            const bool isActive = std::binary_search(activeSteps.begin(), activeSteps.end(), step);
            const bool isPlayhead = (step == playStep);
            const bool isSelected = isStepSelected(step);
            NUIRect cellRect(cellX, cellY, cellWidth, cellHeight);
            NUIColor cellFill = isActive ? activeFill : restFill(step);
            if (isPlayhead && isActive) cellFill = pads.playheadFill; // the note under the playhead fills with the primary
            if (isSelected) {
                cellFill = cellFill.lightened(0.28f); // selection brightens the note
            }
            if (isActive) {
                // Velocity meter: dim base + a brighter bar rising from the
                // bottom to the note's velocity, so accents read at a glance
                // and vertical drag has an obvious target.
                renderer.fillRoundedRect(cellRect, cellRadius, isPlayhead ? cellFill : UnitRowLook::velocityBase(pads, restFill(step))); // opaque base, never an alpha wash
                const float v = isPlayhead ? 1.0f : std::clamp(stepVelocity[step], kMinStepVelocity, 1.0f);
                const float fillH = std::max(2.0f, cellHeight * v);
                const NUIRect velRect(cellX, cellY + cellHeight - fillH, cellWidth, fillH);
                renderer.fillRoundedRect(velRect, cellRadius, cellFill);
            } else {
                renderer.fillRoundedRect(cellRect, cellRadius, cellFill);
            }
            if (isActive && !isSelected) {
                // Subtle inner rim keeps adjacent active pads legible as
                // individual steps instead of one merged bar.
                renderer.strokeRoundedRect(cellRect, cellRadius, 1.0f,
                                           activeFill.lightened(0.25f).withAlpha(0.30f));
            }
            if (isSelected) {
                // Selection halo: expanded light ring, distinct from the
                // playhead (on-edge accent ring) and the active rim.
                const NUIRect haloRect(cellRect.x - 1.5f, cellRect.y - 1.5f,
                                       cellRect.width + 3.0f, cellRect.height + 3.0f);
                renderer.strokeRoundedRect(haloRect, cellRadius + 1.5f, 1.5f,
                                           theme.getColor("textPrimary").withAlpha(0.9f));
            }
            if (isPlayhead) {
                renderer.strokeRoundedRect(cellRect, cellRadius, 1.5f, pads.playhead);
            }
        }
    } else if (m_type == Aestra::Audio::UnitType::PitchedSampler) {
        const NUIColor activeFill = pads.active;
        const NUIColor pitchText = theme.getColor("textSecondary").withAlpha(0.72f);
        const float cellGap = padGap(stepWidth);
        const float topHeight = std::max(8.0f, timelineStrip.height * 0.58f);
        const float pitchLaneHeight = std::max(8.0f, timelineStrip.height * 0.24f);
        const float lengthLaneHeight = std::max(3.0f, timelineStrip.height * 0.10f);
        const float topY = timelineStrip.y;
        const float pitchY = topY + topHeight + 2.0f;
        const float lengthY = timelineStrip.bottom() - lengthLaneHeight - 1.0f;

        std::vector<NUIPoint> slidePoints;
        for (int step = 0; step < m_stepCount; ++step) {
            const float cellX = timelineStrip.x + (step * stepWidth) + static_cast<float>(step / 4) * kStepGroupGap - m_scrollX +
                        (cellGap * 0.5f);
            // Do not exceed the step advance in narrow layouts (triage 2026-08-14).
            const float cellWidth = std::min(stepWidth, std::max(2.0f, stepWidth - cellGap));
            if (cellX + cellWidth < timelineStrip.x || cellX > timelineStrip.right()) {
                continue;
            }
            const bool isActive = std::binary_search(activeSteps.begin(), activeSteps.end(), step);
            const bool isPlayhead = (step == playStep);
            const bool isSelected = isStepSelected(step);
            NUIRect cellRect(cellX, topY, cellWidth, topHeight);
            NUIColor cellFill = isActive ? activeFill : restFill(step);
            if (isPlayhead && isActive) cellFill = pads.playheadFill;
            if (isSelected) {
                cellFill = cellFill.lightened(0.28f); // selection brightens the note
            }
            renderer.fillRoundedRect(cellRect, 3.0f, cellFill);
            if (isSelected) {
                const NUIRect haloRect(cellRect.x - 1.5f, cellRect.y - 1.5f,
                                       cellRect.width + 3.0f, cellRect.height + 3.0f);
                renderer.strokeRoundedRect(haloRect, 4.5f, 1.5f,
                                           theme.getColor("textPrimary").withAlpha(0.9f));
            }
            if (isPlayhead) {
                renderer.strokeRoundedRect(cellRect, 3.0f, 1.5f, pads.playhead);
            }

            const NUIRect pitchRect(cellX, pitchY, cellWidth, pitchLaneHeight);
            if (stepPitch[step] >= 0) {
                const int display = stepPitch[step] - m_rootMidiNote; // semitones from root
                renderer.drawTextCentered((display >= 0 ? "+" : "") + std::to_string(display), pitchRect, 8.0f,
                                          pitchText);
                slidePoints.push_back(
                    NUIPoint(pitchRect.x + pitchRect.width * 0.5f, pitchRect.y + pitchRect.height * 0.5f));
            } else {
                renderer.drawTextCentered("·", pitchRect, 8.0f, pitchText.withAlpha(0.35f));
            }

            const NUIRect lengthBg(cellX, lengthY, cellWidth, lengthLaneHeight);
            renderer.fillRoundedRect(lengthBg, 1.5f, theme.getColor("border").withAlpha(0.05f));
            if (stepLength[step] > 0.0f) {
                const float ratio = std::clamp(stepLength[step] / 1.0f, 0.15f, 1.0f);
                NUIRect lengthFill(cellX, lengthY, std::max(2.0f, cellWidth * ratio), lengthLaneHeight);
                renderer.fillRoundedRect(lengthFill, 1.5f, activeFill.lightened(0.08f));
            }
        }

        for (size_t i = 1; i < slidePoints.size(); ++i) {
            renderer.drawLine(slidePoints[i - 1], slidePoints[i], 1.5f, activeFill.withAlpha(0.6f));
        }
    } else if (noteRollMode) {
        for (int lane = 0; lane < 5; ++lane) {
            const float y = timelineStrip.y + ((lane + 1) * timelineStrip.height / 5.0f);
            renderer.drawLine(NUIPoint(timelineStrip.x, y), NUIPoint(timelineStrip.right(), y), 1.0f,
                              theme.getColor("border").withAlpha(0.07f));
        }

        int minPitch = noteSpans.empty() ? 60 : noteSpans[0].pitch;
        int maxPitch = noteSpans.empty() ? 72 : noteSpans[0].pitch;
        for (const auto& span : noteSpans) {
            minPitch = std::min(minPitch, span.pitch);
            maxPitch = std::max(maxPitch, span.pitch);
        }
        minPitch = std::max(0, minPitch - 2);
        maxPitch = std::min(127, maxPitch + 2);
        const int pitchRange = std::max(12, maxPitch - minPitch);
        const NUIColor noteFill = pads.active;
        const NUIColor noteStroke = theme.getColor("border").withAlpha(0.10f);
        const float noteHeight = 4.0f;

        for (const auto& span : noteSpans) {
            const float startX = timelineStrip.x +
                                 static_cast<float>(span.startBeat / visibleLengthBeats) * totalWidth + 1.5f -
                                 m_scrollX;
            const float endX =
                timelineStrip.x + static_cast<float>(span.endBeat / visibleLengthBeats) * totalWidth - 1.5f - m_scrollX;
            const float width = std::max(6.0f, endX - startX);
            if (startX + width < timelineStrip.x || startX > timelineStrip.right()) {
                continue;
            }

            float normalizedPitch = static_cast<float>(span.pitch - minPitch) / static_cast<float>(pitchRange);
            float noteY = timelineStrip.bottom() - 2.0f -
                          (normalizedPitch * (timelineStrip.height - noteHeight - 4.0f)) - noteHeight;
            NUIRect noteRect(startX, noteY, width, noteHeight);
            const bool isPlaying = (playBeat >= 0.0 && playBeat >= span.startBeat && playBeat < span.endBeat);
            renderer.fillRoundedRect(noteRect, 2.0f, isPlaying ? pads.playheadFill : noteFill);
            renderer.strokeRoundedRect(noteRect, 2.0f, 1.0f, isPlaying ? pads.playhead : noteStroke);
        }
    } else if (m_type == Aestra::Audio::UnitType::Audio) {
        if (!m_audioPreviewWaveform.empty()) {
            const float midY = timelineStrip.y + timelineStrip.height * 0.5f;
            const float ampScale = std::max(4.0f, timelineStrip.height * 0.42f);
            const float binWidth = timelineStrip.width / static_cast<float>(m_audioPreviewWaveform.size());
            const NUIColor waveColor = theme.getColor("waveformLine").withAlpha(0.9f);

            for (size_t i = 0; i < m_audioPreviewWaveform.size(); ++i) {
                const float x = timelineStrip.x + static_cast<float>(i) * binWidth;
                const float amp = std::clamp(m_audioPreviewWaveform[i], 0.02f, 1.0f) * ampScale;
                renderer.drawLine(NUIPoint(x, midY - amp), NUIPoint(x, midY + amp), std::max(1.0f, binWidth * 0.6f),
                                  waveColor);
            }
        }
    }

    if (!unitHasContent && m_isHovered) {
        std::string emptyLabel = "Drop a sample or open Step Editor";
        if (m_type == Aestra::Audio::UnitType::PitchedSampler) {
            emptyLabel = "Drop a sample - pitch and slide per step";
        } else if (m_type == Aestra::Audio::UnitType::Instrument) {
            emptyLabel = "Open Piano Roll to add notes";
        } else if (m_type == Aestra::Audio::UnitType::Audio) {
            emptyLabel = "Drop an audio clip";
        }
        renderer.drawTextCentered("+", NUIRect(timelineStrip.x, timelineStrip.y + 2.0f, timelineStrip.width, 10.0f),
                                  12.0f, theme.getColor("textSecondary").withAlpha(0.72f));
        renderer.drawTextCentered(
            emptyLabel,
            NUIRect(timelineStrip.x, timelineStrip.y + 10.0f, timelineStrip.width, timelineStrip.height - 10.0f), 9.0f,
            theme.getColor("textSecondary").withAlpha(0.72f));
    }
}

double UnitRow::playheadBeatInPattern() const {
    if (!m_trackManager || !m_trackManager->isPatternMode()) {
        return -1.0;
    }
    double lengthBeats = static_cast<double>(m_stepCount) * 0.25;
    if (m_patternId.isValid()) {
        if (const auto* pattern = m_trackManager->getPatternManager().getPattern(m_patternId)) {
            lengthBeats = std::max(lengthBeats, pattern->lengthBeats);
        }
    }
    if (lengthBeats <= 0.0) {
        return -1.0;
    }
    const double bpm = m_trackManager->getTimelineClock().getCurrentTempo();
    double beat = m_trackManager->getPosition() * (bpm / 60.0);
    beat = std::fmod(beat, lengthBeats);
    if (beat < 0.0)
        beat += lengthBeats;
    return beat;
}

bool UnitRow::shouldUseNoteRoll() const {
    if (usesPianoRollForType(m_type)) {
        return true;
    }
    if (m_type != Aestra::Audio::UnitType::Sampler || !m_trackManager || !m_patternId.isValid()) {
        return false;
    }

    const auto* pattern = m_trackManager->getPatternManager().getPattern(m_patternId);
    if (!pattern || !pattern->isMidi()) {
        return false;
    }

    const auto& midi = std::get<Aestra::Audio::MidiPayload>(pattern->payload);
    return std::any_of(midi.notes.begin(), midi.notes.end(), [this](const Aestra::Audio::MidiNote& note) {
        const bool belongsToUnit = note.unitId == m_unitId || note.unitId == 0;
        return belongsToUnit && (note.pitch != m_rootMidiNote || std::abs(note.durationBeats - 0.25) > 0.01);
    });
}

bool UnitRow::onMouseEvent(const NUIMouseEvent& event) {
    // Pointer events outside the panel's list viewport belong to whatever is
    // rendered there (rows scrolled out of view are not clickable). Ongoing
    // drags/step edits keep receiving events so gestures can finish.
    if (m_viewport.width > 0.0f && m_viewport.height > 0.0f && !m_isDragging && m_velEditStep < 0 &&
        !m_viewport.contains(event.position)) {
        if (m_isHovered || m_hoveredStep != -1) {
            m_isHovered = false;
            m_hoveredStep = -1;
            invalidateVisuals();
        }
        return false;
    }

    // Forward to UnitNameLabel first (same local-coordinate transform as old m_nameInput)
    if (m_nameLabel) {
        auto bounds = getBounds();
        NUIMouseEvent localEvent = event;
        localEvent.position.x -= bounds.x;
        localEvent.position.y -= bounds.y;
        if (m_nameLabel->onMouseEvent(localEvent)) {
            return true;
        }
    }

    auto bounds = getBounds();
    const float rowH = bounds.height; // the panel sizes the row (44 px in the grouped rack)
    const NUIRect localDragRect(6.0f, 6.0f, 32.0f, rowH - 12.0f);
    m_controlWidth = controlFloorForDensity(bounds.width);
    const NUIRect localControlRect(42.0f, 0.0f, std::max(0.0f, m_controlWidth - 48.0f), rowH);
    const float separatorX = m_controlWidth;
    const NUIRect localContextRect(separatorX + 8.0f, 6.0f, std::max(0.0f, bounds.width - (separatorX + 2.0f) - routeColumn()), rowH - 12.0f);
    // Step math must use the same geometry the pads are DRAWN with:
    // drawContextBlock insets the context rect by 6px lane padding before
    // laying out steps. Resolving against the un-inset rect skewed the step
    // width and offset, so clicks landed on neighboring pads (worse toward
    // the right edge of long loops).
    const NUIRect localGridRect(localContextRect.x + 6.0f, localContextRect.y + 6.0f,
                                std::max(0.0f, localContextRect.width - 12.0f),
                                std::max(0.0f, localContextRect.height - 12.0f));
    const NUIPoint localPoint(event.position.x - bounds.x, event.position.y - bounds.y);

    auto resolveGridStep = [this](const NUIPoint& position, const NUIRect& gridBounds) -> int {
        float relativeX = position.x - gridBounds.x;
        float availWidth = gridBounds.width;
        float stepWidth = gridStepWidth(availWidth);
        if (stepWidth <= 0.0f || relativeX < 0.0f || relativeX >= availWidth) {
            return -1;
        }
        // Exact pad containment: 4-step groups carry a structural gap, and the
        // 3px lane gap between pads is not clickable — only the drawn cell
        // itself registers (bounded, 32 steps max -> trivial loop).
        const float kCellGap = padGap(stepWidth);
        const float contentX = relativeX + m_scrollX;
        for (int s = 0; s < m_stepCount; ++s) {
            const float slotLeft = s * stepWidth + static_cast<float>(s / 4) * kStepGroupGap;
            const float cellLeft = slotLeft + kCellGap * 0.5f;
            const float cellWidth = std::min(stepWidth, std::max(2.0f, stepWidth - kCellGap));
            if (contentX >= cellLeft && contentX < cellLeft + cellWidth) {
                return s;
            }
        }
        return -1;
    };

    // === Scroll Handling ===
    if (std::abs(event.wheelDelta) > 0.0f) {
        // Only scroll if hovering over context area (right of controls)
        if (bounds.contains(event.position) && (event.position.x - bounds.x > m_controlWidth)) {
            float delta = event.wheelDelta;
            if (delta > 10.0f)
                delta = 1.0f;
            if (delta < -10.0f)
                delta = -1.0f;

            // Step-grid units (Sampler / 808) scroll the grid horizontally so the
            // whole loop is reachable when it's longer than the row is wide. Only
            // the piano-roll / note-roll display scrolls the pitch viewport.
            if (shouldUseNoteRoll()) {
                // Pitch viewport scroll (up/down = see higher/lower pitches)
                m_minimapPitchOffset -= delta * 4.0f; // 4 semitones per tick
                m_minimapPitchOffset = std::clamp(m_minimapPitchOffset, -60.0f, 60.0f);
                invalidateVisuals();
                return true;
            }
            if (m_fitToWidth) {
                // Whole loop is on screen — nothing to scroll horizontally, so
                // let the wheel bubble up to the panel's vertical list scroll.
                return false;
            }
            if (m_onGridScroll) {
                // Panel owns the shared offset: it clamps against the loop
                // width and pushes the result to every row + the header.
                m_onGridScroll(-delta * 40.0f);
            } else {
                // Horizontal scroll for step grid (clamped against content in draw)
                m_scrollX = std::max(0.0f, m_scrollX - delta * 40.0f);
            }
            invalidateVisuals();
            return true;
        }
    }

    // === Hover Detection ===
    bool wasHovered = m_isHovered;
    m_isHovered = bounds.contains(event.position);

    // === Step Hover Detection (with Scroll) ===
    int oldHoveredStep = m_hoveredStep;
    m_hoveredStep = -1;

    if (m_isHovered && localContextRect.contains(localPoint)) {
        const int stepIndex = resolveGridStep(localPoint, localGridRect);
        if (stepIndex >= 0 && stepIndex < m_stepCount) {
            m_hoveredStep = stepIndex;
        }
    }

    if (wasHovered != m_isHovered || oldHoveredStep != m_hoveredStep) {
        invalidateVisuals();
    }

    // === Step-grid gesture session ===
    if (m_velEditStep >= 0) {
        if (event.released || event.type == NUIMouseEventType::Up) {
            // A stationary click selects only when it lands on an already-
            // placed note — placing a new note (press on an empty pad) must
            // never hijack the selection. Paint is placement-only; velocity
            // drags on pre-existing notes select them like a click would.
            if (m_stepGestureMode == StepGestureMode::Pending && m_stepGestureWasActive) {
                applyClickSelection(m_velEditStep, m_stepGestureShiftHeld);
            } else if (m_stepGestureMode == StepGestureMode::Velocity && m_stepGestureWasActive) {
                applyClickSelection(m_velEditStep, false);
            } else if (m_stepGestureMode == StepGestureMode::Erase) {
                // Right-drag erase: drop erased steps from the selection.
                m_selectedSteps.erase(
                    std::remove_if(m_selectedSteps.begin(), m_selectedSteps.end(), [this](int s) {
                        float v = kDefaultStepVelocity;
                        return !stepHasNote(s, v);
                    }),
                    m_selectedSteps.end());
                notifyStepSelectionChanged();
            }
            if (m_stepGestureChanged && m_trackManager && m_patternId.isValid()) {
                const char* label = m_stepGestureMode == StepGestureMode::Velocity ? "Step Velocity"
                                    : m_stepGestureMode == StepGestureMode::Erase ? "Erase Steps"
                                    : m_stepGestureMode == StepGestureMode::Paint ? "Paint Steps"
                                                                                  : "Place Step";
                // One command per gesture: the whole drag undoes in a single step.
                pushNotesEditCommand(std::move(m_gestureNotesBefore), label);
            }
            m_gestureNotesBefore.clear();
            if (m_stepGestureChanged && m_onPatternEdited && m_patternId.isValid()) {
                m_onPatternEdited(m_patternId);
            }
            m_velEditStep = -1;
            m_stepGestureLastStep = -1;
            m_stepGestureMode = StepGestureMode::None;
            m_stepGestureChanged = false;
            invalidateVisuals();
            if (m_onStepGestureEnd) m_onStepGestureEnd(m_unitId); // last: the callback may rebuild the rows
            return true;
        }

        const bool isPointerMove = !event.pressed && !event.released &&
                                   (event.type == NUIMouseEventType::Drag || event.type == NUIMouseEventType::Move ||
                                    event.button == NUIMouseButton::None);
        if (isPointerMove) {
            const float dx = event.position.x - m_stepGestureStartX;
            const float dy = m_velEditStartY - event.position.y; // up = louder
            if (m_stepGestureMode == StepGestureMode::Pending && std::max(std::abs(dx), std::abs(dy)) > 3.0f) {
                if (std::abs(dx) >= std::abs(dy)) {
                    // Horizontal drag paints from any starting pad. Erasing is
                    // now Delete/Backspace (selection-based editing), so a
                    // drag from an active note extends the phrase instead of
                    // destroying it.
                    m_stepGestureMode = StepGestureMode::Paint;
                } else {
                    m_stepGestureMode = StepGestureMode::Velocity;
                }
            }

            if (m_stepGestureMode == StepGestureMode::Paint || m_stepGestureMode == StepGestureMode::Erase) {
                const int currentStep = resolveGridStep(localPoint, localGridRect);
                if (currentStep >= 0 && currentStep < m_stepCount && currentStep != m_stepGestureLastStep) {
                    const int first = std::min(m_stepGestureLastStep, currentStep);
                    const int last = std::max(m_stepGestureLastStep, currentStep);
                    for (int step = first; step <= last; ++step) {
                        m_stepGestureChanged |=
                            m_stepGestureMode == StepGestureMode::Paint ? placeStepNote(step) : removeStepNote(step);
                    }
                    m_stepGestureLastStep = currentStep;
                    invalidateVisuals();
                }
            } else if (m_stepGestureMode == StepGestureMode::Velocity) {
                // Full row height ≈ full velocity range.
                const float vel = m_velEditBaseVelocity + dy / 90.0f;
                setStepNoteVelocity(m_velEditStep, vel);
                m_stepGestureChanged = true;
                invalidateVisuals();
            }
            return true;
        }
    }

    // === Click Handling ===
    if (event.pressed) {
        // Ensure focus
        if (bounds.contains(event.position)) {
            setFocused(true);
        }

        if (event.button == NUIMouseButton::Left) {
            if (bounds.contains(event.position) && m_onSelectUnit) {
                m_onSelectUnit(m_unitId, event.modifiers);
            }
            // Note: NUITextInput handles its own focus loss/commit.
            // We just handle clicks on other elements.

            if (bounds.contains(event.position)) {
                if (localDragRect.contains(localPoint)) {
                    m_isDragging = true;
                    m_dragStartPos = event.position;
                    if (m_onDragStart)
                        m_onDragStart(m_unitId);
                    invalidateVisuals();
                    return true;
                } else if (localControlRect.contains(localPoint) || controlPillRects(localControlRect)[0].contains(localPoint)) {
                    handleControlClick(event, localControlRect);
                    return true;
                } else if (localContextRect.contains(localPoint)) {
                    // Step grids support one continuous gesture on every pad:
                    // vertical movement edits velocity, horizontal movement
                    // paints, and a stationary click creates/selects. The
                    // pattern (not a loaded sample) is what makes pads real —
                    // notes-only units must edit identically to loaded ones.
                    if (usesStepSequencerForType(m_type) && !shouldUseNoteRoll() && m_patternId.isValid() &&
                        m_trackManager) {
                        const int step = resolveGridStep(localPoint, localGridRect);
                        if (step >= 0 && step < m_stepCount) {
                            // Double-click on a unit without a sample opens the
                            // file picker (fast onboarding). Units with a
                            // sample treat rapid taps as step programming.
                            if (m_audioClip.empty() && m_pluginId.empty()) {
                                auto now = std::chrono::steady_clock::now();
                                long long nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                                      now.time_since_epoch())
                                                      .count();
                                const bool isDoubleClick =
                                    ((nowMs - m_lastClipClickTimeMs < 400) && m_lastClipClickStep == step) ||
                                    event.doubleClick;
                                m_lastClipClickTimeMs = nowMs;
                                m_lastClipClickStep = step;
                                if (isDoubleClick) {
                                    if (m_onLoadUnitSample) {
                                        m_onLoadUnitSample(m_unitId);
                                    }
                                    return true;
                                }
                            }
                            float vel = kDefaultStepVelocity;
                            const bool active = stepHasNote(step, vel);
                            m_gestureNotesBefore = currentPatternNotes();
                            m_velEditStep = step;
                            m_stepGestureLastStep = step;
                            m_stepGestureStartX = event.position.x;
                            m_velEditStartY = event.position.y;
                            m_stepGestureMode = StepGestureMode::Pending;
                            m_stepGestureChanged = false;
                            m_stepGestureShiftHeld = (event.modifiers & NUIModifiers::Shift) != 0;
                            m_stepGestureWasActive = active;
                            if (!active) {
                                m_stepGestureChanged = placeStepNote(step);
                                vel = kDefaultStepVelocity;
                            }
                            m_velEditBaseVelocity = vel;
                            invalidateVisuals();
                            return true;
                        }
                    }
                    handleContextClick(event, localGridRect);
                    return true;
                }
            }
        }

        // === Right-click (row body, outside name label which is handled by UnitNameLabel child) ===
        if (event.button == NUIMouseButton::Right) {
            if (bounds.contains(event.position)) {
                if (localControlRect.contains(localPoint) || controlPillRects(localControlRect)[0].contains(localPoint)) {
                    const auto pills = controlPillRects(localControlRect);
                    if (pills[0].contains(localPoint)) {
                        showMixerRoutingMenu(event.position);
                        return true;
                    }
                }

                // Right-drag across the step grid erases crossed pads; the grid never opens menus.
                if (localContextRect.contains(localPoint) && usesStepSequencerForType(m_type) &&
                    !shouldUseNoteRoll() && m_patternId.isValid() && m_trackManager) {
                    const int stepIndex = resolveGridStep(localPoint, localGridRect);
                    if (stepIndex >= 0 && stepIndex < m_stepCount) {
                        float velocity = kDefaultStepVelocity;
                        m_gestureNotesBefore = currentPatternNotes();
                        m_velEditStep = stepIndex;
                        m_stepGestureLastStep = stepIndex;
                        m_stepGestureStartX = event.position.x;
                        m_velEditStartY = event.position.y;
                        m_velEditBaseVelocity = velocity;
                        m_stepGestureMode = StepGestureMode::Erase;
                        m_stepGestureChanged = removeStepNote(stepIndex);
                        invalidateVisuals();
                        return true;
                    }
                }
                // The row menu opens from anywhere on the row except the step grid, where a right-press
                // is the erase gesture (it used to open only from the name label).
                if (!localGridRect.contains(localPoint)) {
                    // A context menu acts on the current selection when its row is already selected. Right-clicking
                    // an unselected row first makes that row the selection, matching desktop list behavior.
                    if (!m_isSelected && m_onSelectUnit) m_onSelectUnit(m_unitId, event.modifiers);
                    showRowContextMenu(event.position);
                }
                return true;
            }
        }
    }

    // === Release drag ===
    if (!event.pressed && m_isDragging) {
        m_isDragging = false;
        invalidateVisuals();
    }

    return false;
}

void UnitRow::handleControlClick(const NUIMouseEvent& event, const NUIRect& bounds) {
    const auto rowBounds = getBounds();
    const float rowLocalX = event.position.x - rowBounds.x;
    const float rowLocalY = event.position.y - rowBounds.y;
    const float localX = rowLocalX - bounds.x;
    const float localY = rowLocalY - bounds.y;
    const float dotCenterX = 12.0f;
    const float dotCenterY = 18.0f;
    const float dx = localX - dotCenterX;
    const float dy = localY - dotCenterY;
    if ((dx * dx + dy * dy) <= 36.0f) {
        m_manager.setUnitEnabled(m_unitId, !m_isEnabled);
        updateState();
        invalidateVisuals();
        return;
    }

    const auto pills = controlPillRects(bounds);
    const NUIRect& muteRect = pills[1];
    const NUIRect& soloRect = pills[2];
    const NUIRect& routeRect = pills[0];
    const NUIPoint rowLocalPoint(rowLocalX, rowLocalY);
    if (routeRect.contains(rowLocalPoint)) {
        showMixerRoutingMenu(event.position);
        return;
    }
    if (muteRect.contains(rowLocalPoint)) {
        if (m_trackManager) {
            auto command = std::make_shared<Aestra::Audio::SetUnitMuteCommand>(m_manager, m_unitId, !m_isMuted);
            m_trackManager->getCommandHistory().pushAndExecute(command);
        } else {
            m_manager.setUnitMute(m_unitId, !m_isMuted);
        }
        updateState();
        invalidateVisuals();
        return;
    }
    if (soloRect.contains(rowLocalPoint)) {
        if (m_trackManager) {
            auto command = std::make_shared<Aestra::Audio::SetUnitSoloCommand>(m_manager, m_unitId, !m_isSolo);
            m_trackManager->getCommandHistory().pushAndExecute(command);
        } else {
            m_manager.setUnitSolo(m_unitId, !m_isSolo);
        }
        updateState();
        invalidateVisuals();
        return;
    }
}

void UnitRow::handleContextClick(const NUIMouseEvent& event, const NUIRect& bounds) {
    const auto rowBounds = getBounds();
    const NUIPoint localPoint(event.position.x - rowBounds.x - bounds.x, event.position.y - rowBounds.y - bounds.y);

    if (shouldUseNoteRoll()) {
        if (m_onOpenPatternEditor && m_patternId.isValid()) {
            m_onOpenPatternEditor(m_patternId, m_unitId);
        }
        return;
    }

    if (m_type == Aestra::Audio::UnitType::Audio) {
        if (m_onLoadUnitSample) {
            m_onLoadUnitSample(m_unitId);
        }
        return;
    }

    // === Step-grid rows: clicks that miss a pad do nothing ===
    // Selection-based editing only creates/selects on a real pad hit; lane
    // padding and cell gaps are dead space now (they used to toggle the
    // nearest pad, which made left-clicks erase active notes). Double-click
    // on a unit without a sample still opens the file picker.
    if (usesStepSequencerForType(m_type)) {
        auto now = std::chrono::steady_clock::now();
        long long nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
        const bool isDoubleClick =
            ((nowMs - m_lastClipClickTimeMs < 400) && m_lastClipClickStep == -1) || event.doubleClick;
        m_lastClipClickTimeMs = nowMs;
        m_lastClipClickStep = -1;
        if (isDoubleClick && m_audioClip.empty() && m_pluginId.empty()) {
            if (m_onLoadUnitSample) {
                m_onLoadUnitSample(m_unitId);
            }
        }
        return;
    }
}

bool UnitRow::isStepSelected(int step) const {
    return std::binary_search(m_selectedSteps.begin(), m_selectedSteps.end(), step);
}

void UnitRow::applyClickSelection(int step, bool additive) {
    if (step < 0 || step >= m_stepCount) {
        return;
    }
    if (additive) {
        if (!isStepSelected(step)) {
            m_selectedSteps.push_back(step);
            std::sort(m_selectedSteps.begin(), m_selectedSteps.end());
            notifyStepSelectionChanged();
            invalidateVisuals();
        }
    } else if (m_selectedSteps.size() != 1 || m_selectedSteps[0] != step) {
        m_selectedSteps = {step};
        notifyStepSelectionChanged();
        invalidateVisuals();
    }
}

void UnitRow::applyRangeSelection(int firstStep, int lastStep) {
    firstStep = std::max(0, firstStep);
    lastStep = std::min(m_stepCount - 1, lastStep);
    if (lastStep < firstStep) {
        return;
    }
    m_selectedSteps.clear();
    for (int s = firstStep; s <= lastStep; ++s) {
        m_selectedSteps.push_back(s);
    }
    notifyStepSelectionChanged();
    invalidateVisuals();
}

void UnitRow::notifyStepSelectionChanged() {
    if (m_onStepSelectionChanged) {
        m_onStepSelectionChanged(m_unitId, m_selectedSteps);
    }
}

void UnitRow::duplicateSelection() {
    if (m_selectedSteps.empty() || !m_patternId.isValid() || !m_trackManager) {
        return;
    }
    const int minStep = *std::min_element(m_selectedSteps.begin(), m_selectedSteps.end());
    const int maxStep = *std::max_element(m_selectedSteps.begin(), m_selectedSteps.end());
    const int span = maxStep - minStep + 1; // occupied span → duplicate starts right after it

    std::vector<int> newSelection;
    bool changed = false;
    const auto notesBefore = currentPatternNotes();
    m_trackManager->getPatternManager().applyPatch(m_patternId,
        [this, span, &newSelection, &changed](Aestra::Audio::PatternSource& p) {
            if (!p.isMidi()) {
                return;
            }
            auto& midi = std::get<Aestra::Audio::MidiPayload>(p.payload);
            const auto covers = [&midi](Aestra::Audio::UnitID unitId, double beat) {
                for (const auto& n : midi.notes) {
                    const double endBeat = std::max(n.startBeat + 0.25, n.startBeat + n.durationBeats);
                    if (n.unitId == unitId && beat >= n.startBeat - 0.01 && beat < endBeat - 0.01) {
                        return true;
                    }
                }
                return false;
            };
            for (const int step : m_selectedSteps) {
                const int dstStep = step + span;
                if (dstStep >= m_stepCount) {
                    continue; // clipped at the pattern end — never grows the loop silently
                }
                const double srcBeat = step * 0.25;
                const double dstBeat = dstStep * 0.25;
                const Aestra::Audio::MidiNote* src = nullptr;
                for (const auto& n : midi.notes) {
                    const double endBeat = std::max(n.startBeat + 0.25, n.startBeat + n.durationBeats);
                    if (n.unitId == m_unitId && srcBeat >= n.startBeat - 0.01 && srcBeat < endBeat - 0.01) {
                        src = &n;
                        break;
                    }
                }
                if (!src || covers(m_unitId, dstBeat)) {
                    continue; // no source note, or destination already occupied
                }
                Aestra::Audio::MidiNote copy = *src; // pitch/duration/velocity preserved
                copy.startBeat = dstBeat;
                midi.notes.push_back(copy);
                newSelection.push_back(dstStep);
                changed = true;
            }
        });
    if (!changed) {
        return;
    }
    pushNotesEditCommand(notesBefore, "Duplicate Steps");
    m_selectedSteps = std::move(newSelection); // sorted: constant offset over a sorted selection
    notifyStepSelectionChanged();
    invalidateVisuals();
    if (m_onPatternEdited) {
        m_onPatternEdited(m_patternId);
    }
}

void UnitRow::deleteSelection() {
    if (m_selectedSteps.empty() || !m_patternId.isValid() || !m_trackManager) {
        return;
    }
    const auto notesBefore = currentPatternNotes();
    bool changed = false;
    m_trackManager->getPatternManager().applyPatch(m_patternId,
        [this, &changed](Aestra::Audio::PatternSource& p) {
            if (!p.isMidi()) {
                return;
            }
            auto& midi = std::get<Aestra::Audio::MidiPayload>(p.payload);
            const auto stepCovered = [this](const Aestra::Audio::MidiNote& n) {
                if (n.unitId != m_unitId) {
                    return false;
                }
                const double endBeat = std::max(n.startBeat + 0.25, n.startBeat + n.durationBeats);
                for (const int s : m_selectedSteps) {
                    const double beat = s * 0.25;
                    if (beat >= n.startBeat - 0.01 && beat < endBeat - 0.01) {
                        return true;
                    }
                }
                return false;
            };
            const size_t before = midi.notes.size();
            midi.notes.erase(std::remove_if(midi.notes.begin(), midi.notes.end(), stepCovered), midi.notes.end());
            changed = midi.notes.size() != before;
        });
    if (changed) {
        pushNotesEditCommand(notesBefore, "Delete Steps");
    }
    m_selectedSteps.clear();
    notifyStepSelectionChanged();
    invalidateVisuals();
    if (changed && m_onPatternEdited) {
        m_onPatternEdited(m_patternId);
    }
}

void UnitRow::moveSelection(int stepDelta) {
    if (m_selectedSteps.empty() || !m_patternId.isValid() || !m_trackManager) {
        return;
    }
    const int dir = stepDelta > 0 ? 1 : -1;
    bool changed = false;
    std::vector<int> newSelection;
    const auto notesBefore = currentPatternNotes();
    m_trackManager->getPatternManager().applyPatch(m_patternId,
        [this, dir, &newSelection, &changed](Aestra::Audio::PatternSource& p) {
            if (!p.isMidi()) {
                return;
            }
            auto& midi = std::get<Aestra::Audio::MidiPayload>(p.payload);
            // Process in movement direction so vacated slots are reusable and
            // blocked cascades resolve (right: high→low; left: low→high).
            std::vector<int> ordered = m_selectedSteps;
            if (dir > 0) {
                std::sort(ordered.rbegin(), ordered.rend());
            } else {
                std::sort(ordered.begin(), ordered.end());
            }

            const auto occupiedBy = [&midi](Aestra::Audio::UnitID uid, double beat) {
                for (const auto& n : midi.notes) {
                    const double endBeat = std::max(n.startBeat + 0.25, n.startBeat + n.durationBeats);
                    if (n.unitId == uid && beat >= n.startBeat - 0.01 && beat < endBeat - 0.01) {
                        return true;
                    }
                }
                return false;
            };
            const auto findAt = [&midi](Aestra::Audio::UnitID uid, double beat) {
                for (auto it = midi.notes.begin(); it != midi.notes.end(); ++it) {
                    const double endBeat = std::max(it->startBeat + 0.25, it->startBeat + it->durationBeats);
                    if (it->unitId == uid && beat >= it->startBeat - 0.01 && beat < endBeat - 0.01) {
                        return it;
                    }
                }
                return midi.notes.end();
            };

            for (const int step : ordered) {
                const int dst = step + dir;
                const double srcBeat = step * 0.25;
                const double dstBeat = dst * 0.25;
                if (dst < 0 || dst >= m_stepCount || occupiedBy(m_unitId, dstBeat)) {
                    newSelection.push_back(step); // stuck: note (or empty slot) stays put
                    continue;
                }
                auto it = findAt(m_unitId, srcBeat);
                if (it == midi.notes.end()) {
                    newSelection.push_back(dst); // empty selected slot moves freely
                    continue;
                }
                Aestra::Audio::MidiNote copy = *it; // pitch/duration/velocity preserved
                copy.startBeat = dstBeat;
                midi.notes.erase(it);
                midi.notes.push_back(copy);
                newSelection.push_back(dst);
                changed = true;
            }
        });
    std::sort(newSelection.begin(), newSelection.end());
    const bool selectionChanged = newSelection != m_selectedSteps;
    m_selectedSteps = std::move(newSelection);
    if (changed) {
        pushNotesEditCommand(notesBefore, "Move Steps");
    }
    if (selectionChanged) {
        notifyStepSelectionChanged();
    }
    invalidateVisuals();
    if (changed && m_onPatternEdited) {
        m_onPatternEdited(m_patternId);
    }
}

void UnitRow::nudgeSelectionVelocity(float delta) {
    if (m_selectedSteps.empty() || !m_patternId.isValid() || !m_trackManager) {
        return;
    }
    bool changed = false;
    const auto notesBefore = currentPatternNotes();
    m_trackManager->getPatternManager().applyPatch(m_patternId,
        [this, delta, &changed](Aestra::Audio::PatternSource& p) {
            if (!p.isMidi()) {
                return;
            }
            auto& midi = std::get<Aestra::Audio::MidiPayload>(p.payload);
            for (const int step : m_selectedSteps) {
                const double beat = step * 0.25;
                for (auto& n : midi.notes) {
                    const double endBeat = std::max(n.startBeat + 0.25, n.startBeat + n.durationBeats);
                    if (n.unitId == m_unitId && beat >= n.startBeat - 0.01 && beat < endBeat - 0.01) {
                        const float v = std::clamp(n.velocity + delta, kMinStepVelocity, 1.0f);
                        if (v != n.velocity) {
                            n.velocity = v;
                            changed = true;
                        }
                    }
                }
            }
        });
    invalidateVisuals();
    if (changed) {
        pushNotesEditCommand(notesBefore, "Step Velocity");
    }
    if (changed && m_onPatternEdited) {
        m_onPatternEdited(m_patternId);
    }
}

void UnitRow::selectAllNotes() {
    if (!m_patternId.isValid() || !m_trackManager) {
        return;
    }
    std::vector<int> steps;
    for (int s = 0; s < m_stepCount; ++s) {
        float v = kDefaultStepVelocity;
        if (stepHasNote(s, v)) {
            steps.push_back(s);
        }
    }
    if (steps == m_selectedSteps) {
        return;
    }
    m_selectedSteps = std::move(steps);
    notifyStepSelectionChanged();
    invalidateVisuals();
}

bool UnitRow::stepHasNote(int step, float& velocityOut) const {
    velocityOut = kDefaultStepVelocity;
    if (!m_patternId.isValid() || !m_trackManager)
        return false;
    const auto* pattern = m_trackManager->getPatternManager().getPattern(m_patternId);
    if (!pattern || !pattern->isMidi())
        return false;
    const auto& midi = std::get<Aestra::Audio::MidiPayload>(pattern->payload);
    const double targetBeat = step * 0.25;
    for (const auto& n : midi.notes) {
        const double endBeat = std::max(n.startBeat + 0.25, n.startBeat + n.durationBeats);
        if (n.unitId == m_unitId && targetBeat >= n.startBeat - 0.01 && targetBeat < endBeat - 0.01) {
            velocityOut = n.velocity;
            return true;
        }
    }
    return false;
}

std::vector<Aestra::Audio::MidiNote> UnitRow::currentPatternNotes() const {
    if (!m_trackManager || !m_patternId.isValid())
        return {};
    const auto* pattern = m_trackManager->getPatternManager().getPattern(m_patternId);
    if (!pattern || !pattern->isMidi())
        return {};
    return std::get<Aestra::Audio::MidiPayload>(pattern->payload).notes;
}

void UnitRow::pushNotesEditCommand(std::vector<Aestra::Audio::MidiNote> before, const char* name) {
    if (!m_trackManager || !m_patternId.isValid())
        return;
    auto after = currentPatternNotes();
    const bool unchanged = after.size() == before.size() &&
                           std::equal(after.begin(), after.end(), before.begin(),
                                      [](const Aestra::Audio::MidiNote& a, const Aestra::Audio::MidiNote& b) {
                                          return a.pitch == b.pitch && a.startBeat == b.startBeat &&
                                                 a.durationBeats == b.durationBeats &&
                                                 a.velocity == b.velocity && a.pan == b.pan &&
                                                 a.unitId == b.unitId && a.gate == b.gate && a.slide == b.slide;
                                      });
    if (unchanged)
        return; // gesture mutated nothing undoable
    auto command = std::make_shared<Aestra::Audio::EditPatternNotesCommand>(
        m_trackManager->getPatternManager(), m_patternId, std::move(before), std::move(after), name);
    m_trackManager->getCommandHistory().pushExecuted(command);
}

bool UnitRow::placeStepNote(int step) {
    if (!m_patternId.isValid() || !m_trackManager)
        return false;
    bool placed = false;
    m_trackManager->getPatternManager().applyPatch(m_patternId, [this, step, &placed](Aestra::Audio::PatternSource& p) {
        if (!p.isMidi())
            return;
        auto& midi = std::get<Aestra::Audio::MidiPayload>(p.payload);
        const double targetBeat = step * 0.25;
        for (const auto& n : midi.notes) {
            const double endBeat = std::max(n.startBeat + 0.25, n.startBeat + n.durationBeats);
            if (n.unitId == m_unitId && targetBeat >= n.startBeat - 0.01 && targetBeat < endBeat - 0.01) {
                return; // already present
            }
        }
        // NB: explicit-field init — positional init would drop m_unitId into
        // MidiNote::pan and leave unitId=0 (dropped by playback). Cf. #447.
        Aestra::Audio::MidiNote note;
        note.pitch = m_rootMidiNote; // root → sample plays untransposed
        note.startBeat = targetBeat;
        note.durationBeats = 0.25;
        note.velocity = kDefaultStepVelocity;
        note.unitId = m_unitId;
        midi.notes.push_back(note);
        placed = true;
    });
    return placed;
}

bool UnitRow::removeStepNote(int step) {
    if (!m_patternId.isValid() || !m_trackManager)
        return false;
    bool removed = false;
    m_trackManager->getPatternManager().applyPatch(m_patternId, [this, step,
                                                                 &removed](Aestra::Audio::PatternSource& p) {
        if (!p.isMidi())
            return;
        auto& midi = std::get<Aestra::Audio::MidiPayload>(p.payload);
        const double targetBeat = step * 0.25;
        auto it =
            std::find_if(midi.notes.begin(), midi.notes.end(), [this, targetBeat](const Aestra::Audio::MidiNote& n) {
                const double endBeat = std::max(n.startBeat + 0.25, n.startBeat + n.durationBeats);
                return n.unitId == m_unitId && targetBeat >= n.startBeat - 0.01 && targetBeat < endBeat - 0.01;
            });
        if (it != midi.notes.end()) {
            midi.notes.erase(it);
            removed = true;
        }
    });
    return removed;
}

void UnitRow::setStepNoteVelocity(int step, float velocity) {
    if (!m_patternId.isValid() || !m_trackManager)
        return;
    const float v = std::clamp(velocity, kMinStepVelocity, 1.0f);
    m_trackManager->getPatternManager().applyPatch(m_patternId, [this, step, v](Aestra::Audio::PatternSource& p) {
        if (!p.isMidi())
            return;
        auto& midi = std::get<Aestra::Audio::MidiPayload>(p.payload);
        const double targetBeat = step * 0.25;
        for (auto& n : midi.notes) {
            const double endBeat = std::max(n.startBeat + 0.25, n.startBeat + n.durationBeats);
            if (n.unitId == m_unitId && targetBeat >= n.startBeat - 0.01 && targetBeat < endBeat - 0.01) {
                n.velocity = v;
                return;
            }
        }
    });
}

bool UnitRow::onKeyEvent(const NUIKeyEvent& event) {
    // Key events are forwarded to children automatically by NUIComponent.
    // The UnitNameLabel (when renaming) receives them via its NUITextInput child.
    if (!event.pressed) {
        return false;
    }
    if (m_nameLabel && m_nameLabel->isRenaming()) {
        return false; // typing a name — Delete/Backspace belong to the text field
    }

    const bool isStepGrid = usesStepSequencerForType(m_type) && !shouldUseNoteRoll() &&
                            m_patternId.isValid() && m_trackManager;
    if (!isStepGrid) {
        return false;
    }

    const bool ctrl = (event.modifiers & NUIModifiers::Ctrl) != 0;
    if (ctrl && event.keyCode == NUIKeyCode::D) {
        if (!event.repeat) {
            duplicateSelection();
        }
        return true;
    }
    if (!ctrl && (event.keyCode == NUIKeyCode::Delete || event.keyCode == NUIKeyCode::Backspace)) {
        deleteSelection();
        return true;
    }
    if (!ctrl && (event.keyCode == NUIKeyCode::Left || event.keyCode == NUIKeyCode::Right)) {
        // Move mirrors the horizontal drag axis: selected notes shift one step.
        moveSelection(event.keyCode == NUIKeyCode::Right ? 1 : -1);
        return true;
    }
    if (!ctrl && (event.keyCode == NUIKeyCode::Up || event.keyCode == NUIKeyCode::Down)) {
        // Velocity mirrors the vertical drag axis: Up louder, Down quieter.
        nudgeSelectionVelocity(event.keyCode == NUIKeyCode::Up ? kVelocityNudgeStep : -kVelocityNudgeStep);
        return true;
    }
    if (ctrl && event.keyCode == NUIKeyCode::A) {
        if (!event.repeat) {
            selectAllNotes(); // Ctrl+A: select the active notes (empty slots stay unselected)
        }
        return true;
    }
    if (!ctrl && event.keyCode == NUIKeyCode::Escape) {
        // Esc dismisses the selection — intuitive way out of the editing grammar.
        if (!m_selectedSteps.empty()) {
            m_selectedSteps.clear();
            notifyStepSelectionChanged();
            invalidateVisuals();
        }
        return true;
    }
    return false;
}

//==============================================================================
// IDropTarget Implementation
//==============================================================================

UnitRow::~UnitRow() {
    detachContextMenu(m_rowContextMenu);
    detachContextMenu(m_mixerRoutingMenu);
    NUIDragDropManager::getInstance().unregisterDropTarget(this);
}

DropFeedback UnitRow::onDragEnter(const DragData& data, const NUIPoint& position) {
    (void)position;
    auto markAccepted = [this]() {
        m_isDropHighlighted = true;
        invalidateVisuals();
        return DropFeedback::Copy;
    };

    if (data.type == DragDataType::Plugin && !data.sourceClipIdString.empty()) {
        if (const auto* plugin = std::any_cast<PluginListItem>(&data.customData)) {
            if (plugin->typeName != "Instrument") {
                return DropFeedback::None;
            }
        }
        return markAccepted();
    }

    // Accept file drags (audio files)
    if (data.type == DragDataType::File) {
        // Check if it's an audio file
        std::string path = data.filePath;
        std::string ext = path.substr(path.find_last_of('.') + 1);
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

        if (ext == "wav" || ext == "mp3" || ext == "flac" || ext == "ogg" || ext == "aiff") {
            return markAccepted();
        }
    }
    return DropFeedback::None;
}

DropFeedback UnitRow::onDragOver(const DragData& data, const NUIPoint& position) {
    return onDragEnter(data, position);
}

void UnitRow::onDragLeave() {
    m_isDropHighlighted = false;
    invalidateVisuals();
}

DropResult UnitRow::onDrop(const DragData& data, const NUIPoint& position) {
    (void)position;
    DropResult result;
    m_isDropHighlighted = false;

    if (data.type == DragDataType::Plugin && !data.sourceClipIdString.empty()) {
        if (const auto* plugin = std::any_cast<PluginListItem>(&data.customData)) {
            if (plugin->typeName != "Instrument") {
                result.accepted = false;
                result.message = "Only instrument plugins can be dropped into Arsenal";
                invalidateVisuals();
                return result;
            }
        }

        if (m_onPluginDropped) {
            const PluginLoadResult loaded = m_onPluginDropped(m_unitId, data.sourceClipIdString);
            updateState();
            invalidateVisuals();
            result.accepted = loaded.ok;
            result.message = loaded.ok ? "Instrument loaded into Arsenal" : loaded.message;
            Aestra::Log::info("[UnitRow] Plugin dropped: " + data.sourceClipIdString +
                              (loaded.ok ? "" : " (refused: " + loaded.message + ")"));
        }
        return result;
    }

    if (data.type == DragDataType::File) {
        std::string path = data.filePath;
        std::string ext = path.substr(path.find_last_of('.') + 1);
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

        if (ext == "wav" || ext == "mp3" || ext == "flac" || ext == "ogg" || ext == "aiff") {
            // Extract filename for unit name
            std::string filename = path.substr(path.find_last_of("/\\") + 1);
            // Remove extension
            filename = filename.substr(0, filename.find_last_of('.'));

            // Update the display name; sample loading is owned by the panel callback so it can be async and undoable.
            m_manager.setUnitName(m_unitId, filename);

            // Trigger callback if set
            if (m_onSampleDropped) {
                m_onSampleDropped(m_unitId, path);
            }

            updateState();
            invalidateVisuals();

            result.accepted = true;
            result.message = "Sample loaded: " + filename;
            Aestra::Log::info("[UnitRow] Sample dropped: " + filename);
        }
    }

    invalidateVisuals();
    return result;
}

NUIRect UnitRow::getDropBounds() const {
    // A row scrolled out of the list viewport is invisible — it must not
    // catch drops either, so trim the drop area to what the user can see.
    NUIRect bounds = getBounds();
    if (m_viewport.width > 0.0f && m_viewport.height > 0.0f) {
        const float top = std::max(bounds.y, m_viewport.y);
        const float bottom = std::min(bounds.bottom(), m_viewport.bottom());
        bounds.y = top;
        bounds.height = std::max(0.0f, bottom - top);
    }
    return bounds;
}

void UnitRow::onResize(int width, int height) {
    (void)width;
    (void)height;
    layoutNameLabel();
}

void UnitRow::layoutNameLabel() {
    if (!m_nameLabel)
        return;
    auto bounds = getBounds();
    // Density tiers from available width: Full >= 620, Compact >= 440,
    // Minimal below. The control block floor follows the tier so narrow rows
    // give the step grid the width back instead of clipping it.
    m_density = densityForWidth(bounds.width);
    float controlWidth = controlFloorForDensity(bounds.width);
    float labelX = 54.0f; // 42 (control block) + 12 (name indent)
    // The label ends before the pill band; the band width follows the tier.
    const float pillBand = (m_density == Density::Minimal) ? 57.0f : 71.0f; // the M, S and open-lanes keys
    float labelWidth = std::max(16.0f, (controlWidth - 48.0f) - pillBand - 10.0f); // 10 px to the M key, as the chip pads
    m_nameLabel->setBounds(NUIRect(labelX, 7.0f, labelWidth, 30.0f));
    m_nameLabel->setCompact(m_density != Density::Full);
}

UnitRow::Density UnitRow::densityForWidth(float width) {
    return (width >= 620.0f)   ? Density::Full
           : (width >= 440.0f) ? Density::Compact
                               : Density::Minimal;
}

float UnitRow::controlFloorForDensity(float width) {
    const Density d = densityForWidth(width);
    return (d == Density::Minimal)   ? 195.0f // 80 px for the name beside the keys, the chip and the stripe (it showed "Sa..." at 54)
           : (d == Density::Compact) ? 262.0f
                                     : 294.0f;
}

void UnitRow::routeToMixerChannel(uint32_t channelId) {
    if (!m_trackManager || !m_manager.getUnit(m_unitId)) {
        return;
    }
    m_trackManager->getCommandHistory().pushAndExecute(
        std::make_shared<Aestra::Audio::SetUnitMixerChannelCommand>(*m_trackManager, m_unitId, channelId));
    updateState();
}

bool UnitRow::routeToFirstFreeMixerChannel() {
    if (!m_trackManager || !m_manager.getUnit(m_unitId)) {
        return false;
    }

    const std::string destinationName = m_name.empty() ? "Mixer Channel" : m_name;
    const bool routed = Aestra::Audio::assignUnitToFirstFreeInsert(*m_trackManager, m_unitId, destinationName, m_color);
    updateState();
    return routed;
}

void UnitRow::showMixerRoutingMenu(const NUIPoint& pos) {
    detachContextMenu(m_mixerRoutingMenu);
    if (!m_trackManager) {
        return;
    }

    m_mixerRoutingMenu = std::make_shared<NUIContextMenu>();
    m_mixerRoutingMenu->setOnHide([this]() { detachContextMenu(m_mixerRoutingMenu); });
    m_mixerRoutingMenu->setMaxHeight(7.0f * m_mixerRoutingMenu->getItemHeight() + 12.0f); // seven rows, then scroll

    const auto addRouteItem = [this](uint32_t channelId, const std::string& label, int paletteIndex = -1) {
        const bool selected = channelId == m_mixerChannelId;
        auto item = std::make_shared<NUIContextMenuItem>(label, NUIContextMenuItem::Type::Checkbox); // tick in the shared slot
        item->setChecked(selected); item->setOnClick([this, channelId]() { routeToMixerChannel(channelId); });
        if (paletteIndex >= 0) item->setSwatch(NUIColor::fromARGB(paletteIndexToARGB(paletteIndex))); // the channel's own colour
        m_mixerRoutingMenu->addItem(item);
    };

    addRouteItem(Aestra::Audio::MASTER_MIXER_CHANNEL_ID, "Master");
    if (m_trackManager->getChannelCount() > 0) m_mixerRoutingMenu->addSeparator(); for (size_t i = 0; i < m_trackManager->getChannelCount(); ++i) {
        const auto* channel = m_trackManager->getChannel(i);
        if (!channel) continue;
        addRouteItem(channel->getChannelId(), std::to_string(i + 1) + " · " + channel->getName(), resolveTrackColorIndex(channel->getTrackColorIndex(), channel->getColor(), i));
    }

    m_mixerRoutingMenu->addSeparator(); m_mixerRoutingMenu->addItem("+ Add Channel", [this]() { routeToNewMixerChannel(); });
    m_mixerRoutingMenu->addItem("Assign to First Free Channel", [this]() { routeToFirstFreeMixerChannel(); });
    attachAndShowContextMenu(this, m_mixerRoutingMenu, pos);
}

void UnitRow::showRowContextMenu(const NUIPoint& pos) {
    detachContextMenu(m_rowContextMenu);

    bool hasPattern = false;
    bool hasSound = false;
    Aestra::Audio::UnitType type = Aestra::Audio::UnitType::Sampler;
    if (auto* unit = m_manager.getUnit(m_unitId)) {
        hasPattern = unit->defaultPatternId.isValid();
        type = unit->type;
        // A sample or a plugin is a sound already; an empty sampler is a slot
        // waiting for one, so the menu says Load there and Replace everywhere else.
        hasSound = !unit->pluginId.empty() || !unit->audioClipPath.empty();
    }
    const char* const instrumentVerb = hasSound ? "Replace instrument" : "Load instrument";

    m_rowContextMenu = std::make_shared<NUIContextMenu>();
    m_rowContextMenu->setOnHide([this]() { detachContextMenu(m_rowContextMenu); });

    // Every pattern unit can open in the piano roll, a loaded one-shot included (it was Instrument-only).
    if (hasPattern && type != Aestra::Audio::UnitType::Audio) {
        m_rowContextMenu->addItem("Open in Piano Roll", [this]() {
            // Verify unit still exists (defensive check against use-after-free)
            if (!m_manager.getUnit(m_unitId))
                return;
            if (m_onOpenPatternEditor && m_patternId.isValid()) {
                m_onOpenPatternEditor(m_patternId, m_unitId);
            }
        });
    }
    if (usesStepSequencerForType(type)) {
        bool hasSample = false;
        if (auto* unit = m_manager.getUnit(m_unitId))
            hasSample = !unit->audioClipPath.empty();

        if (hasSample) {
            m_rowContextMenu->addItem("Replace Sample", [this]() {
                if (!m_manager.getUnit(m_unitId))
                    return;
                if (m_onLoadUnitSample)
                    m_onLoadUnitSample(m_unitId);
            });
        } else {
            m_rowContextMenu->addItem("Load Sample", [this]() {
                if (!m_manager.getUnit(m_unitId))
                    return;
                if (m_onLoadUnitSample)
                    m_onLoadUnitSample(m_unitId);
            });
        }
    }
    if (type == Aestra::Audio::UnitType::Audio) {
        m_rowContextMenu->addItem("Load Audio Clip", [this]() {
            if (!m_manager.getUnit(m_unitId))
                return;
            if (m_onLoadUnitSample)
                m_onLoadUnitSample(m_unitId);
        });
    }

    // Instruments are loaded into this existing Arsenal unit through the
    // same callback used by plugin drag-and-drop. The row only owns the
    // presentation; ArsenalPanel supplies the discovered plugin catalog.
    if (m_instrumentPluginProvider) {
        auto instruments = m_instrumentPluginProvider();
        auto instrumentMenu = std::make_shared<NUIContextMenu>();
        instrumentMenu->setMaxHeight(360.0f);
        instrumentMenu->setScrollable(true);

        std::sort(instruments.begin(), instruments.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });

        size_t validInstrumentCount = 0;

        for (const auto& [name, pluginId] : instruments) {
            if (pluginId.empty())
                continue;

            ++validInstrumentCount;
            const std::string label = name.empty() ? pluginId : name;
            instrumentMenu->addItem(label, [this, pluginId]() {
                if (!m_manager.getUnit(m_unitId))
                    return;
                if (m_onPluginDropped)
                    m_onPluginDropped(m_unitId, pluginId);
            });
        }

        if (validInstrumentCount > 0) {
            m_rowContextMenu->addSubmenu(instrumentVerb, instrumentMenu);
        } else {
            auto loadInstrument = std::make_shared<NUIContextMenuItem>(instrumentVerb);
            loadInstrument->setEnabled(false);
            m_rowContextMenu->addItem(loadInstrument);
        }
    }

    m_rowContextMenu->addSeparator();
    auto rename = std::make_shared<NUIContextMenuItem>("Rename");
    rename->setEnabled(!m_hasMultipleSelection || !m_hasMultipleSelection());
    rename->setOnClick([this]() {
        if (!m_manager.getUnit(m_unitId))
            return;
        if (m_nameLabel)
            m_nameLabel->beginRename();
    });
    m_rowContextMenu->addItem(rename);

    auto categoryMenu = std::make_shared<NUIContextMenu>();
    auto groupMenu = std::make_shared<NUIContextMenu>();
    const auto addGroup = [this, &groupMenu](const char* label, Aestra::Audio::UnitGroup group) {
        auto item = std::make_shared<NUIContextMenuItem>(label);
        item->setOnClick([this, group]() {
            if (m_onMoveSelectedToGroup) m_onMoveSelectedToGroup(m_unitId, group);
        });
        groupMenu->addItem(item);
    };
    addGroup("Drums", Aestra::Audio::UnitGroup::Drums);
    addGroup("Synth", Aestra::Audio::UnitGroup::Synth);
    addGroup("Audio", Aestra::Audio::UnitGroup::Audio);
    const size_t selectedCount = m_getSelectedUnitIds ? m_getSelectedUnitIds().size() : 1;

    // Category: what this sound is in the song. "Auto" reads it from the name; picking one is the user's own
    // choice, which outranks any name. One undo step.
    auto roleMenu = std::make_shared<NUIContextMenu>();
    {
        using namespace Aestra::Audio;
        const MusicalRole current = m_manager.unitRole(m_unitId);
        const auto choose = [this](const MusicalRole& role) {
            if (!m_trackManager || !m_manager.getUnit(m_unitId)) return;
            std::vector<UnitID> targets = m_getSelectedUnitIds ? m_getSelectedUnitIds() : std::vector<UnitID>{};
            if (std::find(targets.begin(), targets.end(), m_unitId) == targets.end()) targets = {m_unitId};
            if (targets.size() == 1) {
                m_trackManager->getCommandHistory().pushAndExecute(
                    std::make_shared<SetUnitRoleCommand>(m_trackManager->getUnitManager(), targets.front(), role));
                return;
            }
            auto transaction = std::make_shared<CommandTransaction>("Set Category for Selected Units");
            for (const UnitID id : targets)
                transaction->add(std::make_shared<SetUnitRoleCommand>(m_trackManager->getUnitManager(), id, role));
            m_trackManager->getCommandHistory().pushAndExecute(transaction);
        };
        auto autoItem = std::make_shared<NUIContextMenuItem>("Auto (from the name)");
        autoItem->setChecked(current.source != RoleSource::User);
        autoItem->setOnClick([choose]() { choose(MusicalRole{}); });
        roleMenu->addItem(autoItem);
        roleMenu->addSeparator();
        static constexpr RoleCategory roleOrder[] = {
            RoleCategory::Drums, RoleCategory::Percussion, RoleCategory::Bass, RoleCategory::Keys,
            RoleCategory::Synth, RoleCategory::Guitar, RoleCategory::Strings, RoleCategory::Vocals,
            RoleCategory::Fx};
        for (const RoleCategory orderedCategory : roleOrder) {
            const auto entryIt = std::find_if(roleCategoryTable().begin(), roleCategoryTable().end(),
                                              [orderedCategory](const RoleNameEntry& entry) {
                                                  return entry.category == orderedCategory;
                                              });
            if (entryIt == roleCategoryTable().end()) continue;
            const auto& entry = *entryIt;
            auto item = std::make_shared<NUIContextMenuItem>(entry.label);
            item->setChecked(selectedCount <= 1 && current.source == RoleSource::User && current.category == entry.category);
            const RoleCategory category = entry.category;
            const RoleSub keepSub = current.category == category ? current.sub : RoleSub::None; // "Kick 01" chosen as Drums stays Kick
            item->setOnClick([choose, category, keepSub]() { choose(userRole(category, keepSub)); });
            roleMenu->addItem(item);
        }
        // The offer: sounds that share a role can share a bus. Made on a sound that would go into it, when there
        // are at least two. One undo step; every member keeps its own channel.
        if (m_trackManager && current.known()) {
            const RoleBusPlan plan = planRoleBus(*m_trackManager, current.category);
            if (plan.worthOffering() && planIncludesUnit(plan, *m_trackManager, m_unitId)) {
                m_rowContextMenu->addItem("Create " + plan.name + " (" + std::to_string(plan.members.size()) + " sounds)", [this, plan]() {
                    if (!m_trackManager) return;
                    auto command = std::make_shared<CreateRoleBusCommand>(*m_trackManager, plan);
                    m_trackManager->getCommandHistory().pushAndExecute(command);
                    if (command->busChannelId() != 0 && m_onNotify)
                        m_onNotify("Created " + plan.name + " with " + std::to_string(command->memberCount()) + " sounds. Undo takes it back.");
                });
            }
        }
    }
    categoryMenu->addSubmenu("Move to group", groupMenu);
    categoryMenu->addSeparator();
    categoryMenu->addSubmenu("Musical role", roleMenu);
    m_rowContextMenu->addSubmenu(selectedCount > 1
        ? "Organize " + std::to_string(selectedCount) + " units"
        : "Organize unit", categoryMenu);

    m_rowContextMenu->addItem(m_hasMultipleSelection && m_hasMultipleSelection()
                                  ? "Duplicate Selected Units"
                                  : "Duplicate Unit", [this]() {
        if (!m_manager.getUnit(m_unitId))
            return;
        if (m_onDuplicateUnit)
            m_onDuplicateUnit(m_unitId);
    });
    addUnitGroupMoveItem(*m_rowContextMenu, m_trackManager.get(), m_unitId, m_onGroupChanged); // the first group was a guess

    m_rowContextMenu->addSeparator();
    m_rowContextMenu->addItem(selectedCount > 1 ? "Delete Selected Units" : "Delete Unit", [this, pos]() {
        if (!m_manager.getUnit(m_unitId))
            return;
        showDeleteConfirmation(pos);
    });

    attachAndShowContextMenu(this, m_rowContextMenu, pos);
}

void UnitRow::showDeleteConfirmation(const NUIPoint& pos) {
    auto confirm = std::make_shared<NUIContextMenu>();
    const size_t selectedCount = m_getSelectedUnitIds ? m_getSelectedUnitIds().size() : 1;
    confirm->addItem(selectedCount > 1 ? "Confirm Delete " + std::to_string(selectedCount) + " Units" : "Confirm Delete",
      [this]() {
        // Verify unit still exists (defensive check against use-after-free)
        if (!m_manager.getUnit(m_unitId))
            return;
        if (m_onDeleteUnit)
            m_onDeleteUnit(m_unitId);
      });
    confirm->addItem("Cancel", []() {});
    attachAndShowContextMenu(this, confirm, pos);
}

} // namespace AestraUI
