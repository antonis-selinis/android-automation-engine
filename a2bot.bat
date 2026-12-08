@echo off
rem Double-click this file to use the bot. It runs from the project folder so
rem config\ and templates\ are found, and keeps the window open afterwards.
cd /d "%~dp0"
set "EXE=build\Release\a2bot.exe"

if not "%~1"=="" (
    "%EXE%" %*
    pause
    exit /b
)

:menu
echo.
echo  Archero 2 bot
echo  -------------
echo   1  List tasks
echo   2  Take a screenshot (saved in screenshots\)
echo   3  Call tasks (pick by number)
echo   4  Play one chapter run
echo   5  Start the full loop (run)
echo   6  Test a template (find)   (or text:Some words)
echo   7  Self-test: check every screen still works (after a game update)
echo   8  Self-test + fix: also recrop the pictures that changed
echo   9  Scan a saved screenshot (which templates / text are on it)
echo   0  Exit
echo.
set "CHOICE="
set /p CHOICE=Choose:

if "%CHOICE%"=="1" "%EXE%" tasks
if "%CHOICE%"=="2" (
    set "SHOT=shot"
    set /p SHOT=Name for this screenshot, e.g. home [shot]: 
    if not exist screenshots mkdir screenshots
    call "%EXE%" screenshot "screenshots\%%SHOT%%.png"
)
if "%CHOICE%"=="3" "%EXE%" pick
if "%CHOICE%"=="4" "%EXE%" chapter 1
if "%CHOICE%"=="5" "%EXE%" run
if "%CHOICE%"=="6" (
    set /p TPL=Template name:
    call "%EXE%" find %%TPL%%
)
if "%CHOICE%"=="7" (
    "%EXE%" selftest
    echo Report: screenshots\selftest\report.txt
)
if "%CHOICE%"=="8" "%EXE%" selftest fix
if "%CHOICE%"=="9" (
    set /p SCANF=Screenshot file, e.g. screenshots\home.png:
    call "%EXE%" scan "%%SCANF%%"
)
if "%CHOICE%"=="0" exit /b
goto menu
