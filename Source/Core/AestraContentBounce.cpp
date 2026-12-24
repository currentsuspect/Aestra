// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Bounce in Place (V8-W5): the app-side wrapper around Audio::bounceClipsInPlace.
#include "AestraContent.h"

#include "../App/ServiceLocator.h"
#include "AudioDeviceManager.h"
#include <tuple>
#include "AuditionEngine.h"
#include "../Panels/AuditionHub.h"
#include "FileBrowser.h"
#include "IO/AudioExporter.h"
#include "IO/BounceInPlace.h"
#include "PreviewEngine.h"
#include "VersionBouncePreview.h"

bool AestraContent::bounceRangeWithStreamPaused(double startBeat, double endBeat, const std::string& path,
                                                int32_t trackId) {
    if (!m_audioEngine) {
        return false;
    }
    // bounceRangeToWav drives the engine by hand on this thread. With the live callback still
    // running, two threads rendered through the same engine at once (shared master and track
    // buffers, the note queue, plugin state): Send to Audition corrupted playback and itself.
    auto* deviceManager = Aestra::ServiceLocator::get<Aestra::Audio::AudioDeviceManager>();
    const bool resume = deviceManager && deviceManager->isStreamRunning();
    if (resume) {
        deviceManager->stopStream();
    }
    const bool ok = m_audioEngine->bounceRangeToWav(startBeat, endBeat, path, trackId);
    if (resume) {
        deviceManager->startStream();
    }
    return ok;
}

void AestraContent::bounceClipsInPlace(const std::vector<Aestra::Audio::ClipInstanceID>& clipIds) {
    // FD-106: off the UI thread when the app can; otherwise (and as that path's own fallback) the blocking bounce.
    if (m_clipJobHooks.bounce) {
        m_clipJobHooks.bounce(clipIds);
        return;
    }
    bounceClipsInPlaceBlocking(clipIds);
}

Aestra::Audio::BounceInPlaceResult
AestraContent::bounceClipsInPlaceBlocking(const std::vector<Aestra::Audio::ClipInstanceID>& clipIds, bool freeze) {
    if (!m_audioEngine || !m_trackManager) {
        return {};
    }
    // The render drives the engine by hand, as Export does: the live callback must not be
    // running it at the same time.
    auto* deviceManager = Aestra::ServiceLocator::get<Aestra::Audio::AudioDeviceManager>();
    const bool resume = deviceManager && deviceManager->isStreamRunning();
    if (resume) {
        deviceManager->stopStream();
    }
    const auto result = Aestra::Audio::bounceClipsInPlace(*m_audioEngine, *m_trackManager, clipIds, freeze);
    if (resume) {
        deviceManager->startStream();
    }
    showToast(!result.ok ? result.error
              : freeze   ? "Track frozen. Right-click it and choose Unfreeze Track to edit it again."
                         : "Bounced in place. Undo puts the clips and effects back.");
    return result;
}

bool AestraContent::pauseStreamForRender() {
    auto* deviceManager = Aestra::ServiceLocator::get<Aestra::Audio::AudioDeviceManager>();
    const bool running = deviceManager && deviceManager->isStreamRunning();
    if (running) deviceManager->stopStream();
    return running;
}

void AestraContent::resumeStreamAfterRender(bool wasRunning) {
    if (!wasRunning) return;
    if (auto* deviceManager = Aestra::ServiceLocator::get<Aestra::Audio::AudioDeviceManager>()) deviceManager->startStream();
}

bool AestraContent::renderMixToBuffer(std::vector<float>& interleaved, uint32_t& channels, uint32_t& sampleRate) {
    const bool resume = pauseStreamForRender();
    const bool ok = renderMixCore(interleaved, channels, sampleRate);
    resumeStreamAfterRender(resume);
    return ok;
}

