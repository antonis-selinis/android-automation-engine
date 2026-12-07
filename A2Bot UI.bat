@echo off
rem Opens the Archero 2 Bot control panel.
start "" powershell -NoProfile -ExecutionPolicy Bypass -STA -WindowStyle Hidden -File "%~dp0ui\a2bot_ui.ps1"
