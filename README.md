# Android Automation Engine (C++17 · OpenCV · ADB)

A desktop program that operates an Android phone or emulator on its own: it reads the screen
with computer vision and decides what to tap. I built it to automate the daily routine of a
mobile game (Archero 2), so the task scripts in `config/` target that game. The engine itself
is general: it knows nothing about the game except what the scripts and template images tell it.

> Built with AI assistance (Claude). I designed the features, tested every task on a real
> device and an emulator, and iterated on the code with the AI.

## What it does
- **Device control over ADB**: screen capture, taps, swipes and held touch gestures
  (a virtual joystick held at full deflection to move a character).
- **Computer vision (OpenCV)**: template matching (normalised cross-correlation) to recognise
  screens and buttons, HSV colour checks for UI state such as notification badges, and a small
  template-based OCR that reads numbers (energy, stage numbers) from the screen.
- **Task scripting language**: flows live in `config/tasks.txt` (about 730 lines) with optional
  and conditional steps, sub-tasks, `goto` to any screen, and "repeat until the value stops
  changing". Behaviour changes without recompiling.
- **Screen map and navigation**: `config/screens.txt` describes how screens connect, so the bot
  can reach any menu from wherever it is.
- **Self-recovery**: detects the current screen, closes popups, wakes the device and restarts
  the app if it gets stuck.
- **Scheduler**: runs a list of daily tasks in cycles and remembers what is already done
  (persistent state file). Two instances can run in parallel (phone + emulator) with separate
  configs, logs and state.
- **GUI**: a control panel in PowerShell/WPF with per-task "run now", live log and screenshots.

## Architecture
```
src/
  Adb.*            ADB wrapper: screencap, input tap/swipe, motion events
  Vision.*         OpenCV template matching, colour checks, digit OCR
  TaskScript.*     parser and interpreter for config/tasks.txt
  ChapterRunner.*  in-run loop: skill choice, movement pattern, result detection
  Bot.*            navigation home, popup handling, scheduler
  Config.*, Log.*  ini-style config, logging
  main.cpp         CLI: run, task <name>, chapter <n>, find <template>, screenshot
config/            bot settings, task scripts, screen map
ui/a2bot_ui.ps1    WPF control panel
```

## Build & run
Needs CMake 3.16+, a C++17 compiler and OpenCV 4. Full steps in [`docs/SETUP.md`](docs/SETUP.md).
```
cmake -B build -S .
cmake --build build --config Release
a2bot tasks              # list tasks
a2bot find <template>    # test one template on the current screen
a2bot run                # full loop
```

## Note
Template images are **not included**: they are crops of the game's graphics, which belong to
the game's publisher. You create your own from screenshots of your own device (see
`docs/SETUP.md`, section 4). Automating play is against the terms of most games and can get an
account banned. This project is shared as a programming portfolio piece.
