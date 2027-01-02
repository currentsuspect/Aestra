// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UIMixerStrip.h"
#include "RoutingDestinationMenu.h"
#include "../Base/NUIContextMenu.h"
#include "CapLook.h"
#include "MixerLane.h"
#include "CorrelationLeds.h"
#include "StripWash.h"
#include "MixerMinimal.h"
#include "../Graphics/NUIDepth.h"

#include "NUIThemeSystem.h"
#include "NUIRenderer.h"
#include "MixerViewModel.h"
#include "TrackColorPalette.h"
#include "ContinuousParamBuffer.h"
#include "ChannelSlotMap.h"
#include "MeterSnapshot.h"
#include "Plugin/AestraComp.h"
#include "../../AestraCore/include/AestraLog.h"
#include "../Platform/NUIPlatformBridge.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <sstream>

namespace AestraUI {

namespace {
constexpr const char* kChannelHint = "Channel\nDouble-click to rename, right-click for colours";
    constexpr float HEADER_H = 30.0f;
    constexpr float PAN_H = 14.0f;       // the pan row (board p-mixer2): a 4px sunk track and a 10px thumb in 14px
    constexpr float MIN_METER_H = 120.0f;
    constexpr float OUTPUT_CHIP_H = 14.0f; // "to Master": one line of 10px muted text
    constexpr int INSERT_ROWS = 3;
    constexpr float BUTTONS_H = 26.0f;
    constexpr float FOOTER_H = 23.0f;    // the dB pill (board p-mixer2): 23 tall
    constexpr float PAD = 8.0f;
    constexpr float GAP = 8.0f;
    constexpr float SIDE_INSET = 4.0f;
    constexpr float SECTION_GAP = 8.0f;
    constexpr float NARROW_METER_W = 18.0f; // Narrow strips: the meter pair with the compact overlay fader beside it
    constexpr float NARROW_FADER_COL_W = 16.0f;
    // Technical master readouts (held peak dBFS, integrated LUFS, gain) are a
    // permanent fixture under the master's meter/fader columns — the master
    // strip has no footer, so this is the strip's live level dashboard.
    constexpr float MASTER_LABEL_H = 12.0f;
    constexpr float MASTER_VALUE_H = 14.0f;
    constexpr float MASTER_BLOCK_H = MASTER_LABEL_H + MASTER_VALUE_H;  // 26
    // The master reserves a labelled Peak/LUFS/Gain block at the foot of the
    // strip (its footer is hidden, so the space is otherwise dead). Two stacked
    // blocks plus bottom slack: with only 4px of slack the second value landed
    // on the strip's bottom edge and was not drawn at all.
    constexpr float MASTER_ROW_H = 15.0f;
    // Integrated, short-term, true peak, correlation (with its bar), gain: one line each.
    constexpr int MASTER_ROWS = 6;
    constexpr float masterReadoutHeight(int rows) { return rows > 0 ? MASTER_ROW_H * static_cast<float>(rows) + 8.0f : 0.0f; }
    // A short mixer gives up readings before the master's fader: all six rows, then the two loudnesses and the true
    // peak, then none (the gain is above the fader too).
    constexpr float MIN_MASTER_LANE_H = 96.0f;

    constexpr float MASTER_LR_LABEL_H = 11.0f; // the master meter's L / R labels (UIMixerMeter LR_LABEL_HEIGHT)

    constexpr float MIXER_MIN_CHANNEL_HEIGHT = 220.0f;

    // Resolve a palette index to a renderer colour (matches UIMixerHeader::colorFromARGB).
    NUIColor trackColorFromIndex(int index)
    {
        const uint32_t argb = trackPaintARGB(paletteIndexToARGB(index));
        return NUIColor(((argb >> 16) & 0xFF) / 255.0f,
                        ((argb >> 8) & 0xFF) / 255.0f,
                        (argb & 0xFF) / 255.0f,
                        ((argb >> 24) & 0xFF) / 255.0f);
    }

    std::string buildFxStatus(const Aestra::ChannelViewModel& channel)
    {
        if (!channel.channel) {
            return {};
        }

        bool hasSidechainSend = false;
        for (const auto& send : channel.sends) {
            if (!send.muted && send.sidechainOnly) {
                hasSidechainSend = true;
                break;
            }
        }

        auto& chain = channel.channel->getEffectChain();
        for (size_t i = 0, slotTotal = chain.slotCount(); i < slotTotal; ++i) {
            auto plugin = chain.getPlugin(i);
            auto comp = std::dynamic_pointer_cast<Aestra::Audio::Plugins::AestraComp>(plugin);
            if (!comp) {
                continue;
            }

            const float grDb = comp->getCurrentGainReductionDb();
            if (grDb >= 0.1f) {
                std::ostringstream out;
                out.setf(std::ios::fixed);
                out.precision(grDb >= 10.0f ? 0 : 1);
                out << "GR " << grDb;
                return out.str();
            }

            if (hasSidechainSend && channel.sidechainPeak > 0.001f) {
                return "SC live";
            }

            return {};
        }

        return {};
    }

