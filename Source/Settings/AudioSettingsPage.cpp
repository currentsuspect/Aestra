#include "AudioDeviceChoice.h"
#include "AudioSettingsStore.h"
#include "../../AestraUI/Core/NUIAppIcons.h"
#include "AudioSettingsPage.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraCore/include/AestraLog.h"
#include "PlaylistMixer.h"
#include "ClipResampler.h"
#include "AestraPlatform.h"
#include <sstream>
#include <fstream>
#include <string>
#include <thread>
#include <iomanip>
#include <filesystem>

namespace Aestra {

using namespace Aestra::Audio;

namespace {
std::filesystem::path getAudioSettingsConfigPath(bool* outIsLegacy = nullptr) {
    if (auto* utils = Aestra::Platform::getUtils()) {
        std::error_code ec;
        std::filesystem::path appDataDir(utils->getAppDataPath("Aestra"));
        if (!appDataDir.empty()) {
            std::filesystem::create_directories(appDataDir, ec);
            if (!ec) {
                std::filesystem::path appDataPath = appDataDir / "audio_settings.conf";
                if (std::filesystem::exists(appDataPath, ec)) {
                    if (outIsLegacy) *outIsLegacy = false;
                    return appDataPath;
                }
            }
        }
    }
    std::filesystem::path legacyPath = std::filesystem::current_path() / "audio_settings.conf";
    std::error_code ec;
    if (std::filesystem::exists(legacyPath, ec)) {
        if (outIsLegacy) *outIsLegacy = true;
        return legacyPath;
    }
    if (outIsLegacy) *outIsLegacy = false;
    if (auto* utils = Aestra::Platform::getUtils()) {
        std::error_code ec;
        std::filesystem::path appDataDir(utils->getAppDataPath("Aestra"));
        if (!appDataDir.empty()) {
            return appDataDir / "audio_settings.conf";
        }
    }
    return std::filesystem::current_path() / "audio_settings.conf";
}
}

// ============================================================================
// ThreadCountDisplay Implementation
// ============================================================================

ThreadCountDisplay::ThreadCountDisplay() 
    : m_value(1), m_min(1), m_max(64), m_dragStartValue(0)
{
    const char* upArrowSvg = AestraUI::Icons::kChevronUp;
    m_upArrow = std::make_shared<AestraUI::NUIIcon>(upArrowSvg);
    m_upArrow->setIconSize(AestraUI::NUIIconSize::Small);
    
    const char* downArrowSvg = AestraUI::Icons::kChevronDown;
    m_downArrow = std::make_shared<AestraUI::NUIIcon>(downArrowSvg);
    m_downArrow->setIconSize(AestraUI::NUIIconSize::Small);
}

void ThreadCountDisplay::setValue(int val) {
    int old = m_value;
    m_value = std::max(m_min, std::min(m_max, val));
    if (m_value != old && m_onChange) m_onChange(m_value);
}

void ThreadCountDisplay::setRange(int minVal, int maxVal) {
    m_min = minVal; m_max = maxVal;
    setValue(m_value);
}

AestraUI::NUIRect ThreadCountDisplay::getUpArrowBounds() const {
    AestraUI::NUIRect bounds = getBounds();
    return AestraUI::NUIRect(bounds.x + bounds.width - 24, bounds.y + 2, 20, 12);
}

AestraUI::NUIRect ThreadCountDisplay::getDownArrowBounds() const {
    AestraUI::NUIRect bounds = getBounds();
    return AestraUI::NUIRect(bounds.x + bounds.width - 24, bounds.y + 16, 20, 12);
}

void ThreadCountDisplay::onUpdate(double deltaTime) {
    if (m_upArrowPressed || m_downArrowPressed) {
        m_holdTimer += (float)deltaTime;
        if (m_holdTimer > 0.4f) { 
             if (m_upArrowPressed) setValue(m_value + 1);
             else setValue(m_value - 1);
             m_holdTimer = 0.35f; 
        }
    }
}

void ThreadCountDisplay::onRender(AestraUI::NUIRenderer& renderer) {
    AestraUI::NUIRect bounds = getBounds();
    auto& themeManager = AestraUI::NUIThemeManager::getInstance();
    const float radius = themeManager.getRadius("m");
    
    // Background (Dark Pill)
    AestraUI::NUIColor bgColor = themeManager.getColor("surfaceTertiary").withAlpha(0.5f);
    renderer.fillRoundedRect(bounds, radius, bgColor);
    
    // Border
    AestraUI::NUIColor borderColor = m_isHovered || m_isDragging ? themeManager.getColor("accentPrimary") : themeManager.getColor("glassBorder");
    renderer.strokeRoundedRect(bounds, radius, 1.0f, borderColor);
    
    // Text
    std::string text = std::to_string(m_value) + " Threads";
    float fontSize = themeManager.getFontSize("m");
    AestraUI::NUIColor textColor = themeManager.getColor("textPrimary");
    
    AestraUI::NUISize textSize = renderer.measureText(text, fontSize);
    float textX = bounds.x + 10;
    float textY = std::round(renderer.calculateTextY(bounds, fontSize));
    renderer.drawText(text, AestraUI::NUIPoint(textX, textY), fontSize, textColor);
    
    // Arrows
    if (m_upArrow) {
        m_upArrow->setBounds(getUpArrowBounds());
        m_upArrow->setColor(m_upArrowHovered || m_upArrowPressed ? themeManager.getColor("accentPrimary") : themeManager.getColor("textSecondary"));
        m_upArrow->onRender(renderer);
    }
    if (m_downArrow) {
        m_downArrow->setBounds(getDownArrowBounds());
        m_downArrow->setColor(m_downArrowHovered || m_downArrowPressed ? themeManager.getColor("accentPrimary") : themeManager.getColor("textSecondary"));
        m_downArrow->onRender(renderer);
    }
}

bool ThreadCountDisplay::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    AestraUI::NUIRect bounds = getBounds();
    
    // Update hover states
    if (!m_isDragging) {
        if (!bounds.contains(event.position)) {
            m_isHovered = false;
            m_upArrowHovered = false; 
            m_downArrowHovered = false;
            return false;
        }
        m_isHovered = true;
        m_upArrowHovered = getUpArrowBounds().contains(event.position);
        m_downArrowHovered = getDownArrowBounds().contains(event.position);
    }
    
