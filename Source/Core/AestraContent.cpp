// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
/**
 * @file AestraContent.cpp
 * @brief Main content area for Aestra - Implementation
 */

// Include panel headers FIRST to define complete types before AestraContent.h forward declarations
#include "../Components/TransportModuleStyle.h"
#include "AestraContent.h"
#include "UnitSignalColor.h"
#include "SamplerEditHistory.h"
#include "ArsenalSoundSetWiring.h"
#include "FloatingPanelDescriptors.h"

namespace {
// Frames (≈1s at 60fps) the app waits for the engine to actually start the
// count-in metronome before degrading to plain playback (e.g. no live stream).
constexpr int kCountInStartupFrameLimit = 60;
} // namespace

#include "../AestraUI/Layout/NUILayoutAlgorithms.h"
#include "../AestraUI/Widgets/PluginBrowserPanel.h"
#include "../AestraUI/Widgets/PluginUIController.h"
#include "../AestraUI/Widgets/UIMixerInspector.h"
#include "../AestraUI/Widgets/UIMixerPanel.h"
#include "TakesPanel.h"
#include "Models/EditingUnit.h"
#include "ArsenalPanel.h"
#include "Models/ProjectReset.h"
#include "AudioGraphBuilder.h"
#include "AuditionEngine.h" // Audition Mode backend
#include "AuditionHub.h"  // Audition Mode UI
#include "Commands/ClipPlacement.h"
#include "Commands/PluginCommands.h"
#include "MidiInputService.h"
#include "MixerChannel.h"
#include "MixerPanel.h"
#include "PatternBrowserPanel.h"
#include "UISurfaceStoreProviders.h"
#include "PianoRollPanel.h"
#include "Plugin/AestraDelay.h"
#include "Plugin/AestraLFO.h"
#include "Plugin/AestraVerb.h"
#include "PluginManager.h"
#include "Plugin/PluginHostStatus.h"
#include "SampleEditorPanel.h"
#include "AudioClipEditorPanel.h"

// AestraUI includes
#include "../AestraUI/Base/NUIContextMenu.h"
#include "../AestraUI/Base/NUITextInput.h"
#include "../AestraUI/Core/NUIThemeSystem.h"
#include "../AestraUI/Graphics/NUIRenderer.h"
#include "../AestraUI/Platform/NUIPlatformBridge.h"
#include "../AestraUI/Widgets/NotificationToast.h"
#include "../AestraUI/Widgets/TrackColorPalette.h"

// Component includes
#include "AudioVisualizer.h"
#include "FileBrowser.h"
#include "FilePreviewPanel.h"
#include "TrackManagerUI.h"
#include "TransportBar.h"
#include "UISurfaceResolution.h"
#include "DockedRailWidths.h"
#include "DividerCoverage.h"

// App includes
#include "../App/ServiceLocator.h"

// Audio includes
#include "../AestraAudio/include/Commands/CommandRegistry.h"
#include "../AestraAudio/include/Commands/LoadSampleCommand.h"
#include "../AestraAudio/include/Playback/PlaybackContextController.h"
#include "../AestraCore/include/AestraLog.h"
#include "AudioEngine.h"
#include "ChannelSlotMap.h"
#include "ClipSource.h"
#include "MiniAudioDecoder.h"
#include "MixerViewModel.h"
#include "PlaybackGraphController.h"
#include "Plugin/SamplerPlugin.h"
#include "PreviewEngine.h"
#include "TrackManager.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

using namespace Aestra;
using namespace AestraUI;
using namespace Aestra::Audio;

namespace {
constexpr float kMinFileBrowserWidth = 260.0f;
constexpr float kMinPatternBrowserWidth = 96.0f;
constexpr float kMinTrackAreaWidth = 420.0f;
constexpr float kResizeHitWidth = 6.0f;

/**
 * One floating panel: the shared geometry plus the panel that owns it.
 *
 * `windowFor` is a pointer-to-member-function, so geometry and panel ownership are described by
 * the SAME row (before, two switches over ViewType: missing the second compiled clean and
 * returned nullptr at runtime). The geometry half lives in FloatingPanelDescriptors.h because it
 * needs no UI and PanelDescriptorRegistryTest checks it headlessly; the accessor pairing lives
 * here because &AestraContent::mixerWindowFor needs the class complete. The kWindowFor table below
 * shares the row order, and its size is asserted against kFloatingPanelGeometry.
 */
struct FloatingPanelDescriptor {
    Content::FloatingPanelGeometry geometry;
    std::shared_ptr<Audio::WindowPanel> (AestraContent::*windowFor)() const;
};

/** The panel accessor for each geometry row, in the same order. */
const std::array<std::shared_ptr<Audio::WindowPanel> (AestraContent::*)() const,
                 Content::kFloatingPanelGeometry.size()>&
floatingPanelWindowAccessors() {
    static const std::array<std::shared_ptr<Audio::WindowPanel> (AestraContent::*)() const,
                            Content::kFloatingPanelGeometry.size()> kWindowFor{{
        &AestraContent::mixerWindowFor,
        &AestraContent::sequencerWindowFor,
        &AestraContent::pianoRollWindowFor,
        &AestraContent::takesWindowFor,
    }};
    static_assert(kWindowFor.size() == Content::kFloatingPanelGeometry.size(),
                  "every geometry row needs a panel accessor, or panelForView returns nothing");
    return kWindowFor;
}

const std::array<FloatingPanelDescriptor, Content::kFloatingPanelGeometry.size()>&
floatingPanelDescriptors() {
    static const std::array<FloatingPanelDescriptor, Content::kFloatingPanelGeometry.size()> kDescriptors{{
        {Content::kFloatingPanelGeometry[0], floatingPanelWindowAccessors()[0]},
        {Content::kFloatingPanelGeometry[1], floatingPanelWindowAccessors()[1]},
        {Content::kFloatingPanelGeometry[2], floatingPanelWindowAccessors()[2]},
        {Content::kFloatingPanelGeometry[3], floatingPanelWindowAccessors()[3]},
    }};
    return kDescriptors;
}

/// The descriptor for @p view, or nullptr when the view is not a floating panel.
///
/// Returning nullptr rather than a default is the point. The old switch's
/// `default:` arm returned the MIXER's geometry for anything unrecognised, which
/// meant a caller asking for Playlist -- the workspace, not an overlay -- was
/// silently handed the mixer's store key and size. Callers that need a fallback
/// now have to say so, and the ones that did not have a fallback say nothing.
const FloatingPanelDescriptor* floatingPanelDescriptor(ViewType view) {
    for (const FloatingPanelDescriptor& d : floatingPanelDescriptors()) {
        if (d.geometry.view == view)
            return &d;
    }
    return nullptr;
}

const Content::FloatingPanelGeometry& floatingPanelSpec(ViewType view) {
    const FloatingPanelDescriptor* d = floatingPanelDescriptor(view);
    if (!d) {
        // A floating view with no descriptor is a registration bug, and the next
        // panel that forgets one is exactly how it gets here. Log loudly and
        // return the mixer's geometry rather than reading past the end: the
        // fallback keeps the UI usable while naming the actual defect.
        AESTRA_LOG_WARNING("No floating-panel descriptor for ViewType " +
                           std::to_string(static_cast<int>(view)) + "; falling back to the mixer");
        return floatingPanelDescriptors().front().geometry;
    }
    return d->geometry;
}

Layout::NUIWindowRect toWindowRect(const NUIRect& rect) {
    return Layout::NUIWindowRect(rect.x, rect.y, rect.width, rect.height);
}

int64_t panelNowSeconds() {
    return static_cast<int64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
            .count());
}

std::vector<float> buildPreviewWaveform(const std::vector<float>& samples, uint32_t channels, size_t targetSize = 128) {
    std::vector<float> waveform(targetSize, 0.0f);
    if (samples.empty() || channels == 0 || targetSize == 0) {
        return waveform;
    }

    const size_t totalFrames = samples.size() / channels;
    if (totalFrames == 0) {
        return waveform;
    }

    const double framesPerBin = static_cast<double>(totalFrames) / static_cast<double>(targetSize);
    for (size_t bin = 0; bin < targetSize; ++bin) {
        const size_t startFrame = static_cast<size_t>(static_cast<double>(bin) * framesPerBin);
        const size_t endFrame =
            std::min(totalFrames, static_cast<size_t>(static_cast<double>(bin + 1) * framesPerBin) + 1);

        float peak = 0.0f;
        for (size_t frame = startFrame; frame < endFrame; ++frame) {
            float sum = 0.0f;
            for (uint32_t ch = 0; ch < channels; ++ch) {
                sum += std::abs(samples[frame * channels + ch]);
            }
            peak = std::max(peak, sum / static_cast<float>(channels));
        }
        waveform[bin] = std::min(1.0f, peak);
    }

    return waveform;
}

std::vector<float> buildEditorWaveform(const std::vector<float>& samples, uint32_t channels, uint32_t sampleLength,
                                       size_t buckets = 1024) {
    std::vector<float> waveform;
    if (samples.empty() || channels == 0 || sampleLength == 0 || buckets == 0) {
        return waveform;
    }

    const size_t framesPerBucket = std::max<size_t>(1, static_cast<size_t>(sampleLength) / buckets);
    waveform.reserve(buckets * 2);
    for (size_t bucket = 0; bucket < buckets; ++bucket) {
        const size_t startFrame = bucket * framesPerBucket;
        const size_t endFrame = std::min<size_t>(static_cast<size_t>(sampleLength), startFrame + framesPerBucket);
        if (startFrame >= endFrame) {
            waveform.push_back(0.0f);
            waveform.push_back(0.0f);
            continue;
        }

        float minV = 1.0f;
        float maxV = -1.0f;
        for (size_t frame = startFrame; frame < endFrame; ++frame) {
            const size_t idx = frame * channels;
            const float mono = (channels > 1) ? 0.5f * (samples[idx] + samples[idx + 1]) : samples[idx];
            minV = std::min(minV, mono);
            maxV = std::max(maxV, mono);
        }
        waveform.push_back(maxV);
        waveform.push_back(minV);
    }
    return waveform;
}
} // namespace

// =============================================================================
// SECTION: Construction
// =============================================================================

AestraContent::~AestraContent() {
    m_musicalTyping.releaseAllNotes();
    if (m_audioEngine) {
        m_audioEngine->setPreviewEngine(nullptr);
    }

    // TrackManager may be shared outside this component; clear the stored owner callbacks before member teardown.
    if (m_trackManager) {
        m_trackManager->setStopPreviewCallback(nullptr);
        m_trackManager->setOnTakeCommitted(nullptr);
    }

    // Cancel any running plugin scan, wake pending approvals, and join the
    // scanner thread before content teardown; drop any stale queued UI work.
    auto& pm = Aestra::Audio::PluginManager::getInstance();
    pm.getScanner().cancelAndJoin();
    clearMainThreadTasks();

    // Clean up temporary audition files
    for (const auto& file : m_tempFiles) {
        try {
            if (std::filesystem::exists(file)) {
                std::filesystem::remove(file);
                AESTRA_LOG_DEBUG("[AestraContent] Deleted temp audition file: " + file);
            }
        } catch (const std::exception& e) {
            // Log but don't fail cleanup
            AESTRA_LOG_WARNING("[AestraContent] Failed to delete temp file: " + std::string(e.what()));
        }
    }
}

void AestraContent::wireFloatingPanel(const std::shared_ptr<Audio::WindowPanel>& panel, Audio::ViewType view) {
    const Content::FloatingPanelGeometry& spec = floatingPanelSpec(view);
    panel->setOnMaximizeToggle([this, view](bool maximized) {
        UISurfaceGeometry prior = panelPreference(view);
        savePanelPreference(view, captureMaximizeToggle(prior, maximized, panelNowSeconds()));
        applyPanelPreference(view);
    });
    panel->setOnDragStart([this, view](const AestraUI::NUIPoint& pos) { beginPanelDrag(view, pos); });
    panel->setOnDragMove([this, view](const AestraUI::NUIPoint& pos) { updatePanelDrag(view, pos); });
    panel->setOnDragEnd([this, view]() { endPanelDrag(view); });
    panel->setMinimumPanelSize(static_cast<float>(spec.minWidth), static_cast<float>(spec.minHeight));
    wirePanelMode(panel, view);
    panel->setOnResizeMove([this, view, weakPanel = std::weak_ptr<Audio::WindowPanel>(panel)](
                               const AestraUI::NUIRect& proposed) {
        // Inbound clamp only: the gesture may saturate at an edge, but what is
        // stored comes from capture, never from a clamped-back write.
        const AestraUI::NUIRect clamped = clampRectToAllowed(proposed, computePlacementRegion());
        UISurfaceGeometry prior = panelPreference(view);
        const Layout::NUIWindowRect region = toWindowRect(computePlacementRegion());
        savePanelPreference(view, captureSurfaceGesture(prior, toWindowRect(clamped), region, panelNowSeconds()));
        if (auto livePanel = weakPanel.lock()) {
            static_cast<void>(livePanel);
            applyPanelPreference(view);
        }
        setDirty(true);
    });
}

std::shared_ptr<Audio::WindowPanel> AestraContent::panelForView(Audio::ViewType view) {
    // The same row that carries the geometry carries the panel, so there is no
    // second place to forget. A view with no descriptor is not a floating panel
    // -- Playlist and anything a future ViewType adds are answered with nullptr,
    // which is what the old `default:` arm did.
    const FloatingPanelDescriptor* d = floatingPanelDescriptor(view);
    return d ? (this->*(d->windowFor))() : nullptr;
}

std::shared_ptr<Audio::WindowPanel> AestraContent::mixerWindowFor() const { return m_mixerPanel; }
std::shared_ptr<Audio::WindowPanel> AestraContent::pianoRollWindowFor() const { return m_pianoRollPanel; }
std::shared_ptr<Audio::WindowPanel> AestraContent::sequencerWindowFor() const { return m_sequencerPanel; }
std::shared_ptr<Audio::WindowPanel> AestraContent::takesWindowFor() const { return m_takesPanel; }

Aestra::UISurfaceStoreFile* AestraContent::surfaceStore() const {
    auto* store = Aestra::ServiceLocator::get<Aestra::UISurfaceStoreFile>();
    if (!store) {
        static bool warned = false;
        if (!warned) {
            AESTRA_LOG_WARNING("No UI preference store; floating-panel geometry will not persist");
            warned = true;
        }
    }
    return store;
}

Aestra::UISurfaceGeometry AestraContent::panelPreference(Audio::ViewType view) const {
    const Content::FloatingPanelGeometry& spec = floatingPanelSpec(view);
    if (auto* store = surfaceStore()) {
        if (const auto stored = store->surfaceGeometry(spec.storeKey)) {
            return *stored;
        }
    }
    return defaultSurfacePreference(spec.defaultWidth, spec.defaultHeight, spec.defaultAnchorX, spec.defaultAnchorY, spec.defaultMaximized);
}

void AestraContent::savePanelPreference(Audio::ViewType view, const Aestra::UISurfaceGeometry& preference) {
    if (auto* store = surfaceStore()) {
        store->setSurfaceGeometry(floatingPanelSpec(view).storeKey, preference);
    }
}

AestraUI::NUIRect AestraContent::applyPanelPreference(Audio::ViewType view) {
    auto panel = panelForView(view);
    if (!panel) return {};
    if (placeFullWindowPanel(*panel)) return panel->getBounds(); // a full-area editor fills the window
    const Content::FloatingPanelGeometry& spec = floatingPanelSpec(view);
    const UISurfaceGeometry preference = panelPreference(view);
    const Layout::NUIWindowRect region = toWindowRect(computePlacementRegion());
    const Layout::NUISizeLimits limits{spec.minWidth, spec.minHeight};
    const auto placement = resolveSurfacePlacement(preference, region, limits);
    if (!placement.applicable) {
        return panel->getBounds();
    }
    const auto resolved = placement.resolved;
    const AestraUI::NUIRect applied(resolved.x, resolved.y, resolved.width, resolved.height);
    panel->setBounds(applied);
    panel->setMaximized(preference.maximized);
    return applied;
}

AestraContent::AestraContent()
    : m_musicalTyping([this](uint64_t unitId, uint8_t status, uint8_t data1, uint8_t data2) {
        return m_audioEngine && m_audioEngine->postLiveMidiEvent(unitId, status, data1, data2);
    }) {
    // Create layers
    m_workspaceLayer = std::make_shared<AestraUI::NUIComponent>();
    m_workspaceLayer->setId("WorkspaceLayer");
    addChild(m_workspaceLayer);

    m_overlayLayer = std::make_shared<OverlayLayer>();
    addChild(m_overlayLayer);

    // Create Plugin Controller
    m_pluginController = std::make_shared<PluginUIController>();
    m_pluginController->setPluginManager(&PluginManager::getInstance());
    m_pluginController->setPluginScanner(&PluginManager::getInstance().getScanner());
    m_pluginController->setPopupLayer(m_overlayLayer.get());
    wireEditorMode();
    // The inspector rack's per-click "+ Add Insert" menu is created on demand,
    // so it pulls the catalog here instead of via refreshPluginList().
    wirePluginFinders();
    // Editor-anchor persistence (V8-C14 step 5b): the controller resolves and
    // captures anchors, the app owns the store. Size crossing the boundary is
    // always the current intrinsic size — the record is anchor-only in
    // practice, and editors never maximize.
    m_pluginController->setEditorAnchorProvider(
        [this](const std::string& key) -> std::optional<AestraUI::Layout::NUIAnchoredRect> {
            auto* store = Aestra::ServiceLocator::get<Aestra::UISurfaceStoreFile>();
            if (!store) {
                return std::nullopt;
            }
            const auto stored = store->surfaceGeometry(key);
            if (!stored.has_value()) {
                return std::nullopt;
            }
            return AestraUI::Layout::NUIAnchoredRect{stored->anchorX, stored->anchorY, stored->width,
                                                     stored->height};
        },
        [this](const std::string& key, const AestraUI::Layout::NUIAnchoredRect& anchor) {
            auto* store = Aestra::ServiceLocator::get<Aestra::UISurfaceStoreFile>();
            if (!store) {
                return;
            }
            Aestra::UISurfaceGeometry preference;
            preference.anchorX = anchor.anchorX;
            preference.anchorY = anchor.anchorY;
            preference.width = anchor.width;
            preference.height = anchor.height;
            preference.maximized = false;
            preference.lastUsedAt = panelNowSeconds();
            store->setSurfaceGeometry(key, preference);
        });

    // Scoped subscriptions for playback-critical callbacks
    // Plugin loaded: mark project dirty
    m_connections.add(m_pluginController->pluginLoaded.subscribe([this](const auto&) {
        if (m_trackManager) {
            m_trackManager->markModified();
        }
    }));
    // Effect chain changed: request graph rebuild
    m_connections.add(m_pluginController->effectChainChanged.subscribe([this]() {
        if (m_playbackGraphController) {
            m_playbackGraphController->requestRebuild(TrackManager::GraphDirtyReason::EffectChainChanged);
        }
    }));

    // Create track manager for multi-track functionality
    m_trackManager = std::make_shared<TrackManager>();
    m_playbackContext = std::make_unique<Audio::PlaybackContextController>(*m_trackManager);

    // Register the Muse command factories once. They are stateless; the engine
    // and track model are supplied per command via CommandContext at parse time.
    Aestra::Audio::CommandRegistry::initialize();

    // TrackManager is owned by AestraContent, and the destructor clears this stored callback before teardown.
    m_trackManager->setStopPreviewCallback([this]() { stopSoundPreview(); });

    // A committed take creates a new track-owned lane in the model; expand the
    // recording track, rebuild the track view, and scroll the take lane into
    // view (FD-14 phase-5: take lanes must be discoverable, not silent rows).
    m_trackManager->setOnTakeCommitted([this](PlaylistLaneID laneId) {
        if (m_trackManagerUI) {
            m_trackManagerUI->revealLane(laneId);
        }
    });

    addDemoTracks();

    // Building the default project is not an edit (#653). addDemoTracks() calls
    // TrackManager::addChannel(), and addChannel legitimately marks
    // the project modified — so construction left every fresh launch dirty, and
    // closing without touching anything prompted "Unsaved Changes".
    //
    // resetToDefaultProject() already ends this way; only the constructor path
    // omitted it. The clear belongs here rather than inside addDemoTracks(),
    // which is named for what it adds and should not carry a surprising
    // dirty-state side effect for any future caller.
    m_trackManager->setModified(false);

    // Defer audio-engine wiring until setAudioEngine() receives the live controller engine.

    setupTrackManagerUI();
    setupTransportBar();
    setupBrowserPanels();
    setupMixerPanels();
    setupPianoRollPanel();
    setupArsenalPanels();
    setupHistoryAndTakesPanels();

    // Create Focus Toggle Buttons
    auto& theme = AestraUI::NUIThemeManager::getInstance();
    const auto& themeProps = theme.getCurrentTheme();
    m_viewToggle = std::make_shared<AestraUI::NUISegmentedControl>(
        std::vector<std::string>(WorkspaceFocusModel::kSegmentLabels.begin(),
                                 WorkspaceFocusModel::kSegmentLabels.end()));
    m_viewToggle->setCornerRadius(themeProps.radiusL);             // tokenized: 12.0
    m_viewToggle->setAccentColor(theme.getColor("primary"));        // tokenized: theme accent
    m_viewToggle->setOnSelectionChanged([this](size_t index) {
        ViewFocus newFocus = WorkspaceFocusModel::focusForSegmentIndex(index);

        // Read before the switch moves anything (WorkspaceFocusModel::panelOpenForTabClick has the rule).
        const auto open = [this, newFocus](Audio::ViewType view) { const auto state = getViewOpenState(view); return WorkspaceFocusModel::panelOpenForTabClick(newFocus, state.visible, state.requestedOpen); };
        const bool pianoRollOpen = open(Audio::ViewType::PianoRoll);
        const bool arsenalOpen = open(Audio::ViewType::Sequencer);

        // This callback is the user's click: setViewFocus() mirrors programmatic switches into the tabs with
        // syncSelectedIndex(), which does not land here, so a mode change alone never opens a panel.
        setViewFocus(newFocus);

        switch (WorkspaceFocusModel::panelRequestForTabClick(newFocus, pianoRollOpen, arsenalOpen)) {
        case WorkspaceFocusModel::TabPanelRequest::ShowArsenal:
            setArsenalPanelVisible(true); // opens it, or raises it when it is open but covered
            break;
        case WorkspaceFocusModel::TabPanelRequest::HideArsenalPanels:
            setViewOpen(Audio::ViewType::PianoRoll, false); // the piano roll is an Arsenal editor, not a workspace
            setArsenalPanelVisible(false);
            break;
        case WorkspaceFocusModel::TabPanelRequest::None:
            break;
        }
    });

    // Initialize with Timeline mode as default (panel closed)
    m_viewToggle->setSelectedIndex(1); // Select "Timeline"
    setViewFocus(ViewFocus::Timeline);
    setArsenalPanelVisible(false);

    // History panel is now a tab in the segmented control (index 3)

    // Create compact master meters
    m_waveformVisualizer = std::make_shared<AestraUI::AudioVisualizer>();
    m_waveformVisualizer->setMode(AestraUI::AudioVisualizationMode::CompactWaveform);
    m_waveformVisualizer->setShowStereo(true);
    m_overlayLayer->addChild(m_waveformVisualizer);

    m_audioVisualizer = std::make_shared<AestraUI::AudioVisualizer>();
    m_audioVisualizer->setMode(AestraUI::AudioVisualizationMode::CompactMeter);
    m_audioVisualizer->setShowStereo(true);
    m_overlayLayer->addChild(m_audioVisualizer);

    // Add the Versions panel LAST to overlay so it is on top and receives mouse events first
    m_overlayLayer->addChild(m_takesPanel);

    // Status toast: topmost but mouse-transparent (no handlers), so it never
    // steals clicks from the panels beneath it.
    m_notificationToast = std::make_shared<AestraUI::NotificationToast>();
    m_notificationToast->setVisible(false);
    m_notificationToast->setAlwaysOnTop(true); m_overlayLayer->addChild(m_notificationToast); // above plugin windows

    // Initialize preview engine
    m_previewEngine = std::make_unique<PreviewEngine>();
    if (m_audioEngine) {
        m_audioEngine->setPreviewEngine(m_previewEngine.get());
    }
    m_previewIsPlaying = false;
    m_previewDuration = AestraUI::PreviewWindow::kSpanSeconds;

    // Add Transport Bar LAST to ensure it renders on top of sidebars (Z-Order Fix)
    if (m_transportBar) {
        m_workspaceLayer->addChild(m_transportBar);
    }

    syncViewState();
}

