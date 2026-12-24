@echo off
rem Installs the newest build from GitHub if there is one, then starts the game.
rem Saves, settings and your disc image are never touched.

rem This file is part of the update too, so run from a copy.
if /i "%~1"=="/run" goto run
copy /y "%~f0" "%TEMP%\mp4dx-play.bat" >nul
"%TEMP%\mp4dx-play.bat" /run "%~dp0."

:run
setlocal EnableExtensions DisableDelayedExpansion
title MP4DX
set "GAME=%~f2"
set "URL=https://github.com/sierzegasean1-star/partyboardMDX/releases/download/mp4dx-latest"
if defined MP4DX_UPDATE_URL set "URL=%MP4DX_UPDATE_URL%"
set "BIN=%SystemRoot%\System32"
set "WORK=%TEMP%\mp4dx-update"
set "HAVE="
set "NEW="
set "SUM="
set "HASH="

"%BIN%\tasklist.exe" /fi "imagename eq partyboard.exe" 2>nul | "%BIN%\find.exe" /i "partyboard.exe" >nul
if not errorlevel 1 (
    echo The game is already running. Close it first to update.
    goto wait
)

echo Checking for updates...
if exist "%WORK%" rd /s /q "%WORK%"
md "%WORK%\new"
if exist "%GAME%\build.txt" set /p HAVE=<"%GAME%\build.txt"
"%BIN%\curl.exe" -fsSL --connect-timeout 8 --max-time 20 -o "%WORK%\latest.txt" "%URL%/latest.txt"
if errorlevel 1 (
    echo Could not reach GitHub, starting the build you have.
    goto play
)
for /f "usebackq tokens=1,2" %%a in ("%WORK%\latest.txt") do (
    set "NEW=%%a"
    set "SUM=%%b"
)
if not defined SUM goto failed
if /i "%NEW%"=="%HAVE%" (
    echo You have the newest build.
    goto play
)

echo Downloading the new build...
"%BIN%\curl.exe" -fL --progress-bar --connect-timeout 8 -o "%WORK%\MP4DX-Windows.zip" "%URL%/MP4DX-Windows.zip"
if errorlevel 1 goto failed
for /f "skip=1 delims=" %%h in ('%BIN%\certutil.exe -hashfile "%WORK%\MP4DX-Windows.zip" SHA256') do if not defined HASH set "HASH=%%h"
if not defined HASH goto failed
set "HASH=%HASH: =%"
if /i not "%HASH%"=="%SUM%" goto failed
"%BIN%\tar.exe" -xf "%WORK%\MP4DX-Windows.zip" -C "%WORK%\new"
if errorlevel 1 goto failed

echo Installing...
rem build.txt goes last, so an interrupted update is simply done again next time.
move /y "%WORK%\new\build.txt" "%WORK%\build.txt" >nul
"%BIN%\robocopy.exe" "%WORK%\new" "%GAME%" /e /r:3 /w:1 /njh /njs /ndl /nfl /np >nul
if errorlevel 8 goto failed
copy /y "%WORK%\build.txt" "%GAME%\build.txt" >nul
echo Updated.
goto play

:failed
echo The update did not work this time, starting the build you have.

:play
if exist "%WORK%" rd /s /q "%WORK%"
if defined MP4DX_NO_START exit /b 0
if not exist "%GAME%\partyboard.exe" (
    echo partyboard.exe is missing from "%GAME%". Unzip the whole download first.
    goto wait
)
start "" /d "%GAME%" "%GAME%\partyboard.exe"
exit /b 0

:wait
if not defined MP4DX_NO_START pause
exit /b 1