    // Handle Press
    if (event.pressed && event.button == AestraUI::NUIMouseButton::Left) {
        // Double click to reset
        if (event.doubleClick) {
             int def = (int)std::thread::hardware_concurrency();
             if (def < 1) def = 4;
             setValue(def);
             return true;
        }
        
        if (m_upArrowHovered) {
             m_upArrowPressed = true; m_holdTimer = 0.0f;
             setValue(m_value + 1);
             return true;
        } else if (m_downArrowHovered) {
             m_downArrowPressed = true; m_holdTimer = 0.0f;
             setValue(m_value - 1);
             return true;
        } else if (bounds.contains(event.position)) {
            // Drag Start on the main body
            m_isDragging = true;
            m_dragStartPos = event.position;
            m_dragStartValue = m_value;
            // Hide cursor could be here if supported
            return true;
        }
    }
    
    // Handle Dragging (Move while dragging)
    if (m_isDragging && !event.pressed && !event.released) {
        float deltaY = m_dragStartPos.y - event.position.y;
        int change = (int)(deltaY / 5.0f); // Revert to 5 pixels per count
        setValue(m_dragStartValue + change);
        return true;
    }
    
    // Handle Release
    if (event.released) {
        m_isDragging = false;
        m_upArrowPressed = false;
        m_downArrowPressed = false;
        return true;
    }
    
    return true; 
}

AudioSettingsPage::AudioSettingsPage(AudioDeviceManager* audioManager, AudioEngine* engine)
    : m_audioManager(audioManager)
    , m_audioEngine(engine)
    , m_dirty(false)
    , m_isInitializing(true)
{
    Log::info("[AudioSettingsPage] Constructor started (with button init)");
    createUI(); // Create UI elements FIRST
    loadCurrentSettings(); // Load initial state
    
    // Create loading indicator
    m_loadingLabel = std::make_shared<AestraUI::NUILabel>();
    m_loadingLabel->setText("Loading audio devices...");
    m_loadingLabel->setVisible(false);
    addChild(m_loadingLabel);
    
    // (Test Sound is created once, in createUI(). A second copy made here used to replace the member, so the
    // first was never placed and drew at the window corner.)
    
    // Start async device enumeration (non-blocking)
    startAsyncDeviceLoad();
}

AudioSettingsPage::~AudioSettingsPage() {
    // Ensure background device enumeration thread is stopped
    if (m_deviceLoadThread.joinable()) {
        m_deviceLoadThread.join();
    }
}

void AudioSettingsPage::loadCurrentSettings() {
    // Mock loading from manager
    // In reality: m_originalState.sampleRate = m_audioManager->getSampleRate(); etc.
    
    // Set UI to match state
    m_dirty = false;
}