void AestraContent::setupTrackManagerUI() {
    // Create track manager UI (add to workspace)
    m_trackManagerUI = std::make_shared<TrackManagerUI>(m_trackManager); m_trackManagerUI->setSelectionModel(&m_selectionModel); // one selection (spec slice 2)
    m_playbackContext->setUiPatternMirror([this](bool patternMode) {
        if (m_trackManagerUI) {
            m_trackManagerUI->setPatternMode(patternMode);
        }
    });

    // Follow-playhead is the user's choice, remembered across launches (SPEC 3 §3.1, FD-23).
    // Default off; focus changes only suspend it (setFollowSuspended), never overwrite it.
    if (auto* store = surfaceStore()) {
        const bool follow = store->boolPreference(Aestra::UISurfaceKeys::kTimelineFollowPlayhead).value_or(false);
        const bool continuous =
            store->boolPreference(Aestra::UISurfaceKeys::kTimelineFollowContinuous).value_or(false);
        m_trackManagerUI->applyFollowPreference(follow, continuous ? TrackManagerUI::FollowMode::Continuous
                                                                   : TrackManagerUI::FollowMode::Page);
    }
    m_trackManagerUI->setOnFollowPreferenceChanged([this](bool enabled, TrackManagerUI::FollowMode mode) {
        if (auto* store = surfaceStore()) {
            store->setBoolPreference(Aestra::UISurfaceKeys::kTimelineFollowPlayhead, enabled);
            store->setBoolPreference(Aestra::UISurfaceKeys::kTimelineFollowContinuous,
                                     mode == TrackManagerUI::FollowMode::Continuous);
        }
    });

    // Wire up TrackManagerUI internal toggles to centralized authority (v3.1)
    m_trackManagerUI->setOnImportFailed([this](const std::string& message) { showToast(message); }); m_trackManagerUI->setOnProjectDropped([this](const std::string& path) { if (onOpenProjectRequested) onOpenProjectRequested(path); }); wireMidiDrops();
    m_trackManagerUI->setOnToggleMixer([this]() { toggleView(Audio::ViewType::Mixer); });
    m_trackManagerUI->setOnTogglePianoRoll([this]() { toggleView(Audio::ViewType::PianoRoll); });
    m_trackManagerUI->setOnOpenPatternInPianoRoll(
        [this](PatternID patternId, double openedFromBeat) { openPatternInPianoRoll(patternId, 0, openedFromBeat); });
    m_trackManagerUI->setOnOpenAudioClipEditor([this](ClipInstanceID clipId) { openAudioClipEditor(clipId); });
    m_trackManagerUI->setLetterKeysTaken([this]() { return m_musicalTyping.isEnabled() || (m_pianoRollPanel && m_pianoRollPanel->isVisible()); }); // S, O are notes then
    m_trackManagerUI->setOnBounceInPlace([this](const std::vector<ClipInstanceID>& ids) { bounceClipsInPlace(ids); });
    m_trackManagerUI->setOnToggleSequencer([this]() { toggleView(Audio::ViewType::Sequencer); });
    m_trackManagerUI->setOnTogglePlaylist([this]() { toggleView(Audio::ViewType::Playlist); });
    m_trackManagerUI->setOnLoopPresetChanged([this](int preset) {
        if (preset == 0 && m_playbackContext) m_playbackContext->setTimelineLoopZone(0.0, 0.0);
    });
    // The timeline loop goes through the playback context authority (its one writer), the
    // same path the piano roll's ruler zone uses in song mode.
    m_trackManagerUI->setOnLoopRegionUpdate([this](double startBeat, double endBeat) {
        if (m_playbackContext) {
            m_playbackContext->setTimelineLoopZone(startBeat, endBeat);
        }
    });
    m_trackManagerUI->setOnSelectionMade([this](double startBeat, double endBeat) {
        if (m_playbackContext) {
            m_playbackContext->setTimelineLoopZone(startBeat, endBeat);
        }
    });

    // Wire TrackManagerUI's graph dirty signal to PlaybackGraphController.
    // TrackManagerUI may emit graphDirty for async plugin operations.
    m_connections.add(m_trackManagerUI->graphDirty.subscribe([this]() {
        if (m_playbackGraphController) {
            m_playbackGraphController->requestRebuild(TrackManager::GraphDirtyReason::EffectChainChanged);
        }
    }));

    m_trackManagerUI->setOnShowRoutingGraph([this](uint32_t channelId) { showRoutingGraph(channelId); });
    // Audition Mode integration - sends track to Audition queue and switches mode
    m_trackManagerUI->setOnSendToAudition([this](uint32_t trackId, const std::string& trackName) {
        // 1. Ensure Audition engine exists
        if (!m_auditionEngine) {
            m_auditionEngine = std::make_shared<Audio::AuditionEngine>();
        }

        // 2. Determine project duration for full track bounce
        double projectDurationBeats = m_trackManager->getPlaylistModel().getTotalDurationBeats();
        if (projectDurationBeats < 0.1)
            projectDurationBeats = 16.0; // Default if empty

        // 3. Generate temporary file path
        auto tempDir = std::filesystem::temp_directory_path();
        auto tempFile =
            tempDir / ("AestraAudition_Track_" + std::to_string(trackId) + "_" +
                       std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) + ".wav");
        std::string tempPath = tempFile.string();

        // 4. Perform bounce (Offline rendering)
        AESTRA_LOG_DEBUG("[AestraContent] Bouncing track " + std::to_string(trackId) + " to " + tempPath);
        bool success =
            bounceRangeWithStreamPaused(0.0, projectDurationBeats, tempPath, static_cast<int32_t>(trackId));

        if (success) {
            m_tempFiles.push_back(tempPath);

            // 5. Add to queue, select it, play it and switch view
            m_auditionEngine->addToQueue(tempPath);

            size_t newIdx = m_auditionEngine->getQueue().size() - 1;
            m_auditionEngine->jumpToTrack(newIdx);
            claimAuditionPreview();
            m_auditionEngine->play();

            setViewFocus(ViewFocus::Audition);
        } else {
            AESTRA_LOG_ERROR("[AestraContent] Failed to bounce track to Audition.");
        }
    });

    m_trackManagerUI->setOnSendSelectionToAudition([this](double startBeat, double endBeat) {
        if (!m_auditionEngine) {
            m_auditionEngine = std::make_shared<Audio::AuditionEngine>();
        }

        // 1. Generate path
        auto tempDir = std::filesystem::temp_directory_path();
        auto tempFile =
            tempDir / ("AestraAudition_Selection_" +
                       std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) + ".wav");
        std::string tempPath = tempFile.string();

        // 2. Perform bounce (trackId -1 means Master Output)
        AESTRA_LOG_DEBUG("[AestraContent] Bouncing selection to " + tempPath);
        bool success = bounceRangeWithStreamPaused(startBeat, endBeat, tempPath, -1);

        if (success) {
            m_tempFiles.push_back(tempPath);

            // 3. Add to queue, select it, play it and switch view
            m_auditionEngine->addToQueue(tempPath);

            size_t newIdx = m_auditionEngine->getQueue().size() - 1;
            m_auditionEngine->jumpToTrack(newIdx);
            claimAuditionPreview();
            m_auditionEngine->play();

            setViewFocus(ViewFocus::Audition);
        } else {
            AESTRA_LOG_ERROR("[AestraContent] Failed to bounce selection to Audition.");
        }
    });
    m_trackManagerUI->setOnClipLibraryChanged([this]() {
        if (m_patternBrowser) {
            m_patternBrowser->refreshClips();
        }
    });

    m_workspaceLayer->addChild(m_trackManagerUI);
}

void AestraContent::setupTransportBar() {
    // Create transport bar (Moved to Workspace Layer and Early Init for correct Z-Order behind Sidebars)
    m_transportBar = std::make_shared<Aestra::TransportBar>();
    m_transportBar->setOnToggleView([this](Audio::ViewType view) { toggleView(view); });
    wireKeyModule(); // the KEY module: song key (undoable) and the typing keyboard root
    // Wire Transport to AudioEngine (timeline playback)
    m_transportBar->setOnPlay([this]() { handleTransportPlayRequest(); });
    m_transportBar->setOnPause([this]() {
        clearPendingCountIn();
        pauseFromCurrentFocus();
    });
    m_transportBar->setOnStop([this](bool hardStop) {
        clearPendingCountIn();
        stopFromCurrentFocus(hardStop);
        stopSoundPreview(); // the browser-owned voice, if any
        // Transport Stop also silences a clip loop owning the preview player (its panel poll only stops clip
        // playback when the SONG starts, so nothing else would silence it here).
        if (m_previewOwnership.current() == PreviewOwner::ClipEditor) {
            m_previewOwnership.release(PreviewOwner::ClipEditor);
            if (m_audioClipEditorPanel)
                m_audioClipEditorPanel->onClipPlaybackTakenOver();
            if (m_previewEngine)
                m_previewEngine->stop();
        }
    });
    m_transportBar->setOnRecord([this](bool recording) {
        if (!m_trackManager) {
            return;
        }
        const bool isRecordArmed = m_trackManager->isRecordArmed();
        // Nothing to record on: say so and don't arm. Arming first would set the record-armed flag with no
        // track to capture, so a later press on a new track would toggle it back off instead of recording.
        if (recording && !m_trackManager->hasArmedTracks()) {
            if (m_trackManager->getTrackCount() == 0) {
                showToast("No tracks: there is nothing to record onto. Add a track and arm it.");
            } else {
                showToast("No armed tracks: recording will capture nothing. Arm a track in the playlist.");
            }
            return;
        }
        if (recording != isRecordArmed) {
            // Through the playback context: an armed record ignores the piano-roll loop zone, so
            // the Arsenal loop is re-applied with the arm, not at the next play.
            if (m_playbackContext) {
                m_playbackContext->setRecordArmed(recording, getActivePatternLengthBeats());
            } else {
                m_trackManager->record();
            }
        }
        if (!recording) {
            // Disarming cancels any pending count-in so the transport does not
            // start rolling (and "record") after the count-in finishes.
            if (m_trackManager->isCountInPending()) {
                clearPendingCountIn();
            }
            return;
        }
        // Count-in enabled: pressing Record enters the count-in phase and
        // recording begins automatically at the post-count-in position.
        if (m_countInEnabled && !isTransportRolling()) {
            handleTransportPlayRequest();
        }
    });
    m_transportBar->setOnMetronomeToggle([this](bool enabled) {
        if (m_trackManager) m_trackManager->enableMetronome(enabled);
    });
    m_transportBar->setOnLoopRecordToggle([this](bool on) { if (m_trackManager) m_trackManager->setLoopRecordEnabled(on); });
    m_transportBar->setOnCountInToggle([this](bool enabled) {
        m_countInEnabled = enabled;
        if (!enabled) {
            clearPendingCountIn();
        }
    });
    m_transportBar->setOnTimeSignatureChange([this](int beatsPerBar) {
        // Propagate the time signature to every bar-math consumer. The clock
        // is the source of truth; the rest cache or re-derive from it.
        if (m_trackManager) {
            m_trackManager->getTimelineClock().setBeatsPerBar(beatsPerBar);
        }
        if (m_audioEngine) {
            m_audioEngine->setMetronomeBeatsPerBar(beatsPerBar);
        }
        if (m_pianoRollPanel) {
            m_pianoRollPanel->setBeatsPerBar(beatsPerBar);
        }
        if (m_trackManagerUI) {
            m_trackManagerUI->setBeatsPerBar(beatsPerBar);
        }
        if (m_sequencerPanel) {
            m_sequencerPanel->refreshUnits(); // Re-derive bar grouping + loop length
        }
    });

    // Helper: Stop preview when Audition Queue changes (drop)
    if (m_auditionEngine) {
        m_auditionEngine->setOnQueueUpdated([this]() { stopSoundPreview(); });
    }

    // Add to WORKSPACE layer but we want it ON TOP of sidebars if it's an island?
    // User says "filebrowser hiding the transport".
    // Browsers are added to workspace too.
    // If we want Transport ON TOP, add it LAST.
    // m_workspaceLayer->addChild(m_transportBar); // Deferred to end
}

void AestraContent::setupBrowserPanels() {
    // Browser toggle removed - browser content now starts directly with search/navigation

    // Create file browser (add to workspace)
    m_fileBrowser = std::make_shared<AestraUI::FileBrowser>(); m_fileBrowser->setSelectionModel(&m_selectionModel); // browser rows (slice 3)
    m_fileBrowser->setOnFileOpened([this](const AestraUI::FileItem& file) {
        AESTRA_LOG_DEBUG("File opened: " + file.path);
        if (file.type == AestraUI::FileType::ProjectFile) { // a project opens as a project, never as a sample
            if (onOpenProjectRequested) onOpenProjectRequested(file.path);
        } else if (file.type == AestraUI::FileType::MidiFile) {
            importMidiFile(file.path);
        } else loadSampleIntoSelectedTrack(file.path);
    });
    m_fileBrowser->setOnSoundPreview([this](const AestraUI::FileItem& file) {
        AESTRA_LOG_DEBUG("Sound preview requested: " + file.path);
        playSoundPreview(file);
    });
    m_fileBrowser->setOnNavActionSelected([this](AestraUI::FileBrowser::BrowserNavAction action) {
        const bool isPlugins = (action == AestraUI::FileBrowser::BrowserNavAction::Plugins);
        const bool isPatterns = (action == AestraUI::FileBrowser::BrowserNavAction::Patterns);
        if (isPlugins || isPatterns) m_fileBrowser->setSearchPlaceholder(isPlugins ? "Search plugins" : "Search patterns");
        if (m_patternBrowser) {
            if (isPatterns) {
                m_patternBrowser->showPatternsTab();
                m_patternBrowser->refreshPatterns();
            }
        }
        const std::string searchQuery = m_fileBrowser->getSearchQuery();
        if (isPlugins && m_pluginBrowser) {
            m_pluginBrowser->setSearchQuery(searchQuery);
        } else if (isPatterns && m_patternBrowser) {
            m_patternBrowser->setSearchQuery(searchQuery);
        }
        onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height));
    });

    m_fileBrowser->setOnSearchTextChanged([this](const std::string& text) {
        const auto action =
            m_fileBrowser ? m_fileBrowser->getActiveNavAction() : AestraUI::FileBrowser::BrowserNavAction::Sounds;
        if (action == AestraUI::FileBrowser::BrowserNavAction::Plugins && m_pluginBrowser) {
            m_pluginBrowser->setSearchQuery(text);
        } else if (action == AestraUI::FileBrowser::BrowserNavAction::Patterns && m_patternBrowser) {
            m_patternBrowser->setSearchQuery(text);
        }
    });

    m_workspaceLayer->addChild(m_fileBrowser);

    // Create Plugin Browser
    m_pluginBrowser = std::make_shared<AestraUI::PluginBrowserPanel>();
    m_pluginBrowser->setVisible(false); // Hidden by default
    Aestra::bindPluginBrowserStore(*m_pluginBrowser); // favorites and recents live in the UI-state store

    m_pluginBrowser->setPluginList({}); // Initialize empty, refresh called later
    refreshPluginList();

    // Scan: one path for the library's Scan button and the finders' "Scan for plugins" (AestraContentPluginCatalog.cpp).
    m_pluginBrowser->setOnScanRequested([this]() { scanPlugins(); });

    // Plugin load callback (single click)
    m_pluginBrowser->setOnPluginLoadRequested([this](const AestraUI::PluginListItem& plugin) {
        AESTRA_LOG_DEBUG("Plugin load requested: " + plugin.name + " (" + plugin.typeName + ")");
        if (plugin.typeName == "Effect") {
            loadEffectToSelectedTrack(plugin.id);
        } else if (plugin.typeName == "Instrument") {
            loadInstrumentToArsenal(plugin.id);
        }
    });

    // Bind browser to controller
    m_pluginController->bindBrowser(m_pluginBrowser.get());

    m_workspaceLayer->addChild(m_pluginBrowser);
    m_fileBrowser->registerContentView(AestraUI::FileBrowser::BrowserNavAction::Plugins, m_pluginBrowser);

    // Create file preview panel (add to workspace, below browser)
    m_previewPanel = std::make_shared<AestraUI::FilePreviewPanel>();
    m_previewPanel->setOnPlay([this](const AestraUI::FileItem& file) { playSoundPreview(file); });
    m_previewPanel->setOnStop([this]() { stopSoundPreview(); });
    m_previewPanel->setOnSeek([this](double seconds) { seekSoundPreview(seconds); });
    // The Add button follows the mode: a sampler row in the Arsenal, a placement on the arrangement in the Timeline.
    m_previewPanel->setAddAction(
        [this]() { return std::string(WorkspaceFocusModel::previewAddLabel(WorkspaceFocusModel::previewAddTarget(m_viewFocus))); },
        [this](const AestraUI::FileItem& f) {
            if (WorkspaceFocusModel::previewAddTarget(m_viewFocus) == WorkspaceFocusModel::PreviewAddTarget::Timeline)
                loadSampleIntoSelectedTrack(f.path);
            else
                addSampleToArsenal(f.path);
        });
    m_previewPanel->setOnAutoPlayChanged([this](bool on) { if (m_fileBrowser) m_fileBrowser->setAutoPreviewEnabled(on); });
    m_workspaceLayer->addChild(m_previewPanel);

    // Link file selection to preview panel
    m_fileBrowser->setOnFileSelected([this](const AestraUI::FileItem& file) {
        stopSoundPreview();
        if (m_previewPanel) {
            m_previewPanel->setFile(file.type == AestraUI::FileType::ProjectFile ? nullptr : &file); // nothing to audition in a project
            const bool filesTabActive = !m_browserToggle || m_browserToggle->getSelectedIndex() == 0;
            m_previewPanel->setVisible(filesTabActive && m_previewPanel->hasFileSelection());
        }
        onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height));
    });
    m_fileBrowser->setOnPathChanged([this](const std::string&) {
        stopSoundPreview();
        if (m_previewPanel) {
            m_previewPanel->clear();
            m_previewPanel->setVisible(false);
        }
        onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height));
    });

    // Create pattern browser panel (add to workspace, side panel)
    m_patternBrowser = std::make_shared<PatternBrowserPanel>(m_trackManager.get()); m_patternBrowser->setSelectionModel(&m_selectionModel); // slice 3
    m_patternBrowser->setOnPatternSelected([this](PatternID patternId) {
        AESTRA_LOG_TRACE("Pattern selected: " + std::to_string(patternId.value));
        const UnitID editingUnit = resolveEditingUnitForPattern(patternId);
        if (m_sequencerPanel) { m_patternFromBrowser = true; m_sequencerPanel->setActivePattern(patternId); m_patternFromBrowser = false; } // no unit (decision 2)
        if (m_pianoRollPanel) {
            m_pianoRollPanel->setEditingUnit(editingUnit);
            m_pianoRollPanel->loadPattern(patternId);
        }
    });
    m_patternBrowser->setOnPatternDragStart(
        [this](PatternID patternId) { AESTRA_LOG_TRACE("Pattern drag started: " + std::to_string(patternId.value)); });
    m_patternBrowser->setOnPatternDoubleClick([this](PatternID patternId) {
        AESTRA_LOG_TRACE("Pattern double-clicked: " + std::to_string(patternId.value));
        openPatternInPianoRoll(patternId);
    });
    m_patternBrowser->setOnPatternPreviewRequested([this](PatternID patternId) { startPatternClipPreview(patternId); });
    m_patternBrowser->setOnPatternPlaceOnTimelineRequested([this](PatternID patternId) {
        if (!m_trackManagerUI || !patternId.isValid()) {
            return;
        }
        if (!m_trackManagerUI->placePatternOnTimeline(patternId)) {
            AESTRA_LOG_WARNING("[AestraContent] Failed to place pattern from bin onto timeline.");
        }
    });
    m_patternBrowser->setOnClipPreviewRequested([this](const std::string& filePath) {
        if (filePath.empty()) {
            return;
        }
        if (!m_auditionEngine) {
            m_auditionEngine = std::make_shared<Audio::AuditionEngine>();
            if (m_audioEngine) {
                m_audioEngine->setAuditionEngine(m_auditionEngine.get());
                m_auditionEngine->setSampleRate(static_cast<double>(m_audioEngine->getSampleRate()));
            }
        }
        if (!m_auditionEngine) {
            return;
        }
        m_auditionEngine->addToQueue(filePath);
        const size_t newIndex = m_auditionEngine->getQueue().empty() ? 0 : (m_auditionEngine->getQueue().size() - 1);
        m_auditionEngine->jumpToTrack(newIndex);
        claimAuditionPreview();
        m_auditionEngine->play();
    });
    m_patternBrowser->setOnClipPlaceOnTimelineRequested(
        [this](const std::string& filePath, const std::string& displayName) {
            if (!m_trackManagerUI || filePath.empty()) {
                return;
            }
            if (!m_trackManagerUI->placeFileOnTimeline(filePath, displayName)) {
                AESTRA_LOG_WARNING("[AestraContent] Failed to place clip from bin onto timeline.");
            }
        });
    m_patternBrowser->setOnClipShowInFileBrowserRequested([this](const std::string& filePath) {
        if (!m_fileBrowser || filePath.empty()) {
            return;
        }
        setBrowserVisible(true);
        if (m_browserToggle) {
            m_browserToggle->setSelectedIndex(0);
        }
        m_fileBrowser->selectFile(filePath); m_fileBrowser->claimRowSelection(); // the revealed row is the one selection
    });
    m_workspaceLayer->addChild(m_patternBrowser);
    m_fileBrowser->registerContentView(AestraUI::FileBrowser::BrowserNavAction::Patterns, m_patternBrowser);
}

void AestraContent::setupMixerPanels() {
    // Create panels (add to overlay)
    m_mixerPanel = std::make_shared<MixerPanel>(m_trackManager);
    m_mixerPanel->setVisible(false); if (auto vm = m_mixerPanel->getViewModel()) vm->setSelectionModel(&m_selectionModel); // a channel is one selection with its track (slice 3)
    m_mixerPanel->setOnClose([this]() { setViewOpen(Audio::ViewType::Mixer, false); }); // close, never toggle: a covered panel's toggle raises it
    if (const auto mixerUI = m_mixerPanel->getMixerUI()) {
        wireMixerFinder(*mixerUI); // catalog refresh, Recent/Favorites, the full list (AestraContentPluginCatalog.cpp)
    }

    // setupBrowserPanels() ran before the mixer existed, so the initial
    // refreshPluginList() silently skipped mixer publication. Catch up now
    // that the mixer panel is in place, then mirror future scans the same
    // way the browser does.
    refreshPluginList();
    wireFloatingPanel(m_mixerPanel, ViewType::Mixer);
    m_overlayLayer->addChild(m_mixerPanel);
    if (m_platformBridge) {
        m_mixerPanel->setPlatformBridge(m_platformBridge);
    }

    // Create routing map full-panel overlay (launched from mixer inspector minimap)
    m_routingMapPanel = std::make_shared<AestraUI::UIRoutingMap>();
    m_routingMapPanel->setVisible(false);
    if (m_mixerPanel && m_mixerPanel->getViewModel()) {
        m_routingMapPanel->setViewModel(m_mixerPanel->getViewModel().get());
    }
    m_routingMapPanel->setOnNodeSelected([this](uint32_t nodeId) {
        if (m_mixerPanel) {
            auto mixerUI = m_mixerPanel->getMixerUI();
            if (mixerUI) {
                if (auto* vm = mixerUI->getViewModel()) {
                    vm->setSelectedChannelId(static_cast<int32_t>(nodeId));
                }
                if (auto* inspector = mixerUI->getInspector()) {
                    inspector->setActiveTab(AestraUI::UIMixerInspector::Tab::Sends);
                }
            }
        }
    });
    m_routingMapPanel->setOnCollapse([this]() {
        setViewFocus(m_previousViewFocus);
    });
    // Every edit goes through the mixer's view model: undoable, and checked against loops.
    const auto mixer = [this]() { return m_mixerPanel ? m_mixerPanel->getViewModel() : nullptr; };
    m_routingMapPanel->setOnRerouteMain([mixer](uint32_t sourceId, uint32_t targetId) {
        if (auto vm = mixer()) vm->setMainOutputDestination(sourceId, targetId);
    });
    m_routingMapPanel->setOnAddSend([mixer](uint32_t sourceId, uint32_t targetId, bool sidechainOnly) {
        if (auto vm = mixer()) vm->addSend(sourceId, targetId, sidechainOnly); // sidechainOnly is part of the route (Contract D2)
    });
    m_routingMapPanel->setOnRetargetSend([mixer](uint32_t channelId, uint64_t sendId, uint32_t targetId) {
        if (auto vm = mixer()) vm->setSendDestination(channelId, sendId, targetId);
    });
    m_routingMapPanel->setOnNodeMuteToggle([mixer](uint32_t channelId) {
        if (auto vm = mixer()) vm->toggleMute(channelId);
    });
    m_routingMapPanel->setOnNodeSoloToggle([mixer](uint32_t channelId) {
        if (auto vm = mixer()) vm->toggleSolo(channelId);
    });
    m_routingMapPanel->setOnRemoveSend([mixer](uint32_t channelId, uint64_t sendId) {
        if (auto vm = mixer()) vm->removeSend(channelId, sendId);
    });
    m_routingMapPanel->setOnEditSendLevel([mixer](uint32_t channelId, uint64_t sendId, float newDb) {
        if (auto vm = mixer()) vm->setSendLevel(channelId, sendId, newDb <= -144.0f ? 0.0f : std::pow(10.0f, newDb / 20.0f));
    });
    m_routingMapPanel->setPlatformBridge(m_platformBridge);
    m_overlayLayer->addChild(m_routingMapPanel);

    // The inspector's "Show in routing graph" link opens the full routing map (the minimap that used to do this is gone).
    if (m_mixerPanel) {
        if (auto mixerUI = m_mixerPanel->getMixerUI()) {
            if (auto* inspector = mixerUI->getInspector()) {
                inspector->onShowRoutingGraph = [this](uint32_t channelId) { showRoutingGraph(channelId); };
            }
        }
    }
}

void AestraContent::setupPianoRollPanel() {
    m_pianoRollPanel = std::make_shared<PianoRollPanel>(m_trackManager); m_pianoRollPanel->setSelectionModel(&m_selectionModel); // notes (slice 4)
    m_pianoRollPanel->setPlaybackContext(m_playbackContext.get());
    m_pianoRollPanel->setOnShowToast([this](const std::string& message) { showToast(message); });
    if (m_audioEngine) {
        m_pianoRollPanel->setAudioEngine(m_audioEngine);
    }
    m_pianoRollPanel->setVisible(false);

    // Musical typing: QWERTY plays the piano roll's editing unit through the
    // live-MIDI path. The target unit (tag) is captured at note-on, so
    // note-offs reach the right unit even if the editing unit changes mid-hold.
    m_keyboardNoteInput.setTagProvider([this]() -> uint64_t {
        if (m_pianoRollPanel && m_pianoRollPanel->isVisible()) {
            return static_cast<uint64_t>(m_pianoRollPanel->getEditingUnitId());
        }
        return 0;
    });
    m_keyboardNoteInput.setSink([this](uint8_t note, uint8_t velocity, bool on, uint64_t tag) {
        if (m_audioEngine && tag != 0) {
            m_audioEngine->postLiveMidiEvent(tag, on ? uint8_t{0x90} : uint8_t{0x80}, note, velocity);
        }
    });
    m_pianoRollPanel->setOnPatternEdited([this](PatternID patternId) {
        // Keep-length samplers render new pitches ahead of playback (non-blocking).
        if (m_trackManager) m_trackManager->prewarmSamplerKeepLength(false);
        // Pattern already saved by PianoRollPanel before firing this callback.
        // Refresh every surface that can render the same pattern.
        if (m_sequencerPanel) {
            m_sequencerPanel->refreshUnits();
        }
        if (m_patternBrowser) {
            m_patternBrowser->refreshPatterns();
            m_patternBrowser->setSelectedPatternId(patternId, false);
        }
        if (m_trackManagerUI) {
            m_trackManagerUI->refreshTracks();
            m_trackManagerUI->invalidateCache();
        }
        if (m_trackManager && m_trackManager->isPlaying()) m_trackManager->patternContentEdited();
        updatePatternLoopLength(patternId);
    });
    m_pianoRollPanel->setOnEditingUnitChanged([this](UnitID unitId) {
        // The Piano Roll's own unit switcher changed the editing unit — route it
        // through the Arsenal's selection choke point so hardware MIDI, musical
        // typing, and the Arsenal highlight all follow the same unit.
        if (m_sequencerPanel) m_sequencerPanel->setSelectedUnit(unitId);
    });
    // Its pattern menu too: the Arsenal's active pattern is what plays, and it switches playback at the same beat.
    m_pianoRollPanel->setOnPatternChosen([this](PatternID id) { if (m_sequencerPanel) { m_sequencerPanel->setSelectedUnit(m_pianoRollPanel->getEditingUnitId()); m_sequencerPanel->setActivePattern(id); } });
    m_pianoRollPanel->setOnClose([this]() {
        m_pianoRollPanel->savePattern();
        setViewOpen(Audio::ViewType::PianoRoll, false);
    });
    wireFloatingPanel(m_pianoRollPanel, ViewType::PianoRoll);
    m_overlayLayer->addChild(m_pianoRollPanel);
}

