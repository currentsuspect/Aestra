// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "AudioDeviceManager.h"
#include "AudioEngine.h"
#include "ISettingsPage.h"
#include "NUIButton.h"
#include "NUICoreWidgets.h" // For NUIToggle
#include "NUIDropdown.h"
#include "NUILabel.h"
#include "SettingsForm.h"
#include "SettingsPersistencePolicy.h"
#include "TrackManager.h"

namespace Aestra {

// ============================================================================
// ThreadCountDisplay (Number Dragger)
// ============================================================================
class ThreadCountDisplay : public AestraUI::NUIComponent {
public:
    ThreadCountDisplay();
    ~ThreadCountDisplay() = default;

    void setValue(int val);
    int getValue() const { return m_value; }
    void setRange(int minVal, int maxVal);
    
    void setOnChange(std::function<void(int)> callback) { m_onChange = callback; }
    
    void onRender(AestraUI::NUIRenderer& renderer) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;
    void onUpdate(double deltaTime) override;

private:
    int m_value;
    int m_min;
    int m_max;
    std::function<void(int)> m_onChange;
    
    // Visual state
    bool m_isHovered{false};
    bool m_isDragging{false};
    AestraUI::NUIPoint m_dragStartPos;
    int m_dragStartValue;
    
    std::shared_ptr<AestraUI::NUIIcon> m_upArrow;
    std::shared_ptr<AestraUI::NUIIcon> m_downArrow;
    bool m_upArrowHovered{false};
    bool m_downArrowHovered{false};
    bool m_upArrowPressed{false};
    bool m_downArrowPressed{false};
    float m_holdTimer{0.0f};
    
    // Cached bounds
    AestraUI::NUIRect getUpArrowBounds() const;
    AestraUI::NUIRect getDownArrowBounds() const;
};

class AudioSettingsPage : public ISettingsPage {
public:
    AudioSettingsPage(Audio::AudioDeviceManager* audioManager, Audio::AudioEngine* engine);
    ~AudioSettingsPage() override;
    
    // Callbacks
    void setOnStreamRestore(std::function<void()> callback) { m_onStreamRestore = callback; }

    // Test Sound Access
    bool isPlayingTestSound() const;
    void setPlayingTestSound(bool playing);

    // ISettingsPage overrides
    std::string getPageID() const override { return "audio"; }
    std::string getTitle() const override { return "Audio"; }
    void applyChanges() override;
    void cancelChanges() override;
    bool hasUnsavedChanges() const override;
    std::shared_ptr<AestraUI::NUIComponent> footerAction() override { return m_testSoundButton; }
    std::string footerNote() const override { return "Plays a short tone on the output"; }
    void onShow() override;
    void onHide() override;

    // NUIComponent overrides
    void onRender(AestraUI::NUIRenderer& renderer) override;
    void onResize(int width, int height) override;
    void onUpdate(double deltaTime) override;
    bool onMouseEvent(const AestraUI::NUIMouseEvent& event) override;

private:
    void createUI();
    void applyQualityPreset(int preset); ///< Eco = 0, High Quality = 2: sets Resampling
    void layoutComponents();
    void updateSampleRateList();
    void updateBufferSizeList();
    void updateLatencyEstimate();
    /// The rate list. On Linux it starts with Match system (0): open at the device's own rate (#1618).
    void addSampleRateItems(int selected);
    /// The rate Match system plays at in this visit: the one playing now. The next start opens at the device's own.
    uint32_t matchSystemRate() const;
    /// The Sample rate row's hint: a picked rate on a shared device switches every app on it (#1618).
    std::string rateHint() const;
    int m_acceptedRateChoice = 0; ///< the rate row's last choice the device took; 0 is Match system
    void loadCurrentSettings();
    
    // Persistence
    /// @return true only when the configuration was actually written. A failed
    /// save must not clear the dirty flag (#648 review).
    bool saveSettings();
    void loadSettings();

    // Apply the current control values to the engine WITHOUT persisting (#648).
    // applyChanges() is this plus saveSettings(); the load path uses this alone,
    // so hydrating the page can never write to disk.
    void applyEngineSettings();

    Audio::AudioDeviceManager* m_audioManager;
    Audio::AudioEngine* m_audioEngine;
    std::function<void()> m_onStreamRestore;
    
    // UI Elements
    std::shared_ptr<AestraUI::NUILabel> m_driverLabel;
    std::shared_ptr<AestraUI::NUIDropdown> m_driverDropdown;
    
    std::shared_ptr<AestraUI::NUILabel> m_deviceLabel;
    std::shared_ptr<AestraUI::NUIDropdown> m_deviceDropdown;

    std::shared_ptr<AestraUI::NUILabel> m_inputDeviceLabel;
    std::shared_ptr<AestraUI::NUIDropdown> m_inputDeviceDropdown;
    
    std::shared_ptr<AestraUI::NUILabel> m_sampleRateLabel;
    std::shared_ptr<AestraUI::NUIDropdown> m_sampleRateDropdown;
    
