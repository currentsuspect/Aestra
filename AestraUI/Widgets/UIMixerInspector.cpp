// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "UIMixerInspector.h"
#include "DrawnMarks.h"
#include "MixerMinimal.h"
#include "SlotText.h"
#include "NUIWheel.h"
#include "MixerScale.h"
#include "UIMixerSendList.h"

#include "ChannelDisplayName.h"
#include "NUIThemeSystem.h"
#include "../Graphics/NUIDepth.h"
#include "../../AestraCore/include/AestraLog.h"
#include "NUIRenderer.h"
#include "RoutingDestinationMenu.h"
#include "UISendCard.h"
#include "PluginBrowserPanel.h"
#include "MixerViewModel.h"
#include "TrackColorPalette.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace AestraUI {

namespace {
    constexpr float PAD = 10.0f;
    constexpr float TAB_H = 28.0f;
    constexpr float TAB_RADIUS = 12.0f;
    constexpr float SECTION_GAP = 10.0f;
    constexpr float HEADER_H = 30.0f;
    // The new look's rows are taller on purpose: a reading or an add row is a well you can hit (owner's drawing, 29 Dec 2026).
    float channelRowH() { return Skin::on() ? 32.0f : 22.0f; }
    // Two rows (trim, width) under the header, with a little air either side.
    float channelBlockH() { return channelRowH() * 2.0f + 14.0f; }
    constexpr float INSERT_SUMMARY_H = 28.0f;
    float addRowH() { return Skin::on() ? 36.0f : 28.0f; }
    float addRowGap() { return Skin::on() ? 4.0f : 0.0f; }
    constexpr float INPUT_METER_H = 12.0f;
    constexpr float IO_CARD_RADIUS = 14.0f;
    float ioDropdownH() { return Skin::on() ? 28.0f : 22.0f; }
    constexpr float SEND_STATUS_CARD_H = 50.0f;
    constexpr float SEND_OUTPUT_CARD_H = 70.0f;
    constexpr float SEND_ROUTE_MAP_H = 116.0f;

    std::string fitText(NUIRenderer& renderer, const std::string& text, float fontSize, float maxWidth)
    {
        if (text.empty() || renderer.measureText(text, fontSize).width <= maxWidth) {
            return text;
        }

        constexpr const char* ellipsis = "...";
        const float ellipsisW = renderer.measureText(ellipsis, fontSize).width;
        if (ellipsisW >= maxWidth) {
            return ellipsis;
        }

        std::string out = text;
        while (!out.empty() && renderer.measureText(out, fontSize).width + ellipsisW > maxWidth) {
            out.pop_back();
        }
        return out + ellipsis;
    }

    // A dropdown hidden while its popup is open keeps its registration in the popup registry, and
    // that registration suppresses hover tooltips app-wide until something else closes it. A hidden
    // dropdown cannot close itself by mouse input, so hide through here.
    void setDropdownVisible(const std::shared_ptr<NUIDropdown>& dropdown, bool visible)
    {
        if (!dropdown) return;
        if (!visible) dropdown->closeOpenPopup();
        if (dropdown->isVisible() == visible) return;
        dropdown->setVisible(visible);
    }

}

void UIMixerInspector::clampScrollOffsets()
{
    m_maxScrollOffset = std::max(0.0f, m_maxScrollOffset);
    m_targetScrollOffset = std::clamp(m_targetScrollOffset, 0.0f, m_maxScrollOffset);
    m_scrollOffset = std::clamp(m_scrollOffset, 0.0f, m_maxScrollOffset);
}

UIMixerInspector::UIMixerInspector(Aestra::MixerViewModel* viewModel)
    : m_viewModel(viewModel)
{
    cacheThemeColors();

    m_effectRack = std::make_shared<EffectChainRack>();
    // Bind Callbacks
    m_effectRack->setOnSlotBypassToggled([this](int slot, bool bypassed) {
        if (m_viewModel) {
            auto* ch = m_viewModel->getSelectedChannel();
            if (ch) m_viewModel->setInsertBypass(ch->id, slot, bypassed);
        }
    });

    m_effectRack->setOnSlotMixChanged([this](int slot, float mix) {
        if (m_viewModel) {
             auto* ch = m_viewModel->getSelectedChannel();
             if (ch) m_viewModel->setInsertMix(ch->id, slot, mix);
        }
    });

    m_effectRack->setOnSlotRestartRequested([this](int slot) {
        auto* ch = m_viewModel ? m_viewModel->getSelectedChannel() : nullptr;
        if (ch && ch->channel && m_viewModel->onRestartInsert) m_viewModel->onRestartInsert(*ch->channel, static_cast<size_t>(slot));
    });

    m_effectRack->setOnSlotMixFinished([this] {
        if (m_viewModel) m_viewModel->finishInsertMix();
    });

    m_effectRack->setOnSlotMoveRequested([this](int from, int to) {
        if (m_viewModel) {
             auto* ch = m_viewModel->getSelectedChannel();
             if (ch) {
                 m_viewModel->moveInsert(ch->id, from, to);
                 rebuildInsertRack(ch);
             }
        }
    });

    m_effectRack->setOnSlotRemoveRequested([this](int slot) {
        Aestra::Log::info("[Inspector] Slot Remove callback triggered.");
        if (m_viewModel) {
             Aestra::Log::info("[Inspector] m_viewModel is valid.");
             auto* ch = m_viewModel->getSelectedChannel();
             if (ch) {
                 char logBuf[128];
                 std::snprintf(logBuf, sizeof(logBuf), "[Inspector] Calling removeInsert(ch=%u, slot=%d)", ch->id, slot);
                 Aestra::Log::info(logBuf);
                 m_viewModel->removeInsert(ch->id, slot);
             } else {
                 Aestra::Log::warning("[Inspector] getSelectedChannel() returned NULL!");
             }
        } else {
            Aestra::Log::warning("[Inspector] m_viewModel is NULL!");
        }
    });

    m_effectRack->setVisible(true);
    addChild(m_effectRack);

    // I/O Input Selector
    m_ioInputDropdown = std::make_shared<NUIDropdown>();
    m_ioInputDropdown->setVisible(false);
    m_ioInputDropdown->setOnSelectionChanged([this](int index, int value, const std::string& text) {
        if (!m_viewModel) return;
        auto* ch = m_viewModel->getSelectedChannel();
        if (ch) {
            // Update engine
            if (auto* mc = ch->channel) {
                mc->setInputChannelIndex(value); 
            }
            // Update ViewModel for UI sync
            ch->inputChannelIndex = value;
        }
    });
    addChild(m_ioInputDropdown);

    m_mainOutputDropdown = std::make_shared<NUIDropdown>();
    m_mainOutputDropdown->setVisible(false);
    m_mainOutputDropdown->setOnSelectionChanged([this](int index, int value, const std::string& text) {
        (void)index;
        (void)text;
        if (!m_viewModel) return;
        auto* ch = m_viewModel->getSelectedChannel();
        if (ch && ch->id != 0) {
            m_viewModel->setMainOutputDestination(ch->id, static_cast<uint32_t>(std::max(0, value)));
        }
    });
    addChild(m_mainOutputDropdown);

    // Channel block (trim, width)
    m_trimBar = std::make_shared<UIParamBar>(UIParamBar::Look::Row);
    m_trimBar->setTooltip("Trim\nTurns the channel up or down before its fader");
    m_trimBar->setLabel("Trim");
    m_trimBar->setRange(-24.0f, 24.0f, 0.0f);
    m_trimBar->setFormatter([](float db) {
        char buf[24];
        std::snprintf(buf, sizeof(buf), "%+.1f dB", std::fabs(db) < 0.05f ? 0.0f : db);
        return std::string(buf);
    });
    m_trimBar->onValueChanged = [this](float db) {
        if (!m_viewModel || !onTrimEdited) return;
        if (auto* ch = m_viewModel->getSelectedChannel()) onTrimEdited(ch->id, db, false);
    };
    m_trimBar->onValueCommitted = [this](float db) {
        if (!m_viewModel || !onTrimEdited) return;
        if (auto* ch = m_viewModel->getSelectedChannel()) onTrimEdited(ch->id, db, true);
    };
    addChild(m_trimBar);

    m_widthBar = std::make_shared<UIParamBar>(UIParamBar::Look::Row);
    m_widthBar->setTooltip("Width\nFrom mono to wider than recorded");
    m_widthBar->setLabel("Width");
    m_widthBar->setRange(0.0f, 3.0f, 1.0f);
    m_widthBar->setFormatter([](float w) {
        char buf[24];
        std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(std::lround(w * 100.0f)));
        return std::string(buf);
    });
    m_widthBar->onValueChanged = [this](float width) {
        if (!m_viewModel || !onWidthEdited) return;
        if (auto* ch = m_viewModel->getSelectedChannel()) onWidthEdited(ch->id, width);
    };
    addChild(m_widthBar);

}

