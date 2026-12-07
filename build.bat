@echo off
rem Double-click to rebuild the bot. Output also goes to build_log.txt,
rem which Claude can read if something fails.
cd /d "%~dp0"
echo Building a2bot... > build_log.txt
rem First build on this PC: configure CMake with the prebuilt OpenCV in C:\opencv
if not exist "build\ALL_BUILD.vcxproj" (
    echo Configuring for the first time... >> build_log.txt
    cmake -S . -B build -A x64 -DOpenCV_DIR=C:/opencv/build -DOpenCV_RUNTIME=vc15 -DOpenCV_ARCH=x64 >> build_log.txt 2>&1
)
cmake --build build --config Release >> build_log.txt 2>&1
set ERR=%ERRORLEVEL%
if not exist "build\Release\opencv_world440.dll" if exist "C:\opencv\build\x64\vc15\bin\opencv_world440.dll" copy /y "C:\opencv\build\x64\vc15\bin\opencv_world440.dll" "build\Release\" >> build_log.txt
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