void AudioSettingsPage::createUI() {
    Log::info("[AudioSettingsPage] createUI started");
    // Labels
    auto createLabel = [&](const std::string& text) {
        auto l = std::make_shared<AestraUI::NUILabel>();
        l->setText(text);
        l->setFontSize(AestraUI::NUIThemeManager::getInstance().getFontSize("m"));
        addChild(l);
        return l;
    };
    
    m_driverLabel = createLabel("Audio Driver:");
    m_deviceLabel = createLabel("Output Device:");
    m_inputDeviceLabel = createLabel("Input Device:");
    m_sampleRateLabel = createLabel("Sample Rate:");
    m_bufferSizeLabel = createLabel("Buffer Size:");
    m_latencyLabel = createLabel("Est. Latency: -- ms");
    m_qualityPresetLabel = createLabel("Quality Preset:");
    m_resamplingLabel = createLabel("Resampling:");
    m_dcRemovalLabel = createLabel("DC Removal:");
    m_softClippingLabel = createLabel("Master Limiter:");
    m_previewDuckingLabel = createLabel("Preview Ducking:");
    m_stopCutsSoundLabel = createLabel("Stop Cuts Sound:");
    m_multiThreadingLabel = createLabel("Multi-threading:");
    m_threadCountLabel = createLabel("Thread Count:");
    
    // Dropdowns
    // Programmatic hydration is not a user edit (#648). The guard lives in the
    // shared wrapper so it covers every control, including ones added later —
    // five callbacks had it and eight did not, so loadSettings() still marked
    // the page dirty by populating it.
    auto createDropdown = [&](std::function<void(int)> onChange) {
        auto d = std::make_shared<AestraUI::NUIDropdown>();
        d->setOnSelectionChanged([this, onChange](int index, int, const std::string&) {
            if (m_isInitializing || m_isPopulatingDeviceUI) return;
            onChange(index);
        });
        addChild(d);
        return d;
    };

    m_driverDropdown = createDropdown([this](int idx) {
        m_dirty = true;

        // SWITCH DRIVER IMMEDIATELY so device list is correct
        if (m_audioManager) {
             m_pickedDriverType = m_driverDropdown->getSelectedValue();
             m_audioManager->setPreferredDriverType((AudioDriverType)m_pickedDriverType);
        }

        // When driver changes, re-enumerate devices off the UI thread (#256)
        startAsyncDeviceLoad();
    });

    m_deviceDropdown = createDropdown([this](int idx) {
        // Programmatic hydration is not a user edit (#648): the guard comes
        // first, so loadSettings()/onDeviceLoadComplete() cannot mark the
        // page dirty by populating it.
        if (m_isInitializing || m_isPopulatingDeviceUI) return;

        m_dirty = true;

        // SWITCH DEVICE IMMEDIATELY
        if (m_audioManager) {
            const bool switched = m_audioManager->switchDevice((uint32_t)m_deviceDropdown->getSelectedValue());
            // An output ends "No sound", and replaces a driver that did not open: the one that plays is the pick.
            const auto type = m_audioManager->getActiveDriverType();
            if (switched && type != AudioDriverType::DUMMY && m_pickedDriverType != Aestra::Settings::kNoPersistedValue)
                m_pickedDriverType = static_cast<int>(type);
        }
    });

    m_inputDeviceDropdown = createDropdown([this](int idx) {
        // Programmatic hydration is not a user edit (#648): the guard comes
        // first, so loadSettings()/onDeviceLoadComplete() cannot mark the
        // page dirty by populating it.
        if (m_isInitializing || m_isPopulatingDeviceUI) return;

        m_dirty = true;

        if (m_audioManager) {
            const int selected = m_inputDeviceDropdown->getSelectedValue();
            if (selected >= 0) {
                m_audioManager->switchInputDevice(static_cast<uint32_t>(selected));
            }
        }
    });

    m_sampleRateDropdown = createDropdown([this](int idx) {
        // Programmatic hydration is not a user edit (#648): the guard comes
        // first, so loadSettings()/onDeviceLoadComplete() cannot mark the
        // page dirty by populating it.
        if (m_isInitializing || m_isPopulatingDeviceUI) return;

        m_dirty = true;
        if (!m_audioManager) return;

        uint32_t requested = (uint32_t)m_sampleRateDropdown->getSelectedValue();
        if (requested == 0) requested = matchSystemRate();
        bool ok = m_audioManager->setSampleRate(requested);

        if (!ok) {
            uint32_t current = m_audioEngine->getSampleRate();
            m_isPopulatingDeviceUI = true;
            m_sampleRateDropdown->setSelectedByValue(m_acceptedRateChoice); // Match system stays Match system
            m_isPopulatingDeviceUI = false;
            m_dirty = false;
            AESTRA_LOG_STREAM_WARNING << "[AudioSettingsPage] setSampleRate("
                << requested << ") failed -- restored to " << current;
        } else {
            m_acceptedRateChoice = m_sampleRateDropdown->getSelectedValue();
            updateLatencyEstimate();
        }
    });

    m_bufferSizeDropdown = createDropdown([this](int idx) {
        // Programmatic hydration is not a user edit (#648): the guard comes
        // first, so loadSettings()/onDeviceLoadComplete() cannot mark the
        // page dirty by populating it.
        if (m_isInitializing || m_isPopulatingDeviceUI) return;

        m_dirty = true;

        uint32_t newBufferSize = (uint32_t)m_bufferSizeDropdown->getSelectedValue();
        if (m_audioManager) {
            // Engine reconfiguration is handled by the manager's pre-restart
            // config hook (#731): it applies the actual granted buffer size
            // while the callback is stopped. Calling setBufferConfig here would
            // race the already-restarted callback.
            if (!m_audioManager->setBufferSize(newBufferSize)) {
                // Failure: restore the dropdown selection to the current config.
                const auto currentConfig = m_audioManager->getCurrentConfig();
                m_isPopulatingDeviceUI = true;
                m_bufferSizeDropdown->setSelectedByValue(static_cast<int>(currentConfig.bufferSize));
                m_isPopulatingDeviceUI = false;
                updateLatencyEstimate();
            }
        }
        updateLatencyEstimate();
    });
    
    // The preset's item VALUE says which it is (Eco = 0, High Quality = 2); the list has two entries, so the
    // index is not the preset.
    m_qualityPresetDropdown = createDropdown([this](int) {
        m_dirty = true;
        applyQualityPreset(m_qualityPresetDropdown->getSelectedValue());
    });
    m_qualityPresetDropdown->addItem("Eco", 0);
    m_qualityPresetDropdown->addItem("High Quality", 2);
    // Move selection to AFTER all dependent dropdowns are created to avoid crash
    
    m_resamplingDropdown = createDropdown([this](int idx) { 
        m_dirty = true; 
    });
    m_resamplingDropdown->addItem("Fast (Linear)", 0);
    m_resamplingDropdown->addItem("Draft (Sinc32)", 1);
    m_resamplingDropdown->addItem("Standard (Cubic)", 2);
    m_resamplingDropdown->addItem("High (Sinc64)", 3);
    
    m_previewDuckingDropdown = createDropdown([this](int idx) {
        (void)idx;
        m_dirty = true;
    });
    m_previewDuckingDropdown->addItem("Off", 0);
    m_previewDuckingDropdown->addItem("-3 dB", 3);
    m_previewDuckingDropdown->addItem("-6 dB", 6);
    m_previewDuckingDropdown->addItem("-9 dB", 9);
    m_previewDuckingDropdown->setSelectedByValue(6);
    
    // The preset's callback is muted while the page is built, so fill its dependents directly: before this the
    // Resampling box opened on "Select an option...".
    m_qualityPresetDropdown->setSelectedByValue(2);
    applyQualityPreset(2);
    
    m_threadCountInput = std::make_shared<ThreadCountDisplay>();
    int maxThreads = (int)std::thread::hardware_concurrency();
    if (maxThreads < 1) maxThreads = 4;
    m_threadCountInput->setRange(1, maxThreads);
    m_threadCountInput->setValue(maxThreads);
    m_threadCountInput->setOnChange([this](int val) {
        if (m_isInitializing || m_isPopulatingDeviceUI) return;
        m_dirty = true;
    });
    addChild(m_threadCountInput);

    // Toggles
    auto createCheck = [&](std::function<void(bool)> onChange) {
        auto t = std::make_shared<AestraUI::NUIToggle>();
        t->setOnToggle([this, onChange](bool value) {
            if (m_isInitializing || m_isPopulatingDeviceUI) return;
            onChange(value);
        });
        addChild(t);
        return t;
    };
    
    m_dcRemovalToggle = createCheck([this](bool v) { m_dirty = true; });
    m_softClippingToggle = createCheck([this](bool v) { m_dirty = true; });
    // Off (default): stop releases notes and tails ring; a new play always starts clean.
    m_stopCutsSoundToggle = createCheck([this](bool v) { m_dirty = true; });
    m_multiThreadingToggle = createCheck([this](bool v) { 
        m_dirty = true; 
        layoutComponents(); // Update layout to show/hide thread count
    });

    m_testSoundButton = std::make_shared<AestraUI::NUIButton>();
    m_testSoundButton->setText("Test sound");
    m_testSoundButton->setStyle(AestraUI::NUIButton::Style::Secondary);
    m_testSoundButton->setOnClick([this]() {
        bool playing = m_audioEngine->isTestToneEnabled();
        playing = !playing;
        m_audioEngine->setTestToneEnabled(playing);

        m_testSoundButton->setText(playing ? "Stop sound" : "Test sound");

        // NOTE: No stream restore needed - test tone uses existing audio callback
    });
    // Not a child: the Settings dialog shows it in its footer (footerAction()).
    Log::info("[AudioSettingsPage] Test sound button created");

    // Initial Population
    // Sample-rate and buffer-size lists are static; populate them now so
    // loadSettings() below can restore the saved selections. Driver and device
    // lists require hardware enumeration, which blocks — they are filled in by
    // startAsyncDeviceLoad() (called from the constructor) off the UI thread (#256).
    const auto& currentConfig = m_audioManager->getCurrentConfig();
    addSampleRateItems((int)currentConfig.sampleRate);

    for (int s : {64, 128, 256, 512, 1024, 2048}) {
        m_bufferSizeDropdown->addItem(std::to_string(s) + " samples", s);
    }
    m_bufferSizeDropdown->setSelectedByValue((int)currentConfig.bufferSize);

    updateLatencyEstimate();

    // Load persisted settings (overrides defaults if exists)
    // NOTE: loadSettings() is called BEFORE m_isInitializing is set to false.
    // This prevents loadSettings() from triggering openStream calls during startup.
    // The audio device was already opened once by AudioEngineController.
    // Settings from disk are applied only if they differ from the active config,
    // and this is handled by the equality-check guards in AudioDeviceManager setters.
    loadSettings();

    // Done with initialization — now allow interactive changes to propagate to audio system
    m_isInitializing = false;
}



