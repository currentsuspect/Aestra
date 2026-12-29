// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "MixerPanel.h"

#include "Commands/AddChannelCommand.h"
#include "Commands/DeleteChannelCommand.h"
#include "Commands/SendToNewReturnCommand.h"

#include "MixerViewModel.h"
#include "Events/Connection.h"
#include "../AestraUI/Widgets/UIMixerPanel.h"
#include "../AestraUI/Base/NUISlider.h"
#include "../App/ServiceLocator.h"
#include "AudioDeviceManager.h"
#include "../Core/UISurfaceStore.h"
#include "../../AestraCore/include/AestraLog.h"

using namespace AestraUI;
using namespace Aestra::Audio;

MixerPanel::MixerPanel(std::shared_ptr<TrackManager> trackManager)
    : WindowPanel("MIXER")
    , m_trackManager(std::move(trackManager))
{
    // Create view model and modern mixer
    m_viewModel = std::make_shared<Aestra::MixerViewModel>();
    if (m_trackManager) {
        // Scoped subscriptions for graph dirty / project modified callbacks
        m_connections.add(m_viewModel->graphDirty.subscribe([trackManager = m_trackManager]() {
            if (trackManager) {
                trackManager->requestAudioGraphRebuild(
                    TrackManager::GraphDirtyReason::EffectChainChanged);
            }
        }));
        m_connections.add(m_viewModel->projectModified.subscribe([trackManager = m_trackManager]() {
            if (trackManager) {
                trackManager->markModified();
            }
        }));
        m_viewModel->setCommandHistory(&m_trackManager->getCommandHistory());
        m_viewModel->setTrackManager(m_trackManager.get());
    }
    m_newMixer = std::make_shared<UIMixerPanel>(m_viewModel, m_trackManager);
    m_newMixer->setId("UIMixerPanel_Inner");

    // Set as content of WindowPanel
    setContent(m_newMixer);

    // Apply the stored preference BEFORE wiring the callback: setInspectorExpandedPreference
    // fires onInspectorPreferenceChanged, so wiring first would echo the load into a save.
    loadUIPreferences();
    m_newMixer->onInspectorPreferenceChanged = [this](bool) { saveUIPreferences(); };
    m_newMixer->onViewPreferencesChanged = [this]() { saveUIPreferences(); };
    // A new project has one channel; "+ Channel" adds the next, as one undo step.
    m_newMixer->onAddChannelRequested = [this]() {
        if (!m_trackManager) return;
        const std::string name = "Channel " + std::to_string(m_trackManager->getChannelCount() + 1);
        m_trackManager->getCommandHistory().pushAndExecute(
            std::make_shared<Aestra::Audio::AddChannelCommand>(*m_trackManager, name));
        refreshChannels();
    };
    m_newMixer->onDeleteChannelRequested = [this](uint32_t channelId) { deleteChannel(channelId); };
    if (auto* inspector = m_newMixer->getInspector())
        inspector->onSendToNewReturn = [this](uint32_t channelId) {
            if (!m_trackManager) return false;
            // "Return 1", or the first number no channel has yet.
            int number = 1;
            const auto taken = [this](const std::string& name) {
                for (const auto& channel : m_trackManager->getChannelsSnapshot())
                    if (channel && channel->getName() == name) return true;
                return false;
            };
            while (taken("Return " + std::to_string(number))) ++number;
            const auto command = std::make_shared<Aestra::Audio::SendToNewReturnCommand>(
                *m_trackManager, channelId, "Return " + std::to_string(number), 0.25f);
            m_trackManager->getCommandHistory().pushAndExecute(command);
            refreshChannels();
            return command->getCreatedChannelId() != 0;
        };

    refreshChannels();
}

