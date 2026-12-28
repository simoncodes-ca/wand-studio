@echo off
setlocal

cd /d "%~dp0"

if not exist ".venv\Scripts\python.exe" (
    echo Set up the Studio environment first:>&2
    echo   py -m venv .venv>&2
    echo   .venv\Scripts\pip install -r web\requirements.txt>&2
    echo %cmdcmdline% | find /i "%~0" >nul && pause
    exit /b 1
)

if "%~1"=="" if exist ".local\ha-webhook-url" (
    ".venv\Scripts\python.exe" web\server.py --ha-webhook-file .local\ha-webhook-url
    exit /b %ERRORLEVEL%
)

".venv\Scripts\python.exe" web\server.py %*