void UIMixerInspector::cacheThemeColors()
{
    auto& theme = NUIThemeManager::getInstance();
    m_bg = theme.getColor("backgroundPrimary");
    m_border = theme.getColor("borderSubtle").withAlpha(0.65f);
    m_text = theme.getColor("textPrimary");
    m_textSecondary = theme.getColor("textSecondary");
    m_tabBg = theme.getColor("buttonBgDefault").withAlpha(0.98f);
    m_tabActive = theme.getColor("selected");
    m_tabHover = theme.getColor("buttonBgHover").withAlpha(0.99f);
    m_addBg = theme.getColor("surfaceTertiary");
    m_addHover = theme.getColor("controlHover");
    m_addText = theme.getColor("textPrimary");
}

void UIMixerInspector::setActiveTab(Tab tab)
{
    // One column: scroll to the section instead of switching a tab.
    m_activeTab = tab;
    const int index = tab == Tab::Inserts ? 0 : tab == Tab::Sends ? 1 : 2;
    m_targetScrollOffset = std::clamp(m_sectionOffset[index], 0.0f, std::max(0.0f, m_maxScrollOffset));
    repaint();
}

void UIMixerInspector::layoutHitRects()
{
    computeColumn(m_viewModel ? m_viewModel->getSelectedChannel() : nullptr);
}

void UIMixerInspector::onResize(int width, int height)
{
    NUIComponent::onResize(width, height);
    layoutHitRects();
}

bool UIMixerInspector::sendCardVisible(size_t i) const
{
    return m_sendCard && m_sendCard->isVisible() && static_cast<int>(i) == expandedSend();
}

int UIMixerInspector::expandedSend() const
{
    const auto* channel = m_viewModel ? m_viewModel->getSelectedChannel() : nullptr;
    if (channel && m_expandedSendId != 0)
        for (size_t i = 0; i < channel->sends.size(); ++i)
            if (channel->sends[i].sendId == m_expandedSendId) return static_cast<int>(i);
    return -1;
}

