#pragma once

#include "config.h"
#include "wasapi_engine.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string>

namespace kiwiears {

struct ControlPanelInfo {
    bool         deviceConnected = false;
    std::wstring renderName;
    std::wstring captureName;
    std::wstring pnpId;
    StreamStatus status;
};

// Opens a modal native Win32 Control Panel dialog.
// Returns true if the user clicked OK and changed any setting (saved to HKCU).
bool showControlPanelDialog(HWND parentHwnd, DriverConfig& inOutConfig, const ControlPanelInfo& info);

} // namespace kiwiears
