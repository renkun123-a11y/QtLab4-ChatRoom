@echo off
cd /d "%~dp0"
if not exist "build\tests\release\tst_chat.exe" (
    echo Please run build.bat first.
    pause
    exit /b 1
)
cd /d "build\tests\release"
tst_chat.exe
echo.
pause
