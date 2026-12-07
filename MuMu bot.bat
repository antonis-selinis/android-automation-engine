@echo off
rem Runs the bot on the MuMu emulator (second account), using config\bot_mumu.ini.
cd /d "%~dp0"
set "EXE=build\Release\a2bot.exe"
set "CFG=--config config\bot_mumu.ini"
for /f "tokens=1,* delims==" %%a in ('findstr /b /c:"adb_path" config\bot.ini') do set ADBLINE=%%b
set ADB=adb
for /f "tokens=1 delims=#" %%c in ("%ADBLINE%") do set ADB=%%c
set ADB=%ADB: =%
"%ADB%" connect 127.0.0.1:16384 >nul 2>&1

:menu
echo.
echo  Archero 2 bot - MuMu emulator
echo  -----------------------------
echo   1  One chapter run (whatever chapter is selected)
echo   2  Several chapter runs in a row
echo   3  Start the full loop
echo   4  Call tasks (pick by number)
echo   5  Screenshot
echo   0  Exit
echo.
set "CHOICE="
set /p CHOICE=Choose: 
if "%CHOICE%"=="1" "%EXE%" %CFG% chapter 1
if "%CHOICE%"=="2" (
    set /p N=How many runs: 
    call "%EXE%" %CFG% chapter %%N%%
)
if "%CHOICE%"=="3" "%EXE%" %CFG% run
if "%CHOICE%"=="4" "%EXE%" %CFG% pick
if "%CHOICE%"=="5" (
    if not exist screenshots mkdir screenshots
    "%EXE%" %CFG% screenshot screenshots\mumu_shot.png
)
if "%CHOICE%"=="0" exit /b
goto menu
