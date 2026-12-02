# Kiwi Ears AD1 ASIO Driver

A dedicated, native C++20 Windows **ASIO 2.3** driver built specifically for the **Kiwi Ears AD1** (`USB\VID_3302&PID_20E3`, KT02H20 chipset) that works directly with Microsoft's built-in USB Audio 2.0 (`usbaudio2.sys`) driver — **no firmware flashing or hardware modification required**.

## Features

- **Zero Firmware Changes**: Uses Windows Core Audio / WASAPI over the stock `usbaudio2.sys` driver.
- **Auto-Discovery**: Automatically finds your Kiwi Ears AD1 (`VID_3302&PID_20E3`) on any USB port.
- **Bit-Perfect Exclusive Mode (Default)**:
  - Bypasses the Windows Audio Engine completely.
  - Native **32-bit Integer PCM** (`ASIOSTInt32LSB`) output (with 24-bit packed and 16-bit options).
  - Full hardware sample-rate support: **44.1, 48, 88.2, 96, 176.4, 192, 352.8, and 384 kHz**.
  - Event-driven MMCSS `"Pro Audio"` real-time thread with automatic `usbaudio2.sys` hardware period alignment.
- **Optional Multi-App Shared Mode**: Toggle in the Control Panel if you want browser/system audio alongside your DAW.
- **Inline Microphone Input Support**: Supports the AD1's 1-channel mono mic (native 24-bit / 48 kHz in Exclusive mode, with graceful shared fallback at other sample rates) or disable it for pure Output-Only DAC mode.
- **DAW & Pro Tools Friendly**: Exposes power-of-2 buffer sizes (`128`–`2048` samples) with a lock-free ring-buffer bridge (and zero-copy fast path when buffer size matches hardware period).
- **Native Win32 Control Panel**: Click **ASIO Control Panel** / **Hardware Setup** in your DAW to change mode, buffer size, bit depth, or mic input (settings stored in `HKCU\Software\KiwiEarsAD1ASIO`).
- **64-bit & 32-bit Support**: Includes both `KiwiEarsAD1ASIO_x64.dll` and `KiwiEarsAD1ASIO_x86.dll`.

## Installation

1. Double-click **`install.bat`** (or right-click -> *Run as administrator*).
2. Accept the UAC prompt. The script copies both DLLs to `C:\Program Files\KiwiEarsAD1ASIO\` and registers them with Windows COM and `HKLM\SOFTWARE\ASIO`.
3. Open your DAW (Pro Tools, Ableton Live, Reaper, FL Studio, Cubase, Studio One, foobar2000) and select **`Kiwi Ears AD1 ASIO`** as your audio device.

## Uninstallation

Double-click **`uninstall.bat`** and accept the UAC prompt to unregister both DLLs and remove `C:\Program Files\KiwiEarsAD1ASIO\`.

## Testing / Troubleshooting

From the project folder, you can run the standalone test harness:

- `build_x64\Release\asio_test.exe` — Runs automated silent verification tests across Exclusive, sample rates, Full-Duplex, and Shared mode.
- `build_x64\Release\asio_test.exe --panel` — Opens the ASIO Control Panel directly.
- `build_x64\Release\asio_test.exe --tone` — Plays a gentle `-24 dBFS` 440 Hz test tone for 1.5 seconds in Exclusive 48 kHz mode.
