// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The track header's identity marks (FD-50, Unified Panels 2 board 8): a colour bar in the track's colour (the
// same colour as its clips, mixer strip and Arsenal row), a 3 px level meter at the header's right edge, and a
// second line under the name saying what plays the track and where it goes. Kept out of TrackUIComponent.cpp,
// which is at its size pin.
#include "TrackUIComponent.h"
#include "../AestraUI/Widgets/DrawnMarks.h"

#include "../AestraUI/Graphics/NUIDepth.h"
#include "../AestraUI/Platform/NUIPlatformBridge.h"
#include "../AestraUI/Widgets/PluginEditorKit.h"
#include "Commands/MacroCommand.h"
#include "Commands/SetPanCommand.h"
#include "Commands/SetVolumeCommand.h"

#include "ChannelSlotMap.h"
#include "MeterSnapshot.h"
#include "MixerChannel.h"
#include "PatternManager.h"
#include "PlaylistModel.h"
#include "TimelineClipPaint.h"
#include "TrackHeaderText.h"
#include "TrackManager.h"
#include "../AestraUI/Core/NUIThemeSystem.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <utility>
#include <unordered_set>

namespace Aestra {
namespace Audio {

namespace {
// The line is rebuilt from the model at most this often: the header paints every frame, and walking every note
// of every clip each frame would be wasted work for a label that changes when the user edits.
constexpr double kSourceLineRefreshSeconds = 0.5;
} // namespace

AestraUI::NUIColor TrackUIComponent::headerInk(float alpha) const {
    const auto& t = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    return (AestraUI::Skin::on() && t.mode == 0 ? t.textPrimary : t.textOnPrimary).withAlpha(alpha); // a selected card stays dark
}

AestraUI::NUIRect TrackUIComponent::headerCard(const AestraUI::NUIRect& r) {
    if (r.width >= TrackHeader::HeaderMetrics::kConsoleWidth) return {r.x + 4.0f, r.y + 1.0f, r.width - 3.0f, std::max(0.0f, r.height - 3.0f)};
    return {r.x + 3.0f, r.y + 2.0f, std::max(0.0f, r.width - 6.0f), std::max(0.0f, r.height - 4.0f)};
}

const std::string& TrackUIComponent::headerSourceLine() {
    // The standard clock, not the platform's: headless harnesses (UIScenarioTest) paint lanes with no platform layer.
    const double now =
        std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if (m_headerSourceLineAt >= 0.0 && now - m_headerSourceLineAt < kSourceLineRefreshSeconds) {
        return m_headerSourceLine;
    }
    m_headerSourceLineAt = now;
    m_headerSourceLine.clear();
    if (!m_trackManager || m_isNestedLane) return m_headerSourceLine;

    // Lanes carry no mixer channel of their own: what a lane "goes to" is the channel its Arsenal units play
    // into. When every unit on the lane shares one channel that channel is named (unless it is Master) and its
    // level drives the header meter; when they split, neither is shown.
    TrackHeader::LaneSource source;
    bool sharedTarget = true;
    bool anyUnit = false;
    uint32_t target = 0;
    m_headerChannelIds.clear();
    const auto plays = [this](uint32_t id) {
        if (id != MASTER_MIXER_CHANNEL_ID && std::find(m_headerChannelIds.begin(), m_headerChannelIds.end(), id) == m_headerChannelIds.end())
            m_headerChannelIds.push_back(id);
    };
    if (const PlaylistLane* lane = m_trackManager->getPlaylistModel().getLane(m_laneId)) {
        std::unordered_set<uint64_t> seen;
        const auto& units = m_trackManager->getUnitManager();
        for (const auto& clip : lane->clips) {
            auto pattern = m_trackManager->getPatternManager().getPattern(clip.patternId);
            if (!pattern) continue;
            if (pattern->isAudio()) {
                source.hasAudio = true;
                plays(pattern->getMixerChannelId());
                continue;
            }
            if (!pattern->isMidi()) continue;
            for (const auto& note : std::get<MidiPayload>(pattern->payload).notes) {
                if (!seen.insert(note.unitId).second) continue;
                const UnitInfo* unit = units.getUnit(note.unitId);
                if (!unit) continue;
                source.unitNames.push_back(unit->name);
                plays(unit->targetMixerChannelId);
                if (!anyUnit) target = unit->targetMixerChannelId;
                else if (unit->targetMixerChannelId != target) sharedTarget = false;
                anyUnit = true;
            }
        }
        if (lane->clips.empty()) // nothing on it yet: its own channel, where what comes next will play
            if (const Track* track = m_trackManager->getTrackForLane(m_laneId)) plays(track->channelId);
    }

    std::string output;
    m_headerMeterChannelId = 0;
    if (anyUnit && sharedTarget && target != MASTER_MIXER_CHANNEL_ID) {
        if (auto channel = m_trackManager->getChannelById(target)) {
            m_headerMeterChannelId = target; // the meter shows what this lane plays
            // Each unit usually plays into its own channel of the same name, so that hop says nothing. The line
            // names the bus the channel feeds, if it feeds one ("Hi Hat - Crisp → Drum Bus"); a channel straight
            // to Master names nothing.
            const uint32_t next = channel->getMainOutputId();
            if (!source.hasAudio && next != 0xFFFFFFFFu && next != MASTER_MIXER_CHANNEL_ID) {
                if (auto bus = m_trackManager->getChannelById(next)) output = bus->getName();
            }
        }
    }
    m_headerSourceLine = TrackHeader::sourceLine(source, output);
    return m_headerSourceLine;
}

void TrackUIComponent::paintHeaderIdentity(AestraUI::NUIRenderer& renderer,
                                           const AestraUI::NUIRect& controlAreaBounds) {
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const PlaylistLane* lane = m_trackManager ? m_trackManager->getPlaylistModel().getLane(m_laneId) : nullptr;

    // Also refreshes the channels. A first clip (or the last one gone) moves the name: two lines, or one.
    if (headerSourceLine().empty() == m_headerLayout.hasSourceText ||
        m_headerLayout.console != (AestraUI::Skin::dark() && controlAreaBounds.width >= TrackHeader::HeaderMetrics::kConsoleWidth) ||
        (m_headerLayout.console && m_headerLayout.controls != controlAreaBounds.width))
        layoutHeaderControls();

    // Colour bar: the track's colour at full strength, 3 px, full row height.
    if (m_headerLayout.console && !m_isNestedLane) {
        paintHeaderConsole(renderer, controlAreaBounds, lane ? ClipPaint::laneIdentity(m_trackManager, *lane) : theme.getColor("primary"));
    } else if (lane && AestraUI::Skin::on() && theme.getCurrentTheme().mode == 0) {
        const auto card = headerCard(controlAreaBounds); // inside the card, clear of its round corners
        renderer.fillRoundedRect({card.x + 3.0f, card.y + 9.0f, 3.0f, card.height - 18.0f}, 1.5f, ClipPaint::laneIdentity(m_trackManager, *lane));
    } else if (lane) {
        renderer.fillRect({controlAreaBounds.x, controlAreaBounds.y, 3.0f, controlAreaBounds.height},
                          ClipPaint::laneIdentity(m_trackManager, *lane));
    }

    // Level meter: 3 px at the header's right edge, rising from the bottom, in the mixer's meter colours.
    auto meterChannel = (!m_headerLayout.console && m_trackManager && m_headerMeterChannelId != 0)
                            ? m_trackManager->getChannelById(m_headerMeterChannelId)
                            : nullptr;
    if (meterChannel && !meterChannel->isMuted()) {
        auto snapshots = m_trackManager->getMeterSnapshots();
        auto slots = m_trackManager->getChannelSlotMapShared();
        if (snapshots && slots) {
            const uint32_t slot = slots->getSlotIndex(meterChannel->getChannelId());
            if (slot != ChannelSlotMap::INVALID_SLOT) {
                const auto readout = snapshots->readSnapshot(slot);
                const float level = std::clamp((readout.peakL + readout.peakR) * 0.5f, 0.0f, 1.0f);
                if (level > 0.001f) {
                    const float visual = std::sqrt(level); // perceptual, as the header's old meter
                    const float span = controlAreaBounds.height - 8.0f;
                    const float h = std::max(1.0f, span * visual);
                    const AestraUI::NUIColor color = visual > 0.9f   ? theme.getColor("meterCrit")
                                                     : visual > 0.7f ? theme.getColor("meterWarn")
                                                                     : theme.getColor("meterSafe");
                    renderer.fillRect({controlAreaBounds.right() - 5.0f, controlAreaBounds.bottom() - 4.0f - h, 3.0f, h},
                                      color);
                }
            }
        }
    }

    // What plays it → where it goes, under the name, when the row is tall enough for two lines.
    // The y comes from the header layout, not from the name's bottom + 2: the name and this line are one block,
    // centred in the row (TrackHeaderLayout.h), so hard-coding the gap here would only agree by luck.
    if (m_nameLabel && m_headerLayout.sourceLineDrawn) {
        const std::string& line = headerSourceLine();
        if (!line.empty()) {
            const auto name = m_nameLabel->getBounds();
            const float fontSize = theme.getFontSize("xs");
            const float maxWidth = std::max(0.0f, name.width - 2.0f * AestraUI::NUILabel::kTextInset);
            std::string shown = line;
            if (renderer.measureText(shown, fontSize).width > maxWidth) {
                // Trim whole UTF-8 characters until the text and an ellipsis fit.
                const std::string ellipsis = "\u2026";
                while (!shown.empty() && renderer.measureText(shown + ellipsis, fontSize).width > maxWidth) {
                    unsigned char removed = 0;
                    do { // one whole character: continuation bytes, then its lead byte
                        removed = static_cast<unsigned char>(shown.back());
                        shown.pop_back();
                    } while (!shown.empty() && (removed & 0xC0) == 0x80);
                }
                shown = shown.empty() ? std::string{} : shown + ellipsis;
            }
            renderer.drawText(shown,
                              AestraUI::NUIPoint(name.x + AestraUI::NUILabel::kTextInset, controlAreaBounds.y + m_headerLayout.sourceLineY), fontSize,
                              m_headerLayout.console ? theme.getColor("controlGuide")
                              : AestraUI::Skin::on() ? theme.getColor("textMuted")
                              : m_selected         ? headerInk(0.85f) : theme.getColor("textSecondary").withAlpha(0.52f));
        }
    }

    // V82-T1: a small curve after the name when this track's automation lane is hidden but holds points; a click
    // on it shows the lane again (TrackUIComponentAutomationRow.cpp).
    m_hiddenAutomationMarkRect = {};
    if (m_hasHiddenAutomation && m_nameLabel && lane) {
        const auto name = m_nameLabel->getBounds();
        const float textWidth = renderer.measureText(m_nameLabel->getText(), m_nameLabel->getFontSize()).width;
        const float x = std::min(name.x + textWidth + 9.0f, name.right() - 12.0f);
        const float cy = std::round(name.y + name.height * 0.5f);
        const AestraUI::NUIPoint wave[] = {{x, cy + 3.0f}, {x + 3.0f, cy + 3.0f}, {x + 6.0f, cy - 3.0f}, {x + 9.0f, cy - 3.0f}};
        renderer.drawPolyline(wave, 4, 1.2f, ClipPaint::laneIdentity(m_trackManager, *lane).withAlpha(0.9f));
        m_hiddenAutomationMarkRect = {x - 3.0f, cy - 8.0f, 15.0f, 16.0f};
    }
}

void TrackUIComponent::layoutHeaderControls() {
    AestraUI::NUIRect bounds = getBounds();

    auto& themeManager = AestraUI::NUIThemeManager::getInstance();
    const auto& layout = themeManager.getLayoutDimensions();
    const float controlAreaWidth = std::min(layout.trackControlsWidth, bounds.width);

    Aestra::Audio::TrackHeader::HeaderRowInput input;
    input.rowHeight = bounds.height;
    input.controlsWidth = controlAreaWidth;
    input.nested = m_isNestedLane; input.hasSourceText = !m_headerSourceLine.empty();
    input.showChevron = m_expandButton && m_expandButton->isVisible();
    input.showLaneCount = m_laneCountLabel && m_laneCountLabel->isVisible();
    input.nameLineHeight = std::max(14.0f, layout.trackLabelHeight - 2.0f);
    input.console = AestraUI::Skin::dark();
    const Aestra::Audio::TrackHeader::HeaderRowLayout placed = Aestra::Audio::TrackHeader::computeRow(input);
    m_headerLayout = placed;

    if (m_expandButton) {
        // A slot that the name could not spare is not a control: keep the hit box at zero size rather than let
        // an invisible target sit over the label.
        m_expandButton->setBounds(placed.chevronDrawn
                                      ? AestraUI::NUIRect(bounds.x + placed.chevronX, bounds.y + placed.chevronY,
                                                          placed.chevronW, placed.chevronH)
                                      : AestraUI::NUIRect());
    }

    // Name label: our bounds are window-absolute, so offset by bounds.x/y
    if (m_nameLabel) {
        m_nameLabel->setBounds(AestraUI::NUIRect(bounds.x + placed.labelX, bounds.y + placed.labelY, placed.labelW,
                                                 placed.labelH));
    }
    if (m_laneCountLabel && m_laneCountIcon) {
        const float laneIconY = placed.buttonsY + std::max(0.0f, (24.0f - 13.0f) * 0.5f);
        m_laneCountIcon->setBounds(
            AestraUI::NUIRect(bounds.x + placed.laneCountX, bounds.y + laneIconY, 13.0f, 13.0f));
        m_laneCountLabel->setBounds(AestraUI::NUIRect(bounds.x + placed.laneCountX, bounds.y + placed.laneCountY,
                                                      placed.laneCountW, placed.laneCountH));
    }

    const float buttonW = placed.button;
    const float spacing = Aestra::Audio::TrackHeader::HeaderMetrics::kButtonGap;
    float xCursor = placed.buttonsX;
    if (m_muteButton) {
        m_muteButton->setBounds(AestraUI::NUIRect(bounds.x + xCursor, bounds.y + placed.buttonsY, buttonW, buttonW));
        xCursor += buttonW + spacing;
    }
    if (m_soloButton) {
        m_soloButton->setBounds(AestraUI::NUIRect(bounds.x + xCursor, bounds.y + placed.buttonsY, buttonW, buttonW));
        xCursor += buttonW + spacing;
    }
    if (placed.console) xCursor = placed.recordX; // the light in front of the name
    if (m_recordButton) {
        m_recordButton->setBounds(AestraUI::NUIRect(bounds.x + xCursor, bounds.y + placed.buttonsY, buttonW, buttonW));
    }
}

// =============================================================================
// SECTION: The new look's header
// =============================================================================

namespace {
namespace HM = TrackHeader::HeaderMetrics;
constexpr float kPi = 3.14159265f;
constexpr float kTurnStart = 0.75f * kPi, kTurnSweep = 1.5f * kPi; // 7 o'clock to 5 o'clock
constexpr float kFloorDb = -60.0f, kTopDb = 6.0f;
constexpr float kPixelsPerTurn = 180.0f;

// Volume by ear, like a fader: 0 dB at three quarters, silence at the stop.
float turnOfVolume(float volume) {
    if (volume <= 0.0f) return 0.0f;
    const float x = std::clamp((20.0f * std::log10(volume) - kFloorDb) / (kTopDb - kFloorDb), 0.0f, 1.0f);
    return x * x * x;
}
float volumeOfTurn(float turn) {
    if (turn <= 0.001f) return 0.0f;
    return std::pow(10.0f, (kFloorDb + (kTopDb - kFloorDb) * std::cbrt(std::min(turn, 1.0f))) / 20.0f);
}

/// A dished cap in a dark ring with the travel lit around it. Turn 0..1; a centred knob lights from the top.
void paintKnob(AestraUI::NUIRenderer& r, const AestraUI::NUIPoint& c, float radius, float turn, bool centred,
               const AestraUI::NUIColor& colour, bool enabled, bool hot) {
    using AestraUI::NUIColor;
    const bool deep = AestraUI::Skin::tactile();
    const float at = kTurnStart + std::clamp(turn, 0.0f, 1.0f) * kTurnSweep, ring = radius * 0.82f;
    r.fillCircle(c, radius, NUIColor::fromHex(0x100f0e));
    r.strokeCircle(c, radius - 0.5f, 1.0f, NUIColor::white().withAlpha(deep ? 0.09f : 0.06f));
    AestraUI::EditorKit::drawArc(r, c, ring, kTurnStart, kTurnStart + kTurnSweep, 2.6f, NUIColor::fromHex(0x333231));
    const float from = centred ? kTurnStart + kTurnSweep * 0.5f : kTurnStart;
    if (enabled && std::fabs(at - from) > 0.02f) AestraUI::EditorKit::drawArc(r, c, ring, std::min(from, at), std::max(from, at), 2.6f, colour);
    const float cap = radius * 0.66f;
    const auto disc = [&](float size, NUIColor top, NUIColor bottom) {
        r.fillRoundedRectVertical({c.x - size, c.y - size, size * 2.0f, size * 2.0f}, size, top, bottom);
    };
    if (deep) {
        r.fillCircle({c.x, c.y + 1.5f}, cap + 1.5f, NUIColor::black().withAlpha(0.45f));
        disc(cap, NUIColor::fromHex(hot ? 0x6a6968 : 0x595857), NUIColor::fromHex(hot ? 0x3b3a39 : 0x302f2e));
        disc(cap * 0.8f, NUIColor::fromHex(0x3e3d3c), NUIColor::fromHex(hot ? 0x52514f : 0x484746));
    } else {
        r.fillCircle(c, cap, NUIColor::fromHex(hot ? 0x4a4948 : 0x3b3a39));
    }
    const auto& t = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    r.drawLine({c.x + std::cos(at) * radius * 0.2f, c.y + std::sin(at) * radius * 0.2f},
               {c.x + std::cos(at) * radius * 0.62f, c.y + std::sin(at) * radius * 0.62f}, 2.2f, enabled ? t.textPrimary : t.textDisabled);
}
} // namespace

AestraUI::NUIRect TrackUIComponent::headerKnobRect(HeaderKnob knob) const {
    if (!m_headerLayout.console || m_isNestedLane || knob == HeaderKnob::None) return {};
    const auto b = getBounds();
    const float most = std::max(6.0f, (b.height - 11.0f) * 0.5f); // a short row gets smaller knobs, never clipped ones
    const bool volume = knob == HeaderKnob::Volume;
    if (!volume && m_headerLayout.panX <= 0.0f) return {};
    const float r = std::min(volume ? HM::kConsoleVolumeR : HM::kConsolePanR, most);
    const float x = volume ? m_headerLayout.volumeX : m_headerLayout.panX, y = volume ? m_headerLayout.centreY : m_headerLayout.panY;
    return {b.x + x - r, b.y + y + 0.5f - r, r * 2.0f, r * 2.0f};
}

AestraUI::NUIRect TrackUIComponent::headerInsertRect() const {
    if (!m_headerLayout.console || m_isNestedLane || m_headerLayout.insertW <= 0.0f) return {};
    const auto b = getBounds();
    const float h = std::min(23.0f, std::max(12.0f, b.height - 10.0f));
    return {b.x + m_headerLayout.insertX, std::round(b.y + m_headerLayout.insertY + 0.5f - h * 0.5f), m_headerLayout.insertW, h};
}

std::vector<MixerChannel*> TrackUIComponent::headerChannels() const {
    std::vector<MixerChannel*> out;
    if (m_trackManager)
        for (const uint32_t id : m_headerChannelIds)
            if (auto* channel = m_trackManager->getChannelById(id)) out.push_back(channel);
    return out;
}

void TrackUIComponent::paintHeaderConsole(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& controls,
                                          const AestraUI::NUIColor& colour) {
    using AestraUI::NUIColor;
    namespace Depth = AestraUI::Depth;
    const auto& t = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    const float cy = controls.y + m_headerLayout.centreY;
    const auto channels = headerChannels();

    // The name's well, with the record light in front.
    const float wellH = std::min(39.0f, std::max(14.0f, controls.height - 7.0f));
    Depth::bed(renderer, {controls.x + HM::kConsoleWellX, std::round(cy - wellH * 0.5f + 0.5f), m_headerLayout.wellW, wellH}, wellH * 0.5f, Depth::Cut::Deep);
    const Track* track = m_trackManager ? m_trackManager->getTrackForLane(m_laneId) : nullptr;
    const AestraUI::NUIPoint lamp(controls.x + 44.0f, cy + 0.5f);
    if (track && track->armed) {
        renderer.fillCircle(lamp, 8.5f, t.recording.withAlpha(0.27f));
        renderer.fillCircle(lamp, 6.0f, t.recording);
    } else {
        renderer.strokeCircle(lamp, 5.0f, 1.8f, m_recordButton && m_recordButton->isHovered() ? t.recording : t.controlGuide);
    }

    // Volume and pan. Several channels turn together: the loudest is the one shown.
    float volume = channels.empty() ? 1.0f : 0.0f, pan = 0.0f;
    for (const auto& c : channels) {
        volume = std::max(volume, c->getVolume());
        pan += c->getPan() / static_cast<float>(channels.size());
    }
    const auto knob = [&](HeaderKnob which, float turn, const NUIColor& lit) {
        const auto r = headerKnobRect(which);
        if (r.isEmpty()) return;
        paintKnob(renderer, r.center(), r.width * 0.5f, turn, which == HeaderKnob::Pan, lit, !channels.empty(),
                  m_headerKnob == which || (m_headerKnob == HeaderKnob::None && m_headerKnobHover == which));
    };
    knob(HeaderKnob::Volume, turnOfVolume(volume), colour);
    knob(HeaderKnob::Pan, (pan + 1.0f) * 0.5f, t.primary);

    if (m_headerLayout.valuesY > 0.0f && !channels.empty()) {
        std::string values = headerValueText(HeaderKnob::Volume) + "  \xC2\xB7  " + headerValueText(HeaderKnob::Pan);
        renderer.drawText(values, {controls.x + HM::kConsoleWellX + 4.0f, renderer.labelTop(controls.y + m_headerLayout.valuesY, 11.0f, controls.y + m_headerLayout.valuesY - 6.0f)},
                          11.0f, t.textMuted);
    }
    paintHeaderMeter(renderer, controls, colour, channels);

    // The inserts: the first one's name and how many follow, or a plus.
    const auto insert = headerInsertRect();
    if (insert.isEmpty()) return;
    Depth::bed(renderer, insert, std::min(8.0f, insert.height * 0.4f), Depth::Cut::Shallow);
    std::string name, more;
    if (channels.size() > 1) {
        name = std::to_string(channels.size()) + " ch";
    } else if (!channels.empty()) {
        const auto& chain = channels.front()->getEffectChain();
        int count = 0;
        for (size_t i = 0; i < chain.slotCount(); ++i) {
            const auto* slot = chain.getSlot(i);
            if (!slot || (!slot->plugin && slot->missingPluginId.empty())) continue;
            if (count++ == 0) name = slot->plugin ? slot->plugin->getInfo().name : "Missing";
        }
        if (name.rfind("Aestra ", 0) == 0) name.erase(0, 7);
        if (count > 1) more = "+" + std::to_string(count - 1);
    }
    const NUIColor quiet = m_headerInsertHover && !channels.empty() ? t.textPrimary : t.controlGuide;
    if (name.empty()) {
        AestraUI::Marks::centredLabel(renderer, "+", insert, 13.0f, channels.empty() ? t.textDisabled : quiet);
    } else {
        constexpr float kSize = 11.5f;
        const float y = std::round(renderer.calculateTextY(insert, kSize));
        float right = insert.right() - 7.0f;
        if (!more.empty()) {
            const float w = renderer.measureText(more, 11.0f).width;
            renderer.drawText(more, {right - w, std::round(renderer.calculateTextY(insert, 11.0f))}, 11.0f, quiet);
            right -= w + 4.0f;
        }
        const float left = insert.x + 7.0f;
        while (name.size() > 1 && renderer.measureText(name, kSize).width > right - left) {
            while (name.size() > 1 && (static_cast<unsigned char>(name.back()) & 0xC0) == 0x80) name.pop_back();
            name.pop_back();
        }
        renderer.drawText(name, {left, y}, kSize, t.textPrimary);
    }
}

// Small blocks in the track's colour, lit from the bottom: left and right, or the louder of the two in a narrow header.
void TrackUIComponent::paintHeaderMeter(AestraUI::NUIRenderer& renderer, const AestraUI::NUIRect& controls,
                                        const AestraUI::NUIColor& colour, const std::vector<MixerChannel*>& channels) {
    namespace Depth = AestraUI::Depth;
    const auto& t = AestraUI::NUIThemeManager::getInstance().getCurrentTheme();
    const auto& at = m_headerLayout;
    const auto* lane = m_trackManager ? m_trackManager->getPlaylistModel().getLane(m_laneId) : nullptr;
    const float meterH = at.meterH;
    const AestraUI::NUIRect meter(controls.x + at.meterX, std::round(controls.y + at.meterY - meterH * 0.5f + 0.5f), at.meterW, meterH);
    Depth::bed(renderer, meter, 3.0f, Depth::Cut::Slot);
    const auto snapshots = m_trackManager ? m_trackManager->getMeterSnapshots() : nullptr;
    const auto slots = m_trackManager ? m_trackManager->getChannelSlotMapShared() : nullptr;
    float level[2] = {0.0f, 0.0f};
    if (snapshots && slots && !(lane && lane->muted))
        for (const auto& c : channels) {
            const uint32_t slot = c->isMuted() ? ChannelSlotMap::INVALID_SLOT : slots->getSlotIndex(c->getChannelId());
            if (slot == ChannelSlotMap::INVALID_SLOT) continue;
            const auto readout = snapshots->readSnapshot(slot);
            level[0] = std::max(level[0], readout.peakL);
            level[1] = std::max(level[1], readout.peakR);
        }
    const int blocks = std::max(1, static_cast<int>((meterH - 3.0f) / 5.0f));
    const int sides = at.meterW >= 11.0f ? 2 : 1;
    if (sides == 1) level[0] = std::max(level[0], level[1]);
    for (int side = 0; side < sides; ++side) {
        if (level[side] <= 0.001f) continue;
        const int lit = std::clamp(static_cast<int>(std::ceil(std::sqrt(std::min(level[side], 1.0f)) * static_cast<float>(blocks))), 1, blocks);
        for (int i = 0; i < lit; ++i)
            renderer.fillRect({meter.x + 2.0f + static_cast<float>(side) * 4.0f, meter.bottom() - 6.0f - static_cast<float>(i) * 5.0f, 3.0f, 4.0f},
                              level[side] > 1.0f && i == blocks - 1 ? t.recording : colour);
    }
}

std::string TrackUIComponent::headerValueText(HeaderKnob knob) const {
    const auto channels = headerChannels();
    char value[32] = "";
    if (knob == HeaderKnob::Volume) {
        float volume = 0.0f;
        for (const auto& c : channels) volume = std::max(volume, c->getVolume());
        const float db = volume > 0.0f ? std::round(200.0f * std::log10(volume)) / 10.0f + 0.0f : 0.0f; // + 0: never "-0.0"
        if (volume <= 0.0f) std::snprintf(value, sizeof(value), "-inf dB");
        else std::snprintf(value, sizeof(value), db == 0.0f ? "%.1f dB" : "%+.1f dB", db);
    } else {
        float pan = 0.0f;
        for (const auto& c : channels) pan += c->getPan() / static_cast<float>(channels.size());
        const int percent = static_cast<int>(std::lround(pan * 100.0f));
        if (percent == 0) std::snprintf(value, sizeof(value), "Pan C");
        else std::snprintf(value, sizeof(value), "Pan %c%d", percent < 0 ? 'L' : 'R', std::abs(percent));
    }
    return value;
}

std::string TrackUIComponent::headerKnobText(HeaderKnob knob) const {
    const auto channels = headerChannels();
    if (channels.empty()) return "This track plays into the master: set its level in the mixer";
    std::string text = (knob == HeaderKnob::Volume ? "Volume " : "") + headerValueText(knob);
    if (channels.size() > 1) text += "\n" + std::to_string(channels.size()) + " channels together";
    return text;
}

void TrackUIComponent::turnHeaderKnob(float travel) {
    if (!m_trackManager || m_headerKnobStart.empty()) return;
    const auto live = m_trackManager->getContinuousParams();
    const auto slots = m_trackManager->getChannelSlotMapShared();
    float loudest = 0.0f, middle = 0.0f;
    for (const auto& s : m_headerKnobStart) {
        loudest = std::max(loudest, s.volume);
        middle += s.pan / static_cast<float>(m_headerKnobStart.size());
    }
    const float volume = volumeOfTurn(std::clamp(turnOfVolume(loudest) + travel, 0.0f, 1.0f));
    const float pan = std::clamp(middle + travel * 2.0f, -1.0f, 1.0f);
    for (const auto& s : m_headerKnobStart) {
        auto* channel = m_trackManager->getChannelById(s.channelId);
        if (!channel) continue;
        const uint32_t slot = slots ? slots->getSlotIndex(s.channelId) : ChannelSlotMap::INVALID_SLOT;
        if (m_headerKnob == HeaderKnob::Volume) {
            const float v = loudest > 0.0f ? s.volume * (volume / loudest) : volume; // the balance between them stays
            channel->setVolume(v);
            if (live && slot != ChannelSlotMap::INVALID_SLOT) live->setFaderDb(slot, v > 0.0f ? std::max(-90.0f, 20.0f * std::log10(v)) : -90.0f);
        } else {
            const float p = std::clamp(s.pan + pan - middle, -1.0f, 1.0f);
            channel->setPan(p);
            if (live && slot != ChannelSlotMap::INVALID_SLOT) live->setPan(slot, p);
        }
    }
    m_trackManager->requestAudioGraphRebuild(GraphDirtyReason::MixerStateChanged);
}

void TrackUIComponent::commitHeaderKnob() {
    const auto start = std::exchange(m_headerKnobStart, {});
    const auto knob = std::exchange(m_headerKnob, HeaderKnob::None);
    if (!m_trackManager || knob == HeaderKnob::None) return;
    auto macro = std::make_shared<MacroCommand>(knob == HeaderKnob::Volume ? "Set Volume" : "Set Pan");
    for (const auto& s : start) {
        auto* channel = m_trackManager->getChannelById(s.channelId);
        if (!channel) continue;
        const float volume = channel->getVolume(), pan = channel->getPan();
        if (knob == HeaderKnob::Volume && std::fabs(volume - s.volume) > 1e-5f) {
            channel->setVolume(s.volume); // the command remembers what it replaces
            macro->addCommand(std::make_shared<SetVolumeCommand>(*m_trackManager, *channel, volume));
        } else if (knob == HeaderKnob::Pan && std::fabs(pan - s.pan) > 1e-5f) {
            channel->setPan(s.pan);
            macro->addCommand(std::make_shared<SetPanCommand>(*m_trackManager, *channel, pan));
        }
    }
    if (!macro->empty()) m_trackManager->getCommandHistory().pushAndExecute(macro);
}

bool TrackUIComponent::handleHeaderConsole(const AestraUI::NUIMouseEvent& event) {
    if (!m_headerLayout.console || m_isNestedLane || m_isAutomationRow) return false;
    const auto redraw = [this]() {
        repaint();
        if (m_onCacheInvalidationCallback) m_onCacheInvalidationCallback();
    };
    if (m_headerKnob != HeaderKnob::None) { // held: every event is its own until the button comes up
        const auto rect = headerKnobRect(m_headerKnob);
        if (event.released && event.button == AestraUI::NUIMouseButton::Left) {
            commitHeaderKnob();
            if (m_platformBridge && m_platformBridge->isCursorCaptureOwner(this))
                m_platformBridge->endCursorCapture(static_cast<int>(rect.center().x), static_cast<int>(rect.center().y));
            AestraUI::NUIComponent::hideRemoteTooltip(this);
        } else if (event.button == AestraUI::NUIMouseButton::None) {
            const float fine = (event.modifiers & AestraUI::NUIModifiers::Shift) ? 0.2f : 1.0f;
            m_headerKnobTravel = std::clamp(m_headerKnobTravel - event.delta.y * fine / kPixelsPerTurn, -1.0f, 1.0f);
            turnHeaderKnob(m_headerKnobTravel);
            AestraUI::NUIComponent::showRemoteTooltip(headerKnobText(m_headerKnob), {rect.x, rect.bottom() + 8.0f}, this, true);
        }
        redraw();
        return true;
    }
    if (event.cursorCaptured) return false;

    const auto over = [&](HeaderKnob knob) { return headerKnobRect(knob).contains(event.position); };
    const HeaderKnob hover = over(HeaderKnob::Volume) ? HeaderKnob::Volume : over(HeaderKnob::Pan) ? HeaderKnob::Pan : HeaderKnob::None;
    const bool insertHover = headerInsertRect().contains(event.position);
    const bool left = (m_headerKnobHover != HeaderKnob::None || m_headerInsertHover) && hover == HeaderKnob::None && !insertHover;
    if (hover != m_headerKnobHover || insertHover != m_headerInsertHover) {
        m_headerKnobHover = hover;
        m_headerInsertHover = insertHover;
        redraw();
    }
    if (left) AestraUI::NUIComponent::hideRemoteTooltip(this);
    if (hover == HeaderKnob::None && !insertHover) return false;

    const auto channels = headerChannels();
    if (event.button == AestraUI::NUIMouseButton::None && !event.pressed && !event.released) {
        const std::string text = hover != HeaderKnob::None ? headerKnobText(hover) + (channels.empty() ? "" : "\nDrag up or down, double-click to reset. Shift is fine")
                                 : channels.empty()        ? "This track plays into the master: its inserts are in the mixer"
                                 : channels.size() > 1     ? "Inserts\nThis track plays into several channels: click to see them in the mixer"
                                                           : "Inserts\nClick to open the first, or to add one";
        AestraUI::NUIComponent::showRemoteTooltip(text, event.position, this);
        return false; // the row still sees the move
    }
    if (!event.pressed || event.button != AestraUI::NUIMouseButton::Left) return false; // right click: the track's menu
    if (m_onTrackSelectedCallback) m_onTrackSelectedCallback(this, TrackSelectionIntent::Replace);
    if (channels.empty()) return true;
    AestraUI::NUIComponent::hideRemoteTooltip(this);
    if (insertHover) {
        int slot = -1;
        const auto& chain = channels.front()->getEffectChain();
        for (size_t i = 0; slot < 0 && channels.size() == 1 && i < chain.slotCount(); ++i)
            if (const auto* s = chain.getSlot(i); s && s->plugin) slot = static_cast<int>(i);
        if (m_onInsertPressed) m_onInsertPressed(channels.front()->getChannelId(), channels.size() > 1 ? -2 : slot);
        return true;
    }
    m_headerKnob = hover;
    m_headerKnobTravel = 0.0f;
    m_headerKnobStart.clear();
    for (const auto& c : channels) m_headerKnobStart.push_back({c->getChannelId(), c->getVolume(), c->getPan()});
    if (m_headerKnobClicks.registerPress() || event.doubleClick) { // back to 0 dB, or to the middle
        float loudest = 0.0f, middle = 0.0f;
        for (const auto& s : m_headerKnobStart) {
            loudest = std::max(loudest, s.volume);
            middle += s.pan / static_cast<float>(m_headerKnobStart.size());
        }
        turnHeaderKnob(hover == HeaderKnob::Volume ? turnOfVolume(1.0f) - turnOfVolume(loudest) : -middle * 0.5f);
        commitHeaderKnob();
        redraw();
        return true;
    }
    if (m_platformBridge)
        m_platformBridge->beginCursorCapture(this, AestraUI::NUICursorRestorePolicy::GrabOrigin, static_cast<int>(event.position.x), static_cast<int>(event.position.y));
    redraw();
    return true;
}

} // namespace Audio
} // namespace Aestra