bool AestraContent::renderMixCore(std::vector<float>& interleaved, uint32_t& channels, uint32_t& sampleRate,
                                  const std::function<void(float)>& progress, const std::function<bool()>& cancel) {
    if (!m_audioEngine || !m_trackManager) return false;
    const double beats = m_trackManager->getPlaylistModel().getTotalDurationBeats();
    if (beats < 0.1) {
        AESTRA_LOG_INFO("[Versions] Nothing on the timeline to bounce");
        return false;
    }
    Aestra::Audio::AudioExporter exporter(*m_audioEngine, *m_trackManager);
    if (progress) exporter.setProgressCallback(progress);
    if (cancel) exporter.setCancelCheck(cancel);
    Aestra::Audio::AudioExporter::Config config;
    config.scope = Aestra::Audio::AudioExporter::RenderScope::FullSong;
    config.startBeat = 0.0;
    config.endBeat = beats;
    config.sampleRate = 44100;
    config.tailSeconds = 1.0;
    Aestra::Audio::AudioExporter::RenderedAudio rendered;
    // Pattern and MIDI clips reach their units through the pattern-playback engine, which only holds what play
    // scheduled: put the timeline in for the render, and take it out again so playback starts clean.
    auto& patterns = m_trackManager->getPatternPlaybackEngine();
    patterns.clearScheduledInstances();
    m_trackManager->scheduleTimelineForOfflineRender(0.0);
    const auto result = exporter.renderToBuffer(config, rendered);
    patterns.clearScheduledInstances();
    if (!result.ok() || rendered.interleaved.empty()) {
        AESTRA_LOG_WARNING("[Versions] Bounce render failed: " + result.errorMessage);
        return false;
    }
    interleaved = std::move(rendered.interleaved);
    channels = rendered.numChannels;
    sampleRate = rendered.sampleRate;
    return true;
}

bool AestraContent::isPreviewFilePlaying(const std::string& path) const {
    return !path.empty() && path == m_versionPreviewPath && m_previewOwnership.current() == PreviewOwner::Versions &&
           m_previewEngine && m_previewEngine->isPlaying();
}

void AestraContent::stopVersionPreview() {
    // Only while the bounce still holds the voice: once the browser or the clip editor took it, it is theirs.
    if (m_previewOwnership.current() != PreviewOwner::Versions)
        return;
    m_previewOwnership.release(PreviewOwner::Versions);
    m_versionPreviewPath.clear();
    if (m_previewEngine)
        m_previewEngine->stop();
}

bool AestraContent::togglePreviewFile(const std::string& path) {
    if (path.empty() || !m_previewEngine) return false;
    if (isPreviewFilePlaying(path)) {
        stopVersionPreview();
        return false;
    }
    // The shared preview voice, which the audio callback mixes in every view. The Audition engine this used before
    // is only heard in the Audition view, so on the Timeline the button showed pause and nothing came out. The bounce
    // decodes on the engine's worker, so a long one never holds up the screen.
    // Take the voice: the browser and clip editor reset their UI (the new voice replaces theirs), Audition pauses,
    // and the Sample Editor's sounding unit stops.
    m_previewOwnership.claim(PreviewOwner::Versions);
    m_versionPreviewPath = path;
    const bool started =
        Aestra::VersionBounce::playForPreview(*m_previewEngine, path) != Aestra::Audio::PreviewResult::Failed;
    if (!started) {
        AESTRA_LOG_WARNING("[Versions] Could not play the bounce: " + path);
        m_previewOwnership.release(PreviewOwner::Versions);
        m_versionPreviewPath.clear();
    }
    return started;
}

void AestraContent::applyAuditionHooks() {
    if (!m_auditionPanel) return;
    m_auditionPanel->setProjectProvider([this]() {
        Aestra::AuditionHub::Project project;
        if (m_auditionHooks.project) std::tie(project.name, project.path) = m_auditionHooks.project();
        return project;
    });
    m_auditionPanel->setLibraryFile(m_auditionHooks.libraryFile);
    m_auditionPanel->setOnImportReference(m_auditionHooks.importReference);
    m_auditionPanel->setOnBounceNow(m_auditionHooks.bounceNow);
    m_auditionPanel->refresh();
}

void AestraContent::addAuditionReference(const std::string& path) {
    if (m_auditionPanel) m_auditionPanel->addReference(path);
}

void AestraContent::setAuditionActive(bool active) {
    if (!m_auditionPanel) return;
    m_auditionPanel->setVisible(active);
    // Audition has its own way of showing files; the browser steps aside while it is shown and comes back as it was.
    if (!m_fileBrowser) return;
    if (active && !m_browserHiddenByAudition) { m_browserWasVisible = m_fileBrowser->isVisible(); m_browserHiddenByAudition = true; m_fileBrowser->setVisible(false); }
    else if (!active && m_browserHiddenByAudition) { m_browserHiddenByAudition = false; m_fileBrowser->setVisible(m_browserWasVisible); }
}
