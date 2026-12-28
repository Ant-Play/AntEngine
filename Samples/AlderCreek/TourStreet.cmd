@echo off
setlocal
set "DOTNET_ADD_GLOBAL_TOOLS_TO_PATH=0"
set "SHOWROOT=%~dp0..\..\out\m28-m35\town"
set "STAGE=%SHOWROOT%\PortableStage"
if not exist "%STAGE%\AntRuntime.exe" exit /b 2
set "TAKE=%SHOWROOT%\AlderCreekUserData\Logs\Tour-%RANDOM%-%RANDOM%"
mkdir "%TAKE%\Temp" 2>nul
if errorlevel 1 exit /b 1
set "TEMP=%TAKE%\Temp"
set "TMP=%TEMP%"
set "TMPDIR=%TEMP%"
set "TIMEOFDAY=afternoon"
if /i "%~1"=="dusk" set "TIMEOFDAY=blue-hour"
"%STAGE%\AntRuntime.exe" --rhi=d3d12 --wait-regions --photo-mode --render-hz=60 --pace-render --resolution=1920x1080 --frames=2700 "--lighting-preset=%TIMEOFDAY%" "--region-route=%~dp0Acceptance\SilverTour.json" "--log=%TAKE%\runtime.log" "--save=%TAKE%\preview.json"
exit /b %errorlevel%
