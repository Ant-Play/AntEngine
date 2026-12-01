@echo off
setlocal
set "PLAYER_DATA=%~dp0..\..\RepairStationUserData"
if not exist "%PLAYER_DATA%\Temp\" mkdir "%PLAYER_DATA%\Temp"
if not exist "%PLAYER_DATA%\Temp\" exit /b 1
set "TEMP=%PLAYER_DATA%\Temp"
set "TMP=%TEMP%"
set "TMPDIR=%TEMP%"
if /i "%~1"=="new" goto play
if not exist "%PLAYER_DATA%\save.json" goto play
"%~dp0..\AntRuntime.exe" "--save=%PLAYER_DATA%\save.json" --resume
exit /b %errorlevel%
:play
"%~dp0..\AntRuntime.exe" "--save=%PLAYER_DATA%\save.json"
exit /b %errorlevel%