void AestraContent::setupArsenalPanels() {
    // Wire PatternManager to UnitManager and PlaylistModel for pattern cloning
    if (m_trackManager) {
        m_trackManager->getUnitManager().setPatternManager(&m_trackManager->getPatternManager());
        m_trackManager->getPlaylistModel().setPatternManager(&m_trackManager->getPatternManager());
    }

    // Create Arsenal panel
    m_sequencerPanel = std::make_shared<ArsenalPanel>(m_trackManager);
    m_sequencerPanel->setSelectionModel(&m_selectionModel); m_sequencerPanel->setPatternBrowser(m_patternBrowser.get());
    m_sequencerPanel->setOnPreferredHeightChanged([this](float preferredHeight) {
        if (!m_sequencerPanel) {
            return;
        }
        // Content-driven height, routed through capture like any other
        // gesture: the width stays the stored preference (never the fitted
        // display width), the height saturates inbound at the region, and the
        // position is today's displayed origin, already inbound.
        UISurfaceGeometry prior = panelPreference(ViewType::Sequencer);
        if (prior.maximized) {
            return;
        }
        const Content::FloatingPanelGeometry& spec = floatingPanelSpec(ViewType::Sequencer);
        const Layout::NUIWindowRect region = toWindowRect(computePlacementRegion());
        const auto displayed = m_sequencerPanel->getBounds();
        // std::clamp requires lo <= hi: on short layouts the minimum floor
        // shrinks with the region height.
        const float floorHeight = std::min(static_cast<float>(spec.minHeight), region.height);
        const float desiredHeight = std::clamp(preferredHeight, floorHeight, region.height);
        const Layout::NUIWindowRect gesture(displayed.x, displayed.y, static_cast<float>(prior.width),
                                            desiredHeight);
        if (std::abs(desiredHeight - static_cast<float>(prior.height)) < 0.5f) {
            return;
        }
        savePanelPreference(ViewType::Sequencer,
                            captureSurfaceGesture(prior, gesture, region, panelNowSeconds()));
        applyPanelPreference(ViewType::Sequencer);
        setDirty(true);
    });

    m_sampleEditorPanel = std::make_shared<SampleEditorPanel>(m_trackManager);
    m_sampleEditorPanel->setVisible(false);
    m_sampleEditorPanel->setOnClose([this]() {
        if (m_sampleEditorPanel) {
            m_sampleEditorPanel->setVisible(false);
        }
    });
    m_sampleEditorPanel->setOnMaximizeToggle(
        [this](bool) { onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height)); });
    m_sampleEditorPanel->setOnDragStart([this](const AestraUI::NUIPoint& pos) {
        if (!m_overlayLayer)
            return;
        m_sampleEditorDragging = true;
        m_sampleEditorDragStartMouse = pos;
        m_sampleEditorDragStartRect = m_sampleEditorRect;
    });
    m_sampleEditorPanel->setOnDragMove([this](const AestraUI::NUIPoint& pos) {
        if (!m_overlayLayer || !m_sampleEditorDragging || !m_sampleEditorPanel)
            return;
        const AestraUI::NUIPoint delta = pos - m_sampleEditorDragStartMouse;
        AestraUI::NUIRect proposed = m_sampleEditorDragStartRect;
        proposed.x += delta.x;
        proposed.y += delta.y;
        const AestraUI::NUIRect allowed = computePlacementRegion();
        m_sampleEditorRect = clampRectToAllowed(proposed, allowed);
        m_sampleEditorPanel->setBounds(m_sampleEditorRect);
        setDirty(true);
    });
    m_sampleEditorPanel->setOnDragEnd([this]() { m_sampleEditorDragging = false; });
    m_sampleEditorPanel->setMinimumPanelSize(480.0f, 320.0f);
    m_sampleEditorPanel->setOnResizeMove([this](const AestraUI::NUIRect& proposed) {
        const auto allowed = computePlacementRegion();
        m_sampleEditorRect = clampRectToAllowed(proposed, allowed);
        if (m_sampleEditorPanel)
            m_sampleEditorPanel->setBounds(m_sampleEditorRect);
        setDirty(true);
    });
    m_sampleEditorPanel->onADSRChanged = [this](const SampleEditorPanel::ADSRParams& adsr) {
        if (!m_trackManager || !m_sampleEditorUnitId) {
            return;
        }
        auto plugin = m_trackManager->getUnitManager().getUnitPlugin(m_sampleEditorUnitId);
        auto sampler = std::dynamic_pointer_cast<Aestra::Audio::Plugins::SamplerPlugin>(plugin);
        if (!sampler) {
            return;
        }
        sampler->setEnvelope(adsr.attack, adsr.decay, adsr.sustain, adsr.release);
    };
    m_sampleEditorPanel->onLoopPointsChanged = [this](const SampleEditorPanel::LoopPoints& loopPoints) {
        if (!m_trackManager || !m_sampleEditorUnitId) {
            return;
        }
        auto plugin = m_trackManager->getUnitManager().getUnitPlugin(m_sampleEditorUnitId);
        auto sampler = std::dynamic_pointer_cast<Aestra::Audio::Plugins::SamplerPlugin>(plugin);
        if (!sampler) {
            return;
        }
        sampler->setSampleWindow(loopPoints.start, loopPoints.end);
        const auto mode = loopPoints.mode == SampleEditorPanel::LoopMode::PingPong
                              ? Aestra::Audio::Plugins::SamplerPlugin::LoopMode::PingPong
                              : (loopPoints.mode == SampleEditorPanel::LoopMode::Loop
                                     ? Aestra::Audio::Plugins::SamplerPlugin::LoopMode::Forward
                                     : Aestra::Audio::Plugins::SamplerPlugin::LoopMode::OneShot);
        sampler->setLoopMode(mode);
    };
    m_sampleEditorPanel->onPitchTuneChanged = [this](const SampleEditorPanel::PitchTune& pitchTune) {
        if (!m_trackManager || !m_sampleEditorUnitId) {
            return;
        }
        auto plugin = m_trackManager->getUnitManager().getUnitPlugin(m_sampleEditorUnitId);
        auto sampler = std::dynamic_pointer_cast<Aestra::Audio::Plugins::SamplerPlugin>(plugin);
        if (!sampler) {
            return;
        }
        sampler->setRootMidiNote(pitchTune.rootMidiNote);
        sampler->setCoarseSemitones(static_cast<float>(pitchTune.coarse));
        sampler->setFineTuneCents(pitchTune.fine);
    };
    m_sampleEditorPanel->onVoiceCountChanged = [this](int voiceCount) {
        if (!m_trackManager || !m_sampleEditorUnitId) {
            return;
        }
        auto plugin = m_trackManager->getUnitManager().getUnitPlugin(m_sampleEditorUnitId);
        auto sampler = std::dynamic_pointer_cast<Aestra::Audio::Plugins::SamplerPlugin>(plugin);
        if (!sampler) {
            return;
        }
        sampler->setMaxVoices(voiceCount);
    };
    m_sampleEditorPanel->onMonoModeChanged = [this](bool monoMode) {
        if (!m_trackManager || !m_sampleEditorUnitId) {
            return;
        }
        auto plugin = m_trackManager->getUnitManager().getUnitPlugin(m_sampleEditorUnitId);
        auto sampler = std::dynamic_pointer_cast<Aestra::Audio::Plugins::SamplerPlugin>(plugin);
        if (!sampler) {
            return;
        }
        sampler->setMonoMode(monoMode);
    };
    m_sampleEditorPanel->onCutSelfModeChanged = [this](bool cutSelf) {
        if (!m_trackManager || !m_sampleEditorUnitId) {
            return;
        }
        auto plugin = m_trackManager->getUnitManager().getUnitPlugin(m_sampleEditorUnitId);
        auto sampler = std::dynamic_pointer_cast<Aestra::Audio::Plugins::SamplerPlugin>(plugin);
        if (!sampler) {
            return;
        }
        sampler->setCutSelfMode(cutSelf);
    };
    m_sampleEditorPanel->onKeepLengthPitchChanged = [this](bool keepLength) {
        if (!m_trackManager || !m_sampleEditorUnitId) {
            return;
        }
        auto plugin = m_trackManager->getUnitManager().getUnitPlugin(m_sampleEditorUnitId);
        auto sampler = std::dynamic_pointer_cast<Aestra::Audio::Plugins::SamplerPlugin>(plugin);
        if (!sampler) {
            return;
        }
        sampler->setPitchMode(keepLength ? Aestra::Audio::Plugins::SamplerPlugin::PitchMode::KeepLength
                                         : Aestra::Audio::Plugins::SamplerPlugin::PitchMode::Resample);
        m_trackManager->prewarmSamplerKeepLength(false); // render the unit's notes before they play
    };
    m_sampleEditorPanel->onControlCommitRequested = [this]() {
        if (!m_trackManager || !m_sampleEditorUnitId) return;
        const auto unit = m_sampleEditorUnitId; // an undo or redo shows the restored values in the editor, if it is still on this unit
        m_samplerEdits.commit(*m_trackManager, [this, unit]() { if (m_sampleEditorUnitId == unit) syncSampleEditorToUnit(unit); });
    };
    m_overlayLayer->addChild(m_sampleEditorPanel);

    m_audioClipEditorPanel = std::make_shared<AudioClipEditorPanel>(m_trackManager);
    m_audioClipEditorPanel->setVisible(false);
    wireEditorActions(); // both editors exist now: normalize, reverse, Preview (AestraContentEditorPreview.cpp)
    m_audioClipEditorPanel->setOnClipEditsCommitted([this]() {
        if (m_trackManagerUI)
            m_trackManagerUI->invalidateCache();
    });
    m_audioClipEditorPanel->setOnClose([this]() {
        if (m_audioClipEditorPanel) {
            m_audioClipEditorPanel->setVisible(false);
        }
    });
    m_audioClipEditorPanel->setOnMaximizeToggle(
        [this](bool) { onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height)); });
    m_audioClipEditorPanel->setOnDragStart([this](const AestraUI::NUIPoint& pos) {
        if (!m_overlayLayer)
            return;
        m_sampleEditorDragging = true;
        m_sampleEditorDragStartMouse = pos;
        m_sampleEditorDragStartRect = m_sampleEditorRect;
    });
    m_audioClipEditorPanel->setOnDragMove([this](const AestraUI::NUIPoint& pos) {
        if (!m_overlayLayer || !m_sampleEditorDragging || !m_audioClipEditorPanel)
            return;
        const AestraUI::NUIPoint delta = pos - m_sampleEditorDragStartMouse;
        AestraUI::NUIRect proposed = m_sampleEditorDragStartRect;
        proposed.x += delta.x;
        proposed.y += delta.y;
        m_sampleEditorRect = clampRectToAllowed(proposed, computePlacementRegion());
        m_audioClipEditorPanel->setBounds(m_sampleEditorRect);
        setDirty(true);
    });
    m_audioClipEditorPanel->setOnDragEnd([this]() { m_sampleEditorDragging = false; });
    m_audioClipEditorPanel->setMinimumPanelSize(480.0f, 320.0f); // the sample editor's: they share one size
    m_audioClipEditorPanel->setOnResizeMove([this](const AestraUI::NUIRect& proposed) {
        m_sampleEditorRect = clampRectToAllowed(proposed, computePlacementRegion());
        if (m_audioClipEditorPanel)
            m_audioClipEditorPanel->setBounds(m_sampleEditorRect);
        setDirty(true);
    });
    m_overlayLayer->addChild(m_audioClipEditorPanel);

    // Antigravity Bindings (v3.1)
    m_sequencerPanel->setOnRequestEditor([this](UnitID id) {
        if (m_trackManager && m_pluginController) {
            auto& unitManager = m_trackManager->getUnitManager();
            auto plugin = unitManager.getUnitPlugin(id);
            if (plugin) {
                if (std::dynamic_pointer_cast<Aestra::Audio::Plugins::SamplerPlugin>(plugin)) {
                    const auto* unit = unitManager.getUnit(id);
                    if (unit) {
                        openSampleEditorForUnit(id, unit->audioClipPath);
                    }
                    return;
                }
                // Stable per-instance surface identity: the unit owns the plugin
                // across sessions, so the editor reopens where this unit's
                // editor was left.
                m_pluginController->openPluginEditor(
                    plugin, nullptr, "unit." + std::to_string(id) + "." + plugin->getInfo().id);
            }
        }
    });
    m_sequencerPanel->setOnNotify([this](const std::string& message) { showToast(message); });
    m_sequencerPanel->setOnRequestPatternEditor([this](PatternID patternId, Aestra::Audio::UnitID unitId) { openPatternInPianoRoll(patternId, unitId); });

    m_sequencerPanel->setOnRequestLoadSample([this](UnitID id) {
        if (!m_fileBrowser)
            return;

        // Show browser if hidden
        if (!m_fileBrowser->isVisible()) {
            m_browserToggle->setSelectedIndex(0); // Select "Files" tab
            m_fileBrowser->setVisible(true);
            if (m_pluginBrowser)
                m_pluginBrowser->setVisible(false);
            if (m_previewPanel)
                m_previewPanel->setVisible(m_previewPanel->hasFileSelection());
            onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height));
        }

        // Arming is otherwise invisible (the browser doesn't navigate or
        // prompt), so tell the user what the next browser click will do.
        std::string unitName;
        if (m_trackManager) {
            if (const auto* unit = m_trackManager->getUnitManager().getUnit(id)) {
                unitName = unit->name;
            }
        }
        showToast(unitName.empty() ? "Click a sample in the browser to load it"
                                   : "Click a sample in the browser to load it into " + unitName);

        // Set one-shot selection callback
        m_fileBrowser->setOnFileSelected([this, id](const AestraUI::FileItem& file) {
            // Folder clicks fire onFileSelected too — ignore them so the pick
            // stays armed while the user navigates to their sample.
            if (file.isDirectory)
                return;

            // Copy out of the closure BEFORE the setOnFileSelected below —
            // replacing the callback destroys this lambda and its captures;
            // reading `id`/`file` afterwards was a use-after-free that made
            // "Load Sample" silently load into a garbage unit id.
            const UnitID targetUnit = id;
            const std::string samplePath = file.path;

            // 1. Restore default behavior (Preview)
            m_fileBrowser->setOnFileSelected([this](const AestraUI::FileItem& f) {
                stopSoundPreview();
                if (m_previewPanel) {
                    m_previewPanel->setFile(&f);
                    const bool filesTabActive = !m_browserToggle || m_browserToggle->getSelectedIndex() == 0;
                    m_previewPanel->setVisible(filesTabActive && m_previewPanel->hasFileSelection());
                }
                onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height));
            });

            // 2. Perform Load — do NOT auto-open the sample editor; loading a
            // sample should just arm the unit. The editor is opened explicitly
            // via the gear / double-click "edit" action.
            loadSampleIntoUnitAsync(targetUnit, samplePath, false);
        });
    });
    wireEmptySoundNotice();
    m_sequencerPanel->setOnUnitAdded([this](UnitID) { applyKeySurfaceEvent(WorkspaceFocusModel::KeySurfaceEvent::UnitAdded); }); // F2 and Delete act on the new row
    m_sequencerPanel->setOnRequestSampleEditor([this](UnitID id) {
        if (!m_trackManager) return;
        const auto* unit = m_trackManager->getUnitManager().getUnit(id);
        if (unit)
            openSampleEditorForUnit(id, unit->audioClipPath);
    });
    m_sequencerPanel->setOnPluginDropped([this](const std::string& pluginId) { return loadInstrumentToArsenal(pluginId); });
    m_sequencerPanel->setOnPluginDroppedToUnit([this](UnitID unitId, const std::string& pluginId) { return loadInstrumentIntoArsenalUnit(unitId, pluginId); });
    m_sequencerPanel->setOnSampleDroppedToUnit([this](UnitID unitId, const std::string& samplePath) { dropFileOnArsenal(unitId, samplePath); });
    wireArsenalKit(); // Browse a folder (AestraContentKit.cpp)
    wireArsenalSoundSets(*m_sequencerPanel, m_fileBrowser, m_trackManager, [this]() { setDirty(true); });
    m_sequencerPanel->setOnSelectedUnitChanged([this](UnitID unitId) {
        if (m_pianoRollPanel) {
            m_pianoRollPanel->setEditingUnit(unitId);
        }
        // Live hardware MIDI follows the selected unit (musical-typing
        // semantics). Every selection path — clicks, refreshes, pattern
        // switches, programmatic setSelectedUnit — fires this callback,
        // so this is the single target-tracking choke point.
        if (m_midiInput) {
            m_midiInput->setTargetUnit(unitId);
        }
        m_musicalTyping.setTargetUnit(unitId);
    });
    m_sequencerPanel->setOnPositionScrubbed([this](double beat, bool active) {
        // Mirror the piano-roll scrub contract for the Arsenal progress header:
        // pattern mode maps beat→seconds directly via the transport tempo.
        if (!m_trackManager)
            return;
        m_trackManager->setUserScrubbing(active);
        const double bpm = std::max(1.0, m_trackManager->getTimelineClock().getCurrentTempo());
        const double positionSeconds = std::max(0.0, beat * (60.0 / bpm));
        m_trackManager->setPosition(positionSeconds);
        m_trackManager->setPlayStartPosition(positionSeconds);
        if (m_audioEngine && !m_trackManager->isPlaying()) { // playing, the app's ScrubSeek moves it
            m_audioEngine->setGlobalSamplePos(
                static_cast<uint64_t>(positionSeconds * static_cast<double>(m_audioEngine->getSampleRate())));
        }
    });
    m_sequencerPanel->setOnPatternEdited([this](PatternID patternId) {
        // Keep-length samplers render new pitches ahead of playback (non-blocking).
        if (m_trackManager) m_trackManager->prewarmSamplerKeepLength(false);
        if (m_patternBrowser) {
            m_patternBrowser->refreshPatterns();
            m_patternBrowser->setSelectedPatternId(patternId, false);
        }
        if (m_pianoRollPanel && m_pianoRollPanel->getCurrentPatternId() == patternId) {
            m_pianoRollPanel->loadPattern(patternId);
        }
        if (m_trackManagerUI) {
            m_trackManagerUI->refreshTracks();
            m_trackManagerUI->invalidateCache();
        }
        // Re-queue the pattern from the playhead so the playback engine picks up
        // the notes just edited in the Arsenal grid: deletions silence at once,
        // additions enter at their exact frame. Deliberately NOT
        // preparePatternForArsenal() — a full rewind here re-fired every note
        // currently sounding (audible flam on each edit) and made fresh
        // placements sound before the playhead reached them (#823).
        if (m_trackManager && m_trackManager->isPlaying()) m_trackManager->patternContentEdited();
        // Update audio engine loop length to match actual pattern length
        updatePatternLoopLength(patternId);
    });
    m_sequencerPanel->setOnActivePatternChanged([this](PatternID patternId) {
        if (!patternId.isValid()) {
            return;
        }
        const UnitID editingUnit = resolveEditingUnitForPattern(patternId);
        if (m_patternBrowser) {
            m_patternBrowser->refreshPatterns();
            m_patternBrowser->setSelectedPatternId(patternId, false);
        }
        const auto& sel = m_selectionModel.active(); // a pattern pick (browser or scene) keeps its selection: no unit over it
        if (m_sequencerPanel && !m_patternFromBrowser && !(sel && (sel->surface == Aestra::SelectionSurface::ArsenalPatterns || sel->surface == Aestra::SelectionSurface::PatternsPanel))) m_sequencerPanel->setSelectedUnit(editingUnit);
        if (m_pianoRollPanel) {
            m_pianoRollPanel->setEditingUnit(editingUnit);
            m_pianoRollPanel->loadPattern(patternId);
        }
        if (m_playbackContext) m_playbackContext->switchArsenalPattern(patternId, getActivePatternLengthBeats()); // playing: takes over at the same beat
        updatePatternLoopLength(patternId); // then the loop follows its length
    });
    m_sequencerPanel->setOnRequestPlaybackActivation([this]() {
        if (m_viewFocus != ViewFocus::Arsenal) {
            setViewFocus(ViewFocus::Arsenal); // syncs the tabs itself
        } else if (m_audioEngine && m_sequencerPanel) {
            // Use actual pattern length, not step count
            double lengthBeats = getActivePatternLengthBeats();
            m_playbackContext->resizeArsenalLoop(lengthBeats);
        }
    });
    m_sequencerPanel->refreshUnits();
    m_patternBrowser->refreshPatterns();
    if (const PatternID initialPattern = m_sequencerPanel->getActivePatternID(); initialPattern.isValid()) {
        const UnitID editingUnit = resolveEditingUnitForPattern(initialPattern);
        m_patternBrowser->setSelectedPatternId(initialPattern, false);
        m_sequencerPanel->setSelectedUnit(editingUnit);
        m_pianoRollPanel->setEditingUnit(editingUnit);
        m_pianoRollPanel->loadPattern(initialPattern);
    }

    m_sequencerPanel->setVisible(false);
    m_sequencerPanel->unregisterDropTargets();
    m_sequencerPanel->setOnClose([this]() { setArsenalPanelVisible(false); });
    wireFloatingPanel(m_sequencerPanel, ViewType::Sequencer);
    m_overlayLayer->addChild(m_sequencerPanel);
}

void AestraContent::setupHistoryAndTakesPanels() {
    // The Versions panel (class TakesPanel; the separate History panel was
    // removed by FD-47, the Versions dock lists a version's steps) — data providers and action callbacks are wired by the
    // app layer (AestraApp) because take operations need the project path and
    // the save/load safety rules that live there.
    m_takesPanel = std::make_shared<Aestra::Audio::TakesPanel>(); m_takesPanel->setSelectionModel(&m_selectionModel); // versions (slice 3)
    m_takesPanel->setVisible(false);
    m_takesPanel->setOnClose([this]() { toggleTakesPanel(); });
    wireFloatingPanel(m_takesPanel, ViewType::Takes);
    m_takesPanel->setMaximized(false);

    // Refresh the mixer on any command state change
    if (m_trackManager) {
        m_trackManager->getCommandHistory().addOnStateChanged([this]() {
            if (m_mixerPanel)
                m_mixerPanel->refreshChannels();
        });
    }

    // Transport Bar moved to early initialization (above) for Z-order fix
    // m_transportBar added to m_workspaceLayer there.
}

// =============================================================================
// SECTION: Lifecycle
// =============================================================================

// Playback "mode" is mirrored in several places that nothing forces to agree:
// the view focus (intent), the engine's pattern flag (which silences every
// timeline clip while set), TrackManager's pattern flag (gates timeline
// scheduling in play()), the pattern loop override (the effective loop), the
// timeline UI's pattern mode, the clip-preview flag, audition mode, and the
// pattern scheduler. A stale mirror is heard as a transport rolling in
// silence. This logs one line whenever any of them changes, so a repro shows
// exactly which mirror diverged and when. Main thread only; no RT access.
void AestraContent::logModeStateIfChanged() {
    if (!m_audioEngine || !m_trackManager) {
        return;
    }
    const char* focus = "?";
    switch (m_viewFocus) {
    case ViewFocus::Arsenal:
        focus = "Arsenal";
        break;
    case ViewFocus::Timeline:
        focus = "Timeline";
        break;
    case ViewFocus::Audition:
        focus = "Audition";
        break;
    case ViewFocus::RoutingMap:
        focus = "RoutingMap";
        break;
    }
    const bool enginePattern = m_audioEngine->isPatternPlaybackMode();
    const bool tmPattern = m_trackManager->isPatternMode();
    const bool override = m_trackManager->isPatternLoopOverrideActive();
    const bool uiPattern = m_trackManagerUI && m_trackManagerUI->isPatternMode();
    const bool audition = m_audioEngine->isAuditionModeEnabled();
    const bool tmPlaying = m_trackManager->isPlaying();
    const bool enginePlaying = m_audioEngine->isTransportPlaying();
    const size_t instances = m_trackManager->getPatternPlaybackEngine().getActiveInstanceCount();

    // Timeline clips render only while the engine flag is clear; in Timeline
    // focus with no clip preview, every pattern mirror should be clear.
    // Audition intent: the DAW transport is parked, so no pattern mirror may
    // be set either (audition itself is expected there).
    const bool timelineIntent = m_viewFocus == ViewFocus::Timeline && !m_patternClipPreviewActive;
    const bool auditionIntent = m_viewFocus == ViewFocus::Audition;
    const bool patternMirrorSet = enginePattern || tmPattern || override || uiPattern;
    // While a context request is still in flight the engine reports the previous context; that is
    // the command queue ordering it with transport (PR 3), not drift. Judge only settled states.
    const bool contextPending = m_playbackContext && !m_playbackContext->settled();
    const bool drift = !contextPending &&
                       ((timelineIntent && (patternMirrorSet || audition)) || (auditionIntent && patternMirrorSet));

    char line[384];
    std::snprintf(line, sizeof(line),
                  "[ModeProbe] focus=%s preview=%d enginePattern=%d len=%.2f tmPattern=%d override=%d uiPattern=%d "
                  "audition=%d tmPlaying=%d enginePlaying=%d instances=%zu ctxPending=%d%s",
                  focus, m_patternClipPreviewActive ? 1 : 0, enginePattern ? 1 : 0,
                  m_audioEngine->getPatternLengthBeats(), tmPattern ? 1 : 0, override ? 1 : 0, uiPattern ? 1 : 0,
                  audition ? 1 : 0, tmPlaying ? 1 : 0, enginePlaying ? 1 : 0, instances, contextPending ? 1 : 0,
                  drift ? "  <-- DRIFT: a pattern mirror is set outside pattern playback" : "");
    if (m_lastModeProbe != line) {
        m_lastModeProbe = line;
        if (drift) {
            AESTRA_LOG_WARNING(line);
        } else {
            AESTRA_LOG_INFO(line);
        }
    }
}