void UIMixerInspector::computeColumn(const Aestra::ChannelViewModel* channel)
{
    updateHeaderCache(channel); // sends and inserts follow the selection even before the first paint
    const auto b = getBounds();
    const float x = b.x + PAD;
    const float w = std::max(1.0f, b.width - PAD * 2.0f);
    m_headerRect = NUIRect{x, b.y + PAD + 2.0f, w, HEADER_H};
    m_viewportRect = NUIRect{b.x, m_headerRect.bottom() + 8.0f, b.width, std::max(0.0f, b.bottom() - m_headerRect.bottom() - 14.0f)};
    m_fedChips.clear();
    m_addFxRect = m_addSidechainRect = m_linkRect = m_levelHeadRect = NUIRect{};
    m_monitorAutoRect = m_monitorArmedRect = NUIRect{};

    const float kHeadH = Skin::on() ? 26.0f : 22.0f;
    constexpr float kSectionGap = 10.0f;
    const bool master = channel && channel->id == 0;
    float y = m_viewportRect.y - m_scrollOffset;
    const float columnTop = m_viewportRect.y;

    auto hide = [](const std::shared_ptr<NUIComponent>& c) { if (c) c->setVisible(false); };
    if (!channel) {
        hide(m_trimBar); hide(m_widthBar); hide(m_effectRack); hide(m_mainOutputDropdown); hide(m_ioInputDropdown);
        hide(m_sendCard);
        m_maxScrollOffset = 0.0f;
        return;
    }

    // Channel block (trim, width): not for the master.
    if (!master) {
        m_levelHeadRect = NUIRect{x, y, w, kHeadH};
        y += kHeadH;
        if (m_trimBar) m_trimBar->setBounds(x, y, w, channelRowH());
        if (m_widthBar) m_widthBar->setBounds(x, y + channelRowH(), w, channelRowH());
        y += channelBlockH();
    }

    // OUTPUT
    m_sectionOffset[2] = y - columnTop + m_scrollOffset;
    m_outputHeadRect = NUIRect{x, y, w, kHeadH};
    y += kHeadH;
    m_outputRowRect = NUIRect{x, y, w, ioDropdownH() + 6.0f};
    if (m_mainOutputDropdown && !master) m_mainOutputDropdown->setBounds(m_outputRowRect);
    y += m_outputRowRect.height + 4.0f;
    // "Routing →" is a quiet button at the end of the Output heading.
    m_linkRect = NUIRect{m_outputHeadRect.right() - 74.0f, m_outputHeadRect.y + 1.0f, 74.0f, kHeadH - 4.0f};

    // FED BY (a bus lists what feeds it)
    if (m_viewModel) {
        std::vector<const Aestra::ChannelViewModel*> feeders;
        for (size_t i = 0; i < m_viewModel->getChannelCount(); ++i) {
            const auto* other = m_viewModel->getChannelByIndex(i);
            if (other && other->id != channel->id && other->mainOutputId == channel->id && channel->id != 0) feeders.push_back(other);
        }
        if (!feeders.empty()) {
            y += 6.0f;
            m_fedHeadRect = NUIRect{x, y, w, kHeadH};
            y += kHeadH;
            float cx = x + 2.0f, cy = y;
            constexpr float kChipH = 20.0f;
            for (const auto* f : feeders) {
                const std::string name = f->name.empty() ? channelFallbackLabel(f->id) : f->name;
                const float chipW = std::min(w - 4.0f, 22.0f + static_cast<float>(name.size()) * 6.2f);
                if (cx + chipW > x + w) { cx = x + 2.0f; cy += kChipH + 4.0f; }
                FedChip chip;
                chip.rect = NUIRect{cx, cy, chipW, kChipH};
                chip.name = name;
                const uint32_t argb = f->trackColorIndex >= 0 ? trackPaintARGB(paletteIndexToARGB(f->trackColorIndex)) : 0xFF808080u;
                chip.color = NUIColor(((argb >> 16) & 0xFF) / 255.0f, ((argb >> 8) & 0xFF) / 255.0f, (argb & 0xFF) / 255.0f, 1.0f);
                m_fedChips.push_back(std::move(chip));
                cx += chipW + 4.0f;
            }
            y = cy + kChipH + 4.0f;
        } else {
            m_fedHeadRect = NUIRect{};
        }
    }
    y += kSectionGap;

    // INSERTS
    m_sectionOffset[0] = y - columnTop + m_scrollOffset;
    m_insertsHeadRect = NUIRect{x, y, w, kHeadH};
    y += kHeadH;
    if (m_effectRack) {
        // Every insert gets its row and the column scrolls to reach them: one scroll, not a rack scroll inside the
        // column's (the column takes the wheel, so a capped rack could never show its 9th insert; owner, 13 Dec 2026).
        const int rows = std::max(1, m_effectRack->visibleRowCount());
        m_rackRect = NUIRect{x, y, w, EffectChainRack::heightForRows(rows)};
        m_effectRack->setBounds(m_rackRect);
        y += m_rackRect.height;
    }
    y += kSectionGap;

    // SENDS (the master has none)
    if (!master) {
        m_sectionOffset[1] = y - columnTop + m_scrollOffset;
        m_sendsHeadRect = NUIRect{x, y, w, kHeadH};
        y += kHeadH;
        const std::string warning = m_viewModel ? m_viewModel->getRoutingWarning(channel->id) : std::string();
        if (!warning.empty()) {
            m_warningRect = NUIRect{x + 2.0f, y, w - 4.0f, 16.0f};
            y += 18.0f;
        } else {
            m_warningRect = NUIRect{};
        }
        // One 32 px row per send; the open one unfolds into its full card right below.
        constexpr float sendRowH = 32.0f;
        m_sendRowRects.clear();
        const int open = expandedSend();
        for (size_t i = 0; i < channel->sends.size(); ++i) {
            m_sendRowRects.push_back(NUIRect{x, y, w, sendRowH});
            y += sendRowH;
            if (static_cast<int>(i) == open && m_sendCard) {
                const auto& send = channel->sends[i];
                const float cardH = UISendCard::heightFor(send.sidechainOnly);
                m_sendCard->setBounds({x, y, w, cardH});
                if (m_levelHeld && !m_viewModel->dragsLevel(channel->id, m_expandedSendId)) {
                    m_levelHeld = false;
                    m_sendCard->dropLevelDrag(); // undone with the button still down: show the level put back
                }
                m_sendCard->setState({send.targetName, destinationColor(send.targetId), send.gain, send.postFader, send.sidechainOnly});
                y += cardH + 4.0f;
            }
        }
        // Adding is a quiet row each, as "Add an effect" is.
        m_addFxRect = NUIRect{x, y, w, addRowH()};
        y += addRowH() + addRowGap();
        m_addSidechainRect = NUIRect{x, y, w, addRowH()};
        y += addRowH() + kSectionGap;

        // INPUT
        m_inputHeadRect = NUIRect{x, y, w, kHeadH};
        y += kHeadH;
        m_inputRowRect = NUIRect{x, y, w, ioDropdownH() + 6.0f};
        if (m_ioInputDropdown) m_ioInputDropdown->setBounds(m_inputRowRect);
        y += m_inputRowRect.height + 6.0f;
        // Monitor: label, then the segment switch.
        m_inputMetaRect = NUIRect{x, y, w, 24.0f};
        {
            const float segX = x + 52.0f;
            const float segW = std::max(40.0f, x + w - segX);
            m_monitorAutoRect = NUIRect{segX + 2.0f, y + 2.0f, segW * 0.5f - 2.0f, 20.0f};
            m_monitorArmedRect = NUIRect{segX + segW * 0.5f, y + 2.0f, segW * 0.5f - 2.0f, 20.0f};
        }
        y += 24.0f + 8.0f;
        m_inputMeterRect = NUIRect{x, y, w, 6.0f};
        y += 6.0f + kSectionGap;
    }

    m_maxScrollOffset = std::max(0.0f, (y + m_scrollOffset) - m_viewportRect.bottom() + 4.0f);

    // Widgets that scrolled entirely out of view (or under the header) are hidden so they take no events.
    auto inView = [&](const NUIRect& r) { return r.bottom() > m_viewportRect.y && r.y < m_viewportRect.bottom(); };
    if (m_trimBar) m_trimBar->setVisible(!master && inView(m_trimBar->getBounds()));
    if (m_widthBar) m_widthBar->setVisible(!master && inView(m_widthBar->getBounds()));
    if (m_effectRack) m_effectRack->setVisible(inView(m_rackRect));
    if (m_mainOutputDropdown) setDropdownVisible(m_mainOutputDropdown, !master && inView(m_outputRowRect));
    if (m_ioInputDropdown) setDropdownVisible(m_ioInputDropdown, !master && inView(m_inputRowRect));
    if (m_sendCard) m_sendCard->setVisible(!master && expandedSend() >= 0 && inView(m_sendCard->getBounds()));
}

void UIMixerInspector::updateHeaderCache(const Aestra::ChannelViewModel* channel)
{
    const uint32_t selectedId = channel ? channel->id : 0xFFFFFFFFu;
    const bool identityUnchanged =
        (m_cachedSelectedId == selectedId) &&
        (channel ? (m_cachedName == channel->name &&
                    m_cachedRoute == channel->routeName &&
                    m_cachedMainOutputId == channel->mainOutputId &&
                    m_cachedMasterSendEnabled == channel->masterSendEnabled &&
                    m_cachedSendsCount == channel->sends.size() &&
                    m_cachedInsertsCount == channel->inserts.size() &&
                    m_cachedFxCount == channel->fxCount)
                 : (m_cachedName.empty() && m_cachedRoute.empty()));
    if (identityUnchanged) return;

    m_cachedSelectedId = selectedId;
    m_cachedHeaderTitle.clear();
    m_cachedHeaderSubtitle.clear();
    m_cachedName = channel ? channel->name : std::string();
    m_cachedRoute = channel ? channel->routeName : std::string();
    m_cachedMainOutputId = channel ? channel->mainOutputId : 0xFFFFFFFFu;
    m_cachedMasterSendEnabled = channel ? channel->masterSendEnabled : true;
    m_cachedSendsCount = channel ? channel->sends.size() : 0;
    m_cachedInsertsCount = channel ? channel->inserts.size() : 0;
    m_cachedFxCount = channel ? channel->fxCount : 0;

    if (!channel) {
        m_cachedHeaderTitle = "Inspector";
        return;
    }

    if (channel->id == 0) {
        m_cachedHeaderTitle = Skin::label("MASTER");
        m_cachedHeaderSubtitle = "Output";
        return;
    }

    // Same stable-id numbering as the strip and the routing map. Numbering from
    // the dense list position instead meant the inspector could call the
    // selected channel "Channel 3" while its own strip said "Channel 7".
    const std::string trackLabel = channelFallbackLabel(channel->id);

    m_cachedHeaderTitle = channel->name.empty()
        ? trackLabel
        : channel->name;

    // Subtitle = track label only when title is a custom name (not the track label itself)
    const bool titleIsTrackLabel = (m_cachedHeaderTitle == trackLabel);
    const bool hasSends = !channel->sends.empty();
    m_cachedHeaderSubtitle.clear();
    if (!titleIsTrackLabel) {
        m_cachedHeaderSubtitle = trackLabel;
    }
    if (!channel->masterSendEnabled && channel->mainOutputId != 0) {
        if (!m_cachedHeaderSubtitle.empty()) m_cachedHeaderSubtitle += "  •  ";
        m_cachedHeaderSubtitle += "Bus only";
    }
    if (hasSends) {
        if (!m_cachedHeaderSubtitle.empty()) m_cachedHeaderSubtitle += "  •  ";
        m_cachedHeaderSubtitle += std::to_string(channel->sends.size()) + " send";
        if (channel->sends.size() != 1) {
            m_cachedHeaderSubtitle += "s";
        }
    }

    rebuildInsertRack(channel); // Sync inserts
}

