// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// The app's side of ReportDetails.h: fills it in, logs it once the sound is up, and copies it from the Help menu.
#include "AestraApp.h"

#include "ReportDetails.h"
#include "../Core/AestraAudioController.h"
#include "../Core/AestraContent.h"
#include "../Core/AestraWindowManager.h"
#include "AudioDriverTypes.h"

#include <sstream>

// The exact build ("0.9.0-beta.2"); see Source/CMakeLists.txt.
#ifndef AESTRA_UPDATE_VERSION_STRING
#define AESTRA_UPDATE_VERSION_STRING AESTRA_VERSION_STRING
#endif

using namespace Aestra;

std::string AestraApp::reportDetails() const {
    ReportDetails d;
    d.version = AESTRA_UPDATE_VERSION_STRING;
    if (const auto* utils = Platform::getUtils()) {
        d.system = utils->getPlatformName();
        d.processors = utils->getProcessorCount();
        d.memoryBytes = utils->getSystemMemory();
    }
    if (m_windowManager) {
        if (auto* window = m_windowManager->getWindow()) {
            window->getSize(d.windowWidth, d.windowHeight);
            d.scale = window->getDPIScale();
        }
        if (auto* renderer = m_windowManager->getRenderer()) d.graphics = renderer->deviceDescription();
    }
    if (auto* manager = m_audioController ? m_audioController->getDeviceManager() : nullptr) {
        const auto type = manager->getActiveDriverType();
        if (type != Audio::AudioDriverType::DUMMY && type != Audio::AudioDriverType::UNKNOWN) d.sound = Audio::DriverTypeToString(type);
        d.sampleRate = manager->getStreamSampleRate();
        d.bufferFrames = manager->getStreamBufferSize();
        for (const auto& device : manager->getDevices()) {
            d.outputs += device.maxOutputChannels > 0 ? 1 : 0;
            d.inputs += device.maxInputChannels > 0 ? 1 : 0;
        }
    }
    return toText(d);
}

void AestraApp::logReportDetails() const {
    std::istringstream lines(reportDetails());
    for (std::string line; std::getline(lines, line);) Log::info("[Computer] " + line);
}

void AestraApp::copyReportDetails() {
    const auto* utils = Platform::getUtils();
    if (!utils) return;
    utils->setClipboardText(reportDetails());
    if (m_content) m_content->showToast("Copied. Paste it into your bug report");
}