void MixerPanel::deleteChannel(uint32_t channelId)
{
    const auto* channel = m_trackManager ? m_trackManager->getChannelById(channelId) : nullptr;
    if (!channel) return;
    const auto remove = [this, channelId]() {
        m_trackManager->getCommandHistory().pushAndExecute(
            std::make_shared<Aestra::Audio::DeleteChannelCommand>(*m_trackManager, channelId));
        refreshChannels();
    };
    const auto uses = Aestra::Audio::DeleteChannelCommand::usesOf(*m_trackManager, channelId);
    if (!uses.any() || !m_onConfirmDelete) return remove(); // nothing on it: it just goes, and undo brings it back
    m_onConfirmDelete("Delete " + channel->getName() + "?", Aestra::Audio::DeleteChannelCommand::describe(uses),
                      "Delete channel", [remove](bool confirmed) { if (confirmed) remove(); });
}

void MixerPanel::loadUIPreferences()
{
    if (!m_newMixer) return;

    const auto* store = Aestra::ServiceLocator::get<Aestra::UISurfaceStoreFile>();
    if (!store) {
        AESTRA_LOG_WARNING("No UI preference store; mixer layout will not persist");
        return;
    }

    // A preference the user never set keeps the panel's own default; nothing is invented.
    if (const auto expanded = store->boolPreference(Aestra::UISurfaceKeys::kMixerInspectorExpanded)) {
        m_newMixer->setInspectorExpandedPreference(*expanded);
    }
    if (const auto group = store->boolPreference(Aestra::UISurfaceKeys::kMixerGroupByOutput)) {
        m_newMixer->setGroupByOutput(*group);
    }
    if (const auto density = store->listPreference(Aestra::UISurfaceKeys::kMixerDensity); density && !density->empty()) {
        m_newMixer->setDensity(AestraUI::mixerDensityFromName((*density)[0].c_str()));
    }
}

void MixerPanel::saveUIPreferences() const
{
    if (!m_newMixer) return;

    auto* store = Aestra::ServiceLocator::get<Aestra::UISurfaceStoreFile>();
    if (!store) return;

    // The explicit preference, never the width-constrained effective state.
    if (!store->setBoolPreference(Aestra::UISurfaceKeys::kMixerInspectorExpanded,
                                  m_newMixer->getInspectorExpandedPreference())) {
        AESTRA_LOG_WARNING("Failed to save mixer layout to " + store->path());
    }
    store->setBoolPreference(Aestra::UISurfaceKeys::kMixerGroupByOutput, m_newMixer->groupByOutput());
    store->setListPreference(Aestra::UISurfaceKeys::kMixerDensity,
                             std::vector<std::string>{AestraUI::mixerDensityName(m_newMixer->density())});
}


void MixerPanel::refreshChannels()
{
    if (!m_trackManager) return;

    if (!m_viewModel || !m_newMixer) return;

    auto slotMap = m_trackManager->getChannelSlotMapSnapshot();
    
    // Refresh inputs from device manager
    if (auto* deviceManager = Aestra::ServiceLocator::get<Aestra::Audio::AudioDeviceManager>()) {
        m_viewModel->refreshInputs(*deviceManager);
    }
    
    m_viewModel->syncFromEngine(*m_trackManager, slotMap);
    m_viewModel->syncSoundsElsewhere(*m_trackManager);
    
    // Direct sync: read volume from MixerChannel and update ViewModel faderGainDb
    // This ensures undo/redo reflects immediately without waiting for audio thread
    for (size_t i = 0; i < m_trackManager->getChannelCount(); ++i) {
        auto* channel = m_trackManager->getChannel(i);
        if (!channel) continue;
        auto* vmChannel = m_viewModel->getChannelById(channel->getChannelId());
        if (vmChannel) {
            float linearGain = channel->getVolume();
            float db = (linearGain > 0.0001f) ? 20.0f * std::log10(linearGain) : -90.0f;
            vmChannel->faderGainDb = db;
            vmChannel->muted = channel->isMuted();
            vmChannel->soloed = channel->isSoloed();
            vmChannel->pan = channel->getPan();
        }
    }
    
    m_newMixer->refreshChannels();
}

void MixerPanel::setPlatformBridge(AestraUI::NUIPlatformBridge* bridge)
{
    if (m_newMixer) m_newMixer->setPlatformBridge(bridge);
}
