// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.

#include "MixerViewModel.h"
#include "Models/AutomationPlaces.h"
#include "Commands/EffectCommands.h"
#include "../AestraCore/include/AestraLog.h"
#include "Commands/RoutingCommands.h"
#include "Commands/SetVolumeCommand.h"
#include "AudioDeviceManager.h"
#include "../App/ServiceLocator.h"
#include "../Core/AestraAudioController.h"
#include "../../AestraUI/Widgets/MixerScale.h"
#include "../../AestraUI/Widgets/TrackColorPalette.h"
#include "Models/AutomationPresence.h"
#include <algorithm>
#include <utility>
#include <cstdio>
#include <unordered_set>
#include <unordered_map>

namespace Aestra {

MixerViewModel::MixerViewModel() {
    // Create master channel
    m_master = std::make_unique<ChannelViewModel>();
    m_master->id = 0;
    m_master->slotIndex = Audio::ChannelSlotMap::MASTER_SLOT_INDEX;
    m_master->name = "MASTER";
    m_master->routeName = "Output";
    m_master->trackColorIndex = 1; // Soft Purple (matches Aestra brand)
}

namespace {
/// Says so when a side is not connected: the track then hears the left one on both sides.
std::string stereoPairName(int left, int available) {
    if (left + 1 >= available && left < available)
        return "Input " + std::to_string(left + 1) + " (" + std::to_string(left + 2) + " not connected)";
    return "Inputs " + std::to_string(left + 1) + "+" + std::to_string(left + 2) + " (stereo)";
}
} // namespace

void MixerViewModel::refreshInputs(const Aestra::Audio::AudioDeviceManager& deviceManager) {
    inputNames.clear();
    inputDeviceIds.clear();
    
    // Add "Auto" and "None" options first.
    inputNames.push_back("Auto");
    inputDeviceIds.push_back(-2);
    inputNames.push_back("None");
    inputDeviceIds.push_back(-1);

    // Get input channel count from current config
    const auto& config = deviceManager.getCurrentConfig();
    int numInputs = config.numInputChannels;

    // Generate channel-based names (Input 1, Input 2, etc.)
    for (int i = 0; i < numInputs; ++i) {
        inputNames.push_back("Input " + std::to_string(i + 1));
        inputDeviceIds.push_back(i); // Channel index
    }
    for (int left = 0; left + 1 < numInputs; left += 2) {
        inputNames.push_back(stereoPairName(left, numInputs));
        inputDeviceIds.push_back(Audio::InputSelection::stereoPair(left));
    }
}

void MixerViewModel::updateMeters(const Audio::MeterSnapshotBuffer& snapshots, double deltaTime) {
    // Update channel meters
    for (auto& channel : m_channels) {
        if (!channel) continue;

        if (auto mc = channel->channel) {
            channel->muted = mc->isMuted();
            channel->soloed = mc->isSoloed();
            // channel->armed = mc->isRecording(); // MixerChannel has no recording state
        }

        const auto snapshot = snapshots.readSnapshot(channel->slotIndex);
        smoothMeterChannel(*channel, snapshot, deltaTime);
    }

    // Update master meter
    if (m_master) {
        const auto snapshot = snapshots.readSnapshot(m_master->slotIndex);
        smoothMeterChannel(*m_master, snapshot, deltaTime);
    }
}

void MixerViewModel::updateInputDiagnostics(const Audio::TrackManager& trackManager, double deltaTime) {
    const float attack = 1.0f - std::exp(static_cast<float>(-deltaTime * 22.0));
    const float release = 1.0f - std::exp(static_cast<float>(-deltaTime * 5.0));
    const int availableInputs = trackManager.getInputChannelCount();

    for (auto& channel : m_channels) {
        if (!channel) continue;

        float targetPeak = 0.0f;
        if (channel->inputChannelIndex == -2) {
            channel->inputSourceName = "Auto";
            for (int i = 0; i < availableInputs; ++i) {
                targetPeak = std::max(targetPeak, trackManager.getInputPeak(i));
            }
        } else if (channel->inputChannelIndex == -1) {
            channel->inputSourceName = "None";
        } else if (Audio::InputSelection::isStereoPair(channel->inputChannelIndex)) {
            const int left = Audio::InputSelection::pairLeft(channel->inputChannelIndex);
            channel->inputSourceName = stereoPairName(left, availableInputs);
            targetPeak = std::max(trackManager.getInputPeak(left), trackManager.getInputPeak(left + 1));
        } else {
            channel->inputSourceName = "Input " + std::to_string(channel->inputChannelIndex + 1);
            targetPeak = trackManager.getInputPeak(channel->inputChannelIndex);
        }

        const float coeff = targetPeak > channel->inputPeak ? attack : release;
        channel->inputPeak += (targetPeak - channel->inputPeak) * coeff;
        channel->inputPeak = std::clamp(channel->inputPeak, 0.0f, 1.0f);
    }
}

void MixerViewModel::setPreviewDuckGain(float gain) {
    setPreviewDuckState(gain, {});
}

void MixerViewModel::setPreviewDuckState(float gain, const std::string& sourceLabel) {
    if (!std::isfinite(gain)) {
        gain = 1.0f;
    }
    m_previewDuckGain = std::clamp(gain, 0.0f, 1.0f);
    m_previewDuckSourceLabel = m_previewDuckGain < 0.995f ? sourceLabel : std::string{};
}

void MixerViewModel::syncSoundsElsewhere(Audio::TrackManager& trackManager) {
    auto elsewhere = Audio::tracksPlayingElsewhere(trackManager);
    for (auto& channel : m_channels) {
        if (!channel) continue;
        const auto it = elsewhere.find(channel->id);
        channel->soundsElsewhere = it == elsewhere.end() ? std::vector<std::string>{} : std::move(it->second.names);
        channel->soundsChannelId = it == elsewhere.end() ? 0 : it->second.first;
    }
}

void MixerViewModel::syncFromEngine(const Audio::TrackManager& trackManager,
                                     const Audio::ChannelSlotMap& slotMap) {
    auto continuousParams = trackManager.getContinuousParams();

    // FD-16: curves address channels by stable mixerChannelId; unassigned (0)
    // matches nothing by construction, so master needs its own lookup below.
    const auto automationPresence = trackManager.getPlaylistModel().withLanes(
        [](const std::vector<Audio::PlaylistLane>& lanes) {
            return Audio::computeAutomationPresence(lanes);
        });

    if (m_master && continuousParams) {
        continuousParams->read(Audio::ChannelSlotMap::MASTER_SLOT_INDEX,
                               m_master->faderGainDb,
                               m_master->pan,
                               m_master->trimDb);
    }

    if (m_master) {
        // Master strip is a plugin host like any other channel (triage
        // 2026-08-14): wire the engine-side Master MixerChannel so the
        // existing insert paths (add/remove/bypass/mix/ordering) work
        // unchanged, and sync its insert slots into the view model. Hoisted
        // out of the continuous-params guard: insert-chain sync does not read
        // continuous params, and gating on them left master unwired (and
        // master inserts silently no-oping) whenever the buffer was absent.
        if (auto* masterChannel = trackManager.getMasterChannel()) {
            m_master->channel = masterChannel;
            if (auto presenceIt = automationPresence.find(masterChannel->getChannelId());
                presenceIt != automationPresence.end()) {
                m_master->automationCurveCount = presenceIt->second.curveCount;
                m_master->automationTargetMask = presenceIt->second.targetMask;
            } else {
                m_master->automationCurveCount = 0;
                m_master->automationTargetMask = 0;
            }
            auto& chain = masterChannel->getEffectChain();
            // The view follows the chain's real slot count (V8-S3): ten until a
            // chain grows, then however many it holds.
            const size_t chainSlots = chain.slotCount();
            if (m_master->inserts.size() != chainSlots) {
                m_master->inserts.resize(chainSlots);
            }
            int fxCount = 0;
            for (size_t i = 0; i < chainSlots; ++i) {
                const auto* slot = chain.getSlot(i);
                auto& vm = m_master->inserts[i];
                const bool hasPlugin = (slot && !slot->isEmpty() && slot->plugin);
                vm.stopped = hasPlugin && slot->plugin->isCrashed();
                if (hasPlugin && slot->plugin->isEditorOpen()) slot->plugin->askOwnBypass(); // it can be clicked in its window
                // The chain is authoritative either way: the engine either
                // confirmed the removal (no plugin) or a plugin occupies the
                // slot again (re-add before confirmation, or a failed
                // removal). Clear the optimistic flag and show the live state.
                vm.pendingRemoval = false;
                if (hasPlugin) {
                    ++fxCount;
                    vm.isEmpty = false;
                    vm.name = slot->plugin->getInfo().name;
                    if (vm.name.empty()) vm.name = "Plugin";
                    // Same optimistic-bypass contract as channel inserts: a UI
                    // bypass toggle is preserved until the engine confirms it,
                    // so the strip does not flicker for one sync cycle.
                    const bool engineBypassed = chain.isSlotOff(i);
                    if (vm.bypassDirty) {
                        if (vm.bypassed == engineBypassed) {
                            vm.bypassDirty = false;
                        }
                    } else {
                        vm.bypassed = engineBypassed;
                    }
                    vm.mix = slot->dryWetMix.load();
                } else {
                    vm.isEmpty = true;
                    vm.name.clear();
                    vm.bypassDirty = false;
                }
            }
            m_master->fxCount = fxCount;
        }
    }

    // Build set of current track IDs for quick lookup
    std::unordered_map<uint32_t, size_t> existingIds;
    
    // NOTE: inputNames is now managed by refreshInputs() from AudioDeviceManager
    // DO NOT overwrite here with trackManager.getInputChannelNames()

    for (size_t i = 0; i < m_channels.size(); ++i) {
        if (m_channels[i]) {
            existingIds[m_channels[i]->id] = i;
        }
    }

    // Collect channel info from engine
    struct ChannelInfo {
        uint32_t id{0};
        std::string name;
        uint32_t color{0};
        uint32_t slot{0};
        Audio::MixerChannel* channel{nullptr};
        bool muted{false};
        bool soloed{false};
        bool armed{false};
        bool monitored{false};
        int fxCount{0};
        int automationCurveCount{0};
        uint32_t automationTargetMask{0};
    };
    std::vector<ChannelInfo> channelInfo;
    auto channels = trackManager.getChannelsSnapshot();
    for (const auto& channel : channels) {
        if (!channel) continue;

        uint32_t id = channel->getChannelId();
        uint32_t slot = slotMap.getSlotIndex(id);
        if (slot != Audio::ChannelSlotMap::INVALID_SLOT) {
            ChannelInfo info;
            info.id = id;
            info.name = channel->getName();
            info.color = channel->getColor();
            info.slot = slot;
            info.channel = channel;
            info.muted = channel->isMuted();
            info.soloed = channel->isSoloed();
            info.armed = channel->isArmed();
            info.monitored = channel->isMonitoringEnabled();
            info.fxCount = static_cast<int>(channel->getEffectChain().getActiveSlotCount());
            if (auto presenceIt = automationPresence.find(id); presenceIt != automationPresence.end()) {
                info.automationCurveCount = presenceIt->second.curveCount;
                info.automationTargetMask = presenceIt->second.targetMask;
            }
            channelInfo.push_back(std::move(info));
        }
    }

    // Rebuild channel list to match tracks
    std::vector<std::unique_ptr<ChannelViewModel>> newChannels;
    newChannels.reserve(channelInfo.size());
    std::unordered_map<uint32_t, std::string> channelInfoById;
    channelInfoById.reserve(channelInfo.size());
    for (const auto& info : channelInfo) {
        channelInfoById[info.id] = info.name;
    }

    auto resolveMainOutputName = [&](uint32_t mainOutputId) -> std::string {
        if (mainOutputId == 0xFFFFFFFFu || mainOutputId == 0u) {
            return "Master";
        }
        auto targetIt = channelInfoById.find(mainOutputId);
        if (targetIt != channelInfoById.end()) {
            return targetIt->second;
        }
        return "Unknown (" + std::to_string(mainOutputId) + ")";
    };

    for (const auto& info : channelInfo) {
        const auto it = existingIds.find(info.id);
        if (it != existingIds.end() && m_channels[it->second]) {
            // Reuse existing channel (preserves meter state)
            auto& existing = m_channels[it->second];
            existing->id = info.id;
            existing->name = info.name;
            existing->slotIndex = info.slot;
            existing->channel = info.channel;
            existing->muted = info.muted;
            existing->soloed = info.soloed;
            existing->armed = info.armed;
            existing->monitored = info.monitored;
            existing->fxCount = info.fxCount;
            existing->automationCurveCount = info.automationCurveCount;
            existing->automationTargetMask = info.automationTargetMask;
            if (auto* mc = info.channel) {
                existing->inputChannelIndex = mc->getInputChannelIndex();
                existing->width = mc->getWidth();
                const uint32_t engineMainOutputId = mc->getMainOutputId();
                existing->mainOutputId = (engineMainOutputId == 0xFFFFFFFFu) ? 0u : engineMainOutputId;
                existing->masterSendEnabled = (engineMainOutputId == 0xFFFFFFFFu);
                existing->routeName = resolveMainOutputName(engineMainOutputId);
            }
            if (continuousParams && info.slot != Audio::ChannelSlotMap::INVALID_SLOT) {
                continuousParams->read(info.slot, existing->faderGainDb, existing->pan, existing->trimDb);
            }
            newChannels.push_back(std::move(existing));
        } else {
            // Create new channel
            auto channel = std::make_unique<ChannelViewModel>();
            channel->id = info.id;
            channel->slotIndex = info.slot;
            channel->channel = info.channel;
            channel->name = info.name;
            // The engine channel's palette index is the persisted source of truth
            // (restored by ProjectSerializer on load). Derive from the RGBA color
            // only when unset, and only then write the derived value back —
            // otherwise a rebuild after load would clobber the saved index.
            const int persistedIndex = info.channel ? info.channel->getTrackColorIndex() : -1;
            if (persistedIndex >= 0 && persistedIndex < AestraUI::PALETTE_SIZE) {
                channel->trackColorIndex = persistedIndex;
            } else {
                channel->trackColorIndex = AestraUI::nearestPaletteIndex(info.color);
                if (channel->trackColorIndex < 0) {
                    channel->trackColorIndex = AestraUI::assignablePaletteIndex(newChannels.size());
                }
                if (channel->channel) {
                    channel->channel->setTrackColorIndex(channel->trackColorIndex);
                }
            }
            channel->muted = info.muted;
            channel->soloed = info.soloed;
            channel->armed = info.armed;
            channel->monitored = info.monitored;
            channel->fxCount = info.fxCount;
            channel->automationCurveCount = info.automationCurveCount;
            channel->automationTargetMask = info.automationTargetMask;
            if (auto* mc = info.channel) {
                channel->inputChannelIndex = mc->getInputChannelIndex();
                channel->width = mc->getWidth();
                const uint32_t engineMainOutputId = mc->getMainOutputId();
                channel->mainOutputId = (engineMainOutputId == 0xFFFFFFFFu) ? 0u : engineMainOutputId;
                channel->masterSendEnabled = (engineMainOutputId == 0xFFFFFFFFu);
                channel->routeName = resolveMainOutputName(engineMainOutputId);
            }
            if (continuousParams && info.slot != Audio::ChannelSlotMap::INVALID_SLOT) {
                continuousParams->read(info.slot, channel->faderGainDb, channel->pan, channel->trimDb);
            }
            newChannels.push_back(std::move(channel));
        }
        
        // Sync Sends from Engine (Persistence Fix)
        if (auto* ch = newChannels.back().get()) {
            if (auto* mc = ch->channel) {
               ch->routingPosition = mc->routingPosition();
               auto engineSends = mc->getSends();
               ch->sends.clear();
               for (const auto& route : engineSends) {
                   ChannelViewModel::SendViewModel uiSend{};
                   // Handle Legacy Master ID
                   if (route.targetChannelId == 0xFFFFFFFF) {
                       uiSend.targetId = 0;
                       uiSend.targetName = "Master";
                   } else {
                       uiSend.targetId = route.targetChannelId;
                       // Try to resolve name from current snapshot info
                       auto targetIt = channelInfoById.find(route.targetChannelId);
                       if (targetIt != channelInfoById.end()) {
                           uiSend.targetName = targetIt->second;
                       } else if (route.targetChannelId == 0) {
                           uiSend.targetName = "Master";
                       } else {
                           uiSend.targetName = "Unknown (" + std::to_string(route.targetChannelId) + ")";
                       }
                   }
                   uiSend.sendId = route.sendId;
                   uiSend.gain = route.gain;
                   uiSend.pan = route.pan;
                   uiSend.postFader = route.postFader;
                   uiSend.muted = route.mute;
                   uiSend.sidechainOnly = route.sidechainOnly;
                   ch->sends.push_back(uiSend);
               }
            }
        }
        
        // Sync Inserts (New)
        if (auto* ch = newChannels.back().get()) {
            if (auto mc = ch->channel) {
                auto& chain = mc->getEffectChain();
                
                // Ensure size matches
                const size_t chainSlots = chain.slotCount();
                if (ch->inserts.size() != chainSlots) {
                    ch->inserts.resize(chainSlots);
                }

                // PRESERVE UI STATE (Fix for Delete Persistence)
                const ChannelViewModel* oldCh = nullptr;
                if (ch->id == 0) {
                     oldCh = m_master.get();
                } else {
                     oldCh = getChannelById(ch->id);
                }

                for (size_t i = 0; i < chainSlots; ++i) {
                    const auto* slot = chain.getSlot(i);
                    auto& vm = ch->inserts[i];

                    // Restore flags from old state
                    if (oldCh && i < oldCh->inserts.size()) {
                        vm.pendingRemoval = oldCh->inserts[i].pendingRemoval;
                        vm.bypassDirty = oldCh->inserts[i].bypassDirty;
                    }

                    const auto* slotptr = slot; // alias for clarity if needed

                    bool hasPlugin = (slot && !slot->isEmpty() && slot->plugin);
                    vm.stopped = hasPlugin && slot->plugin->isCrashed();
                    if (hasPlugin && slot->plugin->isEditorOpen()) slot->plugin->askOwnBypass(); // it can be clicked in its window
                    
                     if (vm.pendingRemoval) {
                          if (!hasPlugin) {
                              // Engine finally removed it
                              vm.pendingRemoval = false;
                              vm.isEmpty = true;
                              vm.name.clear();
                          } else {
                              // A plugin occupied this slot again — either the
                              // user re-added before the engine confirmed the
                              // removal, or the removal failed. The chain is
                              // authoritative: show the live plugin instead of
                              // pinning "Removing..." forever (delete -> re-add
                              // used to leave the insert area stuck red).
                              vm.pendingRemoval = false;
                              vm.isEmpty = false;
                              vm.name = slot->plugin->getInfo().name;
                              if (vm.name.empty()) vm.name = "Plugin";
                              vm.bypassed = chain.isSlotOff(i);
                              vm.mix = slot->dryWetMix.load();
                          }
                    } else {
                        // Normal Sync
                        bool engineBypassed = hasPlugin && chain.isSlotOff(i);
                        float engineMix = hasPlugin ? slot->dryWetMix.load() : 1.0f;

                        if (hasPlugin) {
                             vm.isEmpty = false;
                             vm.name = slot->plugin->getInfo().name;
                             if (vm.name.empty()) vm.name = "Plugin"; 
                        } else {
                             vm.isEmpty = true;
                             vm.name.clear();
                        }

                        // Sync Bypass (Optimistic)
                        if (vm.bypassDirty) {
                            if (vm.bypassed == engineBypassed) {
                                vm.bypassDirty = false; 
                            }
                        } else {
                            vm.bypassed = engineBypassed;
                        }

                        vm.mix = engineMix;
                    }
                }
            }
        }
    }

    m_channels = std::move(newChannels);
    rebuildIdMap();

    // Drop a selection whose channel is gone. Nothing is ever selected for the user (owner, 22 Dec 2026).
    if (m_selectedChannelId >= 0 && !getChannelById(static_cast<uint32_t>(m_selectedChannelId))) {
        m_selectedChannelId = -1;
    }

    // Roles follow the routing: who feeds whom decides what a channel is.
    std::unordered_set<uint32_t> busIds;
    std::unordered_set<uint32_t> returnIds;
    for (const auto& channel : m_channels) {
        if (!channel) continue;
        if (channel->mainOutputId != 0 && channel->mainOutputId != channel->id) busIds.insert(channel->mainOutputId);
        for (const auto& send : channel->sends) {
            if (!send.muted && !send.sidechainOnly) returnIds.insert(send.targetId);
        }
    }
    for (auto& channel : m_channels) {
        if (!channel) continue;
        channel->role = busIds.count(channel->id) ? ChannelViewModel::Role::Bus
                       : returnIds.count(channel->id) ? ChannelViewModel::Role::Return
                                                      : ChannelViewModel::Role::Track;
    }

    // A pair chosen on another interface stays chosen, so the menu has to show it too.
    for (const auto& channel : m_channels) {
        if (!channel || !Audio::InputSelection::isStereoPair(channel->inputChannelIndex)) continue;
        if (std::find(inputDeviceIds.begin(), inputDeviceIds.end(), channel->inputChannelIndex) != inputDeviceIds.end()) continue;
        inputNames.push_back(stereoPairName(Audio::InputSelection::pairLeft(channel->inputChannelIndex), trackManager.getInputChannelCount()));
        inputDeviceIds.push_back(channel->inputChannelIndex);
    }
}

void MixerViewModel::resetPeaks() {
    const auto reset = [](ChannelViewModel& channel) {
        channel.peakSinceResetDb = MixerMath::DB_MIN;
        channel.clipLatchL = false;
        channel.clipLatchR = false;
        channel.suppressClipRelatchL = true;
        channel.suppressClipRelatchR = true;
    };
    for (auto& channel : m_channels) {
        if (channel) reset(*channel);
    }
    if (m_master) reset(*m_master);
}

ChannelViewModel* MixerViewModel::getChannelById(uint32_t id) {
    if (id == 0) return m_master.get();
    auto it = m_idToIndex.find(id);
    if (it == m_idToIndex.end() || it->second >= m_channels.size()) {
        return nullptr;
    }
    ChannelViewModel* ch = m_channels[it->second].get();
    // This list is the last frame's. A track deleted since (undo, Muse) must not be reached through the old pointer.
    if (ch && m_trackManager) ch->channel = m_trackManager->getChannelById(id);
    return ch;
}

const ChannelViewModel* MixerViewModel::getChannelById(uint32_t id) const {
    if (id == 0) return m_master.get();
    auto it = m_idToIndex.find(id);
    if (it == m_idToIndex.end() || it->second >= m_channels.size()) {
        return nullptr;
    }
    return m_channels[it->second].get();
}

ChannelViewModel* MixerViewModel::getSelectedChannel() {
    if (m_selectedChannelId < 0) return nullptr;
    return getChannelById(static_cast<uint32_t>(m_selectedChannelId));
}

const ChannelViewModel* MixerViewModel::getSelectedChannel() const {
    if (m_selectedChannelId < 0) return nullptr;
    return getChannelById(static_cast<uint32_t>(m_selectedChannelId));
}

ChannelViewModel* MixerViewModel::getChannelByIndex(size_t index) {
    if (index >= m_channels.size()) return nullptr;
    return m_channels[index].get();
}

const ChannelViewModel* MixerViewModel::getChannelByIndex(size_t index) const {
    if (index >= m_channels.size()) return nullptr;
    return m_channels[index].get();
}

void MixerViewModel::clearClipLatch(uint32_t id) {
    auto* channel = getChannelById(id);
    if (channel) {
        channel->clipLatchL = false;
        channel->clipLatchR = false;
        channel->suppressClipRelatchL = true;
        channel->suppressClipRelatchR = true;
    }
}

void MixerViewModel::clearMasterClipLatch() {
    if (m_master) {
        m_master->clipLatchL = false;
        m_master->clipLatchR = false;
        m_master->suppressClipRelatchL = true;
        m_master->suppressClipRelatchR = true;
    }
}

void MixerViewModel::rebuildIdMap() {
    m_idToIndex.clear();
    for (size_t i = 0; i < m_channels.size(); ++i) {
        if (m_channels[i]) {
            m_idToIndex[m_channels[i]->id] = i;
        }
    }
}


void MixerViewModel::smoothMeterChannel(ChannelViewModel& channel,
                                        const Audio::MeterSnapshotBuffer::MeterReadout& snapshot,
                                        double deltaTime) {
    auto sanitizeLinear = [](float value) -> float {
        if (!std::isfinite(value)) return 0.0f;
        return std::clamp(value, 0.0f, 4.0f);
    };
    auto sanitizeDb = [](float value) -> float {
        if (!std::isfinite(value)) return MixerMath::DB_MIN;
        return std::clamp(value, MixerMath::DB_MIN, 12.0f);
    };
    constexpr float CLIP_RELEASE_THRESHOLD = 0.999f;

    // Convert LINEAR to dB (UI mapping is log-space).
    const float peakLinearL = sanitizeLinear(snapshot.peakL);
    const float peakLinearR = sanitizeLinear(snapshot.peakR);
    const float peakDbL = sanitizeDb(MixerMath::linearToDb(peakLinearL));
    const float peakDbR = sanitizeDb(MixerMath::linearToDb(peakLinearR));
    const float energyDbL = sanitizeDb(MixerMath::linearToDb(sanitizeLinear(snapshot.rmsL)));
    const float energyDbR = sanitizeDb(MixerMath::linearToDb(sanitizeLinear(snapshot.rmsR)));
    const float lowDbL = sanitizeDb(MixerMath::linearToDb(sanitizeLinear(snapshot.lowL)));
    const float lowDbR = sanitizeDb(MixerMath::linearToDb(sanitizeLinear(snapshot.lowR)));

    auto smoothDb = [&](float current, float target, float attackMs, float releaseMs) -> float {
        current = sanitizeDb(current);
        target = sanitizeDb(target);
        const float ms = static_cast<float>(deltaTime * 1000.0);
        const float tau = (target > current) ? attackMs : releaseMs;
        const float coeff = 1.0f - std::exp(-ms / std::max(1e-3f, tau));
        return sanitizeDb(current + (target - current) * coeff);
    };

    // Analysis envelopes (never drawn directly).
    channel.envPeakL = smoothDb(channel.envPeakL, peakDbL, PEAK_ATTACK_MS, PEAK_RELEASE_MS);
    channel.envPeakR = smoothDb(channel.envPeakR, peakDbR, PEAK_ATTACK_MS, PEAK_RELEASE_MS);
    channel.envEnergyL = smoothDb(channel.envEnergyL, energyDbL, ENERGY_ATTACK_MS, ENERGY_RELEASE_MS);
    channel.envEnergyR = smoothDb(channel.envEnergyR, energyDbR, ENERGY_ATTACK_MS, ENERGY_RELEASE_MS);
    channel.envLowEnergyL = smoothDb(channel.envLowEnergyL, lowDbL, LOW_ATTACK_MS, LOW_RELEASE_MS);
    channel.envLowEnergyR = smoothDb(channel.envLowEnergyR, lowDbR, LOW_ATTACK_MS, LOW_RELEASE_MS);

    // Perceptual mapping (Musical meters are interpretive, not purely peak).
    auto computeMusicalDb = [&](float peakEnvDb, float energyEnvDb, float lowEnvDb) -> float {
        // Transient strength: how much peak stands above energy (in dB).
        const float transientDb = std::max(0.0f, peakEnvDb - energyEnvDb);
        float peakWeight = std::clamp(transientDb / 12.0f, 0.0f, 1.0f);

        // Bass-heavy material shouldn't visually "spike" like transients.
        const float bassProximity = std::clamp((lowEnvDb - (energyEnvDb - 6.0f)) / 12.0f, 0.0f, 1.0f);
        peakWeight *= (1.0f - 0.65f * bassProximity);

        return energyEnvDb + peakWeight * (peakEnvDb - energyEnvDb);
    };

    // Dual-Bar Metering (Ableton Style):
    // 1. Peak Bar (Fast/Technical): Targets pure peak envelope.
    channel.smoothedPeakL = smoothDb(channel.smoothedPeakL, channel.envPeakL, DISPLAY_ATTACK_MS, DISPLAY_RELEASE_MS);
    
    // Correlation and LUFS (already computed/smoothed in audio engine)
    channel.correlation = std::isfinite(snapshot.correlation) ? std::clamp(snapshot.correlation, -1.0f, 1.0f) : 0.0f;
    channel.sidechainPeak = sanitizeLinear(snapshot.sidechainPeak);
    channel.integratedLufs = std::isfinite(snapshot.integratedLufs)
                                 ? std::clamp(snapshot.integratedLufs, -144.0f, 12.0f)
                                 : -144.0f;
    const auto clampLufs = [](float v) { return std::isfinite(v) ? std::clamp(v, -144.0f, 12.0f) : -144.0f; };
    channel.momentaryLufs = clampLufs(snapshot.momentaryLufs);
    channel.shortTermLufs = clampLufs(snapshot.shortTermLufs);
    const float truePeakLinear = std::max(sanitizeLinear(snapshot.truePeakL), sanitizeLinear(snapshot.truePeakR));
    channel.truePeakDb = truePeakLinear > 1e-7f ? 20.0f * std::log10(truePeakLinear) : -144.0f;
    
    channel.smoothedPeakR = smoothDb(channel.smoothedPeakR, channel.envPeakR, DISPLAY_ATTACK_MS, DISPLAY_RELEASE_MS);

    // 2. RMS Bar (Average/Body): Targets energy envelope.
    channel.smoothedRmsL = smoothDb(channel.smoothedRmsL, channel.envEnergyL, ENERGY_ATTACK_MS, ENERGY_RELEASE_MS);
    channel.smoothedRmsR = smoothDb(channel.smoothedRmsR, channel.envEnergyR, ENERGY_ATTACK_MS, ENERGY_RELEASE_MS);

    channel.smoothedPeakL = std::max(channel.smoothedPeakL, MixerMath::DB_MIN);
    channel.smoothedPeakR = std::max(channel.smoothedPeakR, MixerMath::DB_MIN);
    channel.smoothedRmsL = std::max(channel.smoothedRmsL, MixerMath::DB_MIN);
    channel.smoothedRmsR = std::max(channel.smoothedRmsR, MixerMath::DB_MIN);

    channel.smoothedPeakL = std::max(channel.smoothedPeakL, MixerMath::DB_MIN);
    channel.smoothedPeakR = std::max(channel.smoothedPeakR, MixerMath::DB_MIN);

    channel.peakSinceResetDb = std::max({channel.peakSinceResetDb, peakDbL, peakDbR});

    // Peak hold uses true peak (for gain-staging confidence): holds 1.5 s, then falls 20 dB/s (Design Spec, Mixer).
    AestraUI::MixerScale::stepPeakHold(channel.peakHoldL, channel.peakHoldTimerL, peakDbL, deltaTime);
    AestraUI::MixerScale::stepPeakHold(channel.peakHoldR, channel.peakHoldTimerR, peakDbR, deltaTime);

    // Clip latch:
    // - user clear suppresses immediate re-latch while the same continuous clip is still active
    // - once clip drops out, the next distinct clip event can latch again
    if (peakLinearL < CLIP_RELEASE_THRESHOLD) {
        channel.suppressClipRelatchL = false;
    } else if (!channel.suppressClipRelatchL) {
        channel.clipLatchL = true;
    }

    if (peakLinearR < CLIP_RELEASE_THRESHOLD) {
        channel.suppressClipRelatchR = false;
    } else if (!channel.suppressClipRelatchR) {
        channel.clipLatchR = true;
    }
}

std::vector<MixerViewModel::Destination> MixerViewModel::getAvailableDestinations(uint32_t excludeId) const
{
    std::vector<Destination> dests;
    
    // Always add Master if we aren't Master
    if (excludeId != 0) {
        dests.push_back({0, "Master"});
    }

    // Add other channels (e.g. Buses/Returns/Tracks)
    // Note: In a real matrix, might filter to only Buses, but Aestra allows Track-to-Track sends.
    for (const auto& ch : m_channels) {
        if (!ch) continue;
        if (ch->id == excludeId) continue;
        if (ch->id == 0) continue; // Handled above
        if (!canRouteTo(excludeId, ch->id)) continue;

        dests.push_back({ch->id, ch->name});
    }

    return dests;
}

void MixerViewModel::addSend(uint32_t channelId, uint32_t targetId, bool sidechainOnly, float gain) {
    auto* ch = getChannelById(channelId);
    if (!ch) return;
    if (targetId == 0) {
        m_blockedRoutingWarnings[channelId] = "Sends to master are not allowed";
        return;
    }
    if (!canRouteTo(channelId, targetId)) {
        m_blockedRoutingWarnings[channelId] = "Routing loop blocked";
        return;
    }

    ChannelViewModel::SendViewModel send{};
    send.targetId = targetId;
    if (auto* target = getChannelById(targetId)) {
        send.targetName = target->name.empty() ? "Bus" : target->name;
    } else if (targetId == 0) {
        send.targetName = "Master";
    } else {
        send.targetName = "Unknown";
    }
    send.gain = gain;
    send.sidechainOnly = sidechainOnly;
    ch->sends.push_back(send);

    if (auto mc = ch->channel) {
        Audio::AudioRoute route{};
        route.targetChannelId = (targetId == 0) ? 0xFFFFFFFFu : targetId;
        route.gain = gain;
        route.sidechainOnly = sidechainOnly;
        if (m_commandHistory && m_trackManager) {
            m_commandHistory->pushAndExecute(std::make_shared<Audio::AddSendCommand>(*m_trackManager, channelId, route));
        } else {
            mc->addSend(route);
        }
        refreshLocalSendId(ch, mc);
        graphDirty.emit();
        projectModified.emit();
    }
    m_blockedRoutingWarnings.erase(channelId);
}

void MixerViewModel::toggleMute(uint32_t channelId) {
    auto* ch = getChannelById(channelId);
    if (!ch || !ch->channel) return;
    bool newMute = !ch->channel->isMuted();
    ch->channel->setMute(newMute);
    ch->muted = newMute;
    graphDirty.emit();
    projectModified.emit();
}

void MixerViewModel::toggleSolo(uint32_t channelId) {
    auto* ch = getChannelById(channelId);
    if (!ch || !ch->channel) return;
    bool newSolo = !ch->channel->isSoloed();
    ch->channel->setSolo(newSolo);
    ch->soloed = newSolo;
    graphDirty.emit();
    projectModified.emit();
}

void MixerViewModel::removeSend(uint32_t channelId, uint64_t sendId) {
    auto* ch = getChannelById(channelId);
    if (!ch) return;
    const int localIndex = findLocalSendIndex(*ch, sendId);
    if (localIndex < 0) return;

    // Update Local Model
    ch->sends.erase(ch->sends.begin() + localIndex);

    // Update Engine through the command seam (undoable, identity-stable)
    if (auto mc = ch->channel) {
        if (m_commandHistory && m_trackManager) {
            m_commandHistory->pushAndExecute(
                std::make_shared<Audio::RemoveSendCommand>(*m_trackManager, channelId, sendId));
        } else {
            mc->removeSend(sendId);
        }

        graphDirty.emit();
        projectModified.emit();
    }
}

namespace {
float faderVolume(float db) { return db <= -90.0f ? 0.0f : std::pow(10.0f, db / 20.0f); }
/// The same level, give or take what a trip through decibels costs. Silence is only the same as silence.
bool sameLevel(float a, float b) { return a == b || (a > 0.0f && b > 0.0f && std::abs(a - b) <= 1e-4f * std::max(a, b)); }
} // namespace

void MixerViewModel::previewSendLevel(uint32_t channelId, uint64_t sendId, float linearGain) {
    auto* ch = getChannelById(channelId);
    if (!ch || !ch->channel) return;
    const int localIndex = findLocalSendIndex(*ch, sendId);
    Audio::AudioRoute route;
    if (localIndex < 0 || !tryGetEngineRoute(ch->channel, sendId, route)) return;
    if (!m_sendDrag || m_sendDrag->channelId != channelId || m_sendDrag->sendId != sendId)
        m_sendDrag = SendDrag{channelId, sendId, route.gain};
    route.gain = std::isfinite(linearGain) ? std::clamp(linearGain, 0.0f, 4.0f) : 0.0f;
    ch->sends[static_cast<size_t>(localIndex)].gain = route.gain;
    ch->channel->setSend(sendId, route);
    graphDirty.emit();
}

void MixerViewModel::arrangeRouting(const std::vector<RoutingPlacement>& boxes) {
    for (const auto& [id, at] : boxes) {
        auto* ch = getChannelById(id);
        if (!ch || !ch->channel) continue;
        ch->channel->setRoutingPosition(at);
        ch->routingPosition = at;
    }
    if (!boxes.empty()) projectModified.emit();
}

void MixerViewModel::setSendLevel(uint32_t channelId, uint64_t sendId, float linearGain) {
    auto* ch = getChannelById(channelId);
    // The end of a drag: the undo step goes back to where the drag began, not to its last preview.
    const auto drag = std::exchange(m_sendDrag, std::nullopt);
    if (!ch) return;
    const int localIndex = findLocalSendIndex(*ch, sendId);
    if (localIndex < 0) return;

    linearGain = std::isfinite(linearGain) ? std::clamp(linearGain, 0.0f, 4.0f) : 0.0f;
    ch->sends[static_cast<size_t>(localIndex)].gain = linearGain;

    // Update Engine through the command seam (undoable)
    if (auto mc = ch->channel) {
        Audio::AudioRoute route;
        if (!tryGetEngineRoute(mc, sendId, route)) {
            return;
        }
        if (drag && drag->channelId == channelId && drag->sendId == sendId) {
            route.gain = drag->startGain;
            mc->setSend(sendId, route);
        }
        if (sameLevel(route.gain, linearGain)) { // put back where it was (Escape): not an edit, so redo stays
            ch->sends[static_cast<size_t>(localIndex)].gain = route.gain;
            graphDirty.emit();
            if (drag) copyAgain();
            return;
        }
        route.gain = linearGain;
        if (m_commandHistory && m_trackManager) {
            m_commandHistory->pushAndExecute(
                std::make_shared<Audio::EditSendCommand>(*m_trackManager, channelId, sendId, route));
        } else {
            mc->setSend(sendId, route);
        }
        graphDirty.emit();
        projectModified.emit();
    }
}

void MixerViewModel::dropDrags() {
    if (m_commandHistory && !m_commandHistory->canRedo()) return;
    cancelSendLevel();
    cancelFader();
}

void MixerViewModel::copyAgain() {
    if (m_trackManager && m_trackManager->isModified()) projectModified.emit();
}

void MixerViewModel::settleDrags(bool goOn) {
    if (const auto drag = m_sendDrag) {
        float level = drag->startGain;
        if (const auto* ch = getChannelById(drag->channelId))
            for (const auto& send : ch->sends)
                if (send.sendId == drag->sendId) level = send.gain;
        setSendLevel(drag->channelId, drag->sendId, level);
        if (goOn) previewSendLevel(drag->channelId, drag->sendId, level);
    }
    if (const auto drag = m_faderDrag) {
        const auto* ch = getChannelById(drag->channelId);
        const float db = ch ? ch->faderGainDb : 0.0f;
        setFader(drag->channelId, db); // a strip that has gone only drops the drag
        if (goOn) previewFader(drag->channelId, db);
    }
}

void MixerViewModel::showFader(ChannelViewModel& ch, float db) {
    ch.faderGainDb = db;
    if (!m_trackManager) return;
    if (const auto live = m_trackManager->getContinuousParams()) live->setFaderDb(ch.slotIndex, db); // the strips read this
}

void MixerViewModel::previewFader(uint32_t channelId, float db) {
    auto* ch = getChannelById(channelId);
    if (!ch || !ch->channel || !std::isfinite(db)) return;
    if (!m_faderDrag || m_faderDrag->channelId != channelId) m_faderDrag = FaderDrag{channelId, ch->channel->getVolume()};
    db = std::clamp(db, -90.0f, 6.0f);
    ch->channel->setVolume(faderVolume(db));
    showFader(*ch, db);
    graphDirty.emit();
}

void MixerViewModel::cancelFader() {
    const auto drag = std::exchange(m_faderDrag, std::nullopt);
    auto* ch = drag ? getChannelById(drag->channelId) : nullptr;
    if (!ch || !ch->channel) return;
    ch->channel->setVolume(drag->startVolume); // exactly: a project may hold a level below the fader's own range
    showFader(*ch, drag->startVolume > 0.0f ? std::clamp(20.0f * std::log10(drag->startVolume), -90.0f, 6.0f) : -90.0f);
    graphDirty.emit();
    copyAgain();
}

void MixerViewModel::setFader(uint32_t channelId, float db) {
    const auto drag = std::exchange(m_faderDrag, std::nullopt);
    auto* ch = getChannelById(channelId);
    if (!ch || !ch->channel || !std::isfinite(db)) return;
    auto* mc = ch->channel;
    db = std::clamp(db, -90.0f, 6.0f);
    if (drag && drag->channelId == channelId) mc->setVolume(drag->startVolume);
    showFader(*ch, db);
    const float volume = faderVolume(db);
    if (!sameLevel(volume, mc->getVolume())) {
        if (m_commandHistory && m_trackManager)
            m_commandHistory->pushAndExecute(std::make_shared<Audio::SetVolumeCommand>(*m_trackManager, *mc, volume));
        else
            mc->setVolume(volume);
        projectModified.emit();
    } else if (drag) {
        copyAgain();
    }
    graphDirty.emit();
}

void MixerViewModel::setSendDestination(uint32_t channelId, uint64_t sendId, uint32_t targetId) {
    auto* ch = getChannelById(channelId);
    if (!ch) return;
    const int localIndex = findLocalSendIndex(*ch, sendId);
    if (localIndex < 0) return;
    if (targetId == 0) {
        m_blockedRoutingWarnings[channelId] = "Sends to master are not allowed";
        return;
    }
    if (!canRouteTo(channelId, targetId)) {
        m_blockedRoutingWarnings[channelId] = "Routing loop blocked";
        return;
    }

    ch->sends[static_cast<size_t>(localIndex)].targetId = targetId;
    m_blockedRoutingWarnings.erase(channelId);
    
    // Resolve name
    if (targetId == 0) {
        ch->sends[static_cast<size_t>(localIndex)].targetName = "Master";
    } else {
        auto* target = getChannelById(targetId);
        ch->sends[static_cast<size_t>(localIndex)].targetName = target ? target->name : "Unknown";
    }

    // Update Engine through the command seam (undoable, validated)
    if (auto mc = ch->channel) {
        // Normalize 0 to 0xFFFFFFFF for engine master
        const uint32_t engineId = (targetId == 0) ? 0xFFFFFFFFu : targetId;
        Audio::AudioRoute route;
        if (!tryGetEngineRoute(mc, sendId, route)) {
            return;
        }
        route.targetChannelId = engineId;
        if (m_commandHistory && m_trackManager) {
            m_commandHistory->pushAndExecute(
                std::make_shared<Audio::EditSendCommand>(*m_trackManager, channelId, sendId, route));
        } else {
            mc->setSend(sendId, route);
        }

        graphDirty.emit();
        projectModified.emit();
    }
}

void MixerViewModel::setSendPostFader(uint32_t channelId, uint64_t sendId, bool postFader) {
    auto* ch = getChannelById(channelId);
    if (!ch) return;
    const int localIndex = findLocalSendIndex(*ch, sendId);
    if (localIndex < 0) return;

    ch->sends[static_cast<size_t>(localIndex)].postFader = postFader;

    if (auto mc = ch->channel) {
        Audio::AudioRoute route;
        if (!tryGetEngineRoute(mc, sendId, route)) {
            return;
        }
        route.postFader = postFader;
        if (m_commandHistory && m_trackManager) {
            m_commandHistory->pushAndExecute(
                std::make_shared<Audio::EditSendCommand>(*m_trackManager, channelId, sendId, route));
        } else {
            mc->setSend(sendId, route);
        }
        graphDirty.emit();
        projectModified.emit();
    }
}

void MixerViewModel::setSendSidechainOnly(uint32_t channelId, uint64_t sendId, bool sidechainOnly) {
    auto* ch = getChannelById(channelId);
    if (!ch) return;
    const int localIndex = findLocalSendIndex(*ch, sendId);
    if (localIndex < 0) return;

    ch->sends[static_cast<size_t>(localIndex)].sidechainOnly = sidechainOnly;

    if (auto mc = ch->channel) {
        Audio::AudioRoute route;
        if (!tryGetEngineRoute(mc, sendId, route)) {
            return;
        }
        route.sidechainOnly = sidechainOnly;
        if (m_commandHistory && m_trackManager) {
            m_commandHistory->pushAndExecute(
                std::make_shared<Audio::EditSendCommand>(*m_trackManager, channelId, sendId, route));
        } else {
            mc->setSend(sendId, route);
        }
        graphDirty.emit();
        projectModified.emit();
    }
}

void MixerViewModel::setMainOutputDestination(uint32_t channelId, uint32_t targetId) {
    auto* ch = getChannelById(channelId);
    if (!ch || ch->id == 0) return;
    if (!canRouteTo(channelId, targetId)) {
        m_blockedRoutingWarnings[channelId] = "Routing loop blocked";
        return;
    }
    // The inspector's refresh re-selects the current route in its Output menu, which calls this.
    // Re-selecting what is already set is not an edit: recording it as "Reroute Track" cleared the
    // redo history (undo a new track, then nothing to redo) and marked a fresh project unsaved
    // (QA-013, QA-015).
    if (ch->mainOutputId == targetId && ch->masterSendEnabled == (targetId == 0)) {
        m_blockedRoutingWarnings.erase(channelId);
        return;
    }

    ch->mainOutputId = targetId;
    ch->masterSendEnabled = (targetId == 0);
    m_blockedRoutingWarnings.erase(channelId);
    ch->routeName = (targetId == 0) ? "Master" : "Unknown";

    if (targetId != 0) {
        if (auto* target = getChannelById(targetId)) {
            ch->routeName = target->name;
        } else {
            ch->routeName = "Unknown (" + std::to_string(targetId) + ")";
        }
    }

    if (auto mc = ch->channel) {
        const uint32_t engineId = (targetId == 0) ? 0xFFFFFFFFu : targetId;
        if (m_commandHistory && m_trackManager) {
            m_commandHistory->pushAndExecute(
                std::make_shared<Audio::SetMainOutputCommand>(*m_trackManager, channelId, engineId));
        } else {
            mc->setMainOutputId(engineId);
        }
        graphDirty.emit();
        projectModified.emit();
    }
}


// Returns the engine-side route for a sendId, or false when the engine no
// longer holds it (undo/redo or a rejected command can leave the local
// mirror ahead of the engine). Callers must never index getSends() with an
// unchecked findSendIndex result.
bool MixerViewModel::tryGetEngineRoute(const Audio::MixerChannel* mc, uint64_t sendId, Audio::AudioRoute& out) const {
    if (!mc || sendId == 0) {
        return false;
    }
    const int engineIndex = mc->findSendIndex(sendId);
    if (engineIndex < 0) {
        return false;
    }
    out = mc->getSends()[static_cast<size_t>(engineIndex)];
    return true;
}

int MixerViewModel::findLocalSendIndex(const ChannelViewModel& ch, uint64_t sendId) const {
    for (size_t i = 0; i < ch.sends.size(); ++i) {
        if (ch.sends[i].sendId == sendId) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void MixerViewModel::refreshLocalSendId(ChannelViewModel* ch, const Audio::MixerChannel* mc) {
    if (!ch || !mc) {
        return;
    }
    const auto engineSends = mc->getSends();
    if (engineSends.empty()) {
        return;
    }
    // Match by identity, not position: the local entry that still has no id
    // is the one the command just created. A rejected command leaves the
    // engine list unchanged, so the mirror below also pops the phantom.
    for (auto& local : ch->sends) {
        if (local.sendId == 0) {
            local.sendId = engineSends.back().sendId;
            break;
        }
    }
    if (ch->sends.size() > engineSends.size()) {
        // The command was rejected (cycle/master) after the local push: drop
        // the phantom so the mirror never outlives the engine.
        ch->sends.resize(engineSends.size());
    }
}

std::string MixerViewModel::getRoutingWarning(uint32_t channelId) const {
    const auto* ch = getChannelById(channelId);
    if (!ch || ch->id == 0) return {};
    auto blockedIt = m_blockedRoutingWarnings.find(channelId);
    if (blockedIt != m_blockedRoutingWarnings.end()) {
        return blockedIt->second;
    }

    std::unordered_map<uint32_t, int> audibleRouteCounts;
    auto addAudibleTarget = [&](uint32_t targetId) {
        audibleRouteCounts[targetId] += 1;
    };

    const uint32_t mainTarget = (ch->masterSendEnabled || ch->mainOutputId == 0) ? 0u : ch->mainOutputId;
    addAudibleTarget(mainTarget);

    for (const auto& send : ch->sends) {
        if (send.muted || send.sidechainOnly) continue;
        addAudibleTarget(send.targetId);
    }

    int duplicateDestinations = 0;
    for (const auto& entry : audibleRouteCounts) {
        if (entry.second > 1) {
            duplicateDestinations++;
        }
    }

    if (duplicateDestinations <= 0) return {};
    if (duplicateDestinations == 1) return "Duplicate audible route";
    return std::to_string(duplicateDestinations) + " duplicate audible routes";
}

bool MixerViewModel::canRouteTo(uint32_t sourceId, uint32_t targetId) const {
    // Routing Contract D1: TrackManager is the single validation authority.
    if (m_trackManager) {
        return m_trackManager->canRouteTo(sourceId, targetId);
    }
    // Degraded path (no TrackManager wired): VM-local topology check.
    return !routeWouldCreateCycle(sourceId, targetId);
}

bool MixerViewModel::routeWouldCreateCycle(uint32_t sourceId, uint32_t targetId) const {
    if (sourceId == 0 || targetId == 0) return false;
    if (sourceId == targetId) return true;
    return hasRoutePath(targetId, sourceId);
}

bool MixerViewModel::hasRoutePath(uint32_t fromId, uint32_t targetId) const {
    if (fromId == 0 || targetId == 0) return false;

    std::vector<uint32_t> stack{fromId};
    std::unordered_map<uint32_t, bool> visited;

    while (!stack.empty()) {
        const uint32_t currentId = stack.back();
        stack.pop_back();

        if (currentId == targetId) {
            return true;
        }
        if (visited[currentId]) {
            continue;
        }
        visited[currentId] = true;

        const auto* ch = getChannelById(currentId);
        if (!ch) {
            continue;
        }

        if (!ch->masterSendEnabled && ch->mainOutputId != 0 && !visited[ch->mainOutputId]) {
            stack.push_back(ch->mainOutputId);
        }

        for (const auto& send : ch->sends) {
            if (send.targetId == 0 || visited[send.targetId]) {
                continue;
            }
            stack.push_back(send.targetId);
        }
    }

    return false;
}



void MixerViewModel::setInsertBypass(uint32_t channelId, int slotIndex, bool bypassed) {
    auto* ch = getChannelById(channelId);
    if (!ch || slotIndex < 0 || slotIndex >= static_cast<int>(ch->inserts.size())) return;

    // Update Local
    ch->inserts[slotIndex].bypassed = bypassed;
    ch->inserts[slotIndex].bypassDirty = true; // Mark as pending sync

    // Update Engine
    if (auto mc = ch->channel) {
        if (m_trackManager && m_commandHistory) {
            m_commandHistory->pushAndExecute(std::make_shared<Audio::SetEffectBypassCommand>(
                *m_trackManager, *mc, static_cast<size_t>(slotIndex), bypassed));
        } else {
            mc->getEffectChain().switchSlot(static_cast<size_t>(slotIndex), bypassed);
        }
        graphDirty.emit();
        projectModified.emit();
    }
}

void MixerViewModel::setInsertMix(uint32_t channelId, int slotIndex, float mix) {
    auto* ch = getChannelById(channelId);
    if (!ch || slotIndex < 0 || slotIndex >= static_cast<int>(ch->inserts.size())) return;

    // Update Local
    ch->inserts[slotIndex].mix = mix;

    // Update Engine
    if (auto mc = ch->channel) {
        auto& chain = mc->getEffectChain();
        if (!m_mixDrag || m_mixDrag->channelId != channelId || m_mixDrag->slot != slotIndex) {
            finishInsertMix();
            m_mixDrag = MixDrag{channelId, slotIndex, chain.getSlotDryWetMix(static_cast<size_t>(slotIndex))};
        }
        chain.setSlotDryWetMix(slotIndex, mix);
        graphDirty.emit();
         // Often mix changes don't need project dirty flag every frame, 
         // but for now we can trigger it or handle throttling elsewhere.
    }
}

void MixerViewModel::finishInsertMix() {
    const auto drag = std::exchange(m_mixDrag, std::nullopt);
    auto* ch = drag ? getChannelById(drag->channelId) : nullptr;
    if (!ch || !ch->channel || !m_commandHistory || !m_trackManager) return;
    const auto slot = static_cast<size_t>(drag->slot);
    const float now = ch->channel->getEffectChain().getSlotDryWetMix(slot);
    if (now == drag->startMix) return;
    m_commandHistory->pushExecuted(
        std::make_shared<Audio::SetEffectMixCommand>(*m_trackManager, *ch->channel, slot, drag->startMix, now));
}

void MixerViewModel::moveInsert(uint32_t channelId, int fromSlot, int toSlot) {
    auto* ch = getChannelById(channelId);
    if (!ch) return;

    // Validate bounds
    if (fromSlot < 0 || fromSlot >= (int)ch->inserts.size() || 
        toSlot < 0 || toSlot >= (int)ch->inserts.size()) return;
    
    if (fromSlot == toSlot) return;

    // Validate the source BEFORE touching the view model: MovePluginCommand
    // rejects empty sources (including missing-plugin placeholders, which are
    // occupied but not movable). Swapping the local inserts first would leave
    // the view model changed while the engine move is refused.
    if (fromSlot < 0 || fromSlot >= (int)ch->inserts.size()) return;
    const auto& sourceVm = ch->inserts[fromSlot];
    if (sourceVm.isEmpty) return;
    if (auto mc = ch->channel) {
        if (mc->getEffectChain().getSlot(static_cast<size_t>(fromSlot)) == nullptr ||
            mc->getEffectChain().getSlot(static_cast<size_t>(fromSlot))->isEmpty()) {
            return;
        }
    }

    // Update Local (Swap/Move)
    std::swap(ch->inserts[fromSlot], ch->inserts[toSlot]);

    // Update Engine through the command seam (undoable; identities travel with
    // the instances — automation never retargets on reorder).
    if (auto mc = ch->channel) {
        if (m_commandHistory && m_trackManager) {
            m_commandHistory->pushAndExecute(std::make_shared<Audio::MovePluginCommand>(
                *m_trackManager, *mc, static_cast<size_t>(fromSlot), static_cast<size_t>(toSlot)));
        } else {
            auto& chain = mc->getEffectChain();
            const auto* targetSlotPtr = chain.getSlot(toSlot);
            const bool targetEmpty = (!targetSlotPtr || targetSlotPtr->isEmpty());
            if (targetEmpty) {
                chain.movePlugin(fromSlot, toSlot);
            } else {
                chain.swapPlugins(fromSlot, toSlot);
            }
        }
        graphDirty.emit();
        projectModified.emit();
    }
}

// ... inside removeInsert ...

void MixerViewModel::removeInsert(uint32_t channelId, int slot) {
    if (auto* ch = getChannelById(channelId)) {
        // Validate bounds
        if (slot < 0 || slot >= static_cast<int>(ch->inserts.size())) {
            char logBuf[128];
            std::snprintf(logBuf, sizeof(logBuf), "[MixerVM] removeInsert: Invalid slot %d for Ch %u", slot, channelId);
            Aestra::Log::warning(logBuf);
            return;
        }

        // Optimistic update
        ch->inserts[slot] = ChannelViewModel::InsertViewModel{};
        
        // Mark as pending removal so sync doesn't overwrite it immediately
        ch->inserts[slot].pendingRemoval = true;
        ch->inserts[slot].isEmpty = true; 
        
        if (auto mc = ch->channel) {
            auto& chain = mc->getEffectChain();
            if (m_commandHistory) {
                m_commandHistory->pushAndExecute(
                    std::make_shared<Audio::RemovePluginCommand>(*mc, static_cast<size_t>(slot)));
            } else {
                chain.removePlugin(slot);
            }

            graphDirty.emit();
            projectModified.emit();
        }
    }
}

} // namespace Aestra

namespace Aestra {

// =============================================================================
// Selection System Spec slice 3: a mixer channel is one selection with its timeline track
// =============================================================================

void MixerViewModel::setSelectionModel(Aestra::SelectionModel* model) {
    m_selectionSub.reset();
    m_selectionModel = model;
    if (!m_selectionModel) return;
    m_selectionSub = m_selectionModel->subscribe([this](const Aestra::SelectionChange&) { onSelectionModelChanged(); });
    onSelectionModelChanged();
}

void MixerViewModel::setSelectedChannelId(int32_t id, bool fromUser) {
    m_selectedChannelId = id;
    if (!fromUser || !m_selectionModel) return;
    m_pushingSelection = true;
    if (id < 0) {
        const auto& active = m_selectionModel->active();
        if (active && active->surface == Aestra::SelectionSurface::TracksAndChannels)
            m_selectionModel->clear(Aestra::Reason::Click);
    } else {
        m_selectionModel->select(Aestra::SelectionSurface::TracksAndChannels, {channelSelectionKey(id)},
                                 Aestra::SelectMode::Replace, Aestra::Reason::Click);
    }
    m_pushingSelection = false;
}

void MixerViewModel::onSelectionModelChanged() {
    if (m_pushingSelection || !m_selectionModel) return;
    const auto& active = m_selectionModel->active();
    if (!active || active->surface != Aestra::SelectionSurface::TracksAndChannels) {
        // Another surface owns the selection: the mixer shows none (founder decisions 1 and 2).
        m_selectedChannelId = -1;
        return;
    }
    // The track or channel the model names: the primary if it is a channel here, else any channel in the set.
    const auto channelFor = [this](uint64_t key) -> int32_t {
        if (key == kMasterSelectionKey) return m_master ? static_cast<int32_t>(m_master->id) : 0;
        for (const auto& ch : m_channels)
            if (ch && channelSelectionKey(static_cast<int32_t>(ch->id)) == key) return static_cast<int32_t>(ch->id);
        return -1;
    };
    int32_t pick = channelFor(active->primary);
    for (size_t i = 0; pick < 0 && i < active->ids.size(); ++i) pick = channelFor(active->ids[i]);
    m_selectedChannelId = pick;
}

} // namespace Aestra
