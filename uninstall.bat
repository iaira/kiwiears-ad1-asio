@echo off
setlocal

:: Self-elevate to Administrator if not already elevated
net session >nul 2>&1
if %errorlevel% neq 0 (
    echo Requesting Administrator privileges to uninstall Kiwi Ears AD1 ASIO...
    powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

set "DEST_DIR=C:\Program Files\KiwiEarsAD1ASIO"

if exist "%DEST_DIR%\KiwiEarsAD1ASIO_x64.dll" (
    echo Unregistering 64-bit ASIO driver...
    "%SystemRoot%\System32\regsvr32.exe" /u /s "%DEST_DIR%\KiwiEarsAD1ASIO_x64.dll"
)

if exist "%DEST_DIR%\KiwiEarsAD1ASIO_x86.dll" (
    echo Unregistering 32-bit ASIO driver...
    "%SystemRoot%\SysWOW64\regsvr32.exe" /u /s "%DEST_DIR%\KiwiEarsAD1ASIO_x86.dll"
)

if exist "%DEST_DIR%" (
    rmdir /S /Q "%DEST_DIR%"
)

echo.
echo Kiwi Ears AD1 ASIO driver has been uninstalled.
pause
endlocal