    std::string formatDuckGain(float gain, const std::string& sourceLabel)
    {
        const std::string prefix = sourceLabel.empty() ? "DUCK" : sourceLabel;
        if (!std::isfinite(gain) || gain <= 0.0f) {
            return prefix;
        }
        const float db = 20.0f * std::log10(std::clamp(gain, 1.0e-6f, 1.0f));
        std::ostringstream out;
        out.setf(std::ios::fixed);
        out.precision(std::abs(db) >= 9.5f ? 0 : 1);
        out << prefix << " " << db << "dB";
        return out.str();
    }
}

void UIMixerStrip::showWhereSoundsAre(const Aestra::ChannelViewModel& channel) {
    m_soundsChannelId = channel.soundsChannelId;
    if (channel.soundsElsewhere == m_soundsElsewhere) return;
    m_soundsElsewhere = channel.soundsElsewhere;
    if (m_soundsElsewhere.empty()) {
        m_header->setTooltip(kChannelHint);
        m_header->onTagClicked = nullptr;
        return;
    }
    std::string names;
    const size_t shown = m_soundsElsewhere.size() > 3 ? 2 : m_soundsElsewhere.size(); // "and 1 more" says less than a name
    for (size_t i = 0; i < shown; ++i)
        names += (i == 0 ? "" : i + 1 == m_soundsElsewhere.size() ? " and " : ", ") + m_soundsElsewhere[i];
    if (shown < m_soundsElsewhere.size()) names += " and " + std::to_string(m_soundsElsewhere.size() - shown) + " more";
    m_header->setTooltip("No sound here\n" + names + (m_soundsElsewhere.size() == 1 ? " has its own channel. Click to go there" : " have their own channels. Click to go there"));
    m_header->onTagClicked = [this]() { if (onGoToSounds) onGoToSounds(m_soundsChannelId); };
}

UIMixerStrip::UIMixerStrip(uint32_t channelId,
                           int trackNumber,
                           Aestra::MixerViewModel* viewModel,
                           std::shared_ptr<Aestra::Audio::MeterSnapshotBuffer> meterSnapshots,
                           std::shared_ptr<Aestra::Audio::ContinuousParamBuffer> continuousParams)
    : m_channelId(channelId)
    , m_trackNumber(trackNumber)
    , m_viewModel(viewModel)
    , m_meterSnapshots(std::move(meterSnapshots))
    , m_continuousParams(std::move(continuousParams))
{
    m_staticCacheId = reinterpret_cast<uint64_t>(this);
    cacheThemeColors();

    m_header = std::make_shared<UIMixerHeader>();
    if (m_channelId != 0) m_header->setTooltip(kChannelHint);
    m_header->setIsMaster(m_channelId == 0);
    m_header->onRenameRequested = [this]() {
        if (onRenameRequested && m_header) onRenameRequested(m_channelId, m_header->getBounds());
    };
    m_header->onDeleteRequested = [this]() {
        if (onDeleteRequested) onDeleteRequested(m_channelId);
    };
    m_header->onColorChanged = [this](int index) {
        if (!m_viewModel) return;
        auto* channel = m_viewModel->getChannelById(m_channelId);
        if (!channel) return;
        channel->trackColorIndex = index;
        if (onColorPicked && m_channelId != 0) onColorPicked(m_channelId, index);
        else if (channel->channel) channel->channel->setTrackColorIndex(index);
        invalidateStaticCache();
    };
    addChild(m_header);

    // Input Selector REMOVED (Moved to Inspector)

    m_insertList = std::make_shared<UIMixerInsertList>();
    m_insertList->onInvalidateRequested = [this]() { invalidateStaticCache(); };
    m_insertList->onClicked = [this]() {
        if (onFXClicked) onFXClicked(m_channelId);
    };
    m_insertList->onRowClicked = [this](int slot) {
        if (onInsertOpened) onInsertOpened(m_channelId, slot);
    };
    addChild(m_insertList);

    // Where this channel goes, by name and colour (FD-28). The master has no output to name.
    m_outputChip = std::make_shared<UIOutputChip>();
    m_outputChip->setVisible(m_channelId != 0);
    m_outputChip->setTooltip("Output\nClick to choose where this channel goes");
    m_outputChip->onClicked = [this]() { openOutputMenu(); };
    addChild(m_outputChip);

    // Pan as a bar with its value under it (the strip's pan, V81-M1): drag along it, double-click to centre.
    m_panBar = std::make_shared<UIParamBar>(UIParamBar::Look::Bar);
    m_panBar->setRange(-1.0f, 1.0f, 0.0f);
    m_panBar->setBipolar(true);
    m_panBar->setTooltip("Pan\nDrag left or right, double-click for the centre");
    m_panBar->onValueChanged = [this](float pan) {
        if (!m_viewModel || !m_continuousParams) return;
        auto* channel = m_viewModel->getChannelById(m_channelId);
        if (!channel) return;

        channel->pan = pan;
        m_continuousParams->setPan(channel->slotIndex, pan);

        // Fire undo/redo callback
        if (onPanChanged) onPanChanged(pan);
    };
    addChild(m_panBar);

    // Sends by destination and level; a click opens the channel's inspector.
    m_sendList = std::make_shared<UIMixerSendList>();
    m_sendList->setTooltip("Sends\nClick to change them");
    m_sendList->onClicked = [this]() {
        if (m_viewModel) m_viewModel->setSelectedChannelId(static_cast<int32_t>(m_channelId));
    };
    addChild(m_sendList);

    m_buttons = std::make_shared<UIMixerButtonRow>();
    m_buttons->onInvalidateRequested = [this]() { invalidateStaticCache(); };
    m_buttons->onMuteToggled = [this](bool muted) {
        if (!m_viewModel) return;
        auto* channel = m_viewModel->getChannelById(m_channelId);
        if (!channel || channel->id == 0) return;

        channel->muted = muted;
        invalidateStaticCache();

        // Fire undo/redo callback
        if (onMuteChanged) onMuteChanged(muted);
    };
    m_buttons->onSoloToggled = [this](bool soloed, NUIModifiers modifiers) {
        if (!m_viewModel) return;
        auto* channel = m_viewModel->getChannelById(m_channelId);
        if (!channel || channel->id == 0) return;

        // Solo Safe Logic (Ctrl + Click)
        const bool isCtrl = (modifiers & NUIModifiers::Ctrl);
        if (isCtrl) {
            // Solo-safe is independent from solo. Restore the button's prior
            // state, then toggle only the processing-safe flag.
            m_buttons->setSoloed(!soloed);
            if (auto mc = channel->channel) {
                mc->setSoloSafe(!mc->isSoloSafe());
            }
            return;
        }

        channel->soloed = soloed;
        invalidateStaticCache();

        // Fire undo/redo callback
        if (onSoloChanged) onSoloChanged(soloed);
    };
    m_buttons->onMonitorToggled = [this](bool monitored) {
        if (!m_viewModel) return;
        auto* channel = m_viewModel->getChannelById(m_channelId);
        if (!channel || channel->id == 0) return;

        // FD-14 #6: the mixer slot is input monitoring, not record arm; the
        // engine routes a channel's input whenever its monitoring is on.
        channel->monitored = monitored;
        invalidateStaticCache();

        // Engine side goes through the command history (SetMonitoringCommand)
        // for dirty/undo parity with mute/solo/pan.
        if (onMonitorToggled) onMonitorToggled(monitored);
    };
    addChild(m_buttons);

    m_meter = std::make_shared<UIMixerMeter>();
    m_meter->setTooltip("Level\nClick to clear the clip light");
    m_meter->setShowCorrelation(true);
    m_meter->setMasterMode(m_channelId == 0);
    addChild(m_meter);

    m_fader = std::make_shared<UIMixerFader>();
    m_fader->setTooltip("Volume\nDrag, or double-click for 0 dB. Shift is fine");
    m_fader->setRangeDb(-90.0f, 6.0f);
    m_fader->setDefaultDb(0.0f);
    // The master keeps its gain readout above the travel; every fader prints its own scale (MixerLane.h). Only a
    // Narrow strip (setDensity) swaps to the compact overlay fader.
    m_fader->setShowScaleLabels(m_channelId == 0);
    m_fader->onValueChanged = [this](float db) {
        if (!m_viewModel || !m_continuousParams) return;
        auto* channel = m_viewModel->getChannelById(m_channelId);
        if (!channel) return;

        channel->faderGainDb = db;
        m_continuousParams->setFaderDb(channel->slotIndex, db);
        
        // Fire undo/redo callback
        if (onFaderChanged) onFaderChanged(db);
    };
    addChild(m_fader);

    m_footer = std::make_shared<UIMixerFooter>();
    m_footer->onInvalidateRequested = [this]() { invalidateStaticCache(); };
    m_footer->onResetPeakRequested = [this]() {
        if (!m_viewModel) return;
        auto* channel = m_viewModel->getChannelById(m_channelId);
        if (!channel) return;
        channel->peakSinceResetDb = Aestra::MixerMath::DB_MIN;
        m_viewModel->clearClipLatch(channel->id);
        if (m_meterSnapshots) m_meterSnapshots->clearClip(channel->slotIndex);
        if (m_meter) m_meter->setClipLatch(false, false);
    };
    // Double-click the gain pill to type a gain: the fader's own entry opens over the pill, so it commits through
    // setValueDb (clamped, one undo step) like a drag does. The pill steps aside while the field covers it.
    m_footer->onGainEditRequested = [this](const NUIRect& field) {
        if (!m_fader) return;
        m_fader->beginEditAt(field);
        if (m_fader->isEditing()) m_footer->setGainEditing(true);
    };
    m_fader->onEditClosed = [this]() {
        if (m_footer) m_footer->setGainEditing(false);
    };
    addChild(m_footer);

    // Clip clear callback
    m_meter->onClipCleared = [this]() {
        if (!m_viewModel) return;
        auto* channel = m_viewModel->getChannelById(m_channelId);
        if (!channel) return;

        m_viewModel->clearClipLatch(channel->id);
        if (m_meterSnapshots) {
            m_meterSnapshots->clearClip(channel->slotIndex);
        }
        m_meter->setClipLatch(false, false);
        invalidateStaticCache();
    };

    // Hide strip buttons for master (keeps it visually distinct and avoids non-sense M/S/R).
    if (m_channelId == 0 && m_buttons) {
        m_buttons->setVisible(false);
    }
    if (m_channelId == 0 && m_panBar) {
        m_panBar->setVisible(false);
    }
    if (m_channelId == 0 && m_sendList) {
        m_sendList->setVisible(false);
    }
    if (m_channelId == 0 && m_footer) {
        m_footer->setVisible(false);
    }

    layoutChildren();
}

void UIMixerStrip::setPlatformBridge(NUIPlatformBridge* bridge)
{
    if (m_fader) m_fader->setPlatformBridge(bridge);
}

void UIMixerStrip::cacheThemeColors()
{
    auto& theme = NUIThemeManager::getInstance();
    // Selection is a navigation state, not a second channel colour. The
    // inspector and a thin top marker carry it; the strip surface stays calm.
    // A quiet body in the highlight's own hue; the name plate carries the full colour.
    m_selectedTint = theme.getColor("selectionTint");
    m_selectedOutline = theme.getColor("selectionEdge");
    m_hairline = theme.getColor("borderSubtle");
    
    // A muted strip fades toward the bed: darker on dark themes, paler on light ones, never a grey slab (polish pass).
    m_mutedOverlay = theme.getColor("backgroundPrimary").withAlpha(0.55f);
    
    // Strips are layered surfaces, not individual floating cards.
    m_stripBg = theme.getColor("mixerStripBg");
    m_backgroundUnder = theme.getColor("backgroundSecondary");
    
    // Master Border
    m_masterBorder = theme.getColor("border").withAlpha(0.36f);
}

void UIMixerStrip::setDensity(MixerDensity density)
{
    if (density == m_density) return;
    m_density = density;
    const bool narrow = density == MixerDensity::Narrow;
    const bool master = m_channelId == 0;
    // Narrow keeps the name, the meters, the fader, M S and the output's colour; the rest waits for room.
    if (m_insertList) m_insertList->setVisible(master || !narrow);
    if (m_sendList) m_sendList->setVisible(!master && !narrow);
    if (m_panBar) m_panBar->setVisible(!master && !narrow);
    if (m_buttons && !master) m_buttons->setCompact(narrow);
    if (m_outputChip && !master) m_outputChip->setCompact(narrow);
    if (m_footer && !master) m_footer->setCompact(narrow);
    if (m_header && !master) m_header->setCompact(narrow);
    if (m_fader && !master) m_fader->setOverlay(narrow, NARROW_METER_W + 2.0f);
    layoutChildren();
    invalidateStaticCache();
    repaint();
}

UIMixerStrip::~UIMixerStrip() {
    if (m_outputMenu && m_outputMenu->isVisible()) m_outputMenu->hide(); // gives the keyboard back to who had it
    NUIContextMenu::detach(m_outputMenu); // the window holds the menu, and would keep it
}

void UIMixerStrip::openOutputMenu()
{
    const auto* channel = m_viewModel ? m_viewModel->getChannelById(m_channelId) : nullptr;
    if (!channel) return;
    RoutingDestinationMenu list;
    list.source = m_channelId;
    list.offerMaster = true;
    list.current = channel->mainOutputId;
    // The menu lives on the window, and the strips are rebuilt when a channel comes or goes.
    list.onPick = [this, alive = weak_from_this()](uint32_t target) {
        const auto self = alive.lock();
        if (!self || !m_viewModel) return;
        m_viewModel->setMainOutputDestination(m_channelId, target);
        invalidateStaticCache();
    };
    NUIContextMenu::detach(m_outputMenu);
    m_outputMenu = list.build(*m_viewModel);
    const auto at = m_outputChip->getBounds();
    NUIContextMenu::attachAndShow(this, m_outputMenu, {at.x, at.bottom() + 2.0f}, at);
}

void UIMixerStrip::layoutChildren()
{
    auto bounds = getBounds();

    const float contentX = bounds.x + SIDE_INSET;
    const float contentW = std::max(1.0f, bounds.width - SIDE_INSET * 2.0f);
    const bool isMaster = (m_channelId == 0);
    const bool narrow = !isMaster && (m_density == MixerDensity::Narrow);
    float y = bounds.y + PAD * 0.75f;

    if (m_header) {
        m_header->setBounds(contentX, y, contentW, HEADER_H);
        y += HEADER_H + 2.0f;
    }

    // The output, as a named coloured chip right under the name.
    if (m_outputChip && m_outputChip->isVisible()) {
        const float chipH = (m_density == MixerDensity::Narrow) ? 5.0f : OUTPUT_CHIP_H;
        m_outputChip->setBounds(contentX, y, contentW, chipH);
        y += chipH + 4.0f;
    }

    const bool hasFooter = (m_footer && m_footer->isVisible());
    const float footerH = hasFooter ? FOOTER_H : 0.0f;
    const float footerY = bounds.y + bounds.height - PAD - footerH;
    if (hasFooter) {
        m_footer->setBounds(contentX, footerY, contentW, FOOTER_H);
    }

    // Room is spent in priority order: the meter first, then the keys and the pan, then the insert names,
    // and the sends last. A short strip drops rows before it squeezes the meter.
    const bool hasButtons = (m_buttons && m_buttons->isVisible());
    const bool hasPan = (m_panBar && m_panBar->isVisible());
    const float keysH = hasButtons ? BUTTONS_H + 6.0f : 0.0f;
    const float panH = hasPan ? PAN_H + 6.0f : 0.0f;
    // Every strip keeps the same send rows, used or not, so its keys and fader sit level with its neighbours'
    // (owner, 13 Dec 2026: a strip with a send used to push everything under it ~30 px lower).
    const int wantedSends = (m_sendList && m_sendList->isVisible()) ? UIMixerSendList::kReservedRows : 0;
    const bool hasInserts = (m_insertList && m_insertList->isVisible() && !narrow);
    const float masterGap = (isMaster && hasInserts) ? 10.0f : 0.0f;
    m_masterRows = isMaster ? MASTER_ROWS : 0;
    float readoutH = masterReadoutHeight(m_masterRows);

    int insertRows = m_density == MixerDensity::Wide ? INSERT_ROWS * 2 : INSERT_ROWS;
    int sendRows = wantedSends;
    const auto meterHeightFor = [&](int inserts, int sends) {
        const float insertsH = hasInserts ? UIMixerInsertList::heightForRows(inserts) + SECTION_GAP : 0.0f;
        const float sendsH = sends > 0 ? UIMixerSendList::heightForRows(sends) + 4.0f : 0.0f;
        return (footerY - GAP - readoutH) - (y + masterGap + insertsH + sendsH + panH + keysH);
    };
    while (sendRows > 0 && meterHeightFor(insertRows, sendRows) < MIN_METER_H) --sendRows;
    while (insertRows > 1 && meterHeightFor(insertRows, sendRows) < MIN_METER_H) --insertRows;

    while (m_masterRows > 0 && meterHeightFor(insertRows, sendRows) < MIN_MASTER_LANE_H) {
        m_masterRows = m_masterRows > 3 ? 3 : 0;
        readoutH = masterReadoutHeight(m_masterRows);
    }

    y += masterGap;
    if (hasInserts) {
        m_insertList->setBounds(contentX, y, contentW, UIMixerInsertList::heightForRows(insertRows));
        y += UIMixerInsertList::heightForRows(insertRows) + SECTION_GAP;
    }
    if (m_sendList && m_sendList->isVisible()) {
        const float h = UIMixerSendList::heightForRows(sendRows);
        m_sendList->setBounds(contentX, y, contentW, h);
        y += h > 0.0f ? h + 4.0f : 0.0f;
    }
    if (hasPan) {
        m_panBar->setBounds(contentX + 2.0f, y, contentW - 4.0f, PAN_H);
        y += PAN_H + 6.0f;
    }
    if (hasButtons) {
        m_buttons->setBounds(contentX, y, contentW, BUTTONS_H);
        y += BUTTONS_H + 6.0f;
    }

    // Meter + fader fill the strip between the channel controls and the footer.
    const float meterY = y;
    const float meterH = std::max(16.0f, (footerY - GAP - readoutH) - y);
    const float capHalf = CapLook::kH * 0.5f;

    if (isMaster) {
        // The lane (MixerLane.h): printed scale and fader on the left, the meter pair on the right. The master's
        // gain readout sits above the fader's travel, so the lane starts lower; its meter bars start where the
        // fader's travel does and stop where it stops, above the L / R labels.
        const float gx = MixerLane::groupX(contentX, contentW);
        const float barsTop = m_meter ? m_meter->barsTopOffset() : 0.0f;
        const float drop = capHalf + UIMixerFader::kReadoutBand - barsTop;
        if (m_meter) m_meter->setBounds(MixerLane::meterX(gx), meterY + drop, MixerLane::kMeterW,
                                        std::max(16.0f, meterH - drop - capHalf + MASTER_LR_LABEL_H));
        if (m_fader) m_fader->setBounds(MixerLane::faderX(gx), meterY, MixerLane::kFaderW, meterH);
        // Readouts sit under the column they describe: observed signal (Peak, LUFS)
        // under the meter, user-controlled gain under the fader.
        m_masterMeterReadoutRect = m_masterRows > 0 ? NUIRect{contentX, footerY - readoutH, contentW, readoutH} : NUIRect{};
        m_masterGainReadoutRect = NUIRect{};
        return;
    }

    if (!narrow) {
        // Channel strips, Normal and Wide: the lane. The fader's travel starts where the meter bars do and its
        // cap hangs half its height over each end.
        const float gx = MixerLane::groupX(contentX, contentW);
        const float barsTop = m_meter ? m_meter->barsTopOffset() : 0.0f;
        if (m_meter) m_meter->setBounds(MixerLane::meterX(gx), meterY, MixerLane::kMeterW, meterH);
        if (m_fader) m_fader->setBounds(MixerLane::faderX(gx), meterY + barsTop - capHalf, MixerLane::kFaderW,
                                        meterH - barsTop + capHalf * 2.0f);
        m_masterMeterReadoutRect = NUIRect{};
        m_masterGainReadoutRect = NUIRect{};
        return;
    }

    // Narrow: the meters sit centred with the compact fader's handle column on their right edge, and the cap
    // line drawn by the fader runs back across both bars. (No room for the lane; a Trial rules what Narrow becomes.)
    const float groupW = NARROW_METER_W + 2.0f + NARROW_FADER_COL_W;
    const float meterX = std::floor(contentX + (contentW - groupW) * 0.5f);
    if (m_meter) m_meter->setBounds(meterX, meterY, NARROW_METER_W, meterH);
    if (m_fader) {
        const float barsTop = m_meter ? m_meter->barsTopOffset() : 0.0f;
        const float handleHalf = UIMixerFader::overlayHandleHeight() * 0.5f;
        m_fader->setBounds(meterX + NARROW_METER_W + 1.0f, meterY + barsTop - handleHalf, NARROW_FADER_COL_W,
                           meterH - barsTop + handleHalf * 2.0f);
    }
    m_masterMeterReadoutRect = NUIRect{};
    m_masterGainReadoutRect = NUIRect{};
}

void UIMixerStrip::renderWash(NUIRenderer& renderer, const NUIRect& bounds)
{
    // The colour mark (StripWash.h): one 2px line of the track's colour across the top, nothing tinted below it
    // (owner, 13 Dec 2026). The master's line is neutral: it names no track.
    auto& theme = NUIThemeManager::getInstance();
    const NUIColor tc = m_channelId == 0 ? theme.getColor("borderStrong")
                        : m_trackColorIndex >= 0 ? trackColorFromIndex(m_trackColorIndex) : theme.getColor("accentPrimary");
    const float h = StripWash::markHeight(bounds.height);
    if (h > 0.0f && Skin::dark()) renderer.fillRect({bounds.x + 7.0f, bounds.y + 1.0f, bounds.width - 14.0f, h}, tc); // between the round corners
    else if (h > 0.0f) renderer.fillRect({bounds.x, bounds.y, bounds.width, h}, tc);
}

void UIMixerStrip::renderMasterReadout(NUIRenderer& renderer,
                                       const Aestra::ChannelViewModel& channel)
{
    const NUIRect& card = m_masterMeterReadoutRect;
    if (card.width <= 0.0f || card.height <= 0.0f) return;

    auto& theme = NUIThemeManager::getInstance();
    const NUIColor labelColor = theme.getColor("textSecondary").withAlpha(0.864f);
    const NUIColor valueColor = theme.getColor("textPrimary").withAlpha(0.978f);
    const NUIColor warnColor = theme.getColor("meterWarn");
    const NUIColor clipColor = theme.getColor("meterCrit");

    if (Skin::dark()) Depth::bed(renderer, card, 6.0f);
    else renderer.fillRoundedRect(card, 5.0f, theme.getColor("buttonBgDefault").withAlpha(0.55f));

    constexpr const char* kSilence = "\xE2\x88\x92\xE2\x88\x9E"; // minus infinity
    char buf[32];
    int row = 0;
    // One line per reading: the label on the left, the value (sign always kept) on the right, in LU or dB.
    auto line = [&](const char* fullName, const char* shortName, const std::string& value, const char* unit, const NUIColor& color) {
        const std::string label = Skin::label(fullName), shortLabel = Skin::label(shortName);
        const float y = card.y + 4.0f + static_cast<float>(row++) * MASTER_ROW_H;
        const NUIRect labelRect{card.x + 7.0f, y, card.width * 0.5f, MASTER_ROW_H};
        const NUIRect valueRect{card.x + card.width * 0.38f, y, card.width * 0.62f - 7.0f, MASTER_ROW_H};
        const std::string text = value + (unit[0] ? std::string(" ") + unit : std::string());
        const float w = renderer.measureText(text, 10.0f).width;
        // The full label while it clears the value; the short one (INT, ST, PEAK, CORR) when the strip is narrow.
        const bool fits = labelRect.x + renderer.measureText(label, 8.5f).width + 8.0f <= valueRect.right() - w;
        renderer.drawText(fits ? label : shortLabel, {labelRect.x, y + (MASTER_ROW_H - 8.5f) * 0.5f - 1.0f}, 8.5f, labelColor);
        renderer.drawText(text, {valueRect.right() - w, y + (MASTER_ROW_H - 10.0f) * 0.5f - 1.0f}, 10.0f, color);
    };
    auto lufsText = [&](float lufs) {
        if (lufs <= -100.0f) return std::string(kSilence);
        std::snprintf(buf, sizeof(buf), "%.1f", lufs);
        return std::string(buf);
    };

    // Integrated is undefined until the gate has material; short-term ramps in over the first three seconds.
    line("INTEGRATED", "INT", lufsText(channel.integratedLufs), "LUFS", valueColor);
    line("SHORT-TERM", "SHORT", lufsText(channel.shortTermLufs), "LUFS", valueColor);

    // True peak, held. Red once it passes 0 dBTP or the output has clipped, amber within 1 dB of it.
    const bool clipped = channel.clipLatchL || channel.clipLatchR;
    const float tp = channel.truePeakDb;
    std::string tpText = kSilence;
    if (tp > -100.0f) {
        std::snprintf(buf, sizeof(buf), "%.1f", tp);
        tpText = buf;
    }
    line(clipped ? "OVER" : "TRUE PEAK", clipped ? "OVER" : "PEAK", tpText, "dBTP", (clipped || tp > 0.0f) ? clipColor : (tp > -1.0f ? warnColor : valueColor));

    if (m_masterRows < MASTER_ROWS) return;

    // Phase correlation: a value and a bar from -1 (out of phase) through 0 to +1 (mono).
    std::snprintf(buf, sizeof(buf), "%+.2f", channel.correlation);
    line("CORRELATION", "CORR", buf, "", channel.correlation < 0.0f ? warnColor : valueColor);
    {
        // The bar under the value, in the level meters' dotted LEDs (CorrelationLeds.h): its own row, centred.
        const float rowTop = card.y + 4.0f + static_cast<float>(row) * MASTER_ROW_H;
        const NUIRect well{card.x + 7.0f, std::round(rowTop + (MASTER_ROW_H - CorrelationLeds::kWellH) * 0.5f),
                           card.width - 14.0f, CorrelationLeds::kWellH};
        UIMixerMeter::renderCorrelation(renderer, well, channel.correlation);
    }
    // The fader's gain: the one user-controlled number, kept with the readings it governs.
    std::string gainText = kSilence;
    if (channel.faderGainDb > UIMixerFader::FADER_FLOOR_THRESHOLD) {
        std::snprintf(buf, sizeof(buf), "%.1f", channel.faderGainDb);
        gainText = buf;
    }
    ++row; // room under the correlation bar
    line("GAIN", "GAIN", gainText, "dB", valueColor);
}

void UIMixerStrip::onResize(int width, int height)
{
    NUIComponent::onResize(width, height);
    layoutChildren();
    invalidateStaticCache();
}

void UIMixerStrip::onUpdate(double deltaTime)
{
    (void)deltaTime;
    if (!m_viewModel) {
        updateChildren(deltaTime);
        return;
    }

    auto* channel = m_viewModel->getChannelById(m_channelId);
    if (!channel) {
        updateChildren(deltaTime);
        return;
    }

    const bool selected = (m_viewModel->getSelectedChannelId() == static_cast<int32_t>(m_channelId));
    if (m_cachedSelected != selected) {
        m_cachedSelected = selected;
        invalidateStaticCache();
    }

    // Input Dropdown Logic Removed

    if (m_cachedMuted != channel->muted) {
        m_cachedMuted = channel->muted;
        invalidateStaticCache();
        if (m_meter) {
            m_meter->setDimmed(channel->muted);
        }
    }
    if (m_cachedSoloed != channel->soloed) {
        m_cachedSoloed = channel->soloed;
        invalidateStaticCache();
    }
    if (m_cachedArmed != channel->armed) {
        m_cachedArmed = channel->armed;
        invalidateStaticCache();
    }
    if (m_cachedMonitored != channel->monitored) {
        m_cachedMonitored = channel->monitored;
        invalidateStaticCache();
    }

    if (m_header) {
        if (m_cachedName != channel->name) {
            m_cachedName = channel->name;
            invalidateStaticCache();
        }
        m_header->setTrackName(channel->name);
        // BUS / RETURN under the name; plain tracks say nothing.
        const std::string tag = channel->id == 0 ? std::string()
            : channel->role == Aestra::ChannelViewModel::Role::Bus ? std::string("BUS")
            : channel->role == Aestra::ChannelViewModel::Role::Return ? std::string("RETURN")
            : channel->soundsElsewhere.empty() ? std::string() : std::string(m_density == MixerDensity::Narrow ? "No sound" : "No sound here");
        showWhereSoundsAre(*channel);
        if (m_cachedTag != tag) {
            m_cachedTag = tag;
            invalidateStaticCache();
        }
        m_header->setRouteName(channel->id == 0 ? channel->routeName : tag);
        if (m_cachedTrackColorArgb != static_cast<uint32_t>(channel->trackColorIndex + 1)) {
            m_cachedTrackColorArgb = static_cast<uint32_t>(channel->trackColorIndex + 1);
            m_trackColorIndex = channel->trackColorIndex;
            invalidateStaticCache();

            // The track colour is the channel's IDENTITY, so it is carried by the
            // header (and the overview strip) only. It used to be threaded into
            // the fader fill and all three knob arcs as well, which left every
            // control looking permanently "active" and made the coloured fader
            // rail read as a second level meter. The fader now takes the accent
            // for its engaged handle edge alone; the knobs stay neutral.
            if (m_channelId != 0 && channel->trackColorIndex >= 0) {
                const NUIColor accent = trackColorFromIndex(channel->trackColorIndex);
                if (m_fader) m_fader->setAccentColor(accent);
                if (m_meter) m_meter->setTint(accent);
            }
        }
        m_header->setTrackColorIndex(channel->trackColorIndex);
        m_header->setSelected(selected);
        m_header->setMuted(channel && channel->muted);
    }

    if (m_buttons && m_buttons->isVisible()) {
        m_buttons->setMuted(channel->muted);
        m_buttons->setSoloed(channel->soloed);
        // IN shows input monitoring (FD-14 #6), not record arm.
        m_buttons->setMonitored(channel->monitored);
    }

    if (m_panBar && m_panBar->isVisible() && !m_panBar->isDragging()) {
        if (std::abs(m_cachedPan - channel->pan) > 1e-4f) {
            m_cachedPan = channel->pan;
            invalidateStaticCache();
        }
        m_panBar->setValue(channel->pan);
    }

    if (m_sendList && m_sendList->isVisible()) {
        std::vector<UIMixerSendList::Row> rows;
        std::string sig;
        for (const auto& send : channel->sends) {
            UIMixerSendList::Row row;
            row.name = send.targetName;
            row.sidechain = send.sidechainOnly;
            row.muted = send.muted;
            row.levelDb = send.gain > 1e-6f ? 20.0f * std::log10(send.gain) : -90.0f;
            const auto* target = m_viewModel->getChannelById(send.targetId);
            row.color = (target && target->trackColorIndex >= 0) ? trackColorFromIndex(target->trackColorIndex)
                                                                  : NUIThemeManager::getInstance().getColor("accentPrimary");
            sig += row.name + ":" + std::to_string(static_cast<int>(row.levelDb * 10.0f)) + (row.sidechain ? "s" : "") +
                   (row.muted ? "m" : "") + ";";
            rows.push_back(std::move(row));
        }
        if (m_cachedSendSig != sig) {
            const bool countChanged = m_sendList->rows().size() != rows.size();
            m_cachedSendSig = sig;
            m_sendList->setRows(std::move(rows));
            invalidateStaticCache();
            if (countChanged) layoutChildren(); // the send rows ask for height; re-spend the strip's room
        }
    }

    if (m_insertList && m_insertList->isVisible()) {
        std::vector<UIMixerInsertList::Row> rows;
        std::string sig;
        for (size_t slot = 0; slot < channel->inserts.size(); ++slot) {
            const auto& insert = channel->inserts[slot];
            if (insert.isEmpty || insert.pendingRemoval)
                continue;
            rows.push_back({insert.name, insert.bypassed, static_cast<int>(slot), insert.stopped});
            // The slot is part of the row: an insert moved to another slot keeps its name, and a click on it must
            // open the slot it is in now (CodeRabbit, #1570).
            sig += insert.name + "@" + std::to_string(slot) + (insert.bypassed ? "~" : "") + (insert.stopped ? "!|" : "|");
        }
        if (m_cachedInsertSig != sig) {
            m_cachedInsertSig = sig;
            invalidateStaticCache();
            m_insertList->setRows(std::move(rows));
        }
        const std::string fxStatus = buildFxStatus(*channel);
        if (m_cachedFxStatus != fxStatus) {
            m_cachedFxStatus = fxStatus;
            invalidateStaticCache();
            m_insertList->setStatusText(fxStatus);
        }
    }

    if (m_outputChip && m_outputChip->isVisible()) {
        const auto* target = m_viewModel->getChannelById(channel->mainOutputId);
        const int colorIndex = (channel->mainOutputId != 0 && target) ? target->trackColorIndex : -1;
        if (m_cachedOutputLabel != channel->routeName || m_cachedOutputColorIndex != colorIndex) {
            m_cachedOutputLabel = channel->routeName;
            m_cachedOutputColorIndex = colorIndex;
            m_outputChip->setLabel(channel->routeName);
            m_outputChip->setColor(colorIndex >= 0 ? trackColorFromIndex(colorIndex)
                                                    : NUIThemeManager::getInstance().getColor("accentPrimary"));
            invalidateStaticCache();
        }
        // A channel whose main output is off (bus-only elsewhere or muted path) shows its chip dimmed.
        m_outputChip->setDimmed(channel->mainOutputId == 0 && !channel->masterSendEnabled);
    }

    if (m_footer && m_footer->isVisible()) {
        m_footer->setGainDb(channel->faderGainDb);
        m_footer->setPeakDb(channel->peakSinceResetDb, channel->clipLatchL || channel->clipLatchR);
    }

    if (m_meter) {
        m_meter->setLevels(channel->smoothedPeakL, channel->smoothedPeakR);
        m_meter->setRmsLevels(channel->smoothedRmsL, channel->smoothedRmsR);
        m_meter->setPeakOverlay(channel->envPeakL, channel->envPeakR);
        m_meter->setPeakHold(channel->peakHoldL, channel->peakHoldR);
        m_meter->setClipLatch(channel->clipLatchL, channel->clipLatchR);
        
        // Pass correlation to meter (will only be drawn if enabled)
        m_meter->setCorrelation(channel->correlation);
        
        // Pass LUFS only to master meter (ID 0)
        if (m_channelId == 0) {
            m_meter->setIntegratedLufs(channel->integratedLufs);
        }
    }

    if (m_fader && !m_fader->isDragging()) {
        const bool hovered = m_fader->isHovered();
        if (m_cachedFaderHovered != hovered) {
            m_cachedFaderHovered = hovered;
            invalidateStaticCache();
        }

        if (std::abs(m_cachedFaderDb - channel->faderGainDb) > 1e-3f) {
            m_cachedFaderDb = channel->faderGainDb;
            invalidateStaticCache();
        }
        m_fader->setValueDb(channel->faderGainDb);
    }

    updateChildren(deltaTime);
}

void UIMixerStrip::onRender(NUIRenderer& renderer)
{
    Aestra::ChannelViewModel* channel = nullptr;
    if (m_viewModel) {
        channel = m_viewModel->getChannelById(m_channelId);
    }

    const auto bounds = getBounds();
    if (bounds.isEmpty()) return;

    const bool selected = m_viewModel && (m_viewModel->getSelectedChannelId() == static_cast<int32_t>(m_channelId));

    // Mixer redesign (owner, 13 Dec 2026): strips are flat and sit edge to edge, set apart by one hairline, not by a
    // gap, a radius or a shadow. A selected strip's name plate is the solid highlight over a tinted body; the
    // colour line on top stays the track's, so selection never hides which track it is.
    const bool skinned = Skin::dark(); // the new look: a strip is a card, the selected one lighter with a ring
    if (skinned) {
        renderer.fillRect(bounds, m_backgroundUnder);
        Depth::card(renderer, {bounds.x + 1.5f, bounds.y + 1.0f, bounds.width - 3.0f, bounds.height - 3.0f}, 7.0f, selected);
    } else renderer.fillRect(bounds, selected ? m_selectedTint : m_stripBg);
    if (selected && m_header && !skinned) {
        const auto plate = m_header->getBounds();
        renderer.fillRect({bounds.x, bounds.y, bounds.width, plate.bottom() - bounds.y}, NUIThemeManager::getInstance().getColor("primary"));
    }
    if (!skinned) renderer.fillRect({bounds.right() - 1.0f, bounds.y, 1.0f, bounds.height}, m_hairline);
    renderWash(renderer, bounds);

    // While dragging, render live (no caching) so interactive controls update every frame.
    const bool dragging =
        (m_fader && m_fader->isDragging()) ||
        (m_panBar && m_panBar->isDragging());
    if (dragging) {
        invalidateStaticCache();
        renderChildren(renderer);
        if (m_channelId == 0 && channel) {
            renderMasterReadout(renderer, *channel);
        } else if (channel) {
        }
        if (channel && channel->muted) {
            renderer.fillRect(getBounds(), m_mutedOverlay);
            if (m_buttons && m_buttons->isVisible()) m_buttons->onRender(renderer); // keys stay readable (see below)
        }
        return;
    }

    // Static caching Disabled due to HiDPI blurriness issues.
    // The performance impact of redrawing vector UI is minimal on modern systems.
    /*
    if (m_staticCacheInvalidated) {
        renderer.invalidateCache(m_staticCacheId);
        m_staticCacheInvalidated = false;
    }

    const bool usedCache = renderer.renderCachedOrUpdate(m_staticCacheId, bounds, [&]() {
        renderer.clear(NUIColor(0, 0, 0, 0));
        renderer.pushTransform(-bounds.x, -bounds.y);
        renderStaticLayer(renderer);
        renderer.popTransform();
    });

    if (usedCache) {
        if (m_meter) {
            m_meter->onRender(renderer);
        }
        if (channel && channel->muted) {
            renderer.fillRect(getBounds(), m_mutedOverlay);
        }
        return;
    }
    */

    renderChildren(renderer);
    if (m_channelId == 0 && channel) {
        renderMasterReadout(renderer, *channel);
    } else if (channel) {
    }
    if (m_channelId == 0 && m_viewModel && m_viewModel->isPreviewDuckingActive()) {
        auto& theme = NUIThemeManager::getInstance();
        const float duckGain = m_viewModel->getPreviewDuckGain();
        const std::string label = formatDuckGain(duckGain, m_viewModel->getPreviewDuckSourceLabel());
        const NUIColor accent = theme.getColor("warning");
        const NUIColor text = theme.getColor("textPrimary");
        const float badgeW = std::min(86.0f, std::max(66.0f, bounds.width - 20.0f));
        const auto fxBounds = getFXSummaryBounds();
        const float badgeY = fxBounds.height > 0.0f ? fxBounds.y + fxBounds.height + 6.0f : bounds.y + 72.0f;
        const NUIRect badge(bounds.x + (bounds.width - badgeW) * 0.5f, badgeY, badgeW, 17.0f);
        renderer.fillRoundedRect(badge, 5.0f, accent.withAlpha(0.18f));
        renderer.strokeRoundedRect(badge, 5.0f, 1.0f, accent.withAlpha(0.52f));
        renderer.drawTextCentered(label, badge, 8.4f, text.withAlpha(0.964f));
    }
    if (channel && channel->muted) {
        renderer.fillRect(getBounds(), m_mutedOverlay);
        // The keys stay readable and usable on a muted strip: bare letters dimmed by the overlay fell to ~1.8:1
        // (CodeRabbit, #1570). M is lit there anyway, which says why the strip is dim.
        if (m_buttons && m_buttons->isVisible()) m_buttons->onRender(renderer);
    }
}

bool UIMixerStrip::onMouseEvent(const NUIMouseEvent& event)
{
    if (m_meter && m_viewModel && event.pressed &&
        (event.button == NUIMouseButton::Left || event.button == NUIMouseButton::Right) &&
        getBounds().contains(event.position)) {
        const auto stripBounds = getBounds();
        const auto meterBounds = m_meter->getBounds();
        auto* channel = m_viewModel->getChannelById(m_channelId);
        std::ostringstream hitLog;
        hitLog << "[MixerClipHit] channel=" << m_channelId
               << " button=" << static_cast<int>(event.button)
               << " click=(" << event.position.x << "," << event.position.y << ")"
               << " strip=(" << stripBounds.x << "," << stripBounds.y << ","
               << stripBounds.width << "," << stripBounds.height << ")"
               << " meter=(" << meterBounds.x << "," << meterBounds.y << ","
               << meterBounds.width << "," << meterBounds.height << ")"
               << " inMeter=" << (meterBounds.contains(event.position) ? 1 : 0)
               << " latchL=" << (channel ? (channel->clipLatchL ? 1 : 0) : -1)
               << " latchR=" << (channel ? (channel->clipLatchR ? 1 : 0) : -1);
        AESTRA_LOG_INFO(hitLog.str());
    }

    if (m_meter && m_viewModel && event.pressed &&
        (event.button == NUIMouseButton::Left || event.button == NUIMouseButton::Right) &&
        m_meter->getBounds().contains(event.position)) {
        auto* channel = m_viewModel->getChannelById(m_channelId);
        if (channel && (channel->clipLatchL || channel->clipLatchR)) {
            m_viewModel->clearClipLatch(channel->id);
            if (m_meterSnapshots) {
                m_meterSnapshots->clearClip(channel->slotIndex);
            }
            m_meter->setClipLatch(false, false);
            invalidateStaticCache();
        }
        return true;
    }

    bool handledSelection = false;
    if (m_viewModel && event.pressed && event.button == NUIMouseButton::Left) {
        if (getBounds().contains(event.position)) {
            m_viewModel->setSelectedChannelId(static_cast<int32_t>(m_channelId));
            handledSelection = true;
        }
    }

    const bool handledByChildren = NUIComponent::onMouseEvent(event);
    // A right-click no control wanted is on the channel itself: its menu, wherever on the strip it lands.
    if (!handledByChildren && m_header && event.pressed && event.button == NUIMouseButton::Right &&
        getBounds().contains(event.position)) {
        m_header->showMenu(event.position);
        return true;
    }
    return handledSelection || handledByChildren;
}

void UIMixerStrip::invalidateStaticCache()
{
    m_staticCacheInvalidated = true;
}

void UIMixerStrip::renderStaticLayer(NUIRenderer& renderer)
{
    if (m_header && m_header->isVisible()) {
        m_header->onRender(renderer);
    }
    if (m_panBar && m_panBar->isVisible()) {
        m_panBar->onRender(renderer);
    }
    if (m_sendList && m_sendList->isVisible()) {
        m_sendList->onRender(renderer);
    }
    if (m_buttons && m_buttons->isVisible()) {
        m_buttons->onRender(renderer);
    }
    if (m_outputChip && m_outputChip->isVisible()) {
        m_outputChip->onRender(renderer);
    }
    if (m_insertList && m_insertList->isVisible()) {
        m_insertList->onRender(renderer);
    }
    if (m_fader && m_fader->isVisible()) {
        m_fader->onRender(renderer);
    }
    if (m_footer && m_footer->isVisible()) {
        m_footer->onRender(renderer);
    }
}

NUIRect UIMixerStrip::meterBarsRect() const
{
    if (!m_meter) return NUIRect{};
    // The meter reserves its readout and clip lamp above the bars; the panel's scale reads against the bars alone.
    const auto b = m_meter->getBounds();
    const float top = m_meter->barsTopOffset();
    return NUIRect{b.x, b.y + top, b.width, std::max(0.0f, b.height - top)};
}

float UIMixerStrip::markHeight() const
{
    return StripWash::markHeight(getBounds().height);
}

NUIRect UIMixerStrip::faderBounds() const { return m_fader ? m_fader->getBounds() : NUIRect{}; }

NUIRect UIMixerStrip::nameRect() const
{
    return m_header ? m_header->getBounds() : NUIRect{};
}

NUIRect UIMixerStrip::getFXSummaryBounds() const
{
    return m_insertList ? m_insertList->getBounds() : NUIRect{};
}

NUIRect UIMixerStrip::getInsertRowsBounds() const
{
    return m_insertList ? m_insertList->drawnRowsBounds() : NUIRect{};
}

void UIMixerStrip::dismissFaderEdit(const NUIPoint& position)
{
    if (m_fader) {
        m_fader->dismissEditAt(position);
    }
}

} // namespace AestraUI
