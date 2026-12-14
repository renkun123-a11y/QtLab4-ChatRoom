@echo off
cd /d "%~dp0"
if not exist "build\client\release\ChatClient.exe" (
    echo Please run build.bat first.
    pause
    exit /b 1
)
start "" "build\client\release\ChatClient.exe"