void AestraContent::onUpdate(double dt) {
    drainMainThreadTasks();
    syncKeyOwner();
    updateEmptySoundNotice();
    closeContextualPanels();
    syncPanelPresence();
    updatePendingCountIn();
    logModeStateIfChanged();
    updateFrameServices(dt); // DSP load readout, MIDI hot-plug poll (AestraContentMeters.cpp)
    // Heal dropped mixer-state pushes: cheap when clean (one atomic per
    // channel), converges when a queue flood ends (#913).
    if (m_trackManager) {
        m_trackManager->resyncDirtyChannels();
        // The tempo also changes without the field (Muse set_bpm): keep the field showing the song's tempo.
        const double bpm = m_trackManager->getPlaylistModel().getBPM();
        if (m_transportBar && std::abs(m_transportBar->getTempo() - bpm) > 0.005) m_transportBar->showTempo(static_cast<float>(bpm));
    }

    // Drive preview state: clears the pending-load spinner once the decode
    // is ready, feeds playhead/duration to the panel, and stops at the end.
    // (This existed but was never called — the panel's spinner and progress
    // were frozen because nothing pumped the preview engine state.)
    updateSoundPreview();

    // Sync the mixer view-model from the engine — but only while the mixer is
    // visible and only when what it displays has actually changed. This block
    // used to run every frame unconditionally AND redundantly (refreshChannels
    // already calls syncFromEngine), so it re-dirtied the panel ~2x/frame even
    // with the mixer closed, keeping the app off idle and hot with a plugin.
    auto tm = getTrackManager();
    if (tm && m_mixerPanel && m_mixerPanel->isVisible() && m_mixerPanel->getViewModel()) {
        // Cheap fingerprint of the displayed state: structural generation plus
        // per-channel identity/state/level. Quantized levels so float noise
        // doesn't force a resync; live values (automation, drags) still flip it.
        uint64_t fp = tm->graphRebuildRequestGeneration() * 1099511628211ull;
        const size_t channelCount = tm->getChannelCount();
        fp = fp * 31 + channelCount;
        for (size_t i = 0; i < channelCount; ++i) {
            auto* ch = tm->getChannel(i);
            if (!ch) continue;
            uint64_t h = ch->getChannelId();
            h = h * 31 + ch->getColor();
            h = h * 31 + (static_cast<uint64_t>(ch->isMuted())
                          | (static_cast<uint64_t>(ch->isSoloed()) << 1)
                          | (static_cast<uint64_t>(ch->isArmed()) << 2)
                          | (static_cast<uint64_t>(ch->isMonitoringEnabled()) << 3));
            h = h * 31 + static_cast<uint64_t>(std::lround(ch->getVolume() * 1000.0f) & 0xFFFFF);
            h = h * 31 + static_cast<uint64_t>(std::lround((ch->getPan() + 1.0f) * 1000.0f) & 0xFFFFF);
            for (unsigned char c : ch->getName()) h = h * 31 + c;
            fp ^= h + 0x9e3779b97f4a7c15ull + (fp << 6) + (fp >> 2);
        }

        if (fp != m_lastMixerFingerprint) {
            m_lastMixerFingerprint = fp;
            m_mixerPanel->refreshChannels(); // calls syncFromEngine internally

            // Force refresh the rack display if we have one bound
            if (m_pluginController) {
                auto mixerUI = m_mixerPanel->getMixerUI();
                if (mixerUI) {
                    auto inspector = mixerUI->getInspector();
                    if (inspector && inspector->getEffectRack()) {
                        m_pluginController->refreshRackDisplay(inspector->getEffectRack().get());
                    }
                }
            }
        }
    }

    // Update Plugin UI Binding (Effect Rack in Inspector)
    if (m_mixerPanel && m_pluginController) {
        auto viewModel = m_mixerPanel->getViewModel();
        if (viewModel) {
            auto selectedCh = viewModel->getSelectedChannel();
            uint32_t selectedId = selectedCh ? selectedCh->id : 0xFFFFFFFFu;

            if (selectedId != m_lastSelectedChannelId) {
                m_lastSelectedChannelId = selectedId;

                // Unbind previous if any
                // (bindEffectRack currently handles one rack at a time if we reuse the pointer,
                // but let's be safe and assume we need to manage it)

                if (selectedCh) {
                    auto mixerUI = m_mixerPanel->getMixerUI();
                    if (mixerUI) {
                        auto inspector = mixerUI->getInspector();
                        if (inspector && inspector->getEffectRack()) {
                            // Bind by STABLE channel identity: the controller
                            // resolves the chain fresh at refresh time, so a
                            // deleted channel can never leave the rack pointing
                            // at freed memory (#790).
                            m_pluginController->bindEffectRack(inspector->getEffectRack().get(),
                                                               m_trackManager.get(), selectedCh->id);
                        }
                    }
                } else {
                    // Selection cleared (e.g. the selected channel was deleted):
                    // drop the binding so refreshRackDisplay can never dereference
                    // a chain that died with its channel.
                    auto mixerUI = m_mixerPanel->getMixerUI();
                    if (mixerUI) {
                        auto inspector = mixerUI->getInspector();
                        if (inspector && inspector->getEffectRack()) {
                            m_pluginController->unbindEffectRack(inspector->getEffectRack().get());
                        }
                    }
                }
            }
        }
    }

    // Update Mixer Meters (Real-time) — only while the mixer is visible; meters
    // aren't shown otherwise, so smoothing them off-screen is wasted work.
    if (tm && m_mixerPanel && m_mixerPanel->isVisible()) {
        auto snapshots = tm->getMeterSnapshots();
        if (snapshots) {
            auto viewModel = m_mixerPanel->getViewModel();
            if (viewModel) {
                if (m_audioEngine) {
                    const auto source = m_audioEngine->getPreviewDuckSource();
                    std::string sourceLabel;
                    if (source == Audio::AudioEngine::PreviewDuckSource::BrowserPreview) {
                        sourceLabel = "PREVIEW";
                    } else if (source == Audio::AudioEngine::PreviewDuckSource::Audition) {
                        sourceLabel = "AUDITION";
                    } else if (source == Audio::AudioEngine::PreviewDuckSource::ArsenalPreview) {
                        sourceLabel = "ARSENAL";
                    }
                    viewModel->setPreviewDuckState(m_audioEngine->getPreviewDuckGain(), sourceLabel);
                }
                viewModel->updateMeters(*snapshots, dt);
            }
        }
    }

    if (m_audioEngine && (m_audioVisualizer || m_waveformVisualizer)) {
        const uint32_t historyFrames = m_audioEngine->getWaveformHistoryCapacity();
        if (historyFrames > 0) {
            const size_t requiredSamples = static_cast<size_t>(historyFrames) * 2;
            if (m_transportWaveformScratch.size() != requiredSamples) {
                m_transportWaveformScratch.resize(requiredSamples);
            }

            const uint32_t copiedFrames =
                m_audioEngine->copyWaveformHistory(m_transportWaveformScratch.data(), historyFrames);
            if (copiedFrames > 0) {
                if (m_waveformVisualizer) {
                    m_waveformVisualizer->setInterleavedWaveform(m_transportWaveformScratch.data(), copiedFrames);
                }
                if (m_audioVisualizer) {
                    m_audioVisualizer->setInterleavedWaveform(m_transportWaveformScratch.data(), copiedFrames);
                }
            }
        }
    }

    // Poll transport position for waveform visualizer
    if (tm && m_waveformVisualizer) {
        double pos = tm->getUIPosition();
        m_waveformVisualizer->setTransportPosition(pos);
    }

    // Update Arsenal panel progress (if visible)
    if (tm && m_sequencerPanel && m_sequencerPanel->isVisible()) {
        m_sequencerPanel->repaint();
    }

    AestraUI::NUIComponent::onUpdate(dt);
}

void AestraContent::onRender(AestraUI::NUIRenderer& renderer) {
    AestraUI::NUIRect bounds = getBounds();
    float width = bounds.width;
    float height = bounds.height;

    auto& themeManager = AestraUI::NUIThemeManager::getInstance();
    const auto& layout = themeManager.getLayoutDimensions();
    float transportHeight = layout.transportBarHeight;

    AestraUI::NUIColor textColor = themeManager.getColor("textPrimary");
    AestraUI::NUIColor accentColor = themeManager.getColor("accentCyan");
    AestraUI::NUIColor statusColor =
        m_audioActive ? themeManager.getColor("accentLime") : themeManager.getColor("error");

    AestraUI::NUIRect contentArea(bounds.x, bounds.y + transportHeight, width, height - transportHeight);
    renderer.fillRect(contentArea, themeManager.getColor("backgroundPrimary"));
    const auto contentBorder = themeManager.getColor("border");
    renderer.drawLine({contentArea.x, contentArea.y}, {contentArea.x, contentArea.bottom()}, 1.0f, contentBorder);
    renderer.drawLine({contentArea.right(), contentArea.y}, {contentArea.right(), contentArea.bottom()}, 1.0f,
                      contentBorder);
    renderer.drawLine({contentArea.x, contentArea.bottom()}, {contentArea.right(), contentArea.bottom()}, 1.0f,
                      contentBorder);

    // Resize affordance rails for docked browser dividers.
    const auto drawDividerRail = [&renderer, &themeManager](const auto& component) {
        if (!component || !component->isVisible()) {
            return;
        }
        const auto edge = component->getBounds();
        const float x = std::round(edge.right()) + 0.5f;
        const float y0 = edge.y + 12.0f;
        const float y1 = edge.bottom() - 12.0f;
        if (y1 <= y0) {
            return;
        }

        const auto base = themeManager.getColor("border").withAlpha(0.60f);
        const auto accent = themeManager.getColor("selectionEdge");
        renderer.drawLine({x, y0}, {x, y1}, 1.0f, base);
        const float cy = (y0 + y1) * 0.5f;
        const AestraUI::NUIRect handle{x - 3.0f, cy - 18.0f, 7.0f, 36.0f};
        renderer.fillRoundedRect(handle, 3.5f, themeManager.getColor("backgroundSecondary").withAlpha(0.78f));
        renderer.strokeRoundedRect(handle, 3.5f, 1.0f, accent);
        for (int i = -1; i <= 1; ++i) {
            const float gy = cy + static_cast<float>(i) * 7.0f;
            renderer.drawLine({x - 1.5f, gy}, {x + 1.5f, gy}, 1.0f, accent);
        }
    };

    // Skip drawing the timeline while an opaque panel covers all of it (SPEC 3 §4): an open
    // piano roll over the timeline made every frame pay for a full timeline nobody could see
    // (measured 20 -> 9 ms per playing frame when it isn't drawn). A panel counts only when it
    // is visible, not minimized and its rect contains the timeline's. Both bounds are
    // window-absolute, so they compare directly.
    if (m_trackManagerUI) {
        bool occluded = false;
        const auto timeline = m_trackManagerUI->getBounds();
        if (m_overlayLayer && m_overlayLayer->isVisible() && timeline.width > 0.0f && timeline.height > 0.0f) {
            // A panel paints its body with fillRoundedRect, so the pixels in each
            // corner square (radius x radius) fall OUTSIDE the rounded shape and keep
            // whatever the workspace left there. The overlay renders after the
            // workspace, so an uncovered corner would show backgroundPrimary where the
            // timeline should be. Coverage is therefore the panel inset by its corner
            // radius, not its bounding rect.
            const float corner = std::max(0.0f, themeManager.getRadius("m"));
            for (const auto& child : m_overlayLayer->getChildren()) {
                const auto* panel = dynamic_cast<const Aestra::Audio::WindowPanel*>(child.get());
                if (!panel || !panel->isVisible() || panel->isMinimized()) continue;
                const auto p = panel->getBounds();
                // A titlebar is a flat rect, so a panel too short to have a rounded
                // body corner is still fully covered.
                if (p.height <= corner || p.width <= corner) {
                    constexpr float kEps = 0.5f;
                    if (p.x <= timeline.x + kEps && p.y <= timeline.y + kEps && p.right() >= timeline.right() - kEps &&
                        p.bottom() >= timeline.bottom() - kEps) {
                        occluded = true;
                        break;
                    }
                    continue;
                }
                const AestraUI::NUIRect opaque{p.x + corner, p.y + corner, p.width - corner * 2.0f,
                                               p.height - corner * 2.0f};
                constexpr float kEps = 0.5f;
                if (opaque.x <= timeline.x + kEps && opaque.y <= timeline.y + kEps &&
                    opaque.right() >= timeline.right() - kEps && opaque.bottom() >= timeline.bottom() - kEps) {
                    occluded = true;
                    break;
                }
            }
        }
        m_trackManagerUI->setRenderOccluded(occluded);
    }

    if (m_workspaceLayer && m_workspaceLayer->isVisible()) {
        m_workspaceLayer->onRender(renderer);
    }

    const bool embeddedPatternVisible =
        m_fileBrowser && m_fileBrowser->isVisible() &&
        m_fileBrowser->getActiveNavAction() == AestraUI::FileBrowser::BrowserNavAction::Patterns;
    // The divider is workspace: over the browser and timeline, under floating windows (owner, 13 Dec 2026).
    if (m_fileBrowser && m_fileBrowser->isVisible()) {
        drawDividerRail(m_fileBrowser);
    } else if (m_pluginBrowser && m_pluginBrowser->isVisible()) {
        drawDividerRail(m_pluginBrowser);
    }
    if (m_patternBrowser && m_patternBrowser->isVisible() && !embeddedPatternVisible) {
        drawDividerRail(m_patternBrowser);
    }
    if (m_overlayLayer && m_overlayLayer->isVisible()) {
        m_overlayLayer->onRender(renderer);
        if (WindowPanel::renderClosing(*m_overlayLayer, renderer)) setDirty(true); // closing panels fade out on top
    }
}

// The toasts' place, in one spot for onResize() and showToast(): room for kMaxToasts slots, the bottom one 32 above
// the bottom edge, so a lone toast sits where it always did and more stack upward.
static AestraUI::NUIRect toastRect(const AestraUI::NUIRect& b) {
    using namespace AestraUI::Layout;
    const float strip = AestraUI::NotificationToast::kSlotHeight * static_cast<float>(AestraUI::kMaxToasts);
    return localToWindow(NUILocalRect(0.0f, b.height - 32.0f - strip, b.width, strip), NUIWindowPoint(b.x, b.y)).raw();
}

void AestraContent::onResize(int width, int height) {
    auto& themeManager = AestraUI::NUIThemeManager::getInstance();
    const auto& layout = themeManager.getLayoutDimensions();

    AestraUI::NUIRect contentBounds = getBounds();

    if (m_workspaceLayer)
        m_workspaceLayer->setBounds(contentBounds);
    if (m_overlayLayer)
        m_overlayLayer->setBounds(contentBounds);

    // DYNAMIC LAYOUT: Timeline-first hierarchy. V8-X2b: regions are resolved in this
    // component's Local space and converted once (AESTRA_LAYOUT_TRACE=shell explains them).
    using namespace AestraUI::Layout;
    const NUIWindowPoint shellOrigin(contentBounds.x, contentBounds.y);
    const auto toWindow = [&](const NUILocalRect& r) { return localToWindow(r, shellOrigin).raw(); };
    auto* trace = layoutRecorderFor("shell");
    if (trace) trace->beginPass(shellOrigin);
    const NUILocalRect area(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
    const float transportHeight = layout.transportBarHeight;
    float sidebarTopY = transportHeight; // Keep primary content aligned under transport

    bool isAuditionMode = (m_viewFocus == ViewFocus::Audition);

    if (isAuditionMode) {
        sidebarTopY = 0.0f;
    }

    // Transport Bar Positioning
    if (m_transportBar) {
        if (isAuditionMode) {
            // Hide transport bar physically (prevent mouse hits)
            m_transportBar->setBounds(AestraUI::NUIRect(0, -100, 0, 0));
        } else {
            m_transportBar->setBounds(toWindow(NUILocalRect(0.0f, 0.0f, contentBounds.width, transportHeight)));
        }
    }

    if (m_viewToggle) {
        // The view toggle is parented to the custom title bar.
        // Center it horizontally in the window and vertically in the title bar.
        const float yPos = std::round((layout.titleBarHeight - layout.viewToggleHeight) * 0.5f);

        const auto rootBounds = getBounds();
        const float centerX = rootBounds.width * 0.5f;
        const float startX = std::round(centerX - layout.viewToggleWidth * 0.5f);

        m_viewToggle->setBounds(
            AestraUI::NUIRect(startX, yPos, layout.viewToggleWidth, layout.viewToggleHeight));
    }

    if (m_scopeLabel) {
        constexpr float kScopeLabelWidth = 150.0f;
        constexpr float kScopeLabelHeight = 30.0f;
        const float labelY = 15.0f;
        float labelX = 365.0f;
        if (m_viewToggle) {
            const auto toggleBounds = m_viewToggle->getBounds();
            labelX = toggleBounds.right() + 12.0f;
        }
        labelX = std::min(labelX, std::max(0.0f, contentBounds.width - kScopeLabelWidth - 10.0f));
        m_scopeLabel->setBounds(toWindow(NUILocalRect(labelX, labelY, kScopeLabelWidth, kScopeLabelHeight)));
    }

    const float maxFileBrowserWidth = std::max(kMinFileBrowserWidth, std::min(width * 0.42f, 560.0f));
    const float computedFileBrowserWidth = std::clamp(width * 0.24f, kMinFileBrowserWidth, maxFileBrowserWidth);
    // V8-C14 step 5c: first layout seeds unset prefs from the store; absent
    // entries fall through to the computed defaults below, which are never
    // written back — the store only learns a width at resize-drag end.
    seedDockedRailWidths();
    if (m_fileBrowserWidthPref <= 0.0f) {
        m_fileBrowserWidthPref = computedFileBrowserWidth;
    }

    const size_t browserTab = m_browserToggle ? m_browserToggle->getSelectedIndex() : 0;
    const auto activeNavAction =
        m_fileBrowser ? m_fileBrowser->getActiveNavAction() : AestraUI::FileBrowser::BrowserNavAction::Sounds;
    float* activeBrowserWidthPref = getActiveBrowserWidthPrefPtr();
    if (*activeBrowserWidthPref <= 0.0f) {
        *activeBrowserWidthPref = computedFileBrowserWidth;
    }
    if (m_fileBrowser && activeNavAction == AestraUI::FileBrowser::BrowserNavAction::Plugins) {
        m_fileBrowser->setSearchPlaceholder("Search plugins"); // Sounds names its folder itself (FD-47)
    } else if (m_fileBrowser && activeNavAction == AestraUI::FileBrowser::BrowserNavAction::Patterns) {
        m_fileBrowser->setSearchPlaceholder("Search patterns");
    }
    const bool legacyPatternTabActive = browserTab == 2;
    const bool patternNavActive = activeNavAction == AestraUI::FileBrowser::BrowserNavAction::Patterns;
    const bool browserPatternTabActive = legacyPatternTabActive || patternNavActive;
    const bool clipsTabActive = browserTab == 3;

    const bool compactPatternDock = m_patternBrowser && m_patternBrowser->usesCompactRail();
    const float expandedPatternWidth = std::clamp(width * 0.11f, 152.0f, 208.0f);
    const float compactPatternWidth = std::clamp(width * 0.070f, kMinPatternBrowserWidth, 124.0f);
    const float computedPatternBrowserWidth = compactPatternDock ? compactPatternWidth : expandedPatternWidth;
    if (m_patternBrowserWidthPref <= 0.0f) {
        m_patternBrowserWidthPref = computedPatternBrowserWidth;
    }

    const bool patternRailVisible =
        m_patternBrowser && m_patternBrowser->isVisible() && !browserPatternTabActive && !clipsTabActive;
    const float minPatternWidth = patternRailVisible ? kMinPatternBrowserWidth : 0.0f;
    const float maxPatternWidth =
        patternRailVisible ? std::max(minPatternWidth, std::min(width * 0.24f, 280.0f)) : 0.0f;
    const float maxFileByTrack = std::max(kMinFileBrowserWidth, width - kMinTrackAreaWidth - minPatternWidth);
    const float fileBrowserWidth = fileBrowserReservedWidth(!isAuditionMode && m_fileBrowser && m_fileBrowser->isVisible(),
                                                           *activeBrowserWidthPref, kMinFileBrowserWidth, std::min(maxFileBrowserWidth, maxFileByTrack));
    const float maxPatternByTrack = std::max(minPatternWidth, width - kMinTrackAreaWidth - fileBrowserWidth);
    const float patternBrowserWidth = patternRailVisible ? std::clamp(m_patternBrowserWidthPref, minPatternWidth,
                                                                      std::min(maxPatternWidth, maxPatternByTrack))
                                                         : 0.0f;

    if (fileBrowserWidth > 0.0f) *activeBrowserWidthPref = fileBrowserWidth;  // the stored width is the user's, not Audition's or a hidden browser's 0
    if (patternRailVisible) {
        m_patternBrowserWidthPref = patternBrowserWidth;
    }

    const bool filesTabActive = browserTab == 0 && !browserPatternTabActive;
    const bool pluginBrowserVisible = m_pluginBrowser && m_pluginBrowser->isVisible();
    const bool showPreviewDock = !isAuditionMode && m_previewPanel && filesTabActive && m_fileBrowser && m_fileBrowser->isVisible() &&
                                 !pluginBrowserVisible && m_previewPanel->hasFileSelection();
    if (m_previewPanel) {
        m_previewPanel->setVisible(showPreviewDock);
    }
    if (m_fileBrowser) {
        m_fileBrowser->setPreviewPanelVisible(showPreviewDock);
    }

    // Columns, left to right: browser, pattern rail, track area. The sidebars start at
    // sidebarTopY (0 in Audition, which hides the transport); the track area always
    // starts under the transport.
    if (trace) trace->scope("sidebar", "");
    const auto sidebar = splitHorizontal(splitVertical(area, sidebarTopY).trailing, fileBrowserWidth, trace);
    if (trace) trace->scope("rail", "sidebar.trailing");
    const auto rail = splitHorizontal(sidebar.trailing, patternBrowserWidth, trace);
    if (trace) trace->scope("body", "");
    const auto body = splitHorizontal(splitVertical(area, transportHeight).trailing, fileBrowserWidth, trace);
    if (trace) trace->scope("track", "body.trailing");
    const NUILocalRect trackArea = splitHorizontal(body.trailing, patternBrowserWidth, trace).trailing;

    if (m_fileBrowser) {
        if (!isAuditionMode) m_fileBrowser->setBounds(toWindow(sidebar.leading));  // in Audition the hub places it
        m_fileBrowser->setContentViewsEnabled(!isAuditionMode && m_fileBrowser->isVisible());

        if (showPreviewDock && m_previewPanel) {
            const auto browserLayout = m_fileBrowser->computeBrowserLayout();
            const auto fbBounds = m_fileBrowser->getBounds();
            m_previewPanel->setBounds(
                AestraUI::NUIRect(browserLayout.list.x, browserLayout.list.bottom(), browserLayout.list.width,
                                  std::max(0.0f, fbBounds.bottom() - browserLayout.list.bottom())));
        }
    }

    if (m_patternBrowser) {
        if (legacyPatternTabActive || clipsTabActive) {
            m_patternBrowser->setBounds(toWindow(sidebar.leading)); // takes the browser's column
        } else if (patternNavActive && m_fileBrowser) {
            // FileBrowser owns embedded Patterns geometry and visibility.
        } else {
            m_patternBrowser->setBounds(toWindow(rail.leading));
        }
    }

    if (m_audioVisualizer || m_waveformVisualizer) {
        // The OUTPUT module: scope + meter on the transport's shared content
        // line, named and divided by the bar like every other module.
        namespace TM = TransportModule;
        const float meterWidth = 112.0f; // 24 LEDs a side: the meter needs the length, the scope does not
        const float waveformWidth = 98.0f;
        const float gap = 6.0f;
        const float vuY = TM::kContentTop;
        const float visualizerHeight = TM::kContentHeight;

        // Collapse order across the whole row: the scope waveform goes first so
        // everything else keeps fitting; then the bar sheds keys and panels on
        // its own; then the meter; the record aids go last.
        const float outputChrome = TM::kPadX + layout.panelMargin;
        const float fullModules = TransportBar::requiredWidth(true, true, true);
        const float leanModules = TransportBar::requiredWidth(true, false, false);
        // Audition hides the transport bar, and these belong to it.
        const bool showScope = !isAuditionMode && m_waveformVisualizer &&
                               width >= fullModules + outputChrome + waveformWidth + gap + meterWidth;
        const bool showMeter = !isAuditionMode && m_audioVisualizer && width >= leanModules + outputChrome + meterWidth;
        if (m_waveformVisualizer) m_waveformVisualizer->setVisible(showScope);
        if (m_audioVisualizer) m_audioVisualizer->setVisible(showMeter);

        const float totalWidth = (showScope ? waveformWidth + gap : 0.0f) + (showMeter ? meterWidth : 0.0f);
        if (totalWidth <= 0.0f) {
            if (m_transportBar) m_transportBar->setRightReservedWidth(0.0f);
        } else {
            if (m_transportBar) {
                m_transportBar->setRightReservedWidth(totalWidth + outputChrome);
            }
            // Meter flush to the margin, scope one gap further in (nearest the edge first).
            std::vector<float> widths;
            if (showMeter) widths.push_back(meterWidth);
            if (showScope) widths.push_back(waveformWidth);
            if (trace) trace->scope("output", "");
            const auto row = arrangeTrailingRow(NUILocalRect(0.0f, vuY, area.width, visualizerHeight), widths,
                                                visualizerHeight, gap, layout.panelMargin, trace);
            if (showMeter) m_audioVisualizer->setBounds(toWindow(row.front()));
            if (showScope) m_waveformVisualizer->setBounds(toWindow(row.back()));
        }
    }

    if (m_notificationToast && m_notificationToast->isVisible()) {
        m_notificationToast->setBounds(toastRect(contentBounds));
    }

    if (m_trackManagerUI) {
        m_trackManagerUI->setBounds(toWindow(trackArea));

        // AuditionPanel: the track area normally; in Audition, everything right of the browser at
        // full height (the sidebar's trailing column — the pattern rail is 0 wide when hidden).
        if (m_auditionPanel) {
            m_auditionPanel->setBounds(toWindow(m_viewFocus == ViewFocus::Audition ? sidebar.trailing : trackArea));
        }
    }
    finishLayoutPass(trace);

    // Floating panels resolve their stored preference against the current
    // region here. This pass never writes a preference: shrinking the window
    // shrinks what is displayed, never what is stored, so widening it again
    // restores the panel the user left.
    if (m_mixerPanel && m_mixerPanel->isVisible()) {
        applyPanelPreference(ViewType::Mixer);
    }

    if (m_routingMapPanel && m_routingMapPanel->isVisible()) {
        m_routingMapPanel->setBounds(computePlacementRegion());
    }

    if (m_pianoRollPanel && m_pianoRollPanel->isVisible()) {
        applyPanelPreference(ViewType::PianoRoll);
    }

    if (m_sequencerPanel && m_sequencerPanel->isVisible()) {
        applyPanelPreference(ViewType::Sequencer);
    }

    if (m_takesPanel && m_takesPanel->isVisible()) {
        applyPanelPreference(ViewType::Takes);
    }

    const AestraUI::NUIRect region = computePlacementRegion();
    if ((m_sampleEditorPanel && m_sampleEditorPanel->isVisible()) ||
        (m_audioClipEditorPanel && m_audioClipEditorPanel->isVisible())) {
        if (m_sampleEditorRect.x == 0.0f && m_sampleEditorRect.y == 0.0f) {
            m_sampleEditorRect.width = std::min(760.0f, std::max(480.0f, region.width * 0.8f)); // clear of the edges
            m_sampleEditorRect.height = std::min(620.0f, std::max(320.0f, region.height * 0.8f));
            m_sampleEditorRect.x = region.x + (region.width - m_sampleEditorRect.width) * 0.5f;
            m_sampleEditorRect.y = region.y + (region.height - m_sampleEditorRect.height) * 0.5f;
        }
        m_sampleEditorRect = clampRectToAllowed(m_sampleEditorRect, region);
        if (m_sampleEditorPanel && m_sampleEditorPanel->isVisible()) {
            m_sampleEditorPanel->setBounds(m_sampleEditorRect);
        }
        if (m_audioClipEditorPanel && m_audioClipEditorPanel->isVisible()) {
            m_audioClipEditorPanel->setBounds(m_sampleEditorRect);
        }
    }

    if (m_workspaceLayer) {
        m_workspaceLayer->setBounds(NUIRect(0, 0, static_cast<float>(width), static_cast<float>(height)));
    }
    if (m_overlayLayer) {
        m_overlayLayer->setBounds(NUIRect(0, 0, static_cast<float>(width), static_cast<float>(height)));
    }

    AestraUI::NUIComponent::onResize(width, height);
}

// Keys go to the surface the user is working in (WorkspaceFocusModel::nextKeySurface holds the rules).
void AestraContent::applyKeySurfaceEvent(WorkspaceFocusModel::KeySurfaceEvent event) {
    m_keySurface = WorkspaceFocusModel::nextKeySurface(m_keySurface, event);
    publishKeyOwner();
}

void AestraContent::publishKeyOwner() {
    const bool pianoRollShown = m_pianoRollPanel && m_pianoRollPanel->isVisible();
    const bool browserFocused = m_fileBrowser && m_fileBrowser->isVisible() && m_fileBrowser->isFocused();
    const auto owner = WorkspaceFocusModel::keyOwner(m_viewFocus, pianoRollShown, m_keySurface, browserFocused);
    if (owner == WorkspaceFocusModel::currentKeyOwner()) return;
    WorkspaceFocusModel::setCurrentKeyOwner(owner);
    if (m_sequencerPanel) m_sequencerPanel->repaint();
    if (m_pianoRollPanel) m_pianoRollPanel->repaint();
    if (m_fileBrowser) m_fileBrowser->repaint();  // its key-owner tick appears/disappears with the owner
}

// The piano roll becoming visible, by any path (button, F7, a double-click on a pattern, a workspace switch that restores
// it), takes the keys at once; becoming hidden hands them back to the Arsenal.
void AestraContent::syncKeyOwner() {
    const bool shown = m_pianoRollPanel && m_pianoRollPanel->isVisible();
    if (shown != m_pianoRollWasShown) {
        m_pianoRollWasShown = shown;
        applyKeySurfaceEvent(shown ? WorkspaceFocusModel::KeySurfaceEvent::PianoRollOpened
                                   : WorkspaceFocusModel::KeySurfaceEvent::PianoRollClosed);
        return;
    }
    publishKeyOwner(); // the view focus may have changed
}

void AestraContent::notePointerLeftWindow() {
    if (m_notificationToast) m_notificationToast->notePointerLeft();
}

bool AestraContent::onMouseEvent(const AestraUI::NUIMouseEvent& event) {
    if (!isVisible() || !isEnabled()) {
        return false;
    }
    if (m_notificationToast) m_notificationToast->trackPointer(event.position); // a toast with buttons holds its time under the pointer
    // (the window-leave counterpart is notePointerLeftWindow(), wired from the window leave callback)

    // The surface last pressed in owns the selection-level keys. A press inside the visible piano roll makes it
    // the key surface; a press anywhere else hands the keys back to the workspace.
    if (event.pressed && event.button == AestraUI::NUIMouseButton::Left) {
        const bool inPianoRoll = m_pianoRollPanel && m_pianoRollPanel->isVisible() &&
                                 m_pianoRollPanel->getBounds().contains(event.position);
        applyKeySurfaceEvent(inPianoRoll ? WorkspaceFocusModel::KeySurfaceEvent::PressInPianoRoll
                                         : WorkspaceFocusModel::KeySurfaceEvent::PressElsewhere);
        if (m_audioClipEditorPanel) m_audioClipEditorPanel->notePointerPress(event.position); // its keys (CE-2)
    }

    // Any left-press outside the file-browser search box dismisses its caret.
    // The browser's own outside-click blur only fires when the event reaches
    // the browser, but a press in another panel is consumed by that panel
    // first — so drop search focus here, before routing, where every press is
    // visible regardless of which sibling ends up handling it.
    if (event.pressed && event.button == AestraUI::NUIMouseButton::Left && m_fileBrowser) {
        m_fileBrowser->blurSearchIfPressOutside(event.position);
    }

    // Wheel events need explicit hit routing because workspace siblings overlap
    // the browser's screen area and the generic child dispatcher only follows
    // z-order. Keep floating overlays first, then route the visible browser view
    // under the pointer before the timeline can consume the gesture.
    if (event.wheelDelta != 0.0f) {
        if (m_overlayLayer && m_overlayLayer->onMouseEvent(event)) {
            return true;
        }

        if (m_fileBrowser && m_fileBrowser->isVisible() && m_fileBrowser->isEnabled() &&
            m_fileBrowser->getBounds().contains(event.position)) {
            const auto activeView = m_fileBrowser->getActiveNavAction();
            if (activeView == AestraUI::FileBrowser::BrowserNavAction::Plugins && m_pluginBrowser &&
                m_pluginBrowser->isVisible() && m_pluginBrowser->isEnabled() &&
                m_pluginBrowser->getBounds().contains(event.position) && m_pluginBrowser->onMouseEvent(event)) {
                return true;
            }
            if (activeView == AestraUI::FileBrowser::BrowserNavAction::Patterns && m_patternBrowser &&
                m_patternBrowser->isVisible() && m_patternBrowser->isEnabled() &&
                m_patternBrowser->getBounds().contains(event.position) &&
                static_cast<AestraUI::NUIComponent*>(m_patternBrowser.get())->onMouseEvent(event)) {
                return true;
            }
            if (m_fileBrowser->onMouseEvent(event)) {
                return true;
            }

            // Do not let a wheel gesture over browser chrome fall through to
            // the timeline merely because the current browser pane cannot scroll.
            return true;
        }

        return m_workspaceLayer && m_workspaceLayer->onMouseEvent(event);
    }

    if (m_browserResizing) {
        if (event.released && event.button == AestraUI::NUIMouseButton::Left) {
            m_browserResizing = false;
            // V8-C14 step 5c: one store write per resize gesture. Per-move
            // updates stay in the memory prefs; the write-through store would
            // otherwise hit the disk on every mouse move. The target is cleared
            // after the write, not before — it names the rail to persist.
            persistDockedRailWidths();
            m_browserResizeTarget = BrowserResizeTarget::None;
            return true;
        }

        if (event.button == AestraUI::NUIMouseButton::None) {
            updateBrowserResizeDrag(event.position);
            return true;
        }

        return true;
    }

    if (event.pressed && event.button == AestraUI::NUIMouseButton::Left) {
        const BrowserResizeTarget target = hitTestBrowserResizeTarget(event.position);
        if (target != BrowserResizeTarget::None) {
            m_browserResizing = true;
            m_browserResizeTarget = target;
            m_browserResizeStartX = event.position.x;
            m_browserResizeStartFileWidth = std::max(kMinFileBrowserWidth, getBrowserWidth());
            m_browserResizeStartPatternWidth = std::max(kMinPatternBrowserWidth, m_patternBrowserWidthPref);
            return true;
        }
    }

    // The divider's hit test already gives way to floating windows (DividerLayering.h).
    if (!m_browserResizing && event.pressed && m_overlayLayer && m_overlayLayer->onMouseEvent(event)) {
        return true;
    }

    return AestraUI::NUIComponent::onMouseEvent(event);
}

// =============================================================================
// SECTION: View Management
// =============================================================================

AestraContent::ViewOpenState AestraContent::getViewOpenState(Audio::ViewType view) const {
    ViewOpenState state;
    switch (view) {
    case Audio::ViewType::Mixer:
        state.requestedOpen = m_viewState.mixerOpen;
        state.visible = m_mixerPanel && m_mixerPanel->isVisible();
        break;
    case Audio::ViewType::PianoRoll:
        state.requestedOpen = m_viewState.pianoRollOpen;
        state.visible = m_pianoRollPanel && m_pianoRollPanel->isVisible();
        break;
    case Audio::ViewType::Sequencer:
        state.requestedOpen = m_viewState.sequencerOpen;
        state.visible = m_sequencerPanel && m_sequencerPanel->isVisible();
        break;
    case Audio::ViewType::Playlist:
        // The timeline is the workspace itself rather than an overlay panel, so
        // its intent and its visibility are the same stored flag. Reported as
        // both so callers do not have to special-case it.
        state.requestedOpen = m_viewState.playlistActive;
        state.visible = m_viewState.playlistActive;
        break;
    case Audio::ViewType::Takes:
        // Versions carries no separate restore state, because nothing hides it
        // behind the user's back — setViewFocus() only touches the mixer, piano
        // roll and Arsenal panels. The panel is the authority for both halves.
        state.visible = m_takesPanel && m_takesPanel->isVisible();
        state.requestedOpen = state.visible;
        break;
    case Audio::ViewType::Count:
        break; // a sentinel, not a view
    }
    return state;
}

bool AestraContent::isViewOpen(Audio::ViewType view) const {
    return getViewOpenState(view).visible;
}

void AestraContent::setViewOpen(Audio::ViewType view, bool open) {
    ++m_viewChangeSerial; // lets a contextual panel tell a toggle from a plain outside press
    if (open) raiseIfCovered(view); // an open request for a panel that is open but covered brings it forward
    bool changed = false;
    switch (view) {
    case Audio::ViewType::Mixer:
        if (m_viewState.mixerOpen != open) {
            m_viewState.mixerOpen = open;
            if (m_mixerPanel) {
                m_mixerPanel->setVisible(open);
                if (open) { m_mixerPanel->refreshChannels(); m_mixerPanel->bringToFrontPriority(); }
            }
            changed = true;
        }
        break;
    case Audio::ViewType::PianoRoll:
        if (m_viewState.pianoRollOpen != open) {
            m_viewState.pianoRollOpen = open;
            if (m_pianoRollPanel) {
                m_pianoRollPanel->setVisible(open);
                if (open)
                    m_pianoRollPanel->bringToFrontPriority();
            }
            changed = true;
        }
        break;
    case Audio::ViewType::Sequencer:
        if (m_viewState.sequencerOpen != open) {
            m_viewState.sequencerOpen = open;
            if (m_sequencerPanel) {
                m_sequencerPanel->setVisible(open);
                if (open) {
                    m_sequencerPanel->registerDropTargets(true);
                    m_sequencerPanel->bringToFrontPriority();
                } else {
                    m_sequencerPanel->unregisterDropTargets();
                }
            }
            changed = true;
        }
        break;
    case Audio::ViewType::Playlist:
        if (m_viewState.playlistActive != open) {
            m_viewState.playlistActive = open;
            if (m_trackManagerUI)
                m_trackManagerUI->setVisible(open);
            changed = true;
        }
        break;
    case Audio::ViewType::Takes: // was missing: "Open versions..." and Muse's "versions" view did nothing
        if (isViewOpen(view) != open) toggleTakesPanel();
        return;
    case Audio::ViewType::Count:
        break; // a sentinel, not a view
    }

    if (changed) {
        AESTRA_LOG_DEBUG("[ViewState] View changed: " + std::to_string(static_cast<int>(view)) + " -> " +
                         (open ? "OPEN" : "CLOSED"));
        syncViewState();

        if (open) {
            // Initial geometry flows through the resolution path: the stored
            // preference (or the per-panel default) resolved against the
            // current region. Nothing here invents a rect.
            switch (view) {
            case Audio::ViewType::Mixer:
                applyPanelPreference(Audio::ViewType::Mixer);
                break;
            case Audio::ViewType::PianoRoll:
                applyPanelPreference(Audio::ViewType::PianoRoll);
                break;
            case Audio::ViewType::Sequencer:
                applyPanelPreference(Audio::ViewType::Sequencer);
                break;
            default:
                break;
            }
        }

        onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height));
        setDirty(true);
    }
}

