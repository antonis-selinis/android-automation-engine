@echo off
rem Finds the MuMu emulator's adb port, connects, and takes a test screenshot with the bot.
setlocal enabledelayedexpansion
cd /d "%~dp0"
for /f "tokens=1,* delims==" %%a in ('findstr /b /c:"adb_path" config\bot.ini') do set ADBLINE=%%b
set ADB=adb
for /f "tokens=1 delims=#" %%c in ("%ADBLINE%") do set ADB=%%c
set ADB=%ADB: =%

echo Looking for MuMu on the usual ports...
set FOUND=
for %%p in (16384 16416 16448 16480 7555 5555 5557 62001) do (
    if not defined FOUND (
        "%ADB%" connect 127.0.0.1:%%p >nul 2>&1
        "%ADB%" -s 127.0.0.1:%%p get-state 2>nul | findstr /c:"device" >nul && set FOUND=%%p
    )
)
if not defined FOUND (
    echo.
    echo Could not find MuMu. Make sure MuMu is running with Archero 2 open.
    echo Ports MuMu is listening on:
    for /f "tokens=2" %%i in ('tasklist /fi "imagename eq MuMuVMMHeadless.exe" /nh 2^>nul ^| findstr /i mumu') do netstat -ano | findstr LISTENING | findstr " %%i"
    pause
    exit /b
)
echo Found MuMu on port %FOUND%
"%ADB%" devices
echo.
echo Screen size reported by MuMu:
"%ADB%" -s 127.0.0.1:%FOUND% shell wm size
echo.
powershell -NoProfile -Command "(Get-Content 'config\bot_mumu.ini') -replace '^device =.*', 'device = 127.0.0.1:%FOUND%' | Set-Content 'config\bot_mumu.ini'"
if not exist screenshots mkdir screenshots
build\Release\a2bot.exe --config config\bot_mumu.ini screenshot screenshots\mumu_test.png
echo.
echo If it says "Saved screenshots\mumu_test.png (1080x2400)", the bot can control MuMu.
pause