void AudioSettingsPage::applyChanges() {
    // User-confirmed change: apply it, then persist it. This is the ONLY path
    // that writes audio_settings.conf (#648).
    applyEngineSettings();
    // Clear the dirty flag only once the write actually succeeded. Clearing it
    // first reported success for a save that failed, so the user was told their
    // settings were stored when they were not (engineering-health §4).
    if (saveSettings()) {
        m_dirty = false;
        m_baselineBuffer = m_bufferSizeDropdown->getSelectedValue();
        updateLatencyEstimate();
    }
}

void AudioSettingsPage::applyEngineSettings() {
    // 1. Resampling Quality
    int qIdx = m_resamplingDropdown->getSelectedIndex();
    ClipResamplingQuality globalQ = ClipResamplingQuality::High;
    Aestra::Audio::Interpolators::InterpolationQuality engineQ = Aestra::Audio::Interpolators::InterpolationQuality::Sinc16; // Default High
    
    if (qIdx == 0) { 
        globalQ = ClipResamplingQuality::Fast; 
        engineQ = Aestra::Audio::Interpolators::InterpolationQuality::Cubic;
    }
    else if (qIdx == 1) { 
        globalQ = ClipResamplingQuality::Draft;
        engineQ = Aestra::Audio::Interpolators::InterpolationQuality::Sinc32; 
    }
    else if (qIdx == 2) { 
        globalQ = ClipResamplingQuality::Standard;
        engineQ = Aestra::Audio::Interpolators::InterpolationQuality::Cubic; 
    }
    else if (qIdx == 3) { 
        globalQ = ClipResamplingQuality::High;
        engineQ = Aestra::Audio::Interpolators::InterpolationQuality::Sinc64;
    }
    
    PlaylistMixer::setResamplingQuality(globalQ);
    if (m_audioEngine) {
        m_audioEngine->setInterpolationQuality(engineQ);
    }

    // Toggles
    if (m_audioEngine) {
        m_audioEngine->setDCRemovalEnabled(m_dcRemovalToggle->isOn());

        m_audioEngine->setSafetyLimiterEnabled(m_softClippingToggle->isOn());
        m_audioEngine->setStopCutsSound(m_stopCutsSoundToggle->isOn());
        m_audioEngine->setPreviewDuckingAttenuationDb(static_cast<float>(m_previewDuckingDropdown->getSelectedValue()));
    }
    
    // Multi-threading
    if (m_audioEngine) {
        bool mtEnabled = m_multiThreadingToggle->isOn();
        m_audioEngine->setMultiThreadingEnabled(mtEnabled);
        
        if (mtEnabled) {
            int threads = m_threadCountInput->getValue();
            m_audioEngine->setThreadCount(threads);
        }
    }
    
    // 3. Driver/Device changes (Mock)
    // In real impl, we'd call m_audioManager->closeStream() and open new one.
    // For now, we assume user just changes quality mostly.
}

void AudioSettingsPage::cancelChanges() {
    loadCurrentSettings();
}

bool AudioSettingsPage::hasUnsavedChanges() const {
    return m_dirty;
}

void AudioSettingsPage::onShow() {
    m_baselineBuffer = m_bufferSizeDropdown ? m_bufferSizeDropdown->getSelectedValue() : 0;
    updateLatencyEstimate();
    // Refresh device lists in case hardware changed — off the UI thread (#256)
    startAsyncDeviceLoad();
}

void AudioSettingsPage::onHide() {
    // Stop test sound if playing
    if (m_audioEngine->isTestToneEnabled()) {
        m_audioEngine->setTestToneEnabled(false);
        m_testSoundButton->setText("Test sound");
        if (m_onStreamRestore) m_onStreamRestore();
    }
}

// The buffer row's hint: what it costs in milliseconds, and what it was before this visit (board 2).
void AudioSettingsPage::updateLatencyEstimate() {
    const int picked = m_sampleRateDropdown->getSelectedValue();
    const int srVal = picked > 0 ? picked : (m_audioEngine ? static_cast<int>(m_audioEngine->getSampleRate()) : 0);
    const int bufVal = m_bufferSizeDropdown->getSelectedValue();
    m_form.setHint(m_sampleRateDropdown.get(), rateHint());
    std::string hint;
    if (srVal > 0 && bufVal > 0) {
        std::stringstream ss;
        ss.setf(std::ios::fixed);
        ss.precision(1);
        ss << static_cast<double>(bufVal) / static_cast<double>(srVal) * 1000.0 << " ms";
        if (m_baselineBuffer > 0 && bufVal != m_baselineBuffer) {
            ss << " \u00b7 was " << m_baselineBuffer;
        }
        hint = ss.str();
    }
    m_latencyLabel->setText(hint);
    m_form.setHint(m_bufferSizeDropdown.get(), hint);
    setDirty(true);
}

void AudioSettingsPage::layoutComponents() {
    // The form draws every label itself; the old label components stay only as state.
    for (auto* label :
         {&m_driverLabel, &m_deviceLabel, &m_inputDeviceLabel, &m_sampleRateLabel, &m_bufferSizeLabel, &m_latencyLabel,
          &m_qualityPresetLabel, &m_resamplingLabel, &m_dcRemovalLabel, &m_softClippingLabel,
          &m_previewDuckingLabel, &m_stopCutsSoundLabel, &m_multiThreadingLabel, &m_threadCountLabel}) {
        if (*label)
            (*label)->setVisible(false);
    }
    const bool loading = m_isLoadingDevices.load();
    if (m_loadingLabel)
        m_loadingLabel->setVisible(false); // shown as the Driver row's hint instead
    constexpr float kToggle = 36.0f;
    const std::string presetHint = "set by the preset";

    m_form.clear();
    m_form.section("DEVICE");
    m_form.row("Driver", m_driverDropdown, loading ? m_loadingLabel->getText() : std::string());
    m_form.row("Output", m_deviceDropdown);
    m_form.row("Input", m_inputDeviceDropdown);
    m_form.section("FORMAT");
    m_form.row("Sample rate", m_sampleRateDropdown, rateHint());
    m_form.row("Buffer", m_bufferSizeDropdown, m_latencyLabel ? m_latencyLabel->getText() : std::string());
    m_form.section("QUALITY");
    m_form.row("Preset", m_qualityPresetDropdown);
    m_form.row("Resampling", m_resamplingDropdown, presetHint);
    m_form.section("PLAYBACK");
    m_form.row("Master limiter", m_softClippingToggle, "", kToggle);
    m_form.row("Remove DC offset", m_dcRemovalToggle, "", kToggle);
    m_form.row("Duck while previewing", m_previewDuckingDropdown);
    m_form.row("Stop cuts sound", m_stopCutsSoundToggle, "plugin tails end when you stop", kToggle);
    m_form.section("PERFORMANCE");
    m_form.row("Use several cores", m_multiThreadingToggle, "", kToggle);
    const bool threads = m_multiThreadingToggle->isOn();
    m_threadCountInput->setVisible(threads);
    if (threads) {
        m_form.row("Threads", m_threadCountInput, "", 120.0f);
    }
    m_form.layout(getBounds());
    if (!threads)
        m_threadCountInput->setVisible(false);
}