void AestraContent::toggleView(Audio::ViewType view) {
    if (raiseIfCovered(view)) return; // a panel button on a covered panel brings it forward; only a front panel closes
    if (view == Audio::ViewType::Sequencer) {
        // Toggle panel visibility only, don't change mode
        toggleArsenalPanel();
        return;
    }

    bool current = false;
    switch (view) {
    case Audio::ViewType::Mixer: current = m_viewState.mixerOpen; break;
    case Audio::ViewType::PianoRoll: current = m_viewState.pianoRollOpen; break;
    case Audio::ViewType::Playlist: current = m_viewState.playlistActive; break;
    default: break;
    }
    setViewOpen(view, !current);
}

void AestraContent::toggleFileBrowser() {
    if (m_fileBrowser) {
        const bool isVisible = !m_browserAside.ask(!isBrowserVisible());
        m_fileBrowser->setVisible(!isVisible);
        if (m_pluginBrowser) {
            bool showPlugins = !isVisible && m_fileBrowser->getActiveNavAction() == AestraUI::FileBrowser::BrowserNavAction::Plugins;
            m_pluginBrowser->setVisible(showPlugins);
        }
        AESTRA_LOG_DEBUG("File Browser toggled: " + std::string(!isVisible ? "VISIBLE" : "HIDDEN"));
        onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height));
    }
}

void AestraContent::syncViewState() {
    syncPanelPresence(); // the Timeline has no transport key: the title-bar tab owns it
}

// =============================================================================
// SECTION: Panel State Persistence (Issue #120)
// =============================================================================

float* AestraContent::getActiveBrowserWidthPrefPtr() {
    return const_cast<float*>(static_cast<const AestraContent*>(this)->getActiveBrowserWidthPrefPtr());
}

const float* AestraContent::getActiveBrowserWidthPrefPtr() const {
    // Plugins and Patterns replace the contents of the same browser shell. Keeping a
    // separate width for each view made the shell visibly jump when navigation changed.
    return &m_fileBrowserWidthPref;
}

float AestraContent::getBrowserWidth() const {
    const float preferredWidth = *getActiveBrowserWidthPrefPtr();
    if (preferredWidth > 0.0f) {
        return preferredWidth;
    }
    if (m_fileBrowser) {
        return m_fileBrowser->getBounds().width;
    }
    return 0.0f;
}

void AestraContent::setBrowserWidth(float width) {
    if (width > 0.0f) {
        *getActiveBrowserWidthPrefPtr() = width;
        onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height));
    }
}

void AestraContent::seedDockedRailWidths() {
    auto* store = surfaceStore();
    if (!store) {
        return;
    }
    if (m_fileBrowserWidthPref <= 0.0f) {
        applyStoredRailWidth(m_fileBrowserWidthPref, store->surfaceGeometry(UISurfaceKeys::kPanelBrowser));
    }
    if (m_patternBrowserWidthPref <= 0.0f) {
        applyStoredRailWidth(m_patternBrowserWidthPref,
                             store->surfaceGeometry(UISurfaceKeys::kPanelPatternBrowser));
    }
}

void AestraContent::persistDockedRailWidths() {
    auto* store = surfaceStore();
    if (!store) {
        return;
    }
    // Width-only records: rail position is layout-derived every pass, so the
    // anchor and height are never read back.
    //
    // Only the dragged rail is written. Layout backfills *both* prefs with
    // their computed defaults on the first pass, so by drag-end every pref is
    // positive — writing all of them would freeze the untouched rail's
    // responsive default into the store as though the user had chosen it, and
    // that rail would never follow the computed default again.
    const int64_t now = panelNowSeconds();
    if (m_browserResizeTarget == BrowserResizeTarget::FileRail && m_fileBrowserWidthPref > 0.0f) {
        UISurfaceGeometry fileRail;
        fileRail.width = m_fileBrowserWidthPref;
        fileRail.lastUsedAt = now;
        store->setSurfaceGeometry(UISurfaceKeys::kPanelBrowser, fileRail);
    } else if (m_browserResizeTarget == BrowserResizeTarget::PatternRail && m_patternBrowserWidthPref > 0.0f) {
        UISurfaceGeometry patternRail;
        patternRail.width = m_patternBrowserWidthPref;
        patternRail.lastUsedAt = now;
        store->setSurfaceGeometry(UISurfaceKeys::kPanelPatternBrowser, patternRail);
    }
}

bool AestraContent::isBrowserVisible() const {
    return m_fileBrowser && m_browserAside.chosen(m_fileBrowser->isVisible()); // saved with the session
}

void AestraContent::setBrowserVisible(bool visible) {
    if (visible = m_browserAside.ask(visible); m_fileBrowser) {
        bool currentlyVisible = m_fileBrowser->isVisible();
        if (currentlyVisible != visible) {
            m_fileBrowser->setVisible(visible);
            // Also update plugin browser and preview panel visibility
            if (m_pluginBrowser) {
                if (!visible) {
                    m_pluginBrowser->setVisible(false);
                } else {
                    bool showPlugins = m_fileBrowser->getActiveNavAction() == AestraUI::FileBrowser::BrowserNavAction::Plugins;
                    m_pluginBrowser->setVisible(showPlugins);
                }
            }
            if (m_previewPanel) {
                m_previewPanel->setVisible(visible && m_fileBrowser->getActiveNavAction() != AestraUI::FileBrowser::BrowserNavAction::Plugins && m_previewPanel->hasFileSelection());
            }
            onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height));
            AESTRA_LOG_DEBUG("[PanelState] Browser visibility set to: " + std::string(visible ? "VISIBLE" : "HIDDEN"));
        }
    }
}

bool AestraContent::isMixerVisible() const {
    return m_mixerPanel ? m_mixerPanel->isVisible() : false;
}

void AestraContent::setMixerVisible(bool visible) {
    setViewOpen(Audio::ViewType::Mixer, visible);
}

void AestraContent::setViewFocus(ViewFocus focus) {
    // Guard against re-entrancy (setSelectedIndex triggers callback which calls setViewFocus)
    static bool isUpdating = false;
    if (isUpdating)
        return;
    isUpdating = true;

    bool wasPlaying = (m_transportBar && m_transportBar->getState() == TransportState::Playing);
    ViewFocus previousFocus = m_viewFocus;
    const bool focusChanged = (focus != previousFocus);
    const bool preservePlayingTimeline = focusChanged && focus == ViewFocus::Timeline && previousFocus == ViewFocus::Arsenal && m_playbackContext && m_playbackContext->arsenalArmDeferred();

    m_viewFocus = focus;

    auto applyOverlayPanelVisibility = [this](ViewFocus activeFocus) {
        // Overlay visibility is derived from remembered-open state + active
        // focus (see WorkspaceFocusModel::derivePanelVisibility). RoutingMap
        // never reaches here: its branch manages its own panel and mixer.
        const WorkspaceFocusModel::WorkspacePanelVisibility vis =
            WorkspaceFocusModel::derivePanelVisibility(activeFocus, m_viewState.mixerOpen,
                                                       m_viewState.pianoRollOpen, m_viewState.sequencerOpen);
        if (m_mixerPanel)
            m_mixerPanel->setVisible(vis.mixer);
        if (m_pianoRollPanel)
            m_pianoRollPanel->setVisible(vis.pianoRoll);
        if (m_sequencerPanel) {
            m_sequencerPanel->setVisible(vis.sequencer);
            if (vis.sequencer) {
                m_sequencerPanel->registerDropTargets(true);
            } else {
                m_sequencerPanel->unregisterDropTargets();
            }
        }
    };

    // Handle mode transitions
    if (m_audioEngine) {
        // === ENTERING ARSENAL ===
        if (focusChanged && focus == ViewFocus::Arsenal) {
            stopPatternClipPreview(false);
            // Use actual pattern length from the active pattern
            double lengthBeats = getActivePatternLengthBeats();

            // Save current timeline position before switching context
            if (m_trackManager) {
                m_savedTimelinePosition = m_trackManager->getPosition();
            }

            // Engine arms the pattern loop; UI hides the timeline playhead.
            m_playbackContext->enterArsenal(lengthBeats);
            if (m_trackManagerUI) {
                m_trackManagerUI->setFollowSuspended(true); // Stop scrolling
            }

            // Hide Audition panel if it exists (returning from Audition)
            if (m_auditionPanel)
                m_auditionPanel->setVisible(false);
            if (m_trackManagerUI)
                m_trackManagerUI->setVisible(true);
        }
        // === ENTERING TIMELINE ===
        else if (focusChanged && focus == ViewFocus::Timeline) {
            if (!(m_playbackContext->arsenalArmDeferred() && !(m_trackManager && m_trackManager->isPatternMode()))) stopPatternClipPreview(false);
            // Pattern mode is mirrored in two places: AudioEngine (drives the transport's
            // loop/wrap) and TrackManager (gates the pattern scheduler and, in play(),
            // whether the timeline is scheduled at all). The engine mirror is cleared
            // unconditionally below, so keying the TrackManager teardown off previousFocus
            // — where we came FROM rather than what state we are actually IN — lets the two
            // disagree for any path that reaches Timeline without previousFocus==Arsenal.
            // With TrackManager left in pattern mode, play() skips BOTH the scheduler
            // clear and scheduleTimelinePatternInstances(). Keyed off real state,
            // matching the ENTERING AUDITION branch below, which was already written
            // this way.
            // (Hardening: the observed limbo in this pass came from updatePatternLoopLength,
            // fixed separately. This asymmetry is latent, not the measured cause.)
            const bool leavingArsenal = (previousFocus == ViewFocus::Arsenal);
            const bool patternStillArmed = m_trackManager && m_trackManager->isPatternMode();
            const bool arsenalArmDeferred = m_playbackContext->arsenalArmDeferred();
            if ((leavingArsenal || patternStillArmed) && !(arsenalArmDeferred && !patternStillArmed)) {
                if (patternStillArmed) {
                    m_playbackContext->teardownPatternPlayback(); // clears the mirror AND the scheduler
                } else if (m_trackManager && m_trackManager->isPlaying()) {
                    m_trackManager->stop();
                }
                m_audioEngine->panic(); // Kill all voices/ring-outs
            }

            // Every pattern mirror clears here, in one place (Playback Context Authority).
            m_playbackContext->enterTimeline();
            // Reinstall the owner-bound preview callback after returning to timeline mode. The destructor clears it.
            if (m_trackManager) {
                m_trackManager->setStopPreviewCallback([this]() { stopSoundPreview(); });
            }

            // Restore playback position unless timeline-only audio has played through.
            if (m_trackManager && !(arsenalArmDeferred && !patternStillArmed && m_trackManager->isPlaying())) {
                m_trackManager->setPosition(m_savedTimelinePosition);
                m_trackManager->setPlayStartPosition(m_savedTimelinePosition);
            }

            if (m_trackManagerUI) {
                m_trackManagerUI->setFollowSuspended(false); // Resume scrolling
            }

            // Hide Audition panel if it exists (returning from Audition)
            if (m_auditionPanel)
                m_auditionPanel->setVisible(false);
            if (m_trackManagerUI)
                m_trackManagerUI->setVisible(true);
        }
        // Self-transitions refresh UI only. Engine, transport, preview,
        // scheduler, and position state must remain untouched.
        else if (!focusChanged && focus == ViewFocus::Arsenal) {
            m_playbackContext->refreshUiForFocus(true);
            if (m_trackManagerUI) {
                m_trackManagerUI->setFollowSuspended(true);
            }
            if (m_auditionPanel)
                m_auditionPanel->setVisible(false);
            if (m_trackManagerUI)
                m_trackManagerUI->setVisible(true);
        }
        else if (!focusChanged && focus == ViewFocus::Timeline) {
            m_playbackContext->refreshUiForFocus(false);
            if (m_trackManagerUI) {
                m_trackManagerUI->setFollowSuspended(false);
            }
            if (m_auditionPanel)
                m_auditionPanel->setVisible(false);
            if (m_trackManagerUI)
                m_trackManagerUI->setVisible(true);
        }
        // === ENTERING AUDITION ===
        else if (focus == ViewFocus::Audition) {
            stopPatternClipPreview(false);
            // Stop main DAW playback - Audition has its own engine
            if (!m_playbackContext->teardownPatternPlayback() && m_trackManager && m_trackManager->isPlaying()) {
                m_trackManager->stop();
            }
            m_audioEngine->panic(); // Silence all DAW audio

            // Stop any file browser preview: entering Audition takes the preview voice (the clip editor's
            // panel resets its playing state through the takeover callback, and the voice it was looping stops).
            claimAuditionPreview();

            // Save timeline position for when we return
            if (m_trackManager && previousFocus == ViewFocus::Timeline) {
                m_savedTimelinePosition = m_trackManager->getPosition();
            }

            if (m_trackManagerUI) {
                m_trackManagerUI->setFollowSuspended(true); // Freeze timeline
            }

            // === CREATE AUDITION PANEL (lazy init) ===
            if (!m_auditionEngine) {
                m_auditionEngine = std::make_shared<Audio::AuditionEngine>();
            }

            // ALWAYS ensure it's registered with the main engine
            m_audioEngine->setAuditionEngine(m_auditionEngine.get());

            // Sync sample rate from audio engine to audition engine
            m_auditionEngine->setSampleRate(static_cast<double>(m_audioEngine->getSampleRate()));

            // Enable Exclusive Audition Mode (bypasses main DAW graph). Also clears every
            // pattern mirror: the transport is already stopped and panicked above.
            m_playbackContext->enterAudition();

            if (!m_auditionPanel) {
                m_auditionPanel = std::make_shared<AuditionHub>(m_auditionEngine);
                m_auditionPanel->setOnPlayRequest([this]() { claimAuditionPreview(); });
                m_auditionPanel->setOnActiveTrackPathChanged([this](const std::string& path) {
                    if (m_fileBrowser) {
                        m_fileBrowser->setActivePlaybackPath(path);
                    }
                });
                if (m_fileBrowser) {
                    std::string activePath;
                    if (m_auditionEngine && m_auditionEngine->isPlaying()) {
                        auto current = m_auditionEngine->getCurrentItem();
                        if (current)
                            activePath = current->filePath;
                    }
                    m_fileBrowser->setActivePlaybackPath(activePath);
                }
                // Fix Z-Order: Add to workspace layer (below overlay/transport), not root
                if (m_workspaceLayer) {
                    m_workspaceLayer->addChild(m_auditionPanel);
                } else {
                    addChild(m_auditionPanel);
                }
            }

            m_auditionPanel->setVisible(true); applyAuditionHooks();  // the hub, with what it needs from the app
            if (m_trackManagerUI)
                m_trackManagerUI->setVisible(false);
            applyOverlayPanelVisibility(focus);

            // POLISH: Hide Transport, Pattern Browser, and Visualizers for immersion
            if (m_transportBar)
                m_transportBar->setVisible(false);
            if (m_patternBrowser)
                m_patternBrowser->setVisible(false);
            if (m_waveformVisualizer)
                m_waveformVisualizer->setVisible(false);
            if (m_audioVisualizer)
                m_audioVisualizer->setVisible(false);

            AESTRA_LOG_DEBUG("[ViewFocus] Entering Audition Mode");
        }
        // === ENTERING ROUTING MAP ===
        else if (focus == ViewFocus::RoutingMap) {
            // Routing map is an overlay; preserve existing DAW state
            if (m_routingMapPanel) {
                AestraUI::NUIRect allowed = computePlacementRegion();
                m_routingMapPanel->setBounds(allowed);
                m_routingMapPanel->setVisible(true);
                m_routingMapPanel->bringToFrontPriority(); m_routingMapPanel->setFocused(true);
                m_routingMapPanel->setDirty(true);
            }
            // Keep mixer visible so user still sees context. The centralized
            // visibility rules also hide the piano roll and sequencer and
            // unregister sequencer drop targets for the map's isolation.
            applyOverlayPanelVisibility(focus);
            AESTRA_LOG_DEBUG("[ViewFocus] Entering Routing Map");
        }

        // GLOBAL VISIBILITY STATE MANAGEMENT
        // Ensure UI elements are correctly shown/hidden based on mode
        bool isAudition = (focus == ViewFocus::Audition);
        bool isRoutingMap = (focus == ViewFocus::RoutingMap);

        setAuditionActive(isAudition);

        if (m_routingMapPanel) {
            if (isRoutingMap) {
                m_routingMapPanel->setVisible(true);
            } else if (previousFocus == ViewFocus::RoutingMap) {
                m_routingMapPanel->setVisible(false); m_routingMapPanel->letGo();
            }
        }

        if (!isAudition && !isRoutingMap) {
            // Returning to DAW Mode - Restore UI
            if (m_transportBar)
                m_transportBar->setVisible(true);
            const size_t browserTab = m_browserToggle ? m_browserToggle->getSelectedIndex() : 0;
            const bool patternNavActive =
                m_fileBrowser && m_fileBrowser->getActiveNavAction() == AestraUI::FileBrowser::BrowserNavAction::Patterns;
            const bool showBrowserPatternPane =
                focus == ViewFocus::Timeline && (browserTab == 2 || browserTab == 3 || patternNavActive);
            if (m_patternBrowser)
                m_patternBrowser->setVisible(showBrowserPatternPane);
            if (m_waveformVisualizer)
                m_waveformVisualizer->setVisible(true);
            if (m_audioVisualizer)
                m_audioVisualizer->setVisible(true);
            applyOverlayPanelVisibility(focus);
        } else if (isAudition) {
            // Audition Mode - Hide Distractions
            if (m_transportBar)
                m_transportBar->setVisible(false);
            if (m_patternBrowser)
                m_patternBrowser->setVisible(false);
            if (m_waveformVisualizer)
                m_waveformVisualizer->setVisible(false);
            if (m_audioVisualizer)
                m_audioVisualizer->setVisible(false);
            applyOverlayPanelVisibility(focus);
        }

        // Sync segment control to reflect the new focus
        if (m_viewToggle) {
            // RoutingMap doesn't map to a toggle segment; leave prior selection
            size_t idx = 0;
            if (WorkspaceFocusModel::segmentIndexForFocus(focus, idx)) {
                m_viewToggle->syncSelectedIndex(idx); // mirror only: the tab's click handler is not a mode hook
            }
        }

        // Force layout update immediately to apply new visibility and margins
        onResize(getBounds().width, getBounds().height);

        // Panels hidden by this switch stop receiving events, so any hover
        // cursor they set (grab/resize) would linger app-wide via the bridge
        // override. Reset to the default; the panel under the pointer re-claims
        // its own style on the next move.
        if (m_platformBridge) {
            m_platformBridge->setCursorStyle(AestraUI::NUICursorStyle::Arrow);
        }
    }

    // The transport's Arsenal key shows the panel (syncPanelPresence), not the mode: the title-bar tab shows the
    // mode. Writing the mode here fought syncViewState(), which wrote the panel state to the same key.

    // Hot-swap playback on focus switch. Only Arsenal<->Timeline re-arms the
    // transport (pattern == arrangement); Audition and RoutingMap transitions
    // and every ordinary workspace transition leave playback/scheduled-instances
    // untouched.
    const auto transitionKind = WorkspaceFocusModel::classifyTransition(focus, previousFocus);
    if (wasPlaying && m_transportBar && !preservePlayingTimeline &&
        transitionKind == WorkspaceFocusModel::WorkspaceTransitionKind::PlaybackHotSwap) {
        AESTRA_LOG_DEBUG("[Focus] Hot-swapping playback mode");
        m_transportBar->stop(); m_transportBar->play();
    }

    isUpdating = false;
}

