#pragma once
#include "AudioDeviceManager.h"

#include <memory>
#include <string>
#include <vector>

namespace Aestra {
namespace Audio {

/**
 * @brief Called during AudioDeviceManager initialization to register platform-specific
 * audio drivers (WASAPI, ASIO, ALSA, PulseAudio, etc.).
 *
 * This function must be implemented by each platform's audio layer.
 *
 * @param manager Reference to the AudioDeviceManager instance
 */
void RegisterPlatformDrivers(AudioDeviceManager& manager);

} // namespace Audio
} // namespace Aestra
