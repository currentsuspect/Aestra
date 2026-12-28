// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#include "../DummyAudioDriver.h"
#include "ASIODriver.h"
#include "AudioDeviceManager.h"
#include "AudioDriverRegistry.h"
#include "RtAudioBackend.h"
#include "../IO/MediaFoundation.h"
#include "WASAPIExclusiveDriver.h"
#include "WASAPISharedDriver.h"

#include <iostream>

namespace Aestra {
namespace Audio {

void RegisterPlatformDrivers(AudioDeviceManager& manager) {
    std::cout << "[AudioDriverRegistry] Registering Windows drivers..." << std::endl;

    // Register ASIO Drivers (Phase 6)
    try {
        auto asio = std::make_unique<ASIODriver>();
        if (asio->isAvailable()) {
            manager.addDriver(std::move(asio));
        }
    } catch (const std::exception& e) {
        std::cerr << "[AudioDriverRegistry] ASIO exception: " << e.what() << std::endl;
    }

    // Register WASAPI Exclusive
    try {
        auto exclusive = std::make_unique<WASAPIExclusiveDriver>();
        if (exclusive->initialize()) {
            manager.addDriver(std::move(exclusive));
        } else {
            std::cout << "[AudioDriverRegistry] Failed to initialize WASAPI Exclusive" << std::endl;
        }
    } catch (const std::exception& e) {
        std::cerr << "[AudioDriverRegistry] WASAPI Exclusive exception: " << e.what() << std::endl;
    }

    // Register WASAPI Shared
    try {
        auto shared = std::make_unique<WASAPISharedDriver>();
        if (shared->initialize()) {
            manager.addDriver(std::move(shared));
        } else {
            std::cout << "[AudioDriverRegistry] Failed to initialize WASAPI Shared" << std::endl;
        }
    } catch (const std::exception& e) {
        std::cerr << "[AudioDriverRegistry] WASAPI Shared exception: " << e.what() << std::endl;
    }

    // Register RtAudio (Fallback). It changes sample rates with Windows' media files, so it needs them.
    try {
        auto rtaudio = mediaFoundationIsInstalled() ? std::make_unique<RtAudioBackend>() : nullptr;
        if (rtaudio && rtaudio->initialize()) {
            manager.addDriver(std::move(rtaudio));
        }
    } catch (const std::exception& e) {
        std::cerr << "[AudioDriverRegistry] RtAudio exception: " << e.what() << std::endl;
    }

    // Register Dummy Driver (Last Resort / Safety)
    try {
        manager.addDriver(std::make_unique<DummyAudioDriver>());
        std::cout << "[AudioDriverRegistry] Dummy driver registered (Safety fallback active)" << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "[AudioDriverRegistry] Dummy driver failed: " << e.what() << std::endl;
    }
}

} // namespace Audio
} // namespace Aestra