void AudioSettingsPage::applyQualityPreset(int preset) {
    if (preset == 0) { // Eco
        m_resamplingDropdown->setSelectedByValue(0); // Fast
    } else { // High Quality
        m_resamplingDropdown->setSelectedByValue(3); // Sinc64
    }
}

void AudioSettingsPage::onRender(AestraUI::NUIRenderer& renderer) {
    m_form.paint(renderer);
    renderer.setClipRect(m_form.area());
    renderChildren(renderer);
    renderer.clearClipRect();

    // Open dropdown lists draw in the root popup overlay pass, above
    // everything and outside the form clip — no local re-draw needed.
}

void AudioSettingsPage::onResize(int width, int height) {
    AestraUI::NUIComponent::onResize(width, height);
    layoutComponents();
}

void AudioSettingsPage::onUpdate(double deltaTime) {
    AestraUI::NUIComponent::onUpdate(deltaTime);
    
    // Check for async device load completion
    if (m_deviceDataReady && !m_isLoadingDevices.load()) {
        m_deviceDataReady = false; // Consume the flag
        if (m_deviceReloadPending) {
            // A refresh was requested while this load was in flight (e.g. the
            // driver changed) — the results are stale. Discard them and
            // re-enumerate; controls stay disabled with the loading indicator.
            m_deviceReloadPending = false;
            startAsyncDeviceLoad();
        } else {
            onDeviceLoadComplete();
        }
    }
    
    // Animate loading indicator
    if (m_isLoadingDevices.load() && m_loadingLabel) {
        m_loadingAnimTimer += static_cast<float>(deltaTime);
        int dots = static_cast<int>(m_loadingAnimTimer * 2.0f) % 4;
        std::string text = "Loading audio devices";
        for (int i = 0; i < dots; ++i) text += ".";
        m_loadingLabel->setText(text);
        m_form.setHint(m_driverDropdown.get(), text);
        setDirty(true);
    }
}

bool AudioSettingsPage::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    if (AestraUI::NUIComponent::onMouseEvent(event))
        return true;
    if (m_form.onMouseWheel(event)) {
        setDirty(true);
        return true;
    }
    return false;
}


// ============================================================================
// Persistence
// ============================================================================

bool AudioSettingsPage::saveSettings() {
    const auto configPath = getAudioSettingsConfigPath();
    std::string savedOutput, savedInput; // the names in the file, before it is written over
    {
        std::ifstream before(configPath);
        for (std::string l; std::getline(before, l);) {
            if (l.rfind("device_name=", 0) == 0) savedOutput = l.substr(12);
            else if (l.rfind("input_device_name=", 0) == 0) savedInput = l.substr(18);
        }
    }
    std::ostringstream file;
    // Driver/device lists are populated asynchronously. An unpopulated
    // dropdown reports 0 — a legal device id — so writing it blindly is how
    // a stored selection got destroyed (#648). Persist the last known value
    // until the list has actually loaded.
    // "Has a selection", not "has items". clearItems() leaves selectedIndex_
    // at -1 and setSelectedByValue() silently no-ops when the value is
    // absent, so a repopulated list whose stored device is gone is populated
    // with nothing selected — and getSelectedValue() reports 0 there, which
    // is a legal device id. getSelectedItem() is the accessor that can say
    // "nothing" without inventing a value.
    using Aestra::Settings::valueToPersist;
    const auto hasSelection = [](const auto& dropdown) {
        return dropdown && dropdown->getItemCount() > 0 && dropdown->getSelectedItem().has_value();
    };

    const auto activeType = m_audioManager ? m_audioManager->getActiveDriverType() : AudioDriverType::UNKNOWN;
    const auto driverSave = Aestra::Settings::driverToSave(
        m_audioManager ? m_pickedDriverType : Aestra::Settings::kNoPersistedValue, activeType != AudioDriverType::UNKNOWN,
        static_cast<int>(activeType), static_cast<int>(AudioDriverType::DUMMY), hasSelection(m_driverDropdown),
        m_driverDropdown->getSelectedValue(), m_savedDriverType);
    const int driverValue = driverSave.driver;
    int deviceValue = valueToPersist(hasSelection(m_deviceDropdown),
                                           m_deviceDropdown->getSelectedValue(), m_savedDeviceId);
    int inputDeviceValue = valueToPersist(hasSelection(m_inputDeviceDropdown),
                                                m_inputDeviceDropdown->getSelectedValue(), m_savedInputDeviceId);

    // A driver was picked and is not saved yet: what plays now is written, not the lists. They hold the devices of the one
    // before it until they have loaded, and the silent driver when the pick did not open.
    const bool savePlaying = m_audioManager && m_pickedDriverType != Aestra::Settings::kNoPersistedValue;
    std::string playingOn, recordingFrom;
    if (savePlaying) {
        const auto playing = m_audioManager->getCurrentConfig();
        if (driverSave.stillPicked == Aestra::Settings::kNoPersistedValue) {
            deviceValue = static_cast<int>(playing.deviceId);
            playingOn = playing.outputName;
            recordingFrom = m_audioManager->getActiveInputName();
            inputDeviceValue = recordingFrom.empty() ? 0 : static_cast<int>(playing.inputDeviceId);
            if (recordingFrom.empty()) recordingFrom = savedInput; // no input here: the one chosen before is not forgotten
        } else {
            deviceValue = valueToPersist(false, deviceValue, m_savedDeviceId);
            inputDeviceValue = valueToPersist(false, inputDeviceValue, m_savedInputDeviceId);
            playingOn = savedOutput;
            recordingFrom = savedInput;
        }
    }

    file << "driver=" << driverValue << "\n";
    file << "device=" << deviceValue << "\n";
    file << "input_device=" << inputDeviceValue << "\n";
    // Ids are list positions and shift as devices come and go; the name is what the selection means.
    // A list with no device (not loaded yet, or a driver without inputs) says nothing about the name saved before: it is kept.
    std::vector<std::pair<std::string, int>> outputs, inputs;
    {
        std::lock_guard<std::mutex> lock(m_deviceDataMutex); // the lists can be loading right now
        outputs = m_cachedDevices.outputDevices;
        inputs = m_cachedDevices.inputDevices;
    }
    const auto nameFor = [](const std::vector<std::pair<std::string, int>>& list, int id, const std::string& before) {
        if (list.empty() || list.front().second < 0) return before; // -1: the "none found" row
        for (const auto& [name, deviceId] : list) if (deviceId == id) return name;
        return std::string();
    };
    if (const auto n = savePlaying ? playingOn : nameFor(outputs, deviceValue, savedOutput); !n.empty()) file << "device_name=" << n << "\n";
    if (const auto n = savePlaying ? recordingFrom : nameFor(inputs, inputDeviceValue, savedInput); !n.empty()) file << "input_device_name=" << n << "\n";
    // Match system (0) saves the rate playing now beside samplerate_fixed=0, so a driver with no rate of its own reopens it (#1618).
    const int pickedRate = m_sampleRateDropdown->getSelectedValue();
    const int rateToSave = pickedRate > 0 ? pickedRate : (m_audioManager ? static_cast<int>(m_audioManager->getCurrentConfig().sampleRate) : 0);
    if (rateToSave > 0) file << "samplerate=" << rateToSave << "\n";
    file << "samplerate_fixed=" << (pickedRate > 0 ? 1 : 0) << "\n";
    file << "buffersize=" << m_bufferSizeDropdown->getSelectedValue() << "\n";
    file << "quality_preset=" << m_qualityPresetDropdown->getSelectedValue() << "\n";
    file << "resampling=" << m_resamplingDropdown->getSelectedValue() << "\n";
    file << "threads=" << m_threadCountInput->getValue() << "\n";
    file << "dc_removal=" << (m_dcRemovalToggle->isOn() ? "1" : "0") << "\n";
    file << "master_limiter=" << (m_softClippingToggle->isOn() ? "1" : "0") << "\n";
    file << "preview_ducking_db=" << m_previewDuckingDropdown->getSelectedValue() << "\n";
    file << "multi_threading=" << (m_multiThreadingToggle->isOn() ? "1" : "0") << "\n";
    file << "stop_cuts_sound=" << (m_stopCutsSoundToggle->isOn() ? "1" : "0") << "\n";
    if (!Aestra::replaceWholeFile(configPath, file.str())) {
        Log::error("[AudioSettingsPage] Failed to save settings to " + configPath.string());
        return false; // the old file is whole, and the pick is still to be saved
    }
    m_savedDriverType = driverValue;
    m_savedDeviceId = deviceValue;
    m_savedInputDeviceId = inputDeviceValue;
    m_pickedDriverType = driverSave.stillPicked;
    Log::info("[AudioSettingsPage] Settings saved to " + configPath.string());
    return true;
}

