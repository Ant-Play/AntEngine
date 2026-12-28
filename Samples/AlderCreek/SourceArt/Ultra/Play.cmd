@echo off
setlocal
for %%I in ("%~dp0..") do set "ULTRA_ROOT=%%~fI"
for %%I in ("%ULTRA_ROOT%\..") do set "ULTRA_DATA=%%~fI\OrpheumUltraUserData"
if not exist "%ULTRA_ROOT%\AntRuntime.exe" goto incomplete
if not exist "%ULTRA_ROOT%\Game\UltraCamera.json" goto incomplete
if not exist "%ULTRA_DATA%\Logs\" mkdir "%ULTRA_DATA%\Logs"
if not exist "%ULTRA_DATA%\Logs\" goto unwritable
:session
set "ULTRA_RUN=%ULTRA_DATA%\Logs\Tour-%RANDOM%-%RANDOM%"
if exist "%ULTRA_RUN%\" goto session
mkdir "%ULTRA_RUN%" 2>nul
if errorlevel 1 (
    if exist "%ULTRA_RUN%\" goto session
    goto unwritable
)
mkdir "%ULTRA_RUN%\Temp" 2>nul
if not exist "%ULTRA_RUN%\Temp\" goto unwritable
set "TEMP=%ULTRA_RUN%\Temp"
set "TMP=%TEMP%"
set "TMPDIR=%TEMP%"
pushd "%ULTRA_RUN%" || goto unwritable
>"launcher.txt" echo Started %DATE% %TIME%
"%ULTRA_ROOT%\AntRuntime.exe" --rhi=d3d12 --resolution=1600x900 --photo-mode --render-hz=@RENDER_HZ@ --pace-render --frames=@TOUR_FRAMES@ "--region-route=%ULTRA_ROOT%\Game\UltraCamera.json" "--log=%ULTRA_RUN%\runtime.log"
set "ULTRA_EXIT=%errorlevel%"
>>"launcher.txt" echo Finished %DATE% %TIME% ExitCode=%ULTRA_EXIT%
popd
if not "%ULTRA_EXIT%"=="0" echo Runtime log: "%ULTRA_RUN%\runtime.log" 1>&2
exit /b %ULTRA_EXIT%
:incomplete
echo Run Game\Play.cmd from the complete Orpheum ultra package. 1>&2
exit /b 2
:unwritable
echo Could not create a writable tour folder under "%ULTRA_DATA%". 1>&2
exit /b 1
