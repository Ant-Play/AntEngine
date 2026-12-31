@echo off
setlocal
set "DOTNET_ADD_GLOBAL_TOOLS_TO_PATH=0"
set "DOTNET_CLI_TELEMETRY_OPTOUT=1"
set "DOTNET_CLI_WORKLOAD_UPDATE_NOTIFY_DISABLE=1"
pushd "%~dp0" || exit /b 1
set "EDITOR_BIN=%CD%\out\build\windows-vs2026\programs\AntEditor\RelWithDebInfo"
set "EDITOR_EXE=%EDITOR_BIN%\AntEditor.exe"

if /i "%~1"=="--generate-only" goto configure
if /i "%~1"=="--build-only" goto configure
rem Refresh the editor, packaging tools and renderer once for this workspace version.
if not exist "%EDITOR_EXE%" goto configure
if not exist "%EDITOR_EXE%.pulse-ready" goto configure
for %%F in ("AntRuntime.exe" "AntCook.exe" "Shaders\AntBuiltin.ashlib" "SDK\AntManaged.cs" "Templates\Games\Blank.antcook" "Templates\Games\Starter.antcook") do (
    if not exist "%EDITOR_BIN%\%%~F" goto configure
)
if not exist "%CD%\out\build\windows-vs2026\programs\AntImport\RelWithDebInfo\AntImport.exe" goto configure
goto launch

:configure
if defined ANT_CMAKE goto generate
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto fallback
for /f "usebackq delims=" %%C in (`"%VSWHERE%" -latest -prerelease -products * -find Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`) do set "ANT_CMAKE=%%C"
:fallback
if not defined ANT_CMAKE set "ANT_CMAKE=cmake.exe"
:generate
echo [AntEditor] Generating the Visual Studio 2026 solution...
"%ANT_CMAKE%" --preset windows-vs2026
if errorlevel 1 goto failed
if /i "%~1"=="--generate-only" goto done
echo [AntEditor] Building the editor and asset tools...
"%ANT_CMAKE%" --build --preset windows-vs2026-relwithdebinfo --target AntEditor AntImport --parallel 8
if errorlevel 1 goto failed
if not exist "%EDITOR_EXE%" goto failed
type nul > "%EDITOR_EXE%.pulse-ready"
if errorlevel 1 goto failed
if /i "%~1"=="--build-only" goto done

:launch
if "%~1"=="" goto interactive
"%EDITOR_EXE%" %*
set "EDITOR_RESULT=%ERRORLEVEL%"
popd
exit /b %EDITOR_RESULT%

:interactive
start "" "%EDITOR_EXE%"
if errorlevel 1 goto failed
:done
popd
exit /b 0

:failed
echo [AntEditor] Could not build or start AntEditor.
echo Check Visual Studio 2026, the C++ desktop workload, the Windows SDK and CMake 4.2 or later.
popd
if "%~1"=="" pause
exit /b 1