    std::shared_ptr<AestraUI::NUILabel> m_bufferSizeLabel;
    std::shared_ptr<AestraUI::NUIDropdown> m_bufferSizeDropdown;
    
    std::shared_ptr<AestraUI::NUILabel> m_latencyLabel;
    
    // Quality Section
    std::shared_ptr<AestraUI::NUILabel> m_qualityPresetLabel;
    std::shared_ptr<AestraUI::NUIDropdown> m_qualityPresetDropdown;
    
    std::shared_ptr<AestraUI::NUILabel> m_resamplingLabel;
    std::shared_ptr<AestraUI::NUIDropdown> m_resamplingDropdown;
    
    
    std::shared_ptr<AestraUI::NUILabel> m_dcRemovalLabel;
    std::shared_ptr<AestraUI::NUIToggle> m_dcRemovalToggle; // Toggle button
    std::shared_ptr<AestraUI::NUILabel> m_stopCutsSoundLabel;
    std::shared_ptr<AestraUI::NUIToggle> m_stopCutsSoundToggle; // off: stop lets notes release; on: stop cuts
    
    std::shared_ptr<AestraUI::NUILabel> m_softClippingLabel;
    std::shared_ptr<AestraUI::NUIToggle> m_softClippingToggle;

    std::shared_ptr<AestraUI::NUILabel> m_previewDuckingLabel;
    std::shared_ptr<AestraUI::NUIDropdown> m_previewDuckingDropdown;
    
    std::shared_ptr<AestraUI::NUILabel> m_multiThreadingLabel;
    std::shared_ptr<AestraUI::NUIToggle> m_multiThreadingToggle;
    
    std::shared_ptr<AestraUI::NUILabel> m_threadCountLabel;
    std::shared_ptr<ThreadCountDisplay> m_threadCountInput;

    std::shared_ptr<AestraUI::NUIButton> m_testSoundButton;
    SettingsForm m_form;
    int m_baselineBuffer = 0; ///< the buffer when the page was opened or last saved, for the "was 512" hint

    // Test Sound State
    // Managed by AudioEngine now

    
    // Original state for revert
    struct AudioState {
        std::string driver;
        std::string device;
        int sampleRate;
        int bufferSize;
        int qualityPreset;
        int resamplingMode;
        int ditheringMode;
        bool dcRemoval;
        bool softClipping;
        bool multiThreading;
        int threadCount;
    } m_originalState;
    
    bool m_dirty;

    // Guard to suppress stream-reopening calls during UI construction and initial load.
    // When true, dropdown callbacks and loadSettings() do NOT call AudioDeviceManager setters.
    bool m_isInitializing = true;

    // Guard to suppress driver/device changes during async UI population.
    // When true, dropdown callbacks must NOT call setPreferredDriverType, switchDevice, etc.
    // to prevent the async device-load completion path from mutating active audio state.
    bool m_isPopulatingDeviceUI = false;

    // Last values read from (or written to) audio_settings.conf for the three
    // asynchronously-populated controls (#648). An unpopulated dropdown reports
    // 0, which is a legal device id — writing it would destroy the user's stored
    // selection, so these are persisted instead until the lists have loaded.
    int m_savedDriverType = Aestra::Settings::kNoPersistedValue;
    int m_savedDeviceId = Aestra::Settings::kNoPersistedValue;
    int m_savedInputDeviceId = Aestra::Settings::kNoPersistedValue;
    // The driver picked since the last save. The saved values above are then about the driver before it, so the lists show
    // what is really playing.
    int m_pickedDriverType = Aestra::Settings::kNoPersistedValue;
    
    // Async Loading Infrastructure
    std::atomic<bool> m_isLoadingDevices{false};
    std::thread m_deviceLoadThread;
    std::mutex m_deviceDataMutex;
    
    // Cached device data (populated by background thread)
    struct CachedDeviceData {
        std::vector<std::pair<std::string, int>> driverTypes; // name, value
        std::vector<std::pair<std::string, int>> outputDevices; // name, id
        std::vector<std::pair<std::string, int>> inputDevices;  // name, id
        int currentDriverType = 0;
        int currentDeviceId = 0;
        int currentInputDeviceId = 0;
        int currentSampleRate = 48000;
    };
    CachedDeviceData m_cachedDevices;
    std::atomic<bool> m_deviceDataReady{false};

    // Set when startAsyncDeviceLoad() is called while a load is in flight
    // (e.g. driver changed mid-enumeration); onUpdate() then discards the
    // stale results and re-enumerates. UI-thread only, no synchronization needed.
    bool m_deviceReloadPending{false};

    // Loading indicator
    std::shared_ptr<AestraUI::NUILabel> m_loadingLabel;
    float m_loadingAnimTimer{0.0f};
    
    // Async loading helpers
    void startAsyncDeviceLoad();
    void onDeviceLoadComplete();
};

} // namespace Aestra