void AestraContent::restoreWorkspaceState(ViewFocus focus, bool pianoRollOpen, bool sequencerOpen) {
    // Restore remembered-open flags first, then the workspace focus. Because
    // setViewFocus caches engine mode/mirrors keyed off `wasPlaying` and the
    // current focus, restoring focus first would have the overlay visibility
    // derive from the pre-restore flags.
    m_viewState.pianoRollOpen = pianoRollOpen;
    m_viewState.sequencerOpen = sequencerOpen;
    setViewFocus(focus);
}

void AestraContent::setArsenalPanelVisible(bool visible) {
    if (!m_sequencerPanel)
        return;

    const bool wasVisible = m_sequencerPanel->isVisible();
    if (wasVisible == visible && m_viewState.sequencerOpen == visible) {
        if (visible) raiseIfCovered(Audio::ViewType::Sequencer); // the Arsenal tab on an open, covered Arsenal
        return;
    }

    if (visible) {
        m_sequencerPanel->setVisible(true);
        m_sequencerPanel->bringToFrontPriority(); // it opened behind whatever was already up
        applyPanelPreference(Audio::ViewType::Sequencer);
        m_sequencerPanel->refreshUnits();
        m_sequencerPanel->registerDropTargets(true);
    } else {
        m_sequencerPanel->setVisible(false);
        m_sequencerPanel->unregisterDropTargets();
    }

    m_viewState.sequencerOpen = visible;
    syncViewState();
    onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height));
    setDirty(true);
}

void AestraContent::toggleArsenalPanel() {
    setArsenalPanelVisible(!m_viewState.sequencerOpen);
}

// =============================================================================
// SECTION: Panel Physics & Constraints
// =============================================================================

AestraUI::NUIRect AestraContent::computeSafeRect() const {
    AestraUI::NUIRect bounds = getBounds();

    float transportHeight = AestraUI::NUIThemeManager::getInstance().getLayoutDimensions().transportBarHeight;
    if (m_transportBar)
        transportHeight = m_transportBar->getHeight();

    AestraUI::NUIRect safe = bounds;
    safe.y += transportHeight;
    safe.height -= transportHeight;

    float padding = 0.0f;
    safe.x += padding;
    safe.y += padding;
    safe.width -= (padding * 2);
    safe.height -= (padding * 2);

    return safe;
}

float AestraContent::getVisibleBrowserEdge() const {
    float browserEdge = 0.0f;

    if (m_fileBrowser && m_fileBrowser->isVisible()) {
        browserEdge = std::max(browserEdge, m_fileBrowser->getBounds().right());
    }

    if (m_pluginBrowser && m_pluginBrowser->isVisible()) {
        browserEdge = std::max(browserEdge, m_pluginBrowser->getBounds().right());
    }

    return browserEdge;
}

AestraUI::NUIRect AestraContent::computePlacementRegion() const {
    AestraUI::NUIRect region = computeSafeRect();

    float browserEdge = getVisibleBrowserEdge();
    if (browserEdge > region.x) {
        float shift = browserEdge - region.x;
        region.x = browserEdge;
        region.width = std::max(0.0f, region.width - shift);
    }

    region.height = std::max(0.0f, region.height);
    return region;
}

AestraUI::NUIRect AestraContent::clampRectToAllowed(AestraUI::NUIRect panel, const AestraUI::NUIRect& allowed) const {
    // Clamp panel size to allowed area first, so bounds are valid for position clamp
    float w = std::max(100.0f, panel.width);
    float h = std::max(100.0f, panel.height);
    if (w > allowed.width)
        w = allowed.width;
    if (h > allowed.height)
        h = allowed.height;

    float x = std::clamp(panel.x, allowed.x, std::max(allowed.x, allowed.right() - w));
    float y = std::clamp(panel.y, allowed.y, std::max(allowed.y, allowed.bottom() - h));

    x = std::clamp(x, allowed.x, std::max(allowed.x, allowed.right() - w));
    y = std::clamp(y, allowed.y, std::max(allowed.y, allowed.bottom() - h));

    return AestraUI::NUIRect(x, y, w, h);
}

AestraContent::BrowserResizeTarget
AestraContent::hitTestBrowserResizeTarget(const AestraUI::NUIPoint& mouseScreen) const {
    if (DividerLayering::coveredByFloating(m_overlayLayer.get(), mouseScreen, DividerLayering::windowCoverage)) return BrowserResizeTarget::None;
    const auto isNearRightEdge = [&mouseScreen](const auto& component) {
        if (!component || !component->isVisible()) {
            return false;
        }
        const auto global = component->getBounds();
        if (mouseScreen.y < global.y || mouseScreen.y > global.bottom()) {
            return false;
        }
        return std::abs(mouseScreen.x - global.right()) <= kResizeHitWidth;
    };

    const bool embeddedPatternVisible =
        m_fileBrowser && m_fileBrowser->isVisible() &&
        m_fileBrowser->getActiveNavAction() == AestraUI::FileBrowser::BrowserNavAction::Patterns;
    if (!embeddedPatternVisible && isNearRightEdge(m_patternBrowser)) {
        return BrowserResizeTarget::PatternRail;
    }
    if (isNearRightEdge(m_fileBrowser) || isNearRightEdge(m_pluginBrowser) || isNearRightEdge(m_previewPanel)) {
        return BrowserResizeTarget::FileRail;
    }
    return BrowserResizeTarget::None;
}

void AestraContent::updateBrowserResizeDrag(const AestraUI::NUIPoint& mouseScreen) {
    const float deltaX = mouseScreen.x - m_browserResizeStartX;

    if (m_browserResizeTarget == BrowserResizeTarget::FileRail) {
        *getActiveBrowserWidthPrefPtr() = std::max(kMinFileBrowserWidth, m_browserResizeStartFileWidth + deltaX);
    } else if (m_browserResizeTarget == BrowserResizeTarget::PatternRail) {
        m_patternBrowserWidthPref = std::max(kMinPatternBrowserWidth, m_browserResizeStartPatternWidth + deltaX);
    }

    onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height));
    setDirty(true);
}

AestraUI::NUICursorStyle AestraContent::getPanelResizeCursorStyle(const AestraUI::NUIPoint& mouseScreen) const {
    if (m_browserResizing && m_browserResizeTarget != BrowserResizeTarget::None) {
        return AestraUI::NUICursorStyle::ResizeEW;
    }
    if (hitTestBrowserResizeTarget(mouseScreen) != BrowserResizeTarget::None) {
        return AestraUI::NUICursorStyle::ResizeEW;
    }

    const auto resolveStyle = [&mouseScreen](const auto& panel) {
        if (!panel || !panel->isVisible()) {
            return AestraUI::NUICursorStyle::Arrow;
        }
        return panel->getResizeCursorStyleForPoint(mouseScreen);
    };

    const auto sequencerStyle = resolveStyle(m_sequencerPanel);
    if (sequencerStyle != AestraUI::NUICursorStyle::Arrow)
        return sequencerStyle;

    const auto sampleStyle = resolveStyle(m_sampleEditorPanel);
    if (sampleStyle != AestraUI::NUICursorStyle::Arrow)
        return sampleStyle;

    const auto audioClipStyle = resolveStyle(m_audioClipEditorPanel);
    if (audioClipStyle != AestraUI::NUICursorStyle::Arrow)
        return audioClipStyle;

    const auto pianoStyle = resolveStyle(m_pianoRollPanel);
    if (pianoStyle != AestraUI::NUICursorStyle::Arrow)
        return pianoStyle;

    const auto mixerStyle = resolveStyle(m_mixerPanel);
    if (mixerStyle != AestraUI::NUICursorStyle::Arrow)
        return mixerStyle;

    return AestraUI::NUICursorStyle::Arrow;
}

// =============================================================================
// SECTION: Panel Drag Handlers
// =============================================================================

void AestraContent::beginPanelDrag(Audio::ViewType view, const AestraUI::NUIPoint& mouseScreen) {
    auto panel = panelForView(view);
    if (!m_overlayLayer || !panel)
        return;

    m_viewState.isDragging = true;
    m_viewState.draggingView = view;
    m_viewState.dragStartMouse = mouseScreen;
    const auto startBounds = panel->getBounds();
    m_viewState.dragStartPos = AestraUI::NUIPoint(startBounds.x, startBounds.y);

    AESTRA_LOG_TRACE("Started dragging panel: " + std::to_string(static_cast<int>(view)));
}

void AestraContent::updatePanelDrag(Audio::ViewType view, const AestraUI::NUIPoint& mouseScreen) {
    if (!m_viewState.isDragging || !m_overlayLayer || view != m_viewState.draggingView)
        return;
    auto panel = panelForView(view);
    if (!panel)
        return;

    UISurfaceGeometry prior = panelPreference(view);
    const Layout::NUIWindowRect region = toWindowRect(computePlacementRegion());

    AestraUI::NUIPoint delta = mouseScreen - m_viewState.dragStartMouse;

    Layout::NUIWindowRect gesture(0.0f, 0.0f, 0.0f, 0.0f);
    const bool restoringMaximized = prior.maximized;
    if (restoringMaximized) {
        // Dragging a maximized surface restores it under the pointer (founder
        // ruling 2026-09-14): the saved size follows the grab, and capturing
        // the gesture clears `maximized`.
        const auto maximizedBounds = toWindowRect(panel->getBounds());
        gesture = Layout::restoredRectUnderPointer(maximizedBounds, prior.width, prior.height,
                                                   Layout::NUIWindowPoint(mouseScreen.x, mouseScreen.y),
                                                   region);
    } else {
        // A move never resizes: the gesture carries the stored size, so a
        // fitted panel dragged across a small window keeps its size preference.
        gesture = Layout::NUIWindowRect(m_viewState.dragStartPos.x + delta.x, m_viewState.dragStartPos.y + delta.y,
                                        static_cast<float>(prior.width), static_cast<float>(prior.height));
    }

    savePanelPreference(view, captureSurfaceGesture(prior, gesture, region, panelNowSeconds()));
    const AestraUI::NUIRect applied = applyPanelPreference(view);
    if (restoringMaximized) {
        // The next update runs the non-maximized branch, which continues from
        // dragStartPos: rebase it (and the mouse origin) onto the restored
        // position, or the panel jumps on the second pointer update.
        m_viewState.dragStartPos = AestraUI::NUIPoint(applied.x, applied.y);
        m_viewState.dragStartMouse = mouseScreen;
    }

    setDirty(true);
}

void AestraContent::endPanelDrag(Audio::ViewType view) {
    m_viewState.isDragging = false;
    AESTRA_LOG_TRACE("Ended dragging panel: " + std::to_string(static_cast<int>(view)));
}

// =============================================================================
// SECTION: Getters
// =============================================================================

void AestraContent::setAudioStatus(bool active) {
    m_audioActive = active;
}

Aestra::TransportBar* AestraContent::getTransportBar() {
    return m_transportBar.get();
}

std::shared_ptr<AestraUI::AudioVisualizer> AestraContent::getAudioVisualizer() {
    return m_audioVisualizer;
}

std::shared_ptr<AestraUI::AudioVisualizer> AestraContent::getWaveformVisualizer() {
    return m_waveformVisualizer;
}

PreviewEngine* AestraContent::getPreviewEngine() {
    return m_previewEngine.get();
}

std::shared_ptr<TrackManager> AestraContent::getTrackManager() {
    return m_trackManager;
}

std::shared_ptr<TrackManagerUI> AestraContent::getTrackManagerUI() {
    return m_trackManagerUI;
}

std::shared_ptr<AestraUI::NUISegmentedControl> AestraContent::getViewToggle() {
    return m_viewToggle;
}

PatternID AestraContent::getActivePatternID() const {
    if (m_sequencerPanel) {
        return m_sequencerPanel->getActivePatternID();
    }
    return PatternID();
}

void AestraContent::clearPendingCountIn() {
    if (m_trackManager) {
        m_trackManager->cancelCountIn();
    }
    if (m_audioEngine) {
        m_audioEngine->stopMetronomeCountIn();
    }
    m_countInFullyStarted = false;
    m_countInStartupFrames = 0;

    if (m_forcedMetronomeForCountIn && m_trackManager) {
        m_trackManager->enableMetronome(false);
        if (m_audioEngine) {
            m_audioEngine->setMetronomeEnabled(false);
        }
        if (m_transportBar) {
            m_transportBar->setMetronomeActive(false);
        }
    }

    m_forcedMetronomeForCountIn = false;
}

void AestraContent::startPatternClipPreview(PatternID patternId) {
    if (!m_trackManager || !patternId.isValid()) {
        return;
    }

    if (m_patternClipPreviewActive && m_previewPatternId == patternId && m_trackManager->isPlaying()) {
        return;
    }

    if (m_patternClipPreviewActive) {
        stopPatternClipPreview(false);
    }

    if (m_trackManager->isPlaying() && !m_trackManager->isPatternMode()) {
        m_savedTimelinePosition = m_trackManager->getPosition();
        m_trackManager->stop();
    }

    m_patternClipPreviewActive = true;
    m_previewPatternId = patternId;

    if (m_sequencerPanel) {
        m_sequencerPanel->setActivePattern(patternId);
        m_sequencerPanel->setSelectedUnit(resolveEditingUnitForPattern(patternId));
    }

    updatePatternLoopLength(patternId);

    if (m_trackManagerUI) {
        m_trackManagerUI->setFollowSuspended(true);
    }
    m_playbackContext->startClipPreview(patternId);
}

void AestraContent::stopPatternClipPreview(bool restoreTimelineUi) {
    if (!m_patternClipPreviewActive && m_viewFocus == ViewFocus::Arsenal) {
        return;
    }

    // Ending into Arsenal keeps the pattern playing: Arsenal owns it from here.
    if (m_viewFocus != ViewFocus::Arsenal) {
        if (m_playbackContext->endClipPreview(restoreTimelineUi) && m_trackManager) {
            m_trackManager->setPosition(m_savedTimelinePosition);
        }
        if (restoreTimelineUi && m_trackManagerUI) {
            m_trackManagerUI->setFollowSuspended(false);
        }
    }

    m_patternClipPreviewActive = false;
    m_previewPatternId = {};
}

ViewFocus AestraContent::resolveTransportFocus() const {
    if (m_viewToggle) {
        const ViewFocus segmentFocus =
            WorkspaceFocusModel::focusForSegmentIndex(m_viewToggle->getSelectedIndex());
        switch (segmentFocus) {
        case ViewFocus::Arsenal:
            return ViewFocus::Arsenal;
        case ViewFocus::Audition:
            return ViewFocus::Audition;
        default:
            // Timeline is the arrangement transport context.
            return ViewFocus::Timeline;
        }
    }
    return m_viewFocus;
}

bool AestraContent::isTransportRolling() const {
    if (m_trackManager && (m_trackManager->isCountInPending() || m_trackManager->isPlaying())) {
        return true;
    }
    if (m_audioEngine && m_audioEngine->isMetronomeCountInActive()) {
        return true;
    }
    const bool transportBarPlaying = m_transportBar && m_transportBar->getState() == TransportState::Playing;
    return transportBarPlaying;
}

void AestraContent::updatePendingCountIn() {
    if (!m_trackManager || !m_trackManager->isCountInPending()) {
        return;
    }

    // The count-in command travels to the engine through the audio command
    // queue, so isMetronomeCountInActive() stays false for a block or two
    // after beginCountIn. Treating "still false" as "finished" made the
    // transport start immediately with no count-in at all. Instead: wait
    // until the engine has actually started clicking, then complete once it
    // stops (with a degrade timer in case the stream never applies it).
    const bool countInActive = m_audioEngine && m_audioEngine->isMetronomeCountInActive();
    if (countInActive) {
        m_countInFullyStarted = true;
        m_countInStartupFrames = 0;
        return;
    }

    if (!m_countInFullyStarted) {
        if (++m_countInStartupFrames <= kCountInStartupFrameLimit) {
            return; // engine may not have applied the command yet
        }
        AESTRA_LOG_WARNING("[AestraContent] Count-in never started on the engine; degrading to plain playback.");
    }

    if (m_forcedMetronomeForCountIn) {
        m_trackManager->enableMetronome(false);
        if (m_audioEngine) {
            m_audioEngine->setMetronomeEnabled(false);
        }
        if (m_transportBar) {
            m_transportBar->setMetronomeActive(false);
        }
        m_forcedMetronomeForCountIn = false;
    }
    m_countInFullyStarted = false;
    m_countInStartupFrames = 0;
    m_trackManager->completeCountIn();
    stopSoundPreview();
}

double AestraContent::getActivePatternLengthBeats() const {
    if (!m_sequencerPanel || !m_trackManager) {
        return 16.0; // Default fallback: 4 bars
    }
    PatternID pid = m_sequencerPanel->getActivePatternID();
    if (!pid.isValid()) {
        return 16.0;
    }
    auto* pattern = m_trackManager->getPatternManager().getPattern(pid);
    if (pattern && pattern->lengthBeats > 0.0) {
        return pattern->lengthBeats;
    }
    return 16.0; // Fallback
}

void AestraContent::updatePatternLoopLength(PatternID patternId) {
    if (!m_audioEngine || !m_trackManager || !patternId.isValid()) {
        return;
    }
    auto* pattern = m_trackManager->getPatternManager().getPattern(patternId);
    if (!pattern) {
        return;
    }
    // Respect the pattern's real length, floored at one bar of the current
    // time signature. The old 16-beat floor fought the Piano Roll's save path
    // (which sets the true length): the loop length ping-ponged on every edit,
    // playing phantom empty bars and desyncing the pattern scheduler's frame
    // domain from the audio thread (= silence after the next wrap).
    const double barBeats = static_cast<double>(m_trackManager->getTimelineClock().getBeatsPerBar());
    double lengthBeats = std::max(barBeats, pattern->lengthBeats);

    // Only Arsenal focus may put the ENGINE into pattern playback. This function runs
    // from pattern-edit callbacks (setOnPatternEdited), and the Arsenal panel stays open
    // across a focus change — so editing a pattern from it while the user is on the
    // Timeline used to seize the transport: the engine looped the pattern length while
    // TrackManager stayed in timeline mode, so play() scheduled the timeline but the
    // transport never left the pattern's first bars and timeline audio stopped sounding.
    // It was unrecoverable from the UI, because the user was ALREADY on Timeline, so
    // clicking Timeline fired no focus transition to clear the flag.
    // Creating or deleting a unit while in timeline mode is the shortest repro.
    if (resolveTransportFocus() != ViewFocus::Arsenal) {
        return; // Pattern loop length governs Arsenal playback only.
    }
    // Pattern-mode force-loop as an OVERRIDE: timeline loop truth is preserved
    // underneath and restored when pattern mode ends (#845 review round 2).
    m_playbackContext->applyArsenalLoopLength(lengthBeats);
}

void AestraContent::handleTransportPlayRequest() {
    if (resolveTransportFocus() == ViewFocus::Arsenal) noteArsenalPlay(); // a silent Play says why
    if (resolveTransportFocus() != ViewFocus::Timeline || !m_trackManager) {
        playFromCurrentFocus();
        return;
    }

    // Engine truth only: TransportBar::play() latches its button state BEFORE
    // firing this callback, so isTransportRolling() (which includes the bar
    // latch) is already true here on a fresh press. Consulting it would make
    // the count-in branch below dead — the transport would latch "playing"
    // and neither count in nor start (#count-in).
    const bool engineRolling = m_trackManager->isPlaying() || m_trackManager->isCountInPending() ||
                               (m_audioEngine && m_audioEngine->isMetronomeCountInActive());
    if (!engineRolling) {
        m_trackManager->cancelCountIn();
        if (m_audioEngine) {
            m_audioEngine->stopMetronomeCountIn();
        }
    }

    if (!m_countInEnabled) {
        clearPendingCountIn();
        playFromCurrentFocus();
        return;
    }

    if (engineRolling) {
        return;
    }

    const int beatsPerBar = m_transportBar ? std::max(1, m_transportBar->getTimeSignature()) : 4;
    const double requestedStartSeconds = std::max(0.0, m_trackManager->getPosition());

    if (m_audioEngine && !m_audioEngine->isMetronomeEnabled()) {
        m_trackManager->enableMetronome(true);
        m_audioEngine->setMetronomeEnabled(true);
        if (m_transportBar) {
            m_transportBar->setMetronomeActive(true);
        }
        m_forcedMetronomeForCountIn = true;
    } else {
        m_forcedMetronomeForCountIn = false;
    }

    // The count-in machine (TrackManager) pins the position, defers recording
    // capture to the post-count-in beat, and starts the engine metronome.
    m_countInFullyStarted = false;
    m_countInStartupFrames = 0;
    if (!m_trackManager->beginCountIn(static_cast<uint32_t>(beatsPerBar), requestedStartSeconds)) {
        clearPendingCountIn();
        playFromCurrentFocus();
    }
}

void AestraContent::requestTransportPlay() {
    handleTransportPlayRequest();
}

void AestraContent::playFromCurrentFocus() {
    const ViewFocus focus = resolveTransportFocus();
    if (m_patternClipPreviewActive && focus != ViewFocus::Arsenal) {
        stopPatternClipPreview(true);
    }

    if (focus == ViewFocus::Audition) {
        if (m_auditionEngine) {
            if (!m_auditionEngine->isPlaying()) {
                stopPreviewsForAudition(); // the browser's preview, and a bounce or clip loop on the preview voice
            }
            m_auditionEngine->togglePlayPause();
        }
        return;
    }

    if (focus == ViewFocus::Arsenal) {
        if (!m_trackManager || !m_sequencerPanel) {
            return;
        }

        const PatternID activePattern = m_sequencerPanel->getActivePatternID();
        if (!activePattern.isValid()) {
            AESTRA_LOG_ERROR("[Arsenal] Cannot start playback without an active pattern");
            return;
        }

        AESTRA_LOG_DEBUG("[Arsenal] Focus-aware play scheduling pattern " + std::to_string(activePattern.value));
        // Resumes from the cued transport position (e.g. a scrubbed piano-roll
        // playhead) — playPatternInArsenal's default — not from beat zero.
        m_playbackContext->startArsenalPlayback(activePattern, getActivePatternLengthBeats());
        return;
    }

    if (m_trackManager) {
        // Timeline playback: pattern override ends, timeline loop truth applies.
        m_playbackContext->playTimeline();
    }
}

void AestraContent::stopFromCurrentFocus(bool hardStop) {
    const ViewFocus focus = resolveTransportFocus();
    if (m_patternClipPreviewActive && focus != ViewFocus::Arsenal) {
        stopPatternClipPreview(true);
    }
    stopVersionPreview(); // every Stop, in any view, silences a version's bounce started from the Versions dock
    if (focus == ViewFocus::Audition) {
        if (m_auditionEngine) {
            m_auditionEngine->stop();
        }
        return;
    }

    if (focus == ViewFocus::Arsenal) {
        if (m_trackManager) {
            AESTRA_LOG_DEBUG("[Arsenal] Focus-aware stop");
            if (WorkspaceFocusModel::stopReturnsToTop(focus, hardStop)) { // every Arsenal stop: back to beat 1
                // Zero the cue BEFORE the stop command goes out: stop() pushes the stored play-start into the
                // command, and the audio thread's drain is authoritative — a UI-side rewind after it races it.
                m_trackManager->setPlayStartPosition(0.0);
            }
            m_trackManager->stopArsenalPlayback(true);
        }
        if (m_playbackContext && m_playbackContext->arsenalArmDeferred()) m_playbackContext->onArsenalStop(getActivePatternLengthBeats());
        if (hardStop && m_audioEngine) {
            m_audioEngine->panic();
        }
        if (WorkspaceFocusModel::stopReturnsToTop(focus, hardStop) && m_trackManager) {
            m_trackManager->setPlayStartPosition(0.0);
            m_trackManager->setPosition(0.0);
            m_trackManager->clearDisplayPositionOverride();
            if (m_audioEngine) {
                m_audioEngine->setGlobalSamplePos(0);
            }
        }
        return;
    }

    if (m_trackManager) {
        if (hardStop) {
            m_trackManager->setPlayStartPosition(0.0);
        }
        m_trackManager->stop();
    }
    if (hardStop && m_audioEngine) {
        m_audioEngine->panic();
    }
    if (hardStop && m_trackManager) {
        m_trackManager->setPlayStartPosition(0.0);
        m_trackManager->setPosition(0.0);
        m_trackManager->clearDisplayPositionOverride();
        if (m_audioEngine) {
            m_audioEngine->setGlobalSamplePos(0);
        }
    }
}

void AestraContent::pauseFromCurrentFocus() {
    const ViewFocus focus = resolveTransportFocus();
    if (focus == ViewFocus::Audition) {
        if (m_auditionEngine) {
            m_auditionEngine->togglePlayPause();
        }
        return;
    }

    if (focus == ViewFocus::Arsenal) {
        // In Arsenal one-shot workflow, pause hard-cuts active sample voices
        // while preserving the playhead: play() resumes from the stored
        // position instead of beat zero.
        if (m_trackManager) {
            m_trackManager->pauseArsenalPlayback();
        }
        if (m_audioEngine) {
            m_audioEngine->panic();
        }
        return;
    }

    if (m_trackManager) {
        m_trackManager->pause();
    }
}

