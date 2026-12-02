#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#include <string>

namespace kiwiears {

struct DiscoveredEndpoint {
    IMMDevice*   device = nullptr; // Caller owns Release()
    std::wstring endpointId;
    std::wstring friendlyName;
    std::wstring interfaceName;
    std::wstring pnpId;
    bool         matchedByVidPid = false;

    void release() {
        if (device) {
            device->Release();
            device = nullptr;
        }
    }
};

struct AD1Devices {
    DiscoveredEndpoint render;
    DiscoveredEndpoint capture;

    void release() {
        render.release();
        capture.release();
    }
};

// Finds active Kiwi Ears AD1 (USB\VID_3302&PID_20E3) Render and Capture endpoints.
// Returns true if at least the Render endpoint is found.
bool discoverAD1Devices(AD1Devices& outDevices);

} // namespace kiwiears
