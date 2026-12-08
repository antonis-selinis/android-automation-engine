# Archero 2 Bot — progress log

A C++/OpenCV bot that plays Archero 2 on an Android phone (or MuMu emulator) over ADB.
Golden rule throughout: **never spend gems or buy anything** — only Free / Claim / free tickets.

## Daily tasks (config/tasks.txt, order in config/bot.ini `daily_tasks`)
- Quick Hunt: 2 free hunts, then 6 energy hunts (x1)
- Collect energy, friends' energy, claim mail, privilege cards, great value (+ battle pass / funds)
- Raids: Gold Cave, Abyssal Tide, Shackled Jungle, Seal (free quick-raids only, open days only)
- Shop: free daily packs, free gold, free gear chests
- Rune Ruins pack (daily/weekly/monthly free claims)
- Camp: eggs, chests, gifts, airships; Hatchery; Mystling star-up
- Guild help, Guild shop (smart buy, skips maxed heroes)
- Gear upgrade (daily), Rune fuse (weekly)
- Umbral: frontline supplies; **Ebonrot** (play stage 5 until the weekly cap)
- **Monster Invasion**: one real run, claim chests, quick-raid the rest
- **Sacred Hall**: salvage spare shards when the red dot is up
- Arena / Peak Arena (built; off by default until fully verified)
- Chapter 42 runs, then leftover energy into Quick Hunts

## Engine features
- Red-dot checks (only open collect screens when there's something new)
- Screen map (config/screens.txt) + `goto`: reach any menu from wherever the game is
- Reusable run engine (`playrun`): skill picking, movement, Devil/Gluttony reject, result detection
- Per-mode movement & combat: Ebonrot sweeps edge-to-edge (held joystick) and taps its skill
- Stage reader (`setstage`): reads the "Stage N" number and steps straight to the target
- "Run until unchanged" (`stopifsame`): loop Ebonrot until the weekly cap stops rising
- Robust "get home from any screen", wake screen, relaunch game if stuck
- Failsafes: "Level Up (10/10)" skill screen recognised; frozen-screen watchdog inside runs
  (run_stall_sec); stuck or crashed run -> restart the game, Confirm "unfinished battle",
  continue the same run, then its after-steps and the rest of the task list
- Update-proofing: OCR (any template can be "text:..."), size-tolerant template matching,
  "a2bot selftest [fix]" and "a2bot scan FILE"
- WPF UI (ui/a2bot_ui.ps1): Run-now per task, live log, screenshot button, All-chapter-runs

## Setup
See docs/SETUP.md. Needs Visual Studio (C++), CMake, OpenCV 5 at C:\opencv5, and adb on PATH.
Build with build.bat; run via "A2Bot UI.bat".
