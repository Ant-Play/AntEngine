@echo off
setlocal
set "DOTNET_ADD_GLOBAL_TOOLS_TO_PATH=0"
set "DOTNET_CLI_TELEMETRY_OPTOUT=1"
set "DOTNET_CLI_WORKLOAD_UPDATE_NOTIFY_DISABLE=1"
set "PYTHONDONTWRITEBYTECODE=1"
pushd "%~dp0" || exit /b 1
if not defined ANT_CMAKE set "ANT_CMAKE=cmake.exe"
set "PYTHON_COMMAND=python.exe"
where py.exe >nul 2>nul
if not errorlevel 1 set "PYTHON_COMMAND=py.exe -3"

if not exist "Samples\AlderCreek\Content\Environment\ValleySky.anttex" (
    echo Run Setup.bat first to download the Alder Creek assets.
    goto failed
)
echo [1/3] Generating the Visual Studio 2026 solution...
"%ANT_CMAKE%" --preset windows-vs2026
if errorlevel 1 goto failed
echo [2/3] Building the editor, asset tools, and runtime...
"%ANT_CMAKE%" --build --preset windows-vs2026-relwithdebinfo --target AntEditor AntImport AntSandbox --parallel 8
if errorlevel 1 goto failed
echo [3/3] Importing, cooking, and validating Alder Creek...
%PYTHON_COMMAND% -B -X utf8 Samples\AlderCreek\BuildTown.py --in-place --tools out\build\windows-vs2026 --work out\AlderCreek
if errorlevel 1 goto failed
echo.
echo Alder Creek is ready. Start the game with:
echo   "%CD%\out\AlderCreek\Stage\Game\Play.cmd"
popd
if "%~1"=="" pause
exit /b 0

:failed
echo Build failed. See the message above and the prerequisites in README.md.
popd
if "%~1"=="" pause
exit /b 1
