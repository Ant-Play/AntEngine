@echo off
setlocal
set "TOWN_DATA=%~dp0..\..\AlderCreekUserData"
if not exist "%TOWN_DATA%\Temp\" mkdir "%TOWN_DATA%\Temp"
if not exist "%TOWN_DATA%\Temp\" exit /b 1
set "TEMP=%TOWN_DATA%\Temp"
set "TMP=%TEMP%"
set "TMPDIR=%TEMP%"
set "TOWN_CLOCK=--present-hz=60"
set "TOWN_PRESENT_MODE="
set "TOWN_RESOLUTION=1920x1080"
set "TOWN_LOAD=--resume"
if not exist "%TOWN_DATA%\save.json" set "TOWN_LOAD="
:options
if "%~1"=="" goto play
if /i "%~1"=="new" (
    set "TOWN_LOAD="
) else if /i "%~1"=="vsync" (
    if /i "%TOWN_PRESENT_MODE%"=="uncapped" goto mode_conflict
    set "TOWN_PRESENT_MODE=vsync"
    set "TOWN_CLOCK="
) else if /i "%~1"=="uncapped" (
    if /i "%TOWN_PRESENT_MODE%"=="vsync" goto mode_conflict
    set "TOWN_PRESENT_MODE=uncapped"
    set "TOWN_CLOCK=--uncapped"
) else if /i "%~1"=="720p" (
    set "TOWN_RESOLUTION=1280x720"
) else if /i "%~1"=="1080p" (
    set "TOWN_RESOLUTION=1920x1080"
) else if /i "%~1"=="1440p" (
    set "TOWN_RESOLUTION=2560x1440"
) else if /i "%~1"=="2k" (
    set "TOWN_RESOLUTION=2560x1440"
) else if /i "%~1"=="2160p" (
    set "TOWN_RESOLUTION=3840x2160"
) else if /i "%~1"=="4k" (
    set "TOWN_RESOLUTION=3840x2160"
) else (
    echo Play.cmd [new] [vsync ^| uncapped] [720p ^| 1080p ^| 1440p ^| 2160p ^| 2K ^| 4K]
    exit /b 2
)
shift /1
goto options
:mode_conflict
echo Play.cmd: vsync and uncapped are mutually exclusive. 1>&2
exit /b 2
:play
if not exist "%TOWN_DATA%\Logs\" mkdir "%TOWN_DATA%\Logs"
if not exist "%TOWN_DATA%\Logs\" goto without_log
:session
set "TOWN_RUN=%TOWN_DATA%\Logs\Player-%RANDOM%-%RANDOM%"
if exist "%TOWN_RUN%\" goto session
mkdir "%TOWN_RUN%" 2>nul
if errorlevel 1 (
    if exist "%TOWN_RUN%\" goto session
    goto without_log
)
>"%TOWN_RUN%\launcher.txt" echo Started %DATE% %TIME%
"%~dp0..\AntRuntime.exe" "--resolution=%TOWN_RESOLUTION%" %TOWN_CLOCK% %TOWN_LOAD% "--save=%TOWN_DATA%\save.json" "--log=%TOWN_RUN%\runtime.log"
set "TOWN_EXIT=%errorlevel%"
>>"%TOWN_RUN%\launcher.txt" echo Finished %DATE% %TIME% ExitCode=%TOWN_EXIT%
if not "%TOWN_EXIT%"=="0" echo Player log: "%TOWN_RUN%"
exit /b %TOWN_EXIT%
:without_log
echo Could not create a log directory under "%TOWN_DATA%\Logs" 1>&2
"%~dp0..\AntRuntime.exe" "--resolution=%TOWN_RESOLUTION%" %TOWN_CLOCK% %TOWN_LOAD% "--save=%TOWN_DATA%\save.json"
exit /b %errorlevel%