void UIMixerInspector::rebuildInsertRack(const Aestra::ChannelViewModel* channel)
{
    if (!m_effectRack) return;

    if (!channel) {
        // Clear rack
        for (int i = 0; i < EffectChainRack::MAX_SLOTS; ++i) {
             EffectChainRack::EffectSlotInfo info;
             info.isEmpty = true;
             info.name = "Empty";
             m_effectRack->setSlot(i, info);
        }
        return;
    }

    // Sync from ViewModel
    for (size_t i = 0; i < EffectChainRack::MAX_SLOTS; ++i) {
        EffectChainRack::EffectSlotInfo info;
        
        if (i < channel->inserts.size()) {
            const auto& vmInsert = channel->inserts[i];
            
            // Copy pendingRemoval state for visual debugging
            info.pendingRemoval = vmInsert.pendingRemoval;
            
            if (!vmInsert.isEmpty && !vmInsert.pendingRemoval) {
                info.isEmpty = false;
                info.name = vmInsert.name.empty() ? "Plugin" : vmInsert.name;
                info.bypassed = vmInsert.bypassed;
                info.stopped = vmInsert.stopped;
                info.dryWet = vmInsert.mix;
            } else {
                // Mark as empty if actually empty OR if pending removal
                info.isEmpty = true;
                info.name = vmInsert.pendingRemoval ? "Removing..." : "Empty";
            }
        } else {
            info.isEmpty = true;
            info.name = "Empty";
        }
        m_effectRack->setSlot(static_cast<int>(i), info); // repaints only a slot that changed
    }
}

NUIColor UIMixerInspector::destinationColor(uint32_t channelId) const
{
    const auto* target = m_viewModel ? m_viewModel->getChannelById(channelId) : nullptr;
    const uint32_t argb = target && target->trackColorIndex >= 0 ? trackPaintARGB(paletteIndexToARGB(target->trackColorIndex)) : 0xFF808080u;
    return NUIColor(((argb >> 16) & 0xFF) / 255.0f, ((argb >> 8) & 0xFF) / 255.0f, (argb & 0xFF) / 255.0f, 1.0f);
}

void UIMixerInspector::openSend(uint64_t sendId)
{
    m_expandedSendId = sendId;
    m_levelHeld = false;
    if (m_sendCard) removeChild(m_sendCard);
    m_sendCard.reset();
    const auto* channel = m_viewModel ? m_viewModel->getSelectedChannel() : nullptr;
    if (sendId == 0 || !channel) return;
    // A fresh card per send: a level drag still held when its send went away can never move the next one.
    m_sendCard = std::make_shared<UISendCard>();
    const uint32_t cid = channel->id;
    m_sendCard->onPickDestination = [this, cid, sendId](const NUIRect& field) {
        const auto* ch = m_viewModel ? m_viewModel->getChannelById(cid) : nullptr;
        if (!ch) return;
        RoutingDestinationMenu list;
        list.source = cid;
        for (const auto& send : ch->sends)
            if (send.sendId == sendId) list.current = send.targetId;
        list.onPick = [this, cid, sendId](uint32_t target) {
            if (m_viewModel) m_viewModel->setSendDestination(cid, sendId, target);
            repaint();
        };
        showMenu(list.build(*m_viewModel), field);
    };
    m_sendCard->onLevel = [this, cid, sendId](float gain, bool commit) {
        if (!m_viewModel) return;
        const bool dragging = m_viewModel->dragsLevel(cid, sendId);
        if (commit) {
            m_levelHeld = false;
            if (dragging) m_viewModel->setSendLevel(cid, sendId, gain); // else undone meanwhile
        } else if (m_levelHeld && !dragging) {
            m_levelHeld = false;
            m_sendCard->dropLevelDrag(); // undone with the button still down: a further move must not bring it back
        } else {
            m_viewModel->previewSendLevel(cid, sendId, gain);
            m_levelHeld = m_viewModel->dragsLevel(cid, sendId);
        }
    };
    m_sendCard->onTap = [this, cid, sendId](bool post) {
        if (m_viewModel) m_viewModel->setSendPostFader(cid, sendId, post);
    };
    m_sendCard->onKind = [this, cid, sendId](bool sidechain) {
        if (m_viewModel) m_viewModel->setSendSidechainOnly(cid, sendId, sidechain);
    };
    m_sendCard->onRemove = [this, cid, sendId]() {
        // The card stays until the next one opens: this runs inside its own mouse handler.
        m_expandedSendId = 0;
        if (m_viewModel) m_viewModel->removeSend(cid, sendId);
        layoutHitRects();
        repaint();
    };
    addChild(m_sendCard);
}

void UIMixerInspector::showMenu(const std::shared_ptr<NUIContextMenu>& menu, const NUIRect& from)
{
    if (m_menu) m_menu->hide();
    NUIContextMenu::detach(m_menu);
    m_menu = menu;
    NUIContextMenu::attachAndShow(this, m_menu, {from.x, from.bottom() + 4.0f}, from);
}

