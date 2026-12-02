@echo off
setlocal

:: Self-elevate to Administrator if not already elevated
net session >nul 2>&1
if %errorlevel% neq 0 (
    echo Requesting Administrator privileges to install and register Kiwi Ears AD1 ASIO...
    powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b 0
)

set "SRC_X64=%~dp0build_x64\Release\KiwiEarsAD1ASIO_x64.dll"
set "SRC_X86=%~dp0build_x86\Release\KiwiEarsAD1ASIO_x86.dll"
set "DEST_DIR=C:\Program Files\KiwiEarsAD1ASIO"

if not exist "%SRC_X64%" (
    echo ERROR: Missing "%SRC_X64%". Run build.bat first.
    pause
    exit /b 1
)
if not exist "%SRC_X86%" (
    echo ERROR: Missing "%SRC_X86%". Run build.bat first.
    pause
    exit /b 1
)

if not exist "%DEST_DIR%" mkdir "%DEST_DIR%"

copy /Y "%SRC_X64%" "%DEST_DIR%\KiwiEarsAD1ASIO_x64.dll" >nul || (echo Copy x64 failed & pause & exit /b 1)
copy /Y "%SRC_X86%" "%DEST_DIR%\KiwiEarsAD1ASIO_x86.dll" >nul || (echo Copy x86 failed & pause & exit /b 1)

echo Registering 64-bit ASIO driver...
"%SystemRoot%\System32\regsvr32.exe" /s "%DEST_DIR%\KiwiEarsAD1ASIO_x64.dll"
if %errorlevel% neq 0 (
    echo ERROR: 64-bit regsvr32 failed!
    pause
    exit /b 1
)

echo Registering 32-bit ASIO driver...
"%SystemRoot%\SysWOW64\regsvr32.exe" /s "%DEST_DIR%\KiwiEarsAD1ASIO_x86.dll"
if %errorlevel% neq 0 (
    echo ERROR: 32-bit regsvr32 failed!
    pause
    exit /b 1
)

echo.
echo ============================================================
echo  Kiwi Ears AD1 ASIO driver installed and registered!
echo  Location: %DEST_DIR%
echo  Select "Kiwi Ears AD1 ASIO" in Pro Tools, Ableton, Reaper,
echo  FL Studio, Cubase, or foobar2000.
echo ============================================================
pause
endlocal
