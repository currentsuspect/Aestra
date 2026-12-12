// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The app's side of FD-104: Muse renders asked of the running app come from a snapshot.
#include "AestraApp.h"
#include "MuseRenderOffload.h"

using namespace Aestra;

void AestraApp::ensureMuseRenderOffload() {
    if (m_museRenderOffload)
        return;

    MuseRenderOffloadHooks hooks;
    // Same tempo/playhead sources as autosave and Save (serializeCurrentProject).
    hooks.snapshot = [this](std::string& outContents) {
        auto result = serializeCurrentProject(0);
        if (!result.ok || result.pluginStateCaptureFailed)
            return false;
        outContents = std::move(result.contents);
        return true;
    };
    hooks.collectPluginStateTargets = [this]() {
        if (!m_content || !m_content->getTrackManager())
            return std::vector<Audio::PluginInstancePtr>{};
        return ProjectSerializer::collectPluginStateTargets(m_content->getTrackManager());
    };
    hooks.snapshotWithPluginStates = [this](const Audio::PluginStatePreCapture& captured, std::string& outContents) {
        auto capturer = captured.capturer();
        auto result = serializeCurrentProject(0, nullptr, &capturer);
        if (!result.ok || result.pluginStateCaptureFailed)
            return false;
        outContents = std::move(result.contents);
        return true;
    };
    hooks.projectPath = [this]() { return m_documentState.canonicalPath(); };
    hooks.sampleRate = [this]() -> uint32_t {
        const auto* engine = m_audioController ? m_audioController->getEngine() : nullptr;
        return engine ? engine->getSampleRate() : 48000u;
    };
    hooks.safetyLimiterEnabled = [this]() {
        const auto* engine = m_audioController ? m_audioController->getEngine() : nullptr;
        return engine ? engine->isSafetyLimiterEnabled() : true;
    };
    hooks.dcRemovalEnabled = [this]() {
        const auto* engine = m_audioController ? m_audioController->getEngine() : nullptr;
        return engine ? engine->isDCRemovalEnabled() : false;
    };
    hooks.documentGeneration = [this]() { return m_documentGeneration.load(std::memory_order_relaxed); };
    hooks.editRevision = [this]() {
        auto* tracks = m_content ? m_content->getTrackManager().get() : nullptr;
        return tracks ? tracks->editRevision() : uint64_t{0};
    };
    hooks.postToMain = [this](std::function<void()> task) { return enqueueMainThreadTask(std::move(task)); };
    hooks.renderInApp = [this](const std::string& line) {
        return m_museService ? m_museService->handleRequest(line) : std::string();
    };

    m_museRenderOffload = std::make_unique<MuseRenderOffload>(std::move(hooks));
}

void AestraApp::installMuseRenderOffload() {
    if (!m_museService)
        return;
    ensureMuseRenderOffload();
    m_museService->setRenderOffload(m_museRenderOffload->hook());
}
