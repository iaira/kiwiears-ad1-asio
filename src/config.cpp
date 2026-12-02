#include "config.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace kiwiears {

static constexpr wchar_t kConfigRegPath[] = L"Software\\KiwiEarsAD1ASIO";

static uint32_t readDword(HKEY key, const wchar_t* name, uint32_t defVal) {
    DWORD val = 0;
    DWORD size = sizeof(val);
    DWORD type = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<LPBYTE>(&val), &size) == ERROR_SUCCESS &&
        type == REG_DWORD) {
        return val;
    }
    return defVal;
}

static void writeDword(HKEY key, const wchar_t* name, uint32_t val) {
    DWORD dw = val;
    RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&dw), sizeof(dw));
}

DriverConfig loadDriverConfig() {
    DriverConfig cfg;
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kConfigRegPath, 0, KEY_READ, &key) == ERROR_SUCCESS) {
        cfg.exclusiveMode = readDword(key, L"ExclusiveMode", 1) != 0;
        cfg.preferredBufferFrames = readDword(key, L"PreferredBufferFrames", 256);
        cfg.bitDepth = readDword(key, L"BitDepth", 32);
        cfg.enableInput = readDword(key, L"EnableInput", 1) != 0;
        cfg.matchHardwareBuffer = readDword(key, L"MatchHardwareBuffer", 0) != 0;
        RegCloseKey(key);
    }

    // Clamp / sanitize
    if (cfg.preferredBufferFrames < 64) cfg.preferredBufferFrames = 128;
    if (cfg.preferredBufferFrames > 4096) cfg.preferredBufferFrames = 2048;
    if (cfg.bitDepth != 16 && cfg.bitDepth != 24 && cfg.bitDepth != 32) {
        cfg.bitDepth = 32;
    }
    return cfg;
}

bool saveDriverConfig(const DriverConfig& cfg) {
    HKEY key = nullptr;
    DWORD disp = 0;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kConfigRegPath, 0, nullptr, 0,
                        KEY_WRITE, nullptr, &key, &disp) != ERROR_SUCCESS) {
        return false;
    }
    writeDword(key, L"ExclusiveMode", cfg.exclusiveMode ? 1u : 0u);
    writeDword(key, L"PreferredBufferFrames", cfg.preferredBufferFrames);
    writeDword(key, L"BitDepth", cfg.bitDepth);
    writeDword(key, L"EnableInput", cfg.enableInput ? 1u : 0u);
    writeDword(key, L"MatchHardwareBuffer", cfg.matchHardwareBuffer ? 1u : 0u);
    RegCloseKey(key);
    return true;
}

} // namespace kiwiears