void UIMixerInspector::openAddSendMenu(const NUIRect& from, bool sidechain)
{
    const auto* channel = m_viewModel ? m_viewModel->getSelectedChannel() : nullptr;
    if (!channel) return;
    const uint32_t cid = channel->id;
    const auto opened = [this, cid]() { // the new send opens, ready to set
        const auto* ch = m_viewModel ? m_viewModel->getChannelById(cid) : nullptr;
        if (ch && ch == m_viewModel->getSelectedChannel() && !ch->sends.empty()) openSend(ch->sends.back().sendId);
        layoutHitRects();
        repaint();
    };
    RoutingDestinationMenu list;
    list.source = cid;
    list.onPick = [this, cid, sidechain, opened](uint32_t target) {
        if (!m_viewModel) return;
        const auto* ch = m_viewModel->getChannelById(cid);
        const size_t before = ch ? ch->sends.size() : 0;
        m_viewModel->addSend(cid, target, sidechain, sidechain ? 1.0f : 0.25f); // -12 dB: headroom for a parallel path
        ch = m_viewModel->getChannelById(cid);
        if (ch && ch->sends.size() > before) opened();
    };
    if (!sidechain && onSendToNewReturn) {
        list.newLabel = "New return";
        list.onNew = [this, cid, opened]() {
            if (onSendToNewReturn && onSendToNewReturn(cid)) opened();
        };
    }
    auto menu = list.build(*m_viewModel);
    if (menu->getItemCount() == 0) {
        auto none = std::make_shared<NUIContextMenuItem>("No other channel to listen to it");
        none->setEnabled(false);
        menu->addItem(none);
    }
    showMenu(menu, from);
}

