@echo off
setlocal
set "DOTNET_ADD_GLOBAL_TOOLS_TO_PATH=0"
call "%~dp0AntEditor.cmd" --generate-only
if errorlevel 1 (
    if "%~1"=="" pause
    exit /b 1
)
echo Open "%~dp0out\build\windows-vs2026\AntEngine.slnx" and press F5 to start AntEditor.
if "%~1"=="" pause
exit /b 0
