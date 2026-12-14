@echo off
setlocal

rem Qt 6.7.2 + MinGW 13.1 64-bit. Change these two paths if Qt is installed elsewhere.
set QTDIR=E:\Qt\6.7.2\mingw_64
set MINGWDIR=E:\Qt\Tools\mingw1310_64
set PATH=%MINGWDIR%\bin;%QTDIR%\bin;%PATH%

if not exist "%~dp0build" mkdir "%~dp0build"
cd /d "%~dp0build"

echo [1/4] qmake ...
"%QTDIR%\bin\qmake.exe" ..\QtLab4Chat.pro
if errorlevel 1 goto err

echo [2/4] mingw32-make ...
"%MINGWDIR%\bin\mingw32-make.exe" -j4
if errorlevel 1 goto err

echo [3/4] deploy Qt runtime (server / client / tests) ...
"%QTDIR%\bin\windeployqt.exe" --release --no-translations --no-opengl-sw --no-system-d3d-compiler --compiler-runtime server\release\ChatServer.exe
if errorlevel 1 goto err
"%QTDIR%\bin\windeployqt.exe" --release --no-translations --no-opengl-sw --no-system-d3d-compiler --compiler-runtime client\release\ChatClient.exe
if errorlevel 1 goto err
"%QTDIR%\bin\windeployqt.exe" --release --no-translations --no-opengl-sw --no-system-d3d-compiler --compiler-runtime tests\release\tst_chat.exe
if errorlevel 1 goto err

rem windeployqt on MinGW does not always copy the GCC runtime; copy it explicitly.
for %%F in (libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll) do (
    if exist "%MINGWDIR%\bin\%%F" (
        copy /y "%MINGWDIR%\bin\%%F" server\release\ >nul
        copy /y "%MINGWDIR%\bin\%%F" client\release\ >nul
        copy /y "%MINGWDIR%\bin\%%F" tests\release\ >nul
    )
)

echo [4/4] build finished
echo.
echo Run:  run-server.bat   and   run-client.bat
echo Test: run-tests.bat
exit /b 0

:err
echo.
echo Build FAILED
exit /b 1
