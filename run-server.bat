@echo off
cd /d "%~dp0"
if not exist "build\server\release\ChatServer.exe" (
    echo Please run build.bat first.
    pause
    exit /b 1
)
start "" "build\server\release\ChatServer.exe"
