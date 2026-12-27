// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

// Which Windows playback device a device id means, the same for the shared and the exclusive driver: its place in the
// list of active playback devices, which is how both hand ids out.

#ifdef _WIN32

#include "WasapiDiagnostics.h"

#include <mmdeviceapi.h>
#include <windows.h>

#include <cwchar>
#include <string>
#include <vector>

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

/// The permanent id Windows gives @p device; empty when it will not say.
inline std::wstring endpointId(IMMDevice* device) {
    LPWSTR id = nullptr;
    std::wstring result;
    if (SUCCEEDED(device->GetId(&id)) && id) result = id;
    CoTaskMemFree(id);
    return result;
}

/// The playback device that was number @p deviceId when the driver listed @p listed (the permanent ids, in that order: a
/// place in a fresh list is another device once one is unplugged). Windows' default, and a line in the log, when it is
/// not there any more.
inline HRESULT openPlaybackEndpoint(IMMDeviceEnumerator* enumerator, const std::vector<std::wstring>& listed, UINT deviceId,
                                    IMMDevice** device) {
    HRESULT hr = E_INVALIDARG;
    if (deviceId < listed.size() && !listed[deviceId].empty()) {
        hr = enumerator->GetDevice(listed[deviceId].c_str(), device);
        DWORD state = 0;
        if (SUCCEEDED(hr) && *device && SUCCEEDED((*device)->GetState(&state)) && state == DEVICE_STATE_ACTIVE) return hr;
        if (*device) (*device)->Release(); // known to Windows, but unplugged or switched off
        *device = nullptr;
    }
    Log::warning("[WASAPI] Playback device " + std::to_string(deviceId) + " is not there (" + wasapiHex(hr) + "); using Windows' default");
    return enumerator->GetDefaultAudioEndpoint(eRender, eConsole, device);
}

} // namespace Audio
} // namespace Aestra

#endif
