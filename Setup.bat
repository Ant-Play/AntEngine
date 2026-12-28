@echo off
setlocal
set "DOTNET_ADD_GLOBAL_TOOLS_TO_PATH=0"
set "PYTHONDONTWRITEBYTECODE=1"
set "SCRIPT=%~dp0tools\fetch_assets.py"
where py.exe >nul 2>nul
if not errorlevel 1 (
    py -3 -I -B -X utf8 "%SCRIPT%" %*
) else (
    where python.exe >nul 2>nul
    if errorlevel 1 (
        echo Python 3.11 or later is required. Install Python and run Setup.bat again.
        if "%~1"=="" pause
        exit /b 1
    )
    python.exe -I -B -X utf8 "%SCRIPT%" %*
)
set "RESULT=%ERRORLEVEL%"
if not "%RESULT%"=="0" echo Setup did not finish. See the message above and run Setup.bat again.
if "%~1"=="" pause
exit /b %RESULT%
