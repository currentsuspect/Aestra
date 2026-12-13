// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// The Sample Editor's one-off actions (normalize, reverse) and both editors' Preview. Preview in the Sample Editor
// sounds the unit itself (AuditionUnit at its root note, for the trimmed sample's length), so trim, envelope and
// pitch are all heard; in the Audio Clip Editor it plays the clip's part of its source through the preview engine.
// Rumble's editor auditions a picked sound on its own unit the same way (SPEC-025 R6).
#include "../Components/TrackManagerUI.h"
#include "../Panels/ArsenalPanel.h"
#include "../Panels/AudioClipEditorPanel.h"
#include "../Panels/SampleEditorPanel.h"
#include "AestraContent.h"
#include "AudioEngine.h"
#include "Plugin/SamplerPlugin.h"
#include "PreviewEngine.h"
#include "RumblePluginEditor.h"
#include "TrackManager.h"

void AestraContent::wireEditorActions() {
    if (!m_sampleEditorPanel || !m_audioClipEditorPanel)
        return; // called once both editors are built
    // The engine only runs an instrument that has something to play, so Rumble's audition is an AuditionUnit on the
    // unit that owns the instrument, like the Sample Editor's Preview. A one-shot rings for its own length.
    AestraUI::RumblePluginEditor::setAuditionSink([this](const Aestra::Audio::IPluginInstance* instance, int key) {
        if (!m_audioEngine || !m_trackManager || !instance) return;
        auto& units = m_trackManager->getUnitManager();
        for (const auto id : units.getAllUnitIDs()) {
            if (units.getUnitPlugin(id).get() != instance) continue;
            Aestra::Audio::AudioQueueCommand cmd;
            cmd.type = Aestra::Audio::AudioQueueCommandType::AuditionUnit; // as the Sample Editor's Preview
            cmd.trackIndex = static_cast<uint32_t>(id);
            cmd.value1 = static_cast<float>(key);
            cmd.value2 = 1.0f;                                                              // full velocity
            cmd.samplePos = static_cast<uint64_t>(0.1 * m_audioEngine->getSampleRate()); // a short key press
            m_audioEngine->commandQueue().push(cmd);
            return;
        }
    });
    m_sampleEditorPanel->onNormalizeRequested = [this]() {
        if (!m_trackManager || !m_sampleEditorUnitId) {
            return;
        }
        auto plugin = m_trackManager->getUnitManager().getUnitPlugin(m_sampleEditorUnitId);
        auto sampler = std::dynamic_pointer_cast<Aestra::Audio::Plugins::SamplerPlugin>(plugin);
        if (!sampler) {
            return;
        }
        sampler->normalizeSample();
    };
    m_sampleEditorPanel->onReverseRequested = [this]() {
        if (!m_trackManager || !m_sampleEditorUnitId) {
            return;
        }
        auto plugin = m_trackManager->getUnitManager().getUnitPlugin(m_sampleEditorUnitId);
        auto sampler = std::dynamic_pointer_cast<Aestra::Audio::Plugins::SamplerPlugin>(plugin);
        if (!sampler) {
            return;
        }
        sampler->reverseSample();
    };
    // Preview sounds the unit itself (AuditionUnit at its root note), so trim, envelope and pitch are all heard.
    m_sampleEditorPanel->onPreviewRequested = [this](bool start, double seconds) {
        if (!m_audioEngine || !m_sampleEditorUnitId)
            return;
        Aestra::Audio::AudioQueueCommand cmd;
        cmd.type = Aestra::Audio::AudioQueueCommandType::AuditionUnit;
        cmd.trackIndex = static_cast<uint32_t>(m_sampleEditorUnitId);
        if (!start) {
            cmd.value1 = -1.0f; // stop this unit's preview
        } else {
            cmd.value1 = static_cast<float>(m_sampleEditorPanel->getPitchTune().rootMidiNote);
            cmd.value2 = 100.0f / 127.0f;
            cmd.samplePos = static_cast<uint64_t>(seconds * static_cast<double>(m_audioEngine->getSampleRate()));
        }
        m_audioEngine->commandQueue().push(cmd);
    };
    // Play clip loops the clip's rendered pieces in the preview player; Play song is the transport, as Space is (CE-2).
    Aestra::Audio::AudioClipEditorPanel::PlayHooks play;
    play.playLoop = [this](std::shared_ptr<Aestra::Audio::AudioBuffer> buffer, double startSeconds) {
        auto* preview = getPreviewEngine();
        return preview && preview->playBuffer(std::move(buffer), "Clip editor", 0.0f, startSeconds, true) ==
                              Aestra::Audio::PreviewResult::Success;
    };
    play.stop = [this]() {
        if (auto* preview = getPreviewEngine())
            preview->stop();
    };
    play.position = [this]() {
        auto* preview = getPreviewEngine();
        return preview ? preview->getBufferPosition() : 0.0;
    };
    play.songSeconds = [this]() { return m_trackManager ? m_trackManager->getPosition() : 0.0; };
    play.songPlaying = [this]() { return isTransportRolling(); };
    play.toggleSong = [this]() {
        if (!m_transportBar)
            return;
        if (isTransportRolling()) {
            clearPendingCountIn();
            m_transportBar->stop();
        } else {
            m_transportBar->play();
        }
    };
    play.stopSong = [this]() {
        if (m_transportBar && isTransportRolling()) {
            clearPendingCountIn();
            m_transportBar->stop();
        }
    };
    m_audioClipEditorPanel->setPlayHooks(std::move(play));
    m_audioClipEditorPanel->setOnSentToArsenal([this](size_t pads) {
        if (m_sequencerPanel)
            m_sequencerPanel->refreshUnits();
        showToast(std::to_string(pads) + (pads == 1 ? " piece" : " pieces") + " sent to the Arsenal as pads");
    });
}

void AestraContent::setClipJobHooks(Aestra::ClipJobUiHooks hooks) {
    m_clipJobHooks = hooks;
    if (m_audioClipEditorPanel)
        m_audioClipEditorPanel->setClipJobHooks(hooks);
    if (m_trackManagerUI)
        m_trackManagerUI->setClipJobHooks(std::move(hooks));
}

void AestraContent::finalizeClipEditorGesture(Aestra::Audio::ClipInstanceID clip) {
    // openClip() first commits any pending slider gesture, recording it against the audio the
    // gesture was made on — exactly what a job must do before it replaces that audio.
    if (m_audioClipEditorPanel && m_audioClipEditorPanel->isVisible() && m_audioClipEditorPanel->getClipId() == clip)
        m_audioClipEditorPanel->openClip(clip);
}

void AestraContent::clipJobApplied(Aestra::Audio::ClipInstanceID clip) {
    // The clip points at new audio (Denoise) or was replaced (Bounce): re-read the editor and redraw the timeline.
    // Bounce replaces the clip with a new one (CE-4's Bounce key): the open editor follows it instead of closing.
    if (m_audioClipEditorPanel && m_audioClipEditorPanel->isVisible() &&
        (m_audioClipEditorPanel->getClipId() == clip ||
         (m_trackManager && !m_trackManager->getPlaylistModel().getClip(m_audioClipEditorPanel->getClipId()))))
        m_audioClipEditorPanel->openClip(clip);
    if (m_trackManagerUI)
        m_trackManagerUI->afterClipJobApplied();
}