void UIMixerInspector::onRender(NUIRenderer& renderer)
{
    const auto b = getBounds();
    if (b.isEmpty()) return;

    auto& themeManager = NUIThemeManager::getInstance();
    const auto& th = themeManager.getCurrentTheme();
    // Design Spec, "Panels: inspector": a panel resting on the mixer bed, like a strip: flat, rounded, a soft
    // shadow, no outline.
    if (!Skin::dark()) renderer.fillRect(b, m_bg); // in the new look the card stands on the window itself
    const NUIRect panel{b.x + 4.0f, b.y + 4.0f, std::max(0.0f, b.width - 8.0f), std::max(0.0f, b.height - 8.0f)};
    Depth::restingPanel(renderer, panel, Depth::Radius::medium, th.mixerStripBg);

    const auto* channel = m_viewModel ? m_viewModel->getSelectedChannel() : nullptr;
    updateHeaderCache(channel);
    if (channel) rebuildInsertRack(channel); // keeps the rack in step with automation and backend changes
    computeColumn(channel);

    const NUIColor accent = th.primary;
    const NUIColor muted = th.textMuted;

    if (!channel) {
        const float emptyY = m_viewportRect.y + std::max(24.0f, m_viewportRect.height * 0.22f);
        renderer.drawTextCentered("Select a mixer channel",
                                  {b.x + PAD, emptyY, b.width - PAD * 2.0f, 18.0f}, 12.0f, m_textSecondary);
        renderer.drawTextCentered("to see its inserts, sends and input",
                                  {b.x + PAD, emptyY + 18.0f, b.width - PAD * 2.0f, 14.0f}, 10.0f, muted);
        return;
    }
    const bool master = channel->id == 0;

    // --- Pinned head: the channel's name on its colour (as on the strip), where it goes in quiet text ---------------
    {
        NUIColor plate = th.surfaceRaised;
        if (channel->trackColorIndex >= 0) {
            const uint32_t argb = trackPaintARGB(paletteIndexToARGB(channel->trackColorIndex));
            plate = NUIColor(((argb >> 16) & 0xFF) / 255.0f, ((argb >> 8) & 0xFF) / 255.0f, (argb & 0xFF) / 255.0f, 1.0f);
            if (!Skin::dark()) plate = MixerMinimal::desaturate(plate, MixerMinimal::kTintDesaturate); // the new look keeps track colours clean
            else if (master) plate = NUIColor::lerp(th.backgroundPrimary, th.textPrimary, 0.8f); // bone, as its meter
        }
        // Ink by the plate's own lightness: white on a dark plate, the theme's text on a pale one (a light theme's
        // desaturated lilac master plate made white text vanish; polish pass).
        const float plateLuma = 0.2126f * plate.r + 0.7152f * plate.g + 0.0722f * plate.b;
        const NUIColor ink = channel->trackColorIndex >= 0 && plateLuma < 0.55f ? themeManager.getColor("textOnStatus")
                               : channel->trackColorIndex >= 0 && Skin::dark() ? NUIColor::fromHex(0x0b0b0a)
                                                                                 : themeManager.getColor("textPrimary");
        std::string dest = "Output";
        if (!master) {
            const auto* out = m_viewModel->getChannelById(channel->mainOutputId);
            dest = channel->mainOutputId == 0 || !out ? std::string("Master")
                 : (out->name.empty() ? channelFallbackLabel(out->id) : out->name);
        }
        constexpr float kPlateH = 26.0f;
        constexpr float kFs = 12.0f;
        const float toW = renderer.measureText("to", 11.0f).width + 4.0f + renderer.measureText(dest, 11.0f).width;
        const float maxName = std::max(20.0f, m_headerRect.width - toW - 8.0f - 24.0f);
        const std::string name = fitText(renderer, m_cachedHeaderTitle, kFs, maxName);
        const float plateW = renderer.measureText(name, kFs).width + 24.0f;
        const NUIRect pr{m_headerRect.x, m_headerRect.y + (m_headerRect.height - kPlateH) * 0.5f, plateW, kPlateH};
        renderer.fillRoundedRect(pr, Depth::Radius::button(kPlateH), plate);
        renderer.drawTextCentered(name, pr, kFs, ink);
        const float ty = renderer.labelTop(pr.y + kPlateH * 0.5f, 11.0f, pr.y + kPlateH * 0.5f - 11.0f * 0.62f);
        const float tx = pr.right() + 8.0f;
        renderer.drawText("to", {tx, ty}, 11.0f, muted);
        renderer.drawText(fitText(renderer, dest, 11.0f, std::max(0.0f, m_headerRect.right() - tx - 14.0f)),
                          {tx + renderer.measureText("to", 11.0f).width + 4.0f, ty}, 11.0f, m_textSecondary);
    }

    // --- The scrolling column ---------------------------------------------------------------------------
    renderer.setClipRect(m_viewportRect);

    // Section names are labels; space separates sections, not boxes or rules.
    auto heading = [&](const NUIRect& r, const char* label, int count, bool showCount) {
        const float mid = r.y + r.height * 0.5f, fy = renderer.labelTop(mid, 10.5f, mid - 10.5f * 0.62f);
        renderer.drawText(label, {r.x, fy}, 10.5f, m_textSecondary);
        if (showCount) {
            const float lw = renderer.measureText(label, 10.5f).width;
            renderer.drawText(std::to_string(count), {r.x + lw + 6.0f, renderer.labelTop(mid, 10.0f, fy + 0.5f)}, 10.0f, muted);
        }
    };
    // A quiet row: muted "+ label", the row lights on hover.
    auto quietRow = [&](const NUIRect& r, const char* label, bool hot) {
        if (Skin::dark()) Depth::bed(renderer, r, 8.0f);
        else if (hot) renderer.fillRoundedRect(r, 6.0f, th.surfaceTertiary);
        const NUIColor ink = hot ? th.textPrimary : muted;
        const float cy = r.y + r.height * 0.5f;
        const float px = r.x + 14.0f;
        if (Skin::dark()) {
            Marks::plus(renderer, px, cy, ink);
        } else {
            renderer.drawLine({px - 4.5f, cy}, {px + 4.5f, cy}, 1.5f, ink);
            renderer.drawLine({px, cy - 4.5f}, {px, cy + 4.5f}, 1.5f, ink);
        }
        renderer.drawText(label, {r.x + 26.0f, renderer.labelTop(cy, th.fontSizeS, cy - th.fontSizeS * 0.62f)}, th.fontSizeS, ink);
    };

    if (!master) heading(m_levelHeadRect, "Level", 0, false);

    // OUTPUT
    heading(m_outputHeadRect, "Output", 0, false);
    if (master) {
        renderer.drawText("Hardware output 1/2", {m_outputRowRect.x + 4.0f, m_outputRowRect.y + 7.0f}, 11.0f, m_text);
    }
    {
        // "Routing →": a quiet button, lit on hover.
        const bool hot = m_linkHovered;
        if (Skin::dark()) Depth::key(renderer, m_linkRect, 7.0f, hot);
        else if (hot) renderer.fillRoundedRect(m_linkRect, Depth::Radius::button(m_linkRect.height), th.surfaceTertiary);
        const NUIColor ink = hot ? th.textPrimary : m_textSecondary;
        const float lw = renderer.measureText("Routing", 10.5f).width;
        const float lx = m_linkRect.right() - 10.0f - 12.0f - 4.0f - lw;
        const float cy = m_linkRect.y + m_linkRect.height * 0.5f;
        renderer.drawText("Routing", {lx, renderer.labelTop(cy, 10.5f, cy - 10.5f * 0.62f)}, 10.5f, ink);
        const float ax = lx + lw + 4.0f;
        renderer.drawLine({ax, cy}, {ax + 10.0f, cy}, 1.4f, ink);
        renderer.drawLine({ax + 6.5f, cy - 3.5f}, {ax + 10.0f, cy}, 1.4f, ink);
        renderer.drawLine({ax + 6.5f, cy + 3.5f}, {ax + 10.0f, cy}, 1.4f, ink);
    }

    // FED BY
    if (!m_fedChips.empty()) {
        heading(m_fedHeadRect, "Fed by", static_cast<int>(m_fedChips.size()), true);
        for (const auto& chip : m_fedChips) {
            if (Skin::dark()) Depth::bed(renderer, chip.rect, Depth::Radius::button(chip.rect.height), Depth::Cut::Shallow);
            else renderer.fillRoundedRect(chip.rect, Depth::Radius::button(chip.rect.height), th.surfaceTertiary);
            renderer.fillRoundedRect(NUIRect{chip.rect.x + 7.0f, chip.rect.y + 6.5f, 7.0f, 7.0f}, 3.5f, chip.color);
            renderer.drawText(fitText(renderer, chip.name, 10.0f, chip.rect.width - 24.0f),
                              {chip.rect.x + 18.0f, chip.rect.y + 4.5f}, 10.0f, m_text);
        }
    }

    // INSERTS
    int insertCount = 0;
    for (const auto& ins : channel->inserts) if (!ins.isEmpty && !ins.pendingRemoval) ++insertCount;
    heading(m_insertsHeadRect, "Inserts", insertCount, true);

    // SENDS
    if (!master) {
        heading(m_sendsHeadRect, "Sends", static_cast<int>(channel->sends.size()), true);
        if (!m_warningRect.isEmpty()) {
            renderer.drawText(fitText(renderer, m_viewModel->getRoutingWarning(channel->id), 10.0f, m_warningRect.width),
                              {m_warningRect.x, m_warningRect.y + 2.0f}, 10.0f, themeManager.getColor("warning"));
        }
        // The sends, one line each: destination, level, and how it is tapped.
        const int openSendRow = expandedSend();
        for (size_t i = 0; i < m_sendRowRects.size() && i < channel->sends.size(); ++i) {
            const auto& send = channel->sends[i];
            const auto& r = m_sendRowRects[i];
            const bool open = static_cast<int>(i) == openSendRow;
            if (Skin::dark()) Depth::key(renderer, r, 6.0f, open || static_cast<int>(i) == m_hoveredSendRow);
            else if (open || static_cast<int>(i) == m_hoveredSendRow) {
                renderer.fillRoundedRect(r, 6.0f, open ? th.surfaceRaised : th.surfaceTertiary);
            }
            const float alpha = send.muted ? 0.4f : 1.0f;
            const float cy = r.y + r.height * 0.5f;
            const NUIColor amber = themeManager.getColor("warning");
            if (send.sidechainOnly) {
                renderer.drawLine({r.x + 12.0f, cy - 4.0f}, {r.x + 16.0f, cy}, 1.4f, amber.withAlpha(alpha));
                renderer.drawLine({r.x + 16.0f, cy}, {r.x + 12.0f, cy + 4.0f}, 1.4f, amber.withAlpha(alpha));
                renderer.drawLine({r.x + 12.0f, cy + 4.0f}, {r.x + 8.0f, cy}, 1.4f, amber.withAlpha(alpha));
                renderer.drawLine({r.x + 8.0f, cy}, {r.x + 12.0f, cy - 4.0f}, 1.4f, amber.withAlpha(alpha));
            } else {
                renderer.fillRoundedRect(NUIRect{r.x + 8.0f, cy - 4.0f, 8.0f, 8.0f}, 2.0f, destinationColor(send.targetId).withAlpha(alpha));
            }
            renderer.drawText(fitText(renderer, send.targetName, 11.0f, 64.0f), {r.x + 22.0f, SlotText::slotTextY(renderer, r, 11.0f)}, 11.0f,
                              m_text.withAlpha(alpha));
            const std::string tag = send.sidechainOnly ? "SC" : (send.postFader ? "Post" : "Pre");
            const float tagW = renderer.measureText(tag, 9.0f).width;
            const float db = send.gain > 1e-6f ? 20.0f * std::log10(send.gain) : -90.0f;
            const std::string dbText = send.sidechainOnly ? std::string() : UIMixerSendList::formatLevel(db);
            const float dbW = renderer.measureText(dbText, 10.0f).width;
            renderer.drawText(tag, {r.right() - 8.0f - tagW, SlotText::slotTextY(renderer, r, 9.0f)}, 9.0f, muted.withAlpha(alpha));
            if (!dbText.empty()) renderer.drawText(dbText, {r.right() - 8.0f - tagW - 6.0f - dbW, SlotText::slotTextY(renderer, r, 10.0f)}, 10.0f,
                                                 m_textSecondary.withAlpha(alpha));
            const float barL = r.x + 22.0f + 66.0f;
            const float barR = r.right() - 8.0f - tagW - 6.0f - dbW - 8.0f;
            if (barR - barL > 10.0f) {
                // The shared slider's slot, read-only here (click the row to edit the send).
                const float norm = send.sidechainOnly ? 1.0f : MixerScale::norm(db);
                Depth::sliderSlot(renderer, NUIRect{barL, cy - 8.0f, barR - barL, 16.0f}, norm, 0.0f, !send.muted);
            }
        }

        quietRow(m_addFxRect, "Add a send", m_addHovered || m_addPressed);
        quietRow(m_addSidechainRect, "Add a sidechain", m_addSidechainHovered || m_addSidechainPressed);

        // INPUT
        heading(m_inputHeadRect, "Input", 0, false);
        {
            // Monitor: the segment switch (sunk pill track, the choice on a lit thumb, unchosen labels muted).
            const float cy = m_inputMetaRect.y + m_inputMetaRect.height * 0.5f;
            renderer.drawText("Monitor", {m_inputMetaRect.x, renderer.labelTop(cy, 10.5f, cy - 10.5f * 0.62f)}, 10.5f, m_textSecondary);
            const NUIRect track{m_monitorAutoRect.x - 2.0f, m_monitorAutoRect.y - 2.0f,
                                m_monitorArmedRect.right() - m_monitorAutoRect.x + 4.0f, m_monitorAutoRect.height + 4.0f};
            Depth::bed(renderer, track, Depth::Radius::button(track.height), Depth::Cut::Shallow);
            const bool autoOn = channel->monitored;
            const NUIRect& thumb = autoOn ? m_monitorAutoRect : m_monitorArmedRect;
            Depth::object(renderer, thumb, Depth::Radius::button(thumb.height));
            const char* labels[2] = {"On", "Off"};
            const NUIRect* rects[2] = {&m_monitorAutoRect, &m_monitorArmedRect};
            for (int i = 0; i < 2; ++i) {
                const bool chosen = (i == 0) == autoOn;
                const NUIColor ink = chosen ? th.textPrimary : (m_hoveredMonitor == i ? m_textSecondary : muted);
                renderer.drawTextCentered(fitText(renderer, labels[i], 10.0f, rects[i]->width - 8.0f), *rects[i], 10.0f, ink);
            }
        }
        // The input level: a slim sunk meter.
        Depth::bed(renderer, m_inputMeterRect, 3.0f, Depth::Cut::Slot);
        const float fill = std::clamp(channel->inputPeak, 0.0f, 1.0f) * m_inputMeterRect.width;
        if (fill > 1.0f) {
            const NUIColor c = channel->inputPeak >= 0.95f ? themeManager.getColor("error")
                             : channel->inputPeak >= 0.75f ? themeManager.getColor("warning") : themeManager.getColor("meterSafe");
            renderer.fillRoundedRect(NUIRect{m_inputMeterRect.x, m_inputMeterRect.y, fill, m_inputMeterRect.height}, 3.0f, c);
        }
    }

    // Children inside the clip: the bars, the rack and the send cards.
    if (m_trimBar && m_trimBar->isVisible()) m_trimBar->onRender(renderer);
    if (m_widthBar && m_widthBar->isVisible()) m_widthBar->onRender(renderer);
    if (m_effectRack && m_effectRack->isVisible()) {
        m_effectRack->setOuterClip(m_viewportRect); // the rack nests its clip inside the column's
        m_effectRack->onRender(renderer);
    }
    if (m_sendCard && m_sendCard->isVisible()) m_sendCard->onRender(renderer);
    renderer.clearClipRect();

    // Dropdowns draw their open list outside their own rect, so they render after the clip is gone.
    if (m_mainOutputDropdown && m_mainOutputDropdown->isVisible()) m_mainOutputDropdown->onRender(renderer);
    if (m_ioInputDropdown && m_ioInputDropdown->isVisible()) m_ioInputDropdown->onRender(renderer);
}