void AestraContent::openPatternInPianoRoll(PatternID patternId, Aestra::Audio::UnitID unitId, double openedFromBeat) {
    if (!m_pianoRollPanel || !m_trackManager || !patternId.isValid()) {
        return;
    }

    const auto* pattern = m_trackManager->getPatternManager().getPattern(patternId);
    if (!pattern || !pattern->isMidi()) return;

    // The asking unit wins (the 808 row's "Open in Piano Roll" opened the Kick's notes), else the pattern's own.
    const auto editingUnit = m_trackManager->getUnitManager().getUnit(unitId) ? unitId : resolveEditingUnitForPattern(patternId);
    if (m_sequencerPanel) {
        m_sequencerPanel->setActivePattern(patternId);
        m_sequencerPanel->setSelectedUnit(editingUnit);
    }

    m_pianoRollPanel->setEditingUnit(editingUnit);

    // Opening a pattern loads content, not geometry: the panel reopens where
    // the user left it (stored preference, or the per-panel default), via the
    // resolution path in setViewOpen. Forcing a centred rect here used to
    // discard the user's placement on every open.
    m_pianoRollPanel->loadPattern(patternId);
    // After the load (a pattern switch resets it): the clip this open came from, so a
    // song-mode scrub lands in it while the playhead sits elsewhere.
    m_pianoRollPanel->setOpenedFromArrangementBeat(openedFromBeat);
    setViewOpen(Audio::ViewType::PianoRoll, true);
    // The piano roll is a contextual editor, not a workspace: it opens inside
    // the owning focus (Arsenal for pattern construction, Timeline for
    // arrangement material) and keeps that focus. Closing it returns to the
    // owning workspace. No transport/engine state is touched.
}

Aestra::Audio::UnitID AestraContent::resolveEditingUnitForPattern(PatternID patternId) const {
    if (!m_trackManager || !patternId.isValid()) {
        return 0;
    }

    const auto selected = m_sequencerPanel ? m_sequencerPanel->getSelectedUnitId() : 0;
    const auto unit = Aestra::Audio::editingUnitForPattern(
        m_trackManager->getUnitManager(), m_trackManager->getPatternManager().getPattern(patternId), patternId, selected);
    return unit != 0 ? unit : selected; // an empty pattern no unit owns: the selected one, ready to write in
}

std::shared_ptr<AestraUI::FileBrowser> AestraContent::getFileBrowser() const {
    return m_fileBrowser;
}

void AestraContent::setPlatformBridge(AestraUI::NUIPlatformBridge* bridge) {
    m_platformBridge = bridge;
    if (m_trackManagerUI) {
        m_trackManagerUI->setPlatformWindow(bridge);
    }
    if (m_pluginController) {
        m_pluginController->setPlatformBridge(bridge);
    }
    if (m_mixerPanel) {
        m_mixerPanel->setPlatformBridge(bridge);
        if (m_routingMapPanel) m_routingMapPanel->setPlatformBridge(bridge);
    }
    if (m_pianoRollPanel) {
        m_pianoRollPanel->setPlatformBridge(bridge);
    }
    if (m_fileBrowser) {
        m_fileBrowser->setPlatformBridge(bridge);
    }
    if (m_transportBar) {
        m_transportBar->setPlatformBridge(bridge);
    }
}

void AestraContent::setMidiInput(Aestra::Audio::MidiInputService* midiInput) {
    m_midiInput = midiInput;
    // Push the current selection so a controller plays the right unit even if
    // the user never re-selects after startup.
    if (m_midiInput && m_sequencerPanel) {
        m_midiInput->setTargetUnit(m_sequencerPanel->getSelectedUnitId());
    }
}

void AestraContent::setAudioEngine(Aestra::Audio::AudioEngine* engine) {
    m_musicalTyping.releaseAllNotes();
    // Detach preview from old engine before overwriting m_audioEngine
    if (m_audioEngine && m_previewEngine) {
        m_audioEngine->setPreviewEngine(nullptr);
    }
    m_audioEngine = engine;
    m_musicalTyping.setTargetUnit(m_sequencerPanel ? m_sequencerPanel->getSelectedUnitId() : 0);
    if (m_audioEngine && m_previewEngine) {
        m_audioEngine->setPreviewEngine(m_previewEngine.get());
    }
    if (m_pianoRollPanel) {
        m_pianoRollPanel->setAudioEngine(m_audioEngine);
    }

    // Initialize the playback graph controller when engine is available
    if (m_audioEngine && m_trackManager) {
        m_playbackGraphController = std::make_unique<Aestra::Audio::PlaybackGraphController>();
        m_playbackGraphController->setTrackManager(m_trackManager.get());
        m_playbackGraphController->setAudioEngine(m_audioEngine);
    }
    if (m_audioEngine && m_trackManager) {
        m_audioEngine->setUnitManager(&m_trackManager->getUnitManager());
        m_audioEngine->setPatternPlaybackEngine(&m_trackManager->getPatternPlaybackEngine());
        m_audioEngine->setContinuousParams(m_trackManager->getContinuousParams());
        if (auto slotMap = m_trackManager->getChannelSlotMapShared()) {
            m_audioEngine->setChannelSlotMap(slotMap);
        }
        m_trackManager->setCommandSink([this](const AudioQueueCommand& cmd) -> bool {
            if (m_audioEngine) {
                if (cmd.type == AudioQueueCommandType::SetTransportState) {
                    if (!m_audioEngine->commandQueue().pushReliable(cmd)) {
                        AESTRA_LOG_ERROR("[AestraContent] Transport command dropped after retry: queue full");
                        return false;
                    }
                    if (m_trackManager) {
                        const double engineSampleRate =
                            std::max(1.0, static_cast<double>(m_audioEngine->getSampleRate()));
                        // Pass the raw sample position through: onTransportStateApplied
                        // resolves the kTransportPreservePosition pause sentinel and the
                        // seconds conversion in one place (#590).
                        m_trackManager->onTransportStateApplied(cmd.value1 != 0.0f, cmd.samplePos,
                                                                engineSampleRate);
                    }
                } else {
                    // Edges (count-in start/stop) deliver reliably; state keeps
                    // best-effort drop-newest semantics (#913).
                    if (AudioCommandQueue::isEdgeCommand(cmd.type)) {
                        if (!m_audioEngine->commandQueue().pushReliable(cmd)) {
                            AESTRA_LOG_ERROR("[AestraContent] Edge command dropped after retry: queue full");
                            return false;
                        }
                    } else if (!m_audioEngine->commandQueue().push(cmd)) {
                        return false;
                    }
                }
                return true;
            }
            return false;
        });
    }
    AESTRA_LOG_DEBUG("AestraContent::setAudioEngine called - Initializing View State");
    // Timeline is already the default focus on first engine attachment. Since a
    // focus self-transition is engine-idempotent, initialize that engine state
    // explicitly before using setViewFocus() for the UI refresh.
    if (m_playbackContext) {
        m_playbackContext->setEngine(m_audioEngine);
    }
    if (m_audioEngine && m_viewFocus == ViewFocus::Timeline) {
        m_playbackContext->initializeTimeline();
        if (m_trackManager) {
            m_trackManager->setStopPreviewCallback([this]() { stopSoundPreview(); });
            m_trackManager->setPosition(m_savedTimelinePosition);
            m_trackManager->setPlayStartPosition(m_savedTimelinePosition);
        }
    }
    setViewFocus(ViewFocus::Timeline);
}

Aestra::Audio::PlaybackGraphController* AestraContent::getPlaybackGraphController() const {
    return m_playbackGraphController.get();
}

// =============================================================================
// SECTION: Demo & Testing
// =============================================================================

void AestraContent::resetToDefaultProject() {
    AESTRA_LOG_DEBUG("resetToDefaultProject() - clearing and recreating default state");

    if (!m_trackManager)
        return;

    // Every caller replaces the project wholesale, so nothing of the old one
    // survives: clips, patterns, Arsenal units, tracks and the undo history
    // (which must go before the channels it refers to, #611).
    Aestra::Audio::clearProjectContent(*m_trackManager);

    // Recreate the defaults a fresh launch has: one track and its mixer channel, then the Arsenal's
    // Pattern 1 and empty Sampler 1. More are added when the user asks (+ Track, + Channel).
    addDemoTracks();
    if (m_sequencerPanel) m_sequencerPanel->resetToDefault();
    if (m_trackManagerUI) m_trackManagerUI->showStartOfNewProject(); // 16 bars from bar 1, not the last project's view
    // Reset modified flag
    m_trackManager->setModified(false);

    AESTRA_LOG_DEBUG("resetToDefaultProject() completed");
}

void AestraContent::addDemoTracks() {
    AESTRA_LOG_DEBUG("addDemoTracks() called - starting demo track creation (v3.0)");

    if (!m_trackManager)
        return;
    auto& playlist = m_trackManager->getPlaylistModel();

    // One track and one channel: the project grows when the user adds to it, in the timeline and in the mixer alike.
    const int DEFAULT_TRACK_COUNT = 1;

    for (int i = 1; i <= DEFAULT_TRACK_COUNT; ++i) {
        const std::string laneName = "Track " + std::to_string(i);
        PlaylistLaneID laneId = playlist.createLane(laneName);
        // "Channel", not "Insert": an insert is an effect slot living *on* this
        // strip, so naming the strip itself "Insert 1" produced instructions
        // like "add an insert to Insert 1".
        auto* channel = m_trackManager->addChannel("Channel " + std::to_string(i));

        // FD-14 ownership: the default project must be born fully owned, not
        // legacy. Every lane belongs to a Track, and the Track carries the
        // routing — its own channel preserves the historical pairing. Without
        // this, record arm is a silent no-op (getTrackForLane returns null for
        // unowned lanes) until a project file is loaded.
        if (channel) {
            m_trackManager->createTrack(laneId, laneName, channel->getChannelId());
        }

        if (auto* lane = playlist.getLane(laneId)) {
            // Cycle the shared track palette so the lane strip matches the
            // name ink and mixer tint derived from the same index.
            lane->colorRGBA = AestraUI::TRACK_PALETTE[AestraUI::assignablePaletteIndex(i - 1)];
        }
    }

    if (m_trackManagerUI) {
        m_trackManagerUI->refreshTracks();
    }
    AESTRA_LOG_DEBUG("addDemoTracks() completed - created " + std::to_string(DEFAULT_TRACK_COUNT) + " lanes/channels");
}

bool AestraContent::generateTestWavFile(const std::string& filename, float frequency, double duration) {
    AESTRA_LOG_DEBUG("generateTestWavFile called for: " + filename);

    std::ifstream checkFile(filename);
    if (checkFile) {
        checkFile.close();
        AESTRA_LOG_DEBUG("File already exists: " + filename);
        return true;
    }
    checkFile.close();

    AESTRA_LOG_DEBUG("Generating test WAV file: " + filename + " (" + std::to_string(frequency) + " Hz, " +
                     std::to_string(duration) + "s)");

    const uint32_t sampleRate = 44100;
    const uint16_t numChannels = 2;
    const uint16_t bitsPerSample = 16;
    const uint32_t totalSamples = static_cast<uint32_t>(sampleRate * duration * numChannels);

    struct WavHeader {
        char riff[4] = {'R', 'I', 'F', 'F'};
        uint32_t fileSize;
        char wave[4] = {'W', 'A', 'V', 'E'};
        char fmt[4] = {'f', 'm', 't', ' '};
        uint32_t fmtSize = 16;
        uint16_t audioFormat = 1;
        uint16_t numChannels;
        uint32_t sampleRate;
        uint32_t byteRate;
        uint16_t blockAlign;
        uint16_t bitsPerSample;
        char data[4] = {'d', 'a', 't', 'a'};
        uint32_t dataSize;
    } header;

    header.numChannels = numChannels;
    header.sampleRate = sampleRate;
    header.byteRate = sampleRate * numChannels * (bitsPerSample / 8);
    header.blockAlign = numChannels * (bitsPerSample / 8);
    header.bitsPerSample = bitsPerSample;
    header.dataSize = totalSamples * (bitsPerSample / 8);
    header.fileSize = 36 + header.dataSize;

    std::vector<int16_t> audioData(totalSamples);

    for (uint32_t i = 0; i < totalSamples / numChannels; ++i) {
        double phase = 2.0 * M_PI * frequency * i / sampleRate;
        int16_t sample = static_cast<int16_t>(30000 * sin(phase));
        audioData[i * numChannels + 0] = sample;
        audioData[i * numChannels + 1] = sample;
    }

    std::ofstream wavFile(filename, std::ios::binary);
    if (!wavFile) {
        AESTRA_LOG_ERROR("Failed to create test WAV file: " + filename);
        return false;
    }

    wavFile.write(reinterpret_cast<char*>(&header), sizeof(header));
    wavFile.write(reinterpret_cast<char*>(audioData.data()), audioData.size() * sizeof(int16_t));
    wavFile.close();

    std::ifstream verifyFile(filename, std::ios::binary);
    if (verifyFile) {
        verifyFile.seekg(0, std::ios::end);
        verifyFile.close();
        AESTRA_LOG_DEBUG("Test WAV file generated successfully: " + filename);
        return true;
    } else {
        AESTRA_LOG_ERROR("Failed to verify WAV file creation: " + filename);
        return false;
    }
}

// =============================================================================
// SECTION: Sound Preview
// =============================================================================

void AestraContent::playSoundPreview(const AestraUI::FileItem& file) {
    AESTRA_LOG_DEBUG("Playing sound preview for: " + file.path);

    stopSoundPreview();

    if (!m_previewEngine) {
        AESTRA_LOG_ERROR("Preview engine not initialized");
        return;
    }

    // Take the one preview voice: the previous owner (clip editor, Audition, Sample Editor) resets its UI state
    // now, and its voice is replaced by the play below.
    m_previewOwnership.claim(PreviewOwner::BrowserPreview);

    m_previewDuration = AestraUI::PreviewWindow::kSpanSeconds;
    auto result = m_previewEngine->play(file.path, 0.0f, m_previewDuration);

    if (result == PreviewResult::Success || result == PreviewResult::Pending) {
        m_previewIsPlaying = true;
        m_previewStartTime = std::chrono::steady_clock::now();
        m_currentPreviewFile = file.path;
        if (m_fileBrowser)
            m_fileBrowser->setActivePlaybackPath(file.path);

        if (m_previewPanel)
            m_previewPanel->setPlaying(true);

        if (result == PreviewResult::Pending) {
            if (m_previewPanel) {
                m_previewPanel->setLoading(true);
            }
            AESTRA_LOG_DEBUG("Sound preview pending (async decode)");
        } else {
            AESTRA_LOG_DEBUG("Sound preview started (cache hit)");
        }
    } else {
        m_previewOwnership.release(PreviewOwner::BrowserPreview); // nothing started: give the voice back
        AESTRA_LOG_WARNING("Failed to load preview audio: " + file.path);
    }
}

void AestraContent::stopSoundPreview() {
    AESTRA_LOG_TRACE("stopSoundPreview() called");
    if (m_previewPanel) {
        m_previewPanel->setLoading(false);
        m_previewPanel->setPlaying(false);
    }

    if (m_previewEngine) {
        // Stop only our own voice: when the clip editor (or Audition) owns the preview player now, this stop —
        // from transport Play, a file selection, a project load — must not kill the new owner's voice.
        if (m_previewOwnership.current() == PreviewOwner::BrowserPreview) {
            if (m_previewIsPlaying)
                AESTRA_LOG_TRACE("Stopping preview engine...");
            m_previewEngine->stop();
        }
    }
    m_previewOwnership.release(PreviewOwner::BrowserPreview);
    m_previewIsPlaying = false;
    if (m_fileBrowser && (!m_auditionEngine || !m_auditionEngine->isPlaying())) {
        m_fileBrowser->setActivePlaybackPath("");
    }
    AESTRA_LOG_TRACE("Sound preview stopped");
}

void AestraContent::enqueueMainThreadTask(std::function<void()> task) {
    if (!task || !m_mainThreadTasks) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mainThreadTasks->mutex);
    m_mainThreadTasks->tasks.push_back(std::move(task));
}

void AestraContent::drainMainThreadTasks() {
    std::vector<std::function<void()>> tasks;
    {
        std::lock_guard<std::mutex> lock(m_mainThreadTasks->mutex);
        tasks.swap(m_mainThreadTasks->tasks);
    }

    for (auto& task : tasks) {
        if (task) {
            task();
        }
    }
}

void AestraContent::clearMainThreadTasks() {
    if (!m_mainThreadTasks) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mainThreadTasks->mutex);
    m_mainThreadTasks->tasks.clear();
}

void AestraContent::showToast(const std::string& message) {
    if (!m_notificationToast) {
        return;
    }
    m_notificationToast->show(message); // stacks above the ones showing; the oldest of four is pushed off
    m_notificationToast->setBounds(toastRect(getBounds()));
    m_notificationToast->bringToFront();
}

void AestraContent::showActionToast(AestraUI::ActionToastSpec spec) {
    if (!m_notificationToast) {
        return;
    }
    m_notificationToast->showAction(std::move(spec));
    m_notificationToast->setBounds(toastRect(getBounds()));
    m_notificationToast->bringToFront();
}

void AestraContent::loadSampleIntoUnitAsync(UnitID unitId, const std::string& samplePath, bool openEditorWhenReady) {
    if (!m_trackManager || unitId == 0 || samplePath.empty()) return;

    uint64_t generation = 0;
    {
        std::lock_guard<std::mutex> lock(m_sampleUnitLoadGenerationsMutex);
        generation = ++m_sampleUnitLoadGenerations[unitId];
    }
    auto weakSelf = weak_from_this();

    std::string previousSamplePath;
    std::string previousUnitName;
    bool previousUnitEnabled = false;
    if (const auto* currentUnit = m_trackManager->getUnitManager().getUnit(unitId)) {
        previousSamplePath = currentUnit->audioClipPath;
        previousUnitName = currentUnit->name;
        previousUnitEnabled = currentUnit->isEnabled || currentUnit->enabled;
    }
    if (m_trackManager->getUnitManager().getUnit(unitId)) {
        std::string filename = std::filesystem::path(samplePath).stem().string();
        if (!filename.empty()) {
            m_trackManager->getUnitManager().setUnitName(unitId, filename);
        }
        m_trackManager->getUnitManager().setUnitEnabled(unitId, true);
    }
    if (m_sequencerPanel) {
        m_sequencerPanel->setSelectedUnit(unitId);
        m_sequencerPanel->refreshUnits();
        m_sequencerPanel->noteUnitLoading(unitId);
    }

    std::thread([weakSelf, generation, unitId, samplePath, previousSamplePath, previousUnitName, previousUnitEnabled, openEditorWhenReady]() {
        std::vector<float> decodedData;
        uint32_t sampleRate = 0;
        uint32_t numChannels = 0;
        const bool decoded = decodeAudioFile(samplePath, decodedData, sampleRate, numChannels);
        const uint32_t sampleLength =
            (decoded && numChannels > 0) ? static_cast<uint32_t>(decodedData.size() / numChannels) : 0;
        std::vector<float> editorWaveform =
            decoded ? buildEditorWaveform(decodedData, numChannels, sampleLength) : std::vector<float>();

        std::vector<float> previewAudio;
        uint32_t previewRate = 0;
        uint32_t previewChannels = 0;
        constexpr uint64_t kPreviewMaxFrames = 48000 * 24;
        constexpr double kPreviewMaxSeconds = static_cast<double>(kPreviewMaxFrames) / 48000.0;
        std::vector<float> previewWaveform;
        double durationSeconds = 0.0;

        if (decodeAudioPreview(samplePath, previewAudio, previewRate, previewChannels, kPreviewMaxSeconds)) {
            previewWaveform = buildPreviewWaveform(previewAudio, previewChannels);
            if (previewRate > 0 && previewChannels > 0) {
                durationSeconds =
                    static_cast<double>(previewAudio.size()) / static_cast<double>(previewRate * previewChannels);
            }
        }
        if (durationSeconds <= 0.0 && sampleRate > 0 && numChannels > 0) {
            durationSeconds = static_cast<double>(decodedData.size()) / static_cast<double>(sampleRate * numChannels);
        }

        auto self = std::dynamic_pointer_cast<AestraContent>(weakSelf.lock());
        if (!self) return;

        self->enqueueMainThreadTask([weakSelf, generation, unitId, samplePath, previousSamplePath, previousUnitName, previousUnitEnabled, openEditorWhenReady, decoded,
                                     decodedData = std::move(decodedData), sampleRate, numChannels,
                                     sampleLength, editorWaveform = std::move(editorWaveform),
                                     previewWaveform = std::move(previewWaveform), durationSeconds]() mutable {
            auto self = std::dynamic_pointer_cast<AestraContent>(weakSelf.lock());
            if (!self || !self->m_trackManager) {
                return;
            }
            {
                std::lock_guard<std::mutex> lock(self->m_sampleUnitLoadGenerationsMutex);
                const auto generationIt = self->m_sampleUnitLoadGenerations.find(unitId);
                if (generationIt == self->m_sampleUnitLoadGenerations.end() || generationIt->second != generation) {
                    return;
                }
            }

            auto& unitManager = self->m_trackManager->getUnitManager();
            auto sampleCommand = std::make_shared<Audio::LoadSampleCommand>(unitManager, unitId, samplePath);
            sampleCommand->capturePrevious();
            if (!decoded ||
                !unitManager.setUnitAudioClipFromDecoded(unitId, samplePath, std::move(decodedData), sampleRate,
                                                         numChannels, std::move(previewWaveform), durationSeconds)) {
                unitManager.setUnitName(unitId, previousUnitName);
                unitManager.setUnitEnabled(unitId, previousUnitEnabled);
                if (self->m_sequencerPanel) { self->m_sequencerPanel->refreshUnits(); self->m_sequencerPanel->noteUnitLoaded(unitId, false); }
                AESTRA_LOG_ERROR("Failed to load sample into Unit " + std::to_string(unitId) + ": " + samplePath);
                self->showToast("Could not load " + std::filesystem::path(samplePath).filename().string());
                return;
            }
            // A new sample invalidates keep-length renders: re-render the notes already written.
            self->m_trackManager->prewarmSamplerKeepLength(false);

            sampleCommand->markExecuted(previousSamplePath, previousUnitName, previousUnitEnabled);
            self->applyKitSoundSource(unitId, generation, *sampleCommand); // a kit's folder joins the same undo step
            self->m_trackManager->getCommandHistory().pushExecuted(sampleCommand);

            if (self->m_sequencerPanel) {
                // no reselect here: the load gesture selected the unit; anything picked or cleared while decoding stands
                self->m_sequencerPanel->refreshUnits();
                self->m_sequencerPanel->noteUnitLoaded(unitId, true);
            }
            if (openEditorWhenReady) {
                self->m_sampleEditorUnitId = unitId;
                self->syncSampleEditorToUnit(unitId);
                if (self->m_sampleEditorPanel) {
                    self->m_sampleEditorPanel->loadPreparedSample(samplePath, static_cast<double>(sampleRate),
                                                                  sampleLength, std::move(editorWaveform));
                    self->m_sampleEditorPanel->setVisible(true);
                    self->m_sampleEditorPanel->bringToFront();
                    self->m_sampleEditorPanel->setDirty(true);
                }
                self->onResize(static_cast<int>(self->getBounds().width), static_cast<int>(self->getBounds().height));
            }
            AESTRA_LOG_DEBUG("Sample loaded into Unit " + std::to_string(unitId) + " asynchronously: " + samplePath);
        });
    }).detach();
}

void AestraContent::syncSampleEditorToUnit(UnitID unitId) {
    if (!m_trackManager || !m_sampleEditorPanel || !unitId) {
        return;
    }
    auto plugin = m_trackManager->getUnitManager().getUnitPlugin(unitId);
    auto sampler = std::dynamic_pointer_cast<Aestra::Audio::Plugins::SamplerPlugin>(plugin);
    if (!sampler) {
        return;
    }

    m_samplerEdits.begin(*m_trackManager, unitId); // the sampler as it is now is the baseline for the next undo step
    m_sampleEditorPanel->setWaveformColor(unitSignalColor(*m_trackManager, unitId)); // its channel's colour, else bone
    SampleEditorPanel::ADSRParams adsr;
    adsr.attack = sampler->getAttack();
    adsr.decay = sampler->getDecay();
    adsr.sustain = sampler->getSustain();
    adsr.release = sampler->getRelease();
    m_sampleEditorPanel->setADSR(adsr);

    SampleEditorPanel::LoopPoints loop; loop.start = sampler->getLoopStartNorm(); loop.end = sampler->getLoopEndNorm();
    switch (sampler->getLoopMode()) {
    case Aestra::Audio::Plugins::SamplerPlugin::LoopMode::PingPong:
        loop.mode = SampleEditorPanel::LoopMode::PingPong;
        break;
    case Aestra::Audio::Plugins::SamplerPlugin::LoopMode::Forward:
        loop.mode = SampleEditorPanel::LoopMode::Loop;
        break;
    case Aestra::Audio::Plugins::SamplerPlugin::LoopMode::OneShot:
        loop.mode = SampleEditorPanel::LoopMode::OneShot;
        break;
    }
    m_sampleEditorPanel->setLoopPoints(loop);

    SampleEditorPanel::PitchTune pitch;
    pitch.rootMidiNote = sampler->getRootMidiNote();
    pitch.coarse = static_cast<int>(std::round(sampler->getCoarseSemitones()));
    pitch.fine = sampler->getFineTuneCents();
    m_sampleEditorPanel->setPitchTune(pitch);
    m_sampleEditorPanel->setVoiceCount(sampler->getMaxVoices());
    m_sampleEditorPanel->setMonoMode(sampler->isMonoMode());
    m_sampleEditorPanel->setCutSelfMode(sampler->isCutSelfMode());
    m_sampleEditorPanel->setKeepLengthPitch(sampler->getPitchMode() == Aestra::Audio::Plugins::SamplerPlugin::PitchMode::KeepLength);
}

void AestraContent::openSampleEditorForUnit(UnitID unitId, const std::string& samplePath) {
    if (!m_sampleEditorPanel || !m_trackManager || !unitId) {
        return;
    }
    m_sampleEditorUnitId = unitId;
    if (m_audioClipEditorPanel) m_audioClipEditorPanel->setVisible(false);
    syncSampleEditorToUnit(unitId);
    m_sampleEditorPanel->loadSample(samplePath);
    m_sampleEditorPanel->setVisible(true);
    m_sampleEditorPanel->bringToFront();
    onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height));
    m_sampleEditorPanel->setDirty(true);
}

void AestraContent::openAudioClipEditor(ClipInstanceID clipId) {
    if (!m_audioClipEditorPanel || !clipId.isValid()) {
        return;
    }
    if (!m_audioClipEditorPanel->openClip(clipId)) {
        return;
    }
    if (m_sampleEditorPanel) {
        m_sampleEditorPanel->setVisible(false);
    }
    m_sampleEditorUnitId = 0;
    m_audioClipEditorPanel->setVisible(true);
    m_audioClipEditorPanel->bringToFront();
    onResize(static_cast<int>(getBounds().width), static_cast<int>(getBounds().height));
    m_audioClipEditorPanel->setDirty(true);
}

