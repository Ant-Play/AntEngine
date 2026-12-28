@echo off
setlocal
set "DOTNET_ADD_GLOBAL_TOOLS_TO_PATH=0"

set "ROOT_DIR=%~dp0"
set "LOCAL_CMAKE=G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe"

if exist "%LOCAL_CMAKE%" (
    set "CMAKE_EXE=%LOCAL_CMAKE%"
) else (
    where cmake >nul 2>nul
    if errorlevel 1 (
        echo [AntEngine] CMake 4.2 or newer is required to generate a Visual Studio 2026 solution.
        echo [AntEngine] Install CMake or add cmake.exe to PATH, then run this script again.
        echo.
        pause
        exit /b 1
    )

    set "CMAKE_EXE=cmake"
)

"%CMAKE_EXE%" --help | findstr /C:"Visual Studio 18 2026" >nul
if errorlevel 1 (
    echo [AntEngine] CMake with Visual Studio 2026 generator support is required.
    echo [AntEngine] Install CMake 4.2 or newer, or use G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe.
    echo.
    pause
    exit /b 1
)

echo [AntEngine] Generating Visual Studio 2026 solution...
echo [AntEngine] Project root: %ROOT_DIR%
echo.

pushd "%ROOT_DIR%"
"%CMAKE_EXE%" --preset windows-vs2026
if errorlevel 1 (
    echo.
    echo [AntEngine] Failed to generate Visual Studio 2026 solution.
    echo.
    popd
    pause
    exit /b 1
)
popd

echo.
echo [AntEngine] Solution generated:
echo   %ROOT_DIR%out\build\windows-vs2026\AntEngine.slnx
echo.
echo [AntEngine] Open the solution in Visual Studio 2026, or build from a terminal with:
echo   "%CMAKE_EXE%" --build --preset windows-vs2026-debug
echo.
pause
