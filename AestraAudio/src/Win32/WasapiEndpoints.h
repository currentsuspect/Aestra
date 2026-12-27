// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Which Windows playback device a device id means, the same for the shared and the exclusive driver: its place in the
// list of active playback devices, which is how both hand ids out.

#ifdef _WIN32

#include "WasapiDiagnostics.h"

#include <mmdeviceapi.h>
#include <windows.h>

#include <cwchar>

namespace Aestra {
namespace Audio {

/// True when @p device is the one Windows plays on by default.
inline bool isWindowsDefault(IMMDeviceEnumerator* enumerator, IMMDevice* device, EDataFlow flow) {
    IMMDevice* standard = nullptr;
    if (FAILED(enumerator->GetDefaultAudioEndpoint(flow, eConsole, &standard)) || !standard) return false;
    LPWSTR a = nullptr, b = nullptr;
    const bool same = SUCCEEDED(device->GetId(&a)) && SUCCEEDED(standard->GetId(&b)) && std::wcscmp(a, b) == 0;
    CoTaskMemFree(a);
    CoTaskMemFree(b);
    standard->Release();
    return same;
}

/// The playback device @p deviceId was listed as; Windows' default, and a line in the log, when it is not there any more.
inline HRESULT openPlaybackEndpoint(IMMDeviceEnumerator* enumerator, UINT deviceId, IMMDevice** device) {
    IMMDeviceCollection* active = nullptr;
    HRESULT hr = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &active);
    if (SUCCEEDED(hr) && active) {
        hr = active->Item(deviceId, device);
        active->Release();
        if (SUCCEEDED(hr) && *device) return hr;
    }
    Log::warning("[WASAPI] Playback device " + std::to_string(deviceId) + " is not there (" + wasapiHex(hr) + "); using Windows' default");
    return enumerator->GetDefaultAudioEndpoint(eRender, eConsole, device);
}

} // namespace Audio
} // namespace Aestra

#endif