void AestraContent::updateSoundPreview() {
    // Safety net on top of the takeover callbacks: the browser only counts as playing while it owns the voice.
    if (m_previewEngine && m_previewIsPlaying && m_previewOwnership.current() == PreviewOwner::BrowserPreview) {
        if (m_previewEngine->isBufferReady() && m_previewPanel) {
            m_previewPanel->setLoading(false);
            if (m_previewEngine->isPlaying())
                m_previewPanel->setPlaying(true);
        }

        if (!m_previewEngine->isPlaying()) {
            if (m_previewPanel) {
                m_previewPanel->onPreviewEnded();
            }
            if (!m_previewEngine->isPlaying()) {
                stopSoundPreview();
            }
        } else {
            auto currentTime = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(currentTime - m_previewStartTime);
            if (elapsed.count() >= m_previewDuration) {
                stopSoundPreview();
            }
        }
    }
    updatePreviewPlayhead();
}

void AestraContent::seekSoundPreview(double seconds) {
    if (m_previewEngine) {
        bool engineIsPlaying = m_previewEngine->isPlaying();

        m_previewDuration = 300.0;

        // A remembered file (stopSoundPreview keeps it for scrub-restart) must not let a seek retake the voice
        // from another owner: after a stop the owner is None, so a clip claim does not clear it either.
        const bool anotherOwner = m_previewOwnership.current() != PreviewOwner::None &&
                                  m_previewOwnership.current() != PreviewOwner::BrowserPreview;
        if (!anotherOwner && (!m_previewIsPlaying || !engineIsPlaying) && !m_currentPreviewFile.empty()) {
            // Restarting our file claims the voice (a direct takeover also clears m_currentPreviewFile).
            m_previewOwnership.claim(PreviewOwner::BrowserPreview);
            m_previewEngine->play(m_currentPreviewFile, 0.0f, m_previewDuration);
            m_previewIsPlaying = true;
            m_previewStartTime = std::chrono::steady_clock::now();
            if (m_previewPanel)
                m_previewPanel->setPlaying(true);
        }
        if (m_previewOwnership.current() == PreviewOwner::BrowserPreview)
            m_previewEngine->seek(seconds); // never seek another owner's voice
    }
}

bool AestraContent::isPlayingPreview() const {
    return m_previewIsPlaying;
}

bool AestraContent::hasRealtimePlaybackVisuals() const {
    if (m_previewIsPlaying)
        return true;
    if (m_auditionEngine && m_auditionEngine->isPlaying())
        return true;
    return false;
}

void AestraContent::updatePreviewPlayhead() {
    if (m_previewPanel && m_previewEngine && m_previewOwnership.current() == PreviewOwner::BrowserPreview) {
        m_previewPanel->setDuration(m_previewEngine->getDuration());
        m_previewPanel->setPlayheadPosition(m_previewEngine->getPlaybackPosition());
    }
}

// =============================================================================
// SECTION: Plugin Loading
// =============================================================================

// The tempo-synced built-ins follow the project tempo: Delay and LFO divisions, Verb's Pre Sync.
static void giveTempo(const std::shared_ptr<Aestra::Audio::IPluginInstance>& p, float bpm) {
    namespace P = Aestra::Audio::Plugins;
    if (auto d = std::dynamic_pointer_cast<P::AestraDelay>(p)) d->setBPM(bpm);
    if (auto l = std::dynamic_pointer_cast<P::AestraLFO>(p)) l->setBPM(bpm);
    if (auto v = std::dynamic_pointer_cast<P::AestraVerb>(p)) v->setBPM(bpm);
}

void AestraContent::loadEffectToSelectedTrack(const std::string& pluginId) {
    // 1. Get TrackManager
    if (!m_trackManager)
        return;

    // 2. Playlist selection does not imply a mixer destination. Until the
    // mixer exposes its own selected-insert state, use the first insert.
    MixerChannel* channel = m_trackManager->getChannel(0);
    if (!channel) {
        AESTRA_LOG_ERROR("Cannot load effect: no mixer channel available");
        return;
    }

    // 3. Create plugin instance via PluginManager
    auto& pm = Aestra::Audio::PluginManager::getInstance();
    auto instance = pm.createInstanceById(pluginId);
    if (!instance) {
        AESTRA_LOG_ERROR("Failed to create plugin instance for: " + pluginId);
        return;
    }

    if (!instance->initialize(pm.getDefaultSampleRate(), pm.getDefaultBlockSize())) {
        AESTRA_LOG_ERROR("Failed to initialize effect instance for: " + pluginId);
        return;
    }
    giveTempo(instance, m_audioEngine ? m_audioEngine->getBPM() : 120.0f);
    instance->activate();

    // 4. Insert into first available effect chain slot (via CommandHistory for undo)
    auto& chain = channel->getEffectChain();
    chain.prepare(pm.getDefaultSampleRate(), pm.getDefaultBlockSize());
    size_t slot = chain.getFirstEmptySlot();
    if (slot < Aestra::Audio::EffectChain::kMaxSlots) { // kNoSlot (chain full) is not < kMaxSlots
        m_trackManager->getCommandHistory().pushAndExecute(
            std::make_shared<Aestra::Audio::AddPluginCommand>(*channel, slot, std::move(instance)));
        // The playback graph only picks up chain changes on rebuild (which also
        // re-prepares chains with the live sample rate/block size) — without this,
        // the plugin never processes already-playing tracks.
        m_trackManager->requestAudioGraphRebuild(Aestra::Audio::GraphDirtyReason::EffectChainChanged);
        AESTRA_LOG_DEBUG("Loaded effect to channel '" + channel->getName() + "' slot " + std::to_string(slot));
    } else {
        AESTRA_LOG_WARNING("No empty effect slots on channel '" + channel->getName() + "'");
    }
}

void AestraContent::setPluginTempo(float bpm) {
    auto& pluginManager = Aestra::Audio::PluginManager::getInstance();
    for (const auto& instance : pluginManager.getActiveInstances()) giveTempo(instance, bpm);
}

AestraUI::PluginLoadResult AestraContent::reportPluginLoadFailure(const std::string& pluginName,
                                                                  const std::string& fallbackReason) {
    // The helper says why an external plugin failed (missing helper, VST3 not built in, ...); internal plugins don't.
    std::string reason = Aestra::Audio::lastPluginHostLoadFailure();
    if (reason.empty()) {
        reason = fallbackReason;
    }
    const std::string message = "Couldn't load " + pluginName + ": " + reason;
    showToast(message);
    return {false, message};
}

AestraUI::PluginLoadResult AestraContent::loadInstrumentToArsenal(const std::string& pluginId) {
    // 1. Get UnitManager from TrackManager
    if (!m_trackManager)
        return {false, "No project open"};
    auto& unitManager = m_trackManager->getUnitManager();

    // 2. Find plugin info to get the name
    auto& pm = Aestra::Audio::PluginManager::getInstance();
    const auto* pluginInfo = pm.findPlugin(pluginId);
    std::string unitName = "Plugin Synth";
    if (pluginInfo) {
        unitName = pluginInfo->name;
    }

    // 3. Create and initialize plugin instance
    Aestra::Audio::recordPluginHostLoadFailure({});
    auto instance = pm.createInstanceById(pluginId);
    if (!instance) {
        AESTRA_LOG_ERROR("Failed to create instrument instance for Arsenal: " + pluginId);
        return reportPluginLoadFailure(unitName, "plugin not found or could not be created");
    }

    if (!instance->initialize(pm.getDefaultSampleRate(), pm.getDefaultBlockSize())) {
        AESTRA_LOG_ERROR("Failed to initialize instrument instance for Arsenal: " + pluginId);
        return reportPluginLoadFailure(unitName, "plugin failed to start");
    }

    // 4. Create new Unit with the plugin name and attach plugin for audio processing
    UnitID newUnit = unitManager.createUnit(unitName, UnitGroup::Synth);
    unitManager.clearUnitTimelineLane(newUnit);
    unitManager.setUnitEnabled(newUnit, true);
    unitManager.attachPlugin(newUnit, pluginId, instance);
    unitManager.captureUnitPluginState(newUnit);

    // 5. Refresh Arsenal UI
    if (m_sequencerPanel) {
        m_sequencerPanel->refreshUnits();
    }
    m_trackManager->markModified();

    AESTRA_LOG_DEBUG("Loaded instrument '" + unitName + "' to Arsenal as Unit " + std::to_string(newUnit));
    return {};
}

AestraUI::PluginLoadResult AestraContent::loadInstrumentIntoArsenalUnit(UnitID unitId, const std::string& pluginId) {
    if (!m_trackManager)
        return {false, "No project open"};
    auto& unitManager = m_trackManager->getUnitManager();

    auto* unit = unitManager.getUnit(unitId);
    if (!unit) {
        AESTRA_LOG_ERROR("Cannot attach instrument to missing Arsenal Unit " + std::to_string(unitId));
        return {false, "That Arsenal unit no longer exists"};
    }

    auto& pm = Aestra::Audio::PluginManager::getInstance();
    const auto* pluginInfo = pm.findPlugin(pluginId);
    std::string unitName = pluginInfo ? pluginInfo->name : "Plugin Synth";

    Aestra::Audio::recordPluginHostLoadFailure({});
    auto instance = pm.createInstanceById(pluginId);
    if (!instance) {
        AESTRA_LOG_ERROR("Failed to create instrument instance for Arsenal Unit " + std::to_string(unitId) + ": " +
                         pluginId);
        return reportPluginLoadFailure(unitName, "plugin not found or could not be created");
    }

    if (!instance->initialize(pm.getDefaultSampleRate(), pm.getDefaultBlockSize())) {
        AESTRA_LOG_ERROR("Failed to initialize instrument instance for Arsenal Unit " + std::to_string(unitId) + ": " +
                         pluginId);
        return reportPluginLoadFailure(unitName, "plugin failed to start");
    }

    const bool replacedSample = !unit->audioClipPath.empty();

    {
        // A sample decode still running for this unit would land on the main
        // thread after this call and turn the row back into a sampler. Bumping
        // the generation makes that result stale, so the loader drops it.
        std::lock_guard<std::mutex> lock(m_sampleUnitLoadGenerationsMutex);
        ++m_sampleUnitLoadGenerations[unitId];
    }

    unitManager.setUnitName(unitId, unitName);
    unitManager.setUnitType(unitId, UnitType::Instrument);
    unitManager.clearUnitTimelineLane(unitId);
    unitManager.setUnitEnabled(unitId, true);
    // Replacing the instrument replaces the unit's sound. A sample left behind
    // would be rehydrated by the project restore path while the new plugin is
    // what plays, so the row would carry two sources.
    if (replacedSample)
        unitManager.setUnitAudioClip(unitId, "");
    unitManager.attachPlugin(unitId, pluginId, instance);
    unitManager.captureUnitPluginState(unitId);

    // The row draws the model, so it has to be rebuilt: dropping a plugin
    // refreshes in ArsenalPanel::onDrop, a context-menu pick has no such caller.
    if (m_sequencerPanel) {
        m_sequencerPanel->setSelectedUnit(unitId);
        m_sequencerPanel->refreshUnits();
    }
    m_trackManager->markModified();

    AESTRA_LOG_DEBUG("Attached instrument '" + unitName + "' to Arsenal Unit " + std::to_string(unitId));
    return {};
}

void AestraContent::refreshPluginList() {
    auto& pm = Aestra::Audio::PluginManager::getInstance();
    if (!m_pluginBrowser && !m_mixerPanel) {
        AESTRA_LOG_WARNING("[AestraContent] Plugin refresh skipped: no plugin UI panels yet");
        return;
    }

    const auto& scannedPlugins = pm.getScanner().getScannedPlugins();
    std::vector<AestraUI::PluginListItem> uiPlugins;
    uiPlugins.reserve(scannedPlugins.size());
    for (const auto& p : scannedPlugins) {
        uiPlugins.push_back(m_pluginController->convertToListItem(p));
    }
    if (m_pluginBrowser) {
        m_pluginBrowser->setPluginList(uiPlugins);
    }

    AESTRA_LOG_INFO("[AestraContent] Publishing " + std::to_string(scannedPlugins.size()) +
                    " scanned plugins to plugin UI");

    // The mixer's quick-add dropdown shares this catalog; the policy filters
    // to mixer inserts and groups by category (MixerPluginListPolicy.h).
    if (m_mixerPanel) {
        if (const auto mixerUI = m_mixerPanel->getMixerUI()) {
            auto mixerEntries = buildMixerCatalogEntries();
            AESTRA_LOG_INFO("[AestraContent] Publishing " + std::to_string(mixerEntries.size()) +
                            " mixer catalog entries from " + std::to_string(scannedPlugins.size()) + " plugins");
            mixerUI->setPluginEntries(std::move(mixerEntries));
        }
    }
}

void AestraContent::refreshProjectViews() {
    if (m_trackManagerUI) {
        m_trackManagerUI->refreshTracks();
        m_trackManagerUI->invalidateCache();
        m_trackManagerUI->buildAllWaveformCaches();
    }

    if (m_mixerPanel) {
        m_mixerPanel->refreshChannels();
    }

    if (m_patternBrowser) {
        m_patternBrowser->refreshPatterns();
    }

    if (m_sequencerPanel) {
        m_sequencerPanel->refreshUnits();
        const PatternID activePattern = m_sequencerPanel->getActivePatternID();
        if (activePattern.isValid()) {
            const UnitID editingUnit = resolveEditingUnitForPattern(activePattern);
            if (m_patternBrowser) {
                m_patternBrowser->setSelectedPatternId(activePattern, false);
            }
            m_sequencerPanel->setSelectedUnit(editingUnit);
            if (m_pianoRollPanel) {
                m_pianoRollPanel->setEditingUnit(editingUnit);
                m_pianoRollPanel->loadPattern(activePattern);
            }
        }
    }

    setDirty(true);
}

void AestraContent::refreshAfterHistoryChange() {
    if (!m_trackManager)
        return;
    // Refresh ALL panels — not just timeline
    if (m_trackManagerUI) {
        m_trackManagerUI->refreshTracks();
        m_trackManagerUI->invalidateCache();
    }
    if (m_mixerPanel)
        m_mixerPanel->refreshChannels();
    if (m_sequencerPanel)
        m_sequencerPanel->refreshUnits();
    m_trackManager->markModified();
    // Undo/redo of clip ops changes the timeline: audio clips play from the
    // graph snapshot, pattern clips from the scheduler set taken at play().
    m_trackManager->requestAudioGraphRebuild(Aestra::Audio::GraphDirtyReason::TimelineChanged);
    m_trackManager->refreshTimelinePatternInstances();
}

// Global Shortcuts
bool AestraContent::onKeyEvent(const AestraUI::NUIKeyEvent& event) {
    syncKeyOwner(); // a panel opened or closed since the last frame hands the keys over before this key is read
    // A note release must win even if focus moved after its note-on; otherwise
    // an editable field can consume the key-up and leave a stuck voice.
    if (event.released && m_musicalTyping.handleKeyEvent(event)) {
        if (m_transportBar) {
            m_transportBar->setMusicalTypingStatus(m_musicalTyping.isEnabled(), m_musicalTyping.displayOctave());
        }
        return true;
    }
    if (event.keyCode == AestraUI::NUIKeyCode::Space && event.released) {
        m_spaceShortcutLatched = false;
        return true;
    }

    // Musical-typing note-offs need key RELEASES, which nothing else consumes —
    // handle them before the press-only early-return. Runs even if the piano
    // roll closed mid-hold: releases only match keys that produced a note-on.
    if (event.released && m_keyboardNoteInput.handleKeyEvent(event))
        return true;

    if (!event.pressed)
        return false;

    // Popup menus and an open preset browser or Save form own the keys while open. Global
    // shortcuts are evaluated before focused widgets, so route them explicitly before Space
    // or letter keys can trigger transport and musical typing underneath them.
    if (auto* menu = dynamic_cast<AestraUI::NUIContextMenu*>(AestraUI::NUIComponent::getFocusedComponent());
        (menu && menu->isVisible() && menu->onKeyEvent(event)) ||
        (m_pluginController && m_pluginController->routeKeyToPresetBar(event))) {
        return true;
    }

    // Routing map: Escape puts back a held box or wire, then clears the pick, then closes. Its search owns every key.
    if (m_viewFocus == ViewFocus::RoutingMap && m_routingMapPanel &&
        m_routingMapPanel->wantsKeyFirst(event.keyCode == AestraUI::NUIKeyCode::Escape) &&
        m_routingMapPanel->onKeyEvent(event)) return true;
    if (m_sequencerPanel && m_sequencerPanel->isVisible() && m_sequencerPanel->handleDrawerKey(event)) return true; // sound drawer typing
    if ((event.modifiers & AestraUI::NUIModifiers::Ctrl) &&
        (event.keyCode == AestraUI::NUIKeyCode::Z || event.keyCode == AestraUI::NUIKeyCode::Y)) {
        if (auto* input = dynamic_cast<AestraUI::NUITextInput*>(AestraUI::NUIComponent::getFocusedComponent());
            input && input->isVisible() && input->onKeyEvent(event)) return true;
    }
    // Takes panel inline rename captures typing while active: it wins over global shortcuts (Ctrl+Z mid-edit).
    if (m_takesPanel && m_takesPanel->isVisible() && m_takesPanel->handleKeyEvent(event))
        return true;
    if (m_audioClipEditorPanel && m_audioClipEditorPanel->handleKey(event)) return true; // CE-2: Space when linked

    const bool ctrlA = (event.modifiers & AestraUI::NUIModifiers::Ctrl) &&
                       event.keyCode == AestraUI::NUIKeyCode::A;
    if (ctrlA) {
        auto* focused = AestraUI::NUIComponent::getFocusedComponent();
        const auto isWithin = [](AestraUI::NUIComponent* child, const AestraUI::NUIComponent* ancestor) {
            for (auto* current = child; current; current = current->getParent())
                if (current == ancestor) return true;
            return false;
        };
        // Text fields first: a focused text input keeps its own Ctrl+A (select its text).
        if (focused && dynamic_cast<AestraUI::NUITextInput*>(focused) && focused->isVisible()) {
            return false;
        }
        // The key-owner state decides, not widget focus: the piano roll never takes focus,
        // so after a timeline double-click opened it the timeline widget was still focused
        // and Ctrl+A selected every clip instead of every note. When the piano roll owns
        // the keys (syncKeyOwner ran above), it gets Ctrl+A wherever focus sits.
        if (WorkspaceFocusModel::pianoRollOwnsSelectionKeys(m_pianoRollPanel && m_pianoRollPanel->isVisible(),
                                                            m_keySurface) &&
            m_pianoRollPanel && m_pianoRollPanel->handleKeyEvent(event)) {
            return true;
        }
        if (focused && !isWithin(focused, m_sequencerPanel.get())) {
            if (m_pianoRollPanel && m_pianoRollPanel->isVisible() &&
                isWithin(focused, m_pianoRollPanel.get()) && m_pianoRollPanel->handleKeyEvent(event)) {
                return true;
            }
            // The root routes Ctrl shortcuts here before the focused widget.
            // Yield when another editor or unit owns focus so its own Ctrl+A
            // handler gets the key on the root's focused-component pass.
            return false;
        }
    }

    // Arsenal owns selection-level shortcuts even when a child row did not
    // acquire widget focus. Let active text inputs keep Delete/Escape while
    // editing; the pattern rename input is then handled by its own callback.
    const bool arsenalPanelKey = event.keyCode == AestraUI::NUIKeyCode::Escape ||
        event.keyCode == AestraUI::NUIKeyCode::Delete || event.keyCode == AestraUI::NUIKeyCode::Backspace ||
        event.keyCode == AestraUI::NUIKeyCode::F2 ||
        ((event.modifiers & AestraUI::NUIModifiers::Ctrl) && ArsenalPanel::takesCtrlKey(event.keyCode));
    const bool pianoRollShown = m_pianoRollPanel && m_pianoRollPanel->isVisible();
    if (arsenalPanelKey && WorkspaceFocusModel::arsenalOwnsSelectionKeys(m_viewFocus, pianoRollShown, m_keySurface) &&
        m_sequencerPanel &&
        m_sequencerPanel->isVisible() &&
        dynamic_cast<AestraUI::NUITextInput*>(AestraUI::NUIComponent::getFocusedComponent()) == nullptr &&
        m_sequencerPanel->onKeyEvent(event)) {
        return true;
    }

    // Global view-toggle shortcuts (the transport view buttons advertise these
    // in their tooltips). F-keys never reach text inputs or musical typing, so
    // handle them here as unconditional global shortcuts.
    switch (event.keyCode) {
    case AestraUI::NUIKeyCode::F3:
        toggleView(Audio::ViewType::Mixer);
        return true;
    case AestraUI::NUIKeyCode::F4:
        // The browser permanently consumed ~20% of the window; toggleFileBrowser
        // existed but had no caller anywhere, so it could never be collapsed.
        toggleFileBrowser();
        return true;
    case AestraUI::NUIKeyCode::F5:
        toggleView(Audio::ViewType::Playlist);
        return true;
    case AestraUI::NUIKeyCode::F6:
        toggleView(Audio::ViewType::Sequencer); // Channel Rack (Arsenal)
        return true;
    case AestraUI::NUIKeyCode::F7:
        toggleView(Audio::ViewType::PianoRoll);
        return true;
    default:
        break;
    }

    // Forward to piano roll when visible — its local undo/redo
    // and note shortcuts must take priority over global handlers
    if (m_pianoRollPanel && m_pianoRollPanel->isVisible()) {
        if (m_pianoRollPanel->handleKeyEvent(event))
            return true;

        // Musical typing: unconsumed plain keys play the editing unit live.
        // After the piano roll's own shortcuts, before global handlers.
        // (Focused text inputs never reach here — the window manager gives the
        // focused widget first refusal.)
        if (m_keyboardNoteInput.handleKeyEvent(event))
            return true;
    }

    // Global Undo/Redo — intercept BEFORE any panel processes it
    // This prevents text inputs from capturing Ctrl+Z and ensures
    // undo/redo works regardless of which panel has focus
    if (event.modifiers & AestraUI::NUIModifiers::Ctrl) {
        bool performed = false;

        if (m_trackManager) {
            if ((event.keyCode == AestraUI::NUIKeyCode::Z && (event.modifiers & AestraUI::NUIModifiers::Shift)) ||
                event.keyCode == AestraUI::NUIKeyCode::Y) {
                performed = m_trackManager->getCommandHistory().redo();
                AESTRA_LOG_DEBUG("[AestraContent] Ctrl+Shift+Z/Y pressed, redo=" + std::to_string(performed));
            } else if (event.keyCode == AestraUI::NUIKeyCode::H) {
                toggleTakesPanel(); // Versions (Takes and History merged); the step list is View > Show Steps
                return true;
            } else if (event.keyCode == AestraUI::NUIKeyCode::Z) {
                performed = m_trackManager->getCommandHistory().undo();
                AESTRA_LOG_DEBUG("[AestraContent] Ctrl+Z pressed, undo=" + std::to_string(performed));
            } else {
                AESTRA_LOG_DEBUG("[AestraContent] Ctrl+Key: code=" + std::to_string(static_cast<int>(event.keyCode)));
            }
        }

        if (performed) {
            refreshAfterHistoryChange();
            return true; // Consume the event — don't pass to text inputs
        }
    }

    if (event.keyCode == AestraUI::NUIKeyCode::Space) {
        if (m_spaceShortcutLatched) {
            return true;
        }
        m_spaceShortcutLatched = true;
        AESTRA_LOG_DEBUG("[AestraContent] Spacebar pressed. ViewFocus: " +
                         std::to_string(static_cast<int>(m_viewFocus)));
    }

    // Spacebar follows the top-level selected mode first. Overlay/panel focus can
    // drift (for example while editing piano roll with Arsenal assets visible),
    // but the segmented mode reflects the user's actual transport context.
    if (event.keyCode == AestraUI::NUIKeyCode::Space) {
        ViewFocus transportFocus = m_viewFocus;
        if (m_viewToggle) {
            const ViewFocus segmentFocus =
                WorkspaceFocusModel::focusForSegmentIndex(m_viewToggle->getSelectedIndex());
            switch (segmentFocus) {
            case ViewFocus::Arsenal:
                transportFocus = ViewFocus::Arsenal;
                break;
            case ViewFocus::Audition:
                transportFocus = ViewFocus::Audition;
                break;
            case ViewFocus::Timeline:
            default:
                // Timeline is the arrangement transport context.
                transportFocus = ViewFocus::Timeline;
                break;
            }
        }

        if (transportFocus == ViewFocus::Audition && m_auditionPanel && m_auditionPanel->isVisible()) {
            // If Audition Panel didn't handle it (maybe lost focus?), try to toggle play/pause on engine directly
            if (m_auditionEngine) {
                // Resuming Audition takes the preview voice; pausing it gives the voice up.
                if (!m_auditionEngine->isPlaying())
                    claimAuditionPreview();
                m_auditionEngine->togglePlayPause();
                if (!m_auditionEngine->isPlaying())
                    m_previewOwnership.release(PreviewOwner::Audition);
                return true;
            }
        } else {
            if (m_transportBar) {
                if (isTransportRolling()) {
                    clearPendingCountIn();
                    m_transportBar->stop();
                } else {
                    m_transportBar->play();
                }
                return true;
            }
        }
    }

    // Standard text inputs own letter keys (the guard also covers the root path, which routes shortcuts before focus).
    const bool typingInField = dynamic_cast<AestraUI::NUITextInput*>(AestraUI::NUIComponent::getFocusedComponent()) != nullptr;
    if (!typingInField && !m_musicalTyping.isEnabled() && m_transportBar && m_transportBar->handleShortcutKey(event)) return true; // R: Record (a note while Caps Lock typing is on)
    if (!typingInField && m_musicalTyping.handleKeyEvent(event)) {
        if (m_transportBar) {
            m_transportBar->setMusicalTypingStatus(m_musicalTyping.isEnabled(), m_musicalTyping.displayOctave());
        }
        return true;
    }

    return false;
}

void AestraContent::releaseMusicalTypingNotes() {
    m_musicalTyping.releaseAllNotes();
}

Aestra::Audio::CommandResult AestraContent::executeMuseCommand(const std::string& input) {
    if (!m_trackManager) {
        Aestra::Audio::CommandResult err;
        err.status = Aestra::Audio::CommandStatus::ExecutionError;
        err.message = "no track manager available";
        return err;
    }

    auto& history = m_trackManager->getCommandHistory();
    const Aestra::Audio::CommandContext ctx{m_audioEngine, m_trackManager.get()};
    Aestra::Audio::CommandResult result = m_commandParser.parse(input, history, ctx);

    if (m_sessionLog) {
        // Build resolved args map from the parsed input
        std::unordered_map<std::string, std::string> resolvedArgs;
        std::istringstream stream(input);
        std::string token;
        bool first = true;
        while (stream >> token) {
            if (first) {
                first = false;
                continue;
            }
            if (token.size() >= 3 && token[0] == '-' && token[1] == '-') {
                std::string key = token.substr(2);
                if (stream >> token) {
                    resolvedArgs[key] = token;
                }
            }
        }
        m_sessionLog->append(result, resolvedArgs, input);
    }

    return result;
}

void AestraContent::setMuseSessionDirectory(const std::string& path) {
    m_sessionLog = std::make_unique<Aestra::Audio::SessionLog>(path + "/muse_commands.jsonl");
}