void UIMixerInspector::onUpdate(double deltaTime)
{
    if (std::abs(m_targetScrollOffset - m_scrollOffset) > 0.1f) {
        const float ease = 1.0f - std::exp(-static_cast<float>(deltaTime) * 18.0f);
        m_scrollOffset += (m_targetScrollOffset - m_scrollOffset) * ease;
        clampScrollOffsets();
    } else if (std::abs(m_targetScrollOffset - m_scrollOffset) > 0.0f) {
        m_scrollOffset = m_targetScrollOffset;
        clampScrollOffsets();
    }
    
    NUIComponent::onUpdate(deltaTime);

    // Channel block: shown for a channel (the master has neither trim nor width), values follow the model.
    {
        const auto* ch = m_viewModel ? m_viewModel->getSelectedChannel() : nullptr;
        const bool show = ch && ch->id != 0;
        if (m_trimBar) {
            if (show) m_trimBar->setValue(ch->trimDb);
        }
        if (m_widthBar) {
            if (show) m_widthBar->setValue(ch->width);
        }
    }

    // Sync I/O Dropdown
    if (m_ioInputDropdown && m_viewModel) {
        auto* ch = m_viewModel->getSelectedChannel();
        if (ch && ch->id != 0) { // Not for Master

            const auto& inputs = m_viewModel->inputNames;
            const auto& deviceIds = m_viewModel->inputDeviceIds;

            const auto itemCount = m_ioInputDropdown->getItemCount();

            const bool rebuildDropdown =
                itemCount != inputs.size() ||
                m_cachedInputNames != inputs ||
                m_cachedInputDeviceIds != deviceIds;

            if (rebuildDropdown) {
                m_ioInputDropdown->clearItems();
                for (size_t i = 0; i < inputs.size(); ++i) {
                    m_ioInputDropdown->addItem(inputs[i], deviceIds[i]);
                }
                m_cachedInputNames = inputs;
                m_cachedInputDeviceIds = deviceIds;
            }

            const int currentChannelIndex = ch->inputChannelIndex;
            // A value the list does not contain shows as nothing selected; the sync never writes a fallback back.
            int targetIndex = -1;
            for (size_t i = 0; i < deviceIds.size(); ++i) {
                if (deviceIds[i] == currentChannelIndex) {
                    targetIndex = static_cast<int>(i);
                    break;
                }
            }

            if (m_ioInputDropdown->getSelectedIndex() != targetIndex) {
                m_ioInputDropdown->syncSelectedIndex(targetIndex);
            }
        } else {
            setDropdownVisible(m_ioInputDropdown, false);
        }
    }

    if (m_mainOutputDropdown && m_viewModel) {
        auto* ch = m_viewModel->getSelectedChannel();
        if (ch && ch->id != 0) {

            std::vector<std::string> outputNames;
            std::vector<int> outputIds;
            outputNames.push_back("Master");
            outputIds.push_back(0);

            auto available = m_viewModel->getAvailableDestinations(ch->id);
            for (const auto& dest : available) {
                if (dest.id == 0) continue;
                outputNames.push_back(dest.name);
                outputIds.push_back(static_cast<int>(dest.id));
            }

            const auto outputItemCount = m_mainOutputDropdown->getItemCount();

            const bool rebuildDropdown =
                outputItemCount != outputNames.size() ||
                m_cachedOutputNames != outputNames ||
                m_cachedOutputIds != outputIds;

            if (rebuildDropdown) {
                m_mainOutputDropdown->clearItems();
                for (size_t i = 0; i < outputNames.size(); ++i) {
                    m_mainOutputDropdown->addItem(outputNames[i], outputIds[i]);
                }
                m_cachedOutputNames = outputNames;
                m_cachedOutputIds = outputIds;
            }

            const uint32_t currentOutputId = ch->mainOutputId;
            int targetIndex = -1;
            for (size_t i = 0; i < outputIds.size(); ++i) {
                if (static_cast<uint32_t>(outputIds[i]) == currentOutputId) {
                    targetIndex = static_cast<int>(i);
                    break;
                }
            }
            if (m_mainOutputDropdown->getSelectedIndex() != targetIndex) {
                m_mainOutputDropdown->syncSelectedIndex(targetIndex);
            }
        } else {
            setDropdownVisible(m_mainOutputDropdown, false);
        }
    } else {
        setDropdownVisible(m_mainOutputDropdown, false);
    }
}