void AudioSettingsPage::loadSettings() {
    bool isLegacy = false;
    const auto configPath = getAudioSettingsConfigPath(&isLegacy);
    std::ifstream file(configPath);
    if (!file.is_open()) {
        Log::info("[AudioSettingsPage] No saved settings found. Using defaults.");
        return;
    }

    Log::info("[AudioSettingsPage] Loading settings...");

    // During initialization, we skip the audio manager calls.
    // The stream was opened once by AudioEngineController.
    // AudioDeviceManager's equality checks guard against unnecessary reopens on direct calls.
    // We only need to populate the UI dropdowns to reflect saved values.
    // After init, user interactions via dropdown callbacks will handle audio changes.
    const bool skipAudioCalls = m_isInitializing;
    // Saved devices are found by name (ids shift as devices come and go); the id is only the fallback.
    std::string savedDeviceName, savedInputName;
    {
        std::ifstream names(configPath);
        std::string l;
        while (std::getline(names, l)) {
            if (l.rfind("device_name=", 0) == 0) savedDeviceName = l.substr(12);
            else if (l.rfind("input_device_name=", 0) == 0) savedInputName = l.substr(18);
        }
    }
    std::vector<Aestra::DeviceChoiceCandidate> candidates;
    if (m_audioManager)
        for (const auto& d : m_audioManager->getDevices())
            candidates.push_back({static_cast<int>(d.id), d.name, static_cast<int>(d.maxInputChannels), static_cast<int>(d.maxOutputChannels)});
#ifdef __linux__
    constexpr bool offersMatchSystem = true; // addSampleRateItems()
#else
    constexpr bool offersMatchSystem = false;
#endif
    // The rate and its fixed flag come from the shared parser, which trims keys as startup's reader does (#1618).
    Aestra::AudioSettings parsedRate;
    {
        std::ifstream again(configPath);
        parsedRate = Aestra::parseAudioSettings(again);
    }
    const bool rateWasPicked = parsedRate.sampleRateFixed == 1;
    std::string line;
    while (std::getline(file, line)) {
        auto pos = line.find('=');
        if (pos == std::string::npos) continue;
        
        std::string key = line.substr(0, pos);
        std::string valStr = line.substr(pos + 1);
        int val = 0;
        try {
            val = std::stoi(valStr);
        } catch (const std::invalid_argument&) {
            continue;
        } catch (const std::out_of_range&) {
            continue;
        }

        if (key == "driver") {
            m_savedDriverType = val;
            // Apply driver to engine FIRST to ensure device listing works
            if (m_audioManager && !skipAudioCalls) {
                m_audioManager->setPreferredDriverType((AudioDriverType)val);
            }
            m_driverDropdown->setSelectedByValue(val);
        }
        else if (key == "device") {
            val = Aestra::resolveSavedDeviceId(candidates, savedDeviceName, val, false);
            m_savedDeviceId = val;
            if (m_audioManager && !skipAudioCalls) m_audioManager->switchDevice((uint32_t)val);
            m_deviceDropdown->setSelectedByValue(val);
        }
        else if (key == "input_device") {
            val = Aestra::resolveSavedDeviceId(candidates, savedInputName, val, true);
            m_savedInputDeviceId = val;
            if (m_audioManager && !skipAudioCalls) m_audioManager->switchInputDevice((uint32_t)val);
            m_inputDeviceDropdown->setSelectedByValue(val);
        }
        else if (key == "samplerate") {
            continue; // after the loop, from parsedRate
        }
        else if (key == "buffersize") {
            if (m_audioManager && !skipAudioCalls) m_audioManager->setBufferSize((uint32_t)val);
            m_bufferSizeDropdown->setSelectedByValue(val);
        }
        else if (key == "quality_preset") {
            m_qualityPresetDropdown->setSelectedByValue(val);
        }
        else if (key == "resampling") {
            m_resamplingDropdown->setSelectedByValue(val);
        }
        else if (key == "threads") {
            m_threadCountInput->setValue(val);
        }
        else if (key == "dc_removal") {
            m_dcRemovalToggle->setOn(val == 1);
        }
        else if (key == "stop_cuts_sound") {
            m_stopCutsSoundToggle->setOn(val == 1);
        }
        else if (key == "master_limiter") {
            m_softClippingToggle->setOn(val == 1);
            if (m_audioEngine)
                m_audioEngine->setSafetyLimiterEnabled(val == 1);
        }
        else if (key == "preview_ducking_db") {
            m_previewDuckingDropdown->setSelectedByValue(val);
            if (m_audioEngine)
                m_audioEngine->setPreviewDuckingAttenuationDb(static_cast<float>(m_previewDuckingDropdown->getSelectedValue()));
        }
        else if (key == "multi_threading") {
            m_multiThreadingToggle->setOn(val == 1);
        }
    }
    
    // Only a picked rate is put back (#1618): a rate saved beside samplerate_fixed=0, or by a version from before it,
    // stands for Match system, which the stream already follows.
    if (offersMatchSystem && !rateWasPicked) {
        m_sampleRateDropdown->setSelectedByValue(0);
        m_acceptedRateChoice = 0;
    } else if (Aestra::isPlausibleSampleRate(parsedRate.sampleRate)) {
        if (m_audioManager && !skipAudioCalls) m_audioManager->setSampleRate(static_cast<uint32_t>(parsedRate.sampleRate));
        m_sampleRateDropdown->setSelectedByValue(parsedRate.sampleRate);
        m_acceptedRateChoice = m_sampleRateDropdown->getSelectedValue();
    }

    // Apply what was loaded, but do NOT persist: hydrating the page is a read.
    // Before #648 this called applyChanges(), whose final act is saveSettings() —
    // which ran while the async device lists were still empty and wrote 0 over
    // the user's stored device ids.
    applyEngineSettings();
    Log::info("[AudioSettingsPage] Settings loaded successfully.");

    if (isLegacy) {
        // Deliberately does NOT write. Initialisation is read-only (#648), and
        // this was the last remaining write reachable from the load path — with
        // the async device lists still empty, so it could persist 0 over stored
        // device ids exactly like the applyChanges() call removed above.
        //
        // Nothing is lost by deferring: saveSettings() resolves the path through
        // getAudioSettingsConfigPath(), which returns the LEGACY file whenever
        // that is the one that exists. The old call therefore rewrote the legacy
        // file in place — the "migrating to app-data" it logged never happened.
        // Migration needs its own change with a real destination; it is not a
        // side effect of opening a dialog.
        Log::info("[AudioSettingsPage] Loaded from legacy path; migration deferred to an explicit save.");
    }
}



