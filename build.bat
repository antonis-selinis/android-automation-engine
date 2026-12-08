@echo off
rem Double-click to rebuild the bot. Output also goes to build_log.txt,
rem which Claude can read if something fails.
cd /d "%~dp0"

rem ---- Where OpenCV is (the folder that has OpenCVConfig.cmake) ----
set "OPENCV_DIR=C:\opencv5\opencv\build"
rem Text recognition (OCR) needs OpenCV 5; set to OFF to build without it.
set "A2BOT_OCR=ON"

echo Building a2bot... > build_log.txt
if not exist "%OPENCV_DIR%\OpenCVConfig.cmake" (
    echo OpenCV not found in %OPENCV_DIR% - edit OPENCV_DIR at the top of build.bat >> build_log.txt
    type build_log.txt
    echo ===== BUILD FAILED =====
    pause
    exit /b 1
)

rem A build folder made for another OpenCV is configured again from scratch.
set "STAMP=build\opencv_dir.txt"
set "OLD="
if exist "%STAMP%" set /p OLD=<"%STAMP%"
if not "%OLD%"=="%OPENCV_DIR%" if exist build (
    echo OpenCV changed: reconfiguring >> build_log.txt
    rmdir /s /q build
)
if not exist "build\ALL_BUILD.vcxproj" (
    echo Configuring... >> build_log.txt
    cmake -S . -B build -A x64 -DOpenCV_DIR="%OPENCV_DIR%" -DA2BOT_OCR=%A2BOT_OCR% >> build_log.txt 2>&1
    if exist build echo %OPENCV_DIR%> "%STAMP%"
)
cmake --build build --config Release >> build_log.txt 2>&1
set ERR=%ERRORLEVEL%

rem The OpenCV DLL has to sit next to a2bot.exe (opencv_world<version>.dll).
for /d %%V in ("%OPENCV_DIR%\x64\vc*") do (
    if exist "%%V\bin\opencv_world*.dll" copy /y "%%V\bin\opencv_world*.dll" "build\Release\" >nul
)
type build_log.txt
echo.
if %ERR%==0 (
    echo BUILD OK >> build_log.txt
    echo ===== BUILD OK =====
) else (
    echo BUILD FAILED >> build_log.txt
    echo ===== BUILD FAILED - tell Claude, it can read build_log.txt =====
)
pause