bool UIMixerInspector::onMouseEvent(const NUIMouseEvent& event)
{
    if (!isVisible() || !isEnabled()) return false;

    const auto b = getBounds();
    
    // Early exit if event is outside our bounds (except for drags that might have started inside)
    if (!b.contains(event.position) && event.button != NUIMouseButton::None) {
        return false;
    }

    if (event.wheelDelta != 0.0f && m_viewportRect.contains(event.position)) {
        m_targetScrollOffset -= event.wheelDelta * kWheelNotchPx;
        clampScrollOffsets();
        repaint();
        return true;
    }

    // 1. Allow children (the send card, EffectChainRack) to handle events
    // We manually iterate children to ensure the EffectRack gets events even if slightly out of bounds
    // (Standard NUIComponent::onMouseEvent transforms coordinates and enforces strict bounds, which was failing here)
    const auto& kids = getChildren();
    for (auto it = kids.rbegin(); it != kids.rend(); ++it) {
        auto& child = *it;
        if (child->isVisible()) {
             // A NEW press only reaches the scrolling column's widgets inside its viewport: a rack row scrolled under
             // the header is clipped from view (InsertRackClipTest) and must not take a press there either. Moves and
             // releases still reach them, so a gesture that started inside finishes (CodeRabbit, #1570).
             if (event.pressed && !m_viewportRect.contains(event.position) && child.get() != m_mainOutputDropdown.get() &&
                 child.get() != m_ioInputDropdown.get())
                 continue;
             // Try to handle event without transforming coordinates (Raw dispatch)
             if (child->onMouseEvent(event)) return true;
        }
    }
    // if (NUIComponent::onMouseEvent(event)) return true; // Disabled standard dispatch

    if (event.button == NUIMouseButton::None) {
        const bool linkHover = m_linkRect.contains(event.position) && m_viewportRect.contains(event.position);
        if (linkHover != m_linkHovered) {
            m_linkHovered = linkHover;
            repaint();
        }
        int rowHover = -1;
        for (size_t i = 0; i < m_sendRowRects.size(); ++i) if (m_sendRowRects[i].contains(event.position) && m_viewportRect.contains(event.position)) rowHover = static_cast<int>(i);
        if (rowHover != m_hoveredSendRow) { m_hoveredSendRow = rowHover; repaint(); }
        const bool inView = m_viewportRect.contains(event.position);
        const int monHover = !inView ? -1 : m_monitorAutoRect.contains(event.position) ? 0
                           : m_monitorArmedRect.contains(event.position) ? 1 : -1;
        const auto seen = [this](const NUIRect& r) { return m_viewportRect.intersects(r) ? r : NUIRect{}; };
        if (inView && m_viewModel && m_viewModel->getSelectedChannel())
            showHints(event, {{seen(m_monitorAutoRect), "Hear the input all the time"},
                              {seen(m_monitorArmedRect), "Hear the input only while the track is armed"},
                              {seen(m_addFxRect), "Send a copy of this channel to another one"},
                              {seen(m_addSidechainRect), "Sidechain\nLets this channel duck or trigger another one"}});
        else hideRemoteTooltip(this);
        if (!inView) // a control scrolled under the header has no hint there
            for (const auto& child : kids)
                if (child != m_mainOutputDropdown && child != m_ioInputDropdown) child->hideHintsWithin();
        if (monHover != m_hoveredMonitor) { m_hoveredMonitor = monHover; repaint(); }
        const bool addHover = (m_viewModel && m_viewModel->getSelectedChannel()) && m_addFxRect.contains(event.position);
        const bool sidechainHover =
            (m_viewModel && m_viewModel->getSelectedChannel()) && m_addSidechainRect.contains(event.position);
        if (addHover != m_addHovered) {
            m_addHovered = addHover;
            repaint();
        }
        if (sidechainHover != m_addSidechainHovered) {
            m_addSidechainHovered = sidechainHover;
            repaint();
        }
        // Consume hover if inside bounds to prevent hover-through to components behind
        return b.contains(event.position);
    }

    if (event.pressed && event.button == NUIMouseButton::Left) {
        for (size_t i = 0; i < m_sendRowRects.size(); ++i) {
            if (m_sendRowRects[i].contains(event.position) && m_viewportRect.contains(event.position)) {
                const auto* ch = m_viewModel ? m_viewModel->getSelectedChannel() : nullptr;
                if (!ch || i >= ch->sends.size()) return true;
                openSend(m_expandedSendId == ch->sends[i].sendId ? 0 : ch->sends[i].sendId);
                layoutHitRects();
                repaint();
                return true;
            }
        }
        const bool onAuto = m_monitorAutoRect.contains(event.position);
        if ((onAuto || m_monitorArmedRect.contains(event.position)) && m_viewportRect.contains(event.position) &&
            m_viewModel && m_viewModel->getSelectedChannel()) {
            auto* ch = m_viewModel->getSelectedChannel();
            // Input monitoring, as the track header's Input Monitoring menu sets it (not the arm state).
            if (ch->id != 0 && ch->monitored != onAuto) {
                ch->monitored = onAuto;
                if (onMonitorEdited) onMonitorEdited(ch->id, onAuto);
                repaint();
            }
            return true;
        }
        if (m_linkRect.contains(event.position) && m_viewportRect.contains(event.position) && m_viewModel &&
            m_viewModel->getSelectedChannel() && onShowRoutingGraph) {
            onShowRoutingGraph(m_viewModel->getSelectedChannel()->id);
            return true;
        }
        if ((m_viewModel && m_viewModel->getSelectedChannel()) && m_viewportRect.contains(event.position) && m_addFxRect.contains(event.position)) {
            m_addPressed = true;
            repaint();
            return true;
        }
        if ((m_viewModel && m_viewModel->getSelectedChannel()) && m_viewportRect.contains(event.position) &&
            m_addSidechainRect.contains(event.position)) {
            m_addSidechainPressed = true;
            repaint();
            return true;
        }
    }

    if (event.released && event.button == NUIMouseButton::Left) {
        if (m_addPressed) {
            m_addPressed = false;
            repaint();
            if (m_addFxRect.contains(event.position)) openAddSendMenu(m_addFxRect, false);
            return true;
        }
        if (m_addSidechainPressed) {
            m_addSidechainPressed = false;
            repaint();
            if (m_addSidechainRect.contains(event.position)) openAddSendMenu(m_addSidechainRect, true);
            return true;
        }
    }

    // Consume events within our visual bounds to prevent clickthrough
    return b.contains(event.position);
}

void UIMixerInspector::setPlatformBridge(NUIPlatformBridge* bridge)
{
    if (m_effectRack) m_effectRack->setPlatformBridge(bridge);
}

} // namespace AestraUI