void AudioSettingsPage::addSampleRateItems(int selected) {
#ifdef __linux__
    m_sampleRateDropdown->addItem("Match system", 0);
    selected = 0; // a saved pick is put back by loadSettings()
#endif
    for (int rate : {44100, 48000, 88200, 96000}) m_sampleRateDropdown->addItem(std::to_string(rate) + " Hz", rate);
    m_sampleRateDropdown->setSelectedByValue(selected);
    m_acceptedRateChoice = m_sampleRateDropdown->getSelectedValue();
}

// Not the device's rate read now: a rate picked earlier in this visit has already switched a shared device, and the
// backend's list keeps the rate it first saw. Staying put switches nothing more; the next start follows the device.
uint32_t AudioSettingsPage::matchSystemRate() const {
    return m_audioManager ? m_audioManager->getCurrentConfig().sampleRate : Aestra::kDefaultStreamRate;
}

std::string AudioSettingsPage::rateHint() const {
    const bool picked = m_sampleRateDropdown && m_sampleRateDropdown->getSelectedValue() > 0;
    const bool sharesDevice = m_audioManager && driverSharesDeviceRate(m_audioManager->getActiveDriverType());
    return picked && sharesDevice ? "Other apps on this device switch to it too" : std::string();
}

bool AudioSettingsPage::isPlayingTestSound() const {
    if (m_audioEngine) return m_audioEngine->isTestToneEnabled();
    return false;
}

void AudioSettingsPage::setPlayingTestSound(bool playing) {
    if (m_audioEngine) {
        m_audioEngine->setTestToneEnabled(playing);
        if (m_testSoundButton) {
            m_testSoundButton->setText(playing ? "Stop sound" : "Test sound");
        }
    }
}

//==============================================================================
// Async Device Loading
//==============================================================================

void AudioSettingsPage::startAsyncDeviceLoad() {
    // This is the only path that may call getAvailableDriverTypes()/getDevices()
    // (blocking hardware enumeration) — keep those calls on the worker thread (#256).

    // If a load is already in flight, don't drop this request — the in-flight
    // results may be for a stale driver selection. Remember it and re-enumerate
    // once the current load finishes (consumed in onUpdate()).
    if (m_isLoadingDevices.load()) {
        m_deviceReloadPending = true;
        return;
    }
    
    m_isLoadingDevices.store(true);
    m_deviceDataReady = false;
    
    // Show loading indicator
    if (m_loadingLabel) {
        m_loadingLabel->setVisible(true);
    }
    
    // Disable dropdowns while loading
    if (m_driverDropdown) m_driverDropdown->setEnabled(false);
    if (m_deviceDropdown) m_deviceDropdown->setEnabled(false);
    if (m_inputDeviceDropdown) m_inputDeviceDropdown->setEnabled(false);
    
    Log::info("[AudioSettingsPage] Starting async device enumeration...");
    
    // Start background thread
    if (m_deviceLoadThread.joinable()) {
        m_deviceLoadThread.join();
    }
    
    m_deviceLoadThread = std::thread([this]() {
        CachedDeviceData data;

        // Backend enumeration can throw (e.g. RtAudio errors). An uncaught
        // exception in a std::thread calls std::terminate, and the page would
        // stay stuck in the loading state — catch, log, and publish fallback
        // data so the UI always recovers.
        try {
            // === Enumerate driver types ===
            auto types = m_audioManager->getAvailableDriverTypes();
            for (int i = 0; i < static_cast<int>(types.size()); ++i) {
                std::string name = "Unknown";
                if (types[i] == AudioDriverType::WASAPI_SHARED)
                    name = "WASAPI Shared";
                else if (types[i] == AudioDriverType::WASAPI_EXCLUSIVE)
                    name = "WASAPI Exclusive";
                else if (types[i] == AudioDriverType::ASIO_EXTERNAL)
                    name = "ASIO (External)";
                else if (types[i] == AudioDriverType::ASIO_Aestra)
                    name = "ASIO (Aestra)";
                else if (types[i] == AudioDriverType::DIRECTSOUND)
                    name = "DirectSound";
                else if (types[i] == AudioDriverType::RTAUDIO)
                    name = "RtAudio (Auto)";
                else if (types[i] == AudioDriverType::PULSEAUDIO)
                    name = "PulseAudio";
                else if (types[i] == AudioDriverType::ALSA)
                    name = "ALSA";
                else if (types[i] == AudioDriverType::JACK)
                    name = "JACK";
                else if (types[i] == AudioDriverType::DUMMY)
                    name = "No sound";

                data.driverTypes.push_back({name, static_cast<int>(types[i])});
            }

            data.currentDriverType = static_cast<int>(m_audioManager->getActiveDriverType());

            // === Enumerate devices ===
            auto devices = m_audioManager->getDevices();
            for (const auto& dev : devices) {
                if (dev.maxOutputChannels > 0) {
                    data.outputDevices.push_back({dev.name, static_cast<int>(dev.id)});
                }
                if (dev.maxInputChannels > 0) {
                    data.inputDevices.push_back({dev.name, static_cast<int>(dev.id)});
                }
            }

            auto currentConfig = m_audioManager->getCurrentConfig();
            data.currentDeviceId = static_cast<int>(currentConfig.deviceId);
            data.currentInputDeviceId = static_cast<int>(currentConfig.inputDeviceId);
            data.currentSampleRate = static_cast<int>(currentConfig.sampleRate);
        } catch (const std::exception& e) {
            Log::error(std::string("[AudioSettingsPage] Device enumeration failed: ") + e.what());
        } catch (...) {
            Log::error("[AudioSettingsPage] Device enumeration failed with unknown error");
        }

        // Fallbacks apply to both the empty-hardware and the failure case
        if (data.driverTypes.empty()) {
            data.driverTypes.push_back({"DirectSound", static_cast<int>(AudioDriverType::DIRECTSOUND)});
        }
        if (data.outputDevices.empty()) {
            data.outputDevices.push_back({ "No Output Devices Found", -1 });
        }
        if (data.inputDevices.empty()) {
            data.inputDevices.push_back({ "No Input Devices Found", -1 });
        }

        // Store results thread-safely
        {
            std::lock_guard<std::mutex> lock(m_deviceDataMutex);
            m_cachedDevices = std::move(data);
            m_deviceDataReady = true;
        }
        
        m_isLoadingDevices.store(false);
        Log::info("[AudioSettingsPage] Async device enumeration complete!");
    });
}

