@echo off
setlocal

set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat"
if not exist "%VCVARS%" (
    echo ERROR: Visual Studio 2022 BuildTools not found at "%VCVARS%"
    exit /b 1
)

echo === Configuring and Building x64 Release ===
cmake -S "%~dp0." -B "%~dp0build_x64" -G "Visual Studio 17 2022" -A x64 || exit /b 1
cmake --build "%~dp0build_x64" --config Release || exit /b 1

echo.
echo === Configuring and Building x86 Release ===
cmake -S "%~dp0." -B "%~dp0build_x86" -G "Visual Studio 17 2022" -A Win32 || exit /b 1
cmake --build "%~dp0build_x86" --config Release || exit /b 1

echo.
echo Build succeeded:
echo   x64: %~dp0build_x64\Release\KiwiEarsAD1ASIO_x64.dll
echo   x86: %~dp0build_x86\Release\KiwiEarsAD1ASIO_x86.dll
endlocal
