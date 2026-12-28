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
    d.soundStarting = m_audioController && m_audioController->isOpening(); // asking now would hold the window until it is
    if (auto* manager = m_audioController && !d.soundStarting ? m_audioController->getDeviceManager() : nullptr) {
        const auto type = manager->getActiveDriverType();
        const bool silent = type == Audio::AudioDriverType::DUMMY;
        // An ASIO driver calls itself what its device is called, and devices are not named here.
        if (type == Audio::AudioDriverType::ASIO_EXTERNAL) d.sound = "ASIO";
        else if (!silent) d.sound = manager->getActiveDriverName();
        d.sampleRate = manager->getStreamSampleRate();
        d.bufferFrames = manager->getStreamBufferSize();
        for (const auto& device : manager->getDevices()) {
            if (silent && device.name == Audio::kDummyOutputName) continue; // nobody hears that one
            d.outputs += device.maxOutputChannels > 0 ? 1 : 0;
            d.inputs += device.maxInputChannels > 0 ? 1 : 0;
        }
    }
    return toText(d);
}

void AestraApp::logComputer() const {
    if (const auto* utils = Platform::getUtils())
        Log::info("[Computer] " + utils->getPlatformName() + ", " + std::to_string(utils->getProcessorCount()) + " processor threads, " +
                  std::to_string(utils->getSystemMemory() >> 20) + " MB");
}

std::string AestraApp::startProblem() const { return m_windowManager ? m_windowManager->startProblem() : std::string(); }

void AestraApp::logReportDetails() const {
    std::istringstream lines(reportDetails());
    for (std::string line; std::getline(lines, line);) Log::info("[Computer] " + line);
}

void AestraApp::copyReportDetails() {
    const auto* utils = Platform::getUtils();
    if (!utils) return;
    const bool copied = utils->setClipboardText(reportDetails());
    if (m_content) m_content->showToast(copied ? "Copied. Paste it into your bug report" : "Could not copy. Try once more");
}