void AudioSettingsPage::onDeviceLoadComplete() {
    // Apply cached data to UI (called from main thread)
    std::lock_guard<std::mutex> lock(m_deviceDataMutex);

    // Guard: during UI population, dropdown selection changes must NOT
    // call AudioDeviceManager setters. The stream is already open — UI
    // hydration must not mutate audio device state.
    m_isPopulatingDeviceUI = true;

    // Stored intent wins over the active value whenever the saved entry is
    // actually present (#648). Populating used to select the *current* value
    // unconditionally, discarding what loadSettings() had restored — so the next
    // save persisted the runtime value over the user's choice.
    using Aestra::Settings::selectionAfterPopulate;
    const auto hasDriver = [](const auto& entries, int value) {
        for (const auto& [name, entryValue] : entries) {
            (void)name;
            if (static_cast<int>(entryValue) == value) return true;
        }
        return false;
    };
    const auto hasDevice = [](const auto& devices, int id) {
        for (const auto& [name, deviceId] : devices) {
            (void)name;
            if (static_cast<int>(deviceId) == id) return true;
        }
        return false;
    };

    // A driver was just picked: the saved driver and device numbers belong to the one before it, and selecting them put
    // the list back on ASIO as soon as it had loaded (beta report, 28 Dec 2026). Show what plays now.
    const bool pickNotSaved = m_pickedDriverType != Aestra::Settings::kNoPersistedValue;
    const bool refused = pickNotSaved && m_pickedDriverType != m_cachedDevices.currentDriverType;
    const int savedDriver = pickNotSaved ? Aestra::Settings::kNoPersistedValue : m_savedDriverType;
    const int savedDevice = pickNotSaved ? Aestra::Settings::kNoPersistedValue : m_savedDeviceId;
    const int savedInput = pickNotSaved ? Aestra::Settings::kNoPersistedValue : m_savedInputDeviceId;

    // Populate driver dropdown
    m_driverDropdown->clearItems();
    for (const auto& [name, value] : m_cachedDevices.driverTypes) {
        m_driverDropdown->addItem(name, value);
    }
    // Stored intent wins here too. Selecting currentDriverType unconditionally
    // discarded what loadSettings() restored, exactly as it did for the device
    // dropdowns before this PR.
    m_driverDropdown->setSelectedByValue(selectionAfterPopulate(
        savedDriver, hasDriver(m_cachedDevices.driverTypes, savedDriver),
        m_cachedDevices.currentDriverType));
    
    // Populate device dropdown
    m_deviceDropdown->clearItems();
    for (const auto& [name, id] : m_cachedDevices.outputDevices) {
        m_deviceDropdown->addItem(name, id);
    }
    m_deviceDropdown->setSelectedByValue(selectionAfterPopulate(
        savedDevice, hasDevice(m_cachedDevices.outputDevices, savedDevice),
        static_cast<int>(m_cachedDevices.currentDeviceId)));

    m_inputDeviceDropdown->clearItems();
    for (const auto& [name, id] : m_cachedDevices.inputDevices) {
        m_inputDeviceDropdown->addItem(name, id);
    }
    m_inputDeviceDropdown->setSelectedByValue(selectionAfterPopulate(
        savedInput, hasDevice(m_cachedDevices.inputDevices, savedInput),
        static_cast<int>(m_cachedDevices.currentInputDeviceId)));
    
    // Populate sample rates
    if (m_sampleRateDropdown->getItemCount() == 0) addSampleRateItems(m_cachedDevices.currentSampleRate);
    
    // Populate buffer sizes
    if (m_bufferSizeDropdown->getItemCount() == 0) {
        m_bufferSizeDropdown->addItem("64 samples", 64);
        m_bufferSizeDropdown->addItem("128 samples", 128);
        m_bufferSizeDropdown->addItem("256 samples", 256);
        m_bufferSizeDropdown->addItem("512 samples", 512);
        m_bufferSizeDropdown->addItem("1024 samples", 1024);
        m_bufferSizeDropdown->addItem("2048 samples", 2048);
        m_bufferSizeDropdown->setSelectedByValue(256);
    }
    
    // Hide loading indicator
    if (m_loadingLabel) {
        m_loadingLabel->setVisible(false);
    }
    m_form.setHint(m_driverDropdown.get(), refused ? "that one did not open" : "");

    // Re-enable dropdowns
    if (m_driverDropdown) m_driverDropdown->setEnabled(true);
    if (m_deviceDropdown) m_deviceDropdown->setEnabled(true);
    if (m_inputDeviceDropdown) m_inputDeviceDropdown->setEnabled(true);
    
    updateLatencyEstimate();

    m_isPopulatingDeviceUI = false;

    Log::info("[AudioSettingsPage] UI populated with device data");
}

} // namespace Aestra
