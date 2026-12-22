// © 2025 Aestra Studios – All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "WindowPanel.h"
#include "Events/Connection.h"
#include "TrackManager.h"
#include "../AestraUI/Core/NUIComponent.h"
#include "NUIButton.h"
#include <memory>
#include <functional>

namespace Aestra {
class MixerViewModel;
}

namespace AestraUI {
class NUIPlatformBridge;
class UIMixerPanel;
}

namespace Aestra {
namespace Audio {

/**
 * @brief Mixer Panel - Multi-track audio mixer
 * Standardized as a native NUIComponent (v3.1)
 */
class MixerPanel : public WindowPanel {
public:
    MixerPanel(std::shared_ptr<TrackManager> trackManager);
    ~MixerPanel() override = default;

    // Mixer operations
    void refreshChannels();
    std::shared_ptr<MixerViewModel> getViewModel() const { return m_viewModel; }
    std::shared_ptr<AestraUI::UIMixerPanel> getMixerUI() const { return m_newMixer; }

    void setPlatformBridge(AestraUI::NUIPlatformBridge* bridge);

    /// Mixer layout preferences live in the shared UI preference store
    /// (`panel.mixer.inspectorExpanded` in ui_surface_store.json, app data) —
    /// deliberately outside the project file so switching projects never
    /// rearranges the mixer.
    void loadUIPreferences();
    /// Deletes a channel as one undo step; asks first when tracks, sounds, other channels or effects are on it.
    void deleteChannel(uint32_t channelId);
    using ConfirmRequest = std::function<void(const std::string& title, const std::string& message,
                                              const std::string& confirmLabel, std::function<void(bool)> onResult)>;
    void setOnConfirmDelete(ConfirmRequest request) { m_onConfirmDelete = std::move(request); }
    void saveUIPreferences() const;

private:
    std::shared_ptr<TrackManager> m_trackManager;
    ConfirmRequest m_onConfirmDelete;

    // New mixer implementation (meters-only for now)
    std::shared_ptr<Aestra::MixerViewModel> m_viewModel;
    std::shared_ptr<AestraUI::UIMixerPanel> m_newMixer;

    // Scoped connections for callback lifecycle safety
    Aestra::Events::ScopedConnections m_connections;
};

} // namespace Audio
} // namespace Aestra
