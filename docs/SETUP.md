# Archero 2 bot (C++ / ADB / OpenCV)

Runs on your PC and controls your phone (1080x2400) over ADB. It does the following:

- collects energy, quick hunt, quick raids on Abyssal Seal and Shackled Jungle (`config/tasks.txt`)
- now and then plays chapter 42: stands still to shoot, walks with a set pattern, picks skills from a priority list

## 1. Requirements

- **Android platform-tools** (adb): https://developer.android.com/tools/releases/platform-tools
- **CMake 3.16+** and a C++17 compiler (Visual Studio 2022, or g++/clang)
- **OpenCV 5** (5.1 tested). Windows: the prebuilt package from the OpenCV releases page,
  extracted to `C:\opencv5` (`build.bat` expects `C:\opencv5\opencv\build`; edit
  `OPENCV_DIR` at its top if yours is elsewhere). OpenCV 4 still works with `-DA2BOT_OCR=OFF`,
  without text recognition.
- **ocr-cpp** (text recognition): https://github.com/antonis-selinis/ocr-cpp. CMake uses
  `../ocr-cpp` if you cloned it next to this folder, otherwise it downloads it.

## 2. Build

Windows: double-click `build.bat`. It configures CMake, builds, copies
`opencv_world*.dll` next to `a2bot.exe`, and copies the OCR models to `ocr_models/`.

Elsewhere:

```
cmake -B build -S . -DOpenCV_DIR=<OpenCV 5>/build
cmake --build build --config Release
```

Run it from the project folder so it finds `config/` and `templates/`.

## 3. Phone

1. Settings → About phone → tap "Build number" 7 times → Developer options → **USB debugging** on.
2. Plug the phone in, accept the prompt, then check `adb devices`.
3. Wi-Fi (optional): `adb tcpip 5555`, unplug, `adb connect <phone-ip>:5555`, and put that in `device =`.
4. Keep the phone charging. The bot keeps the screen on while plugged in.

## 4. Templates (the main setup work)

The bot finds everything by matching small PNG images. These come from **your own phone's screenshots**, since the bot ships with none:

1. Open the screen in the game, then run `a2bot screenshot shot.png`.
2. Crop **only the button/icon** (tight, no changing numbers or timers) in any image editor. Don't resize it.
3. Save it as `templates/archero2/<name>.png`, using the names from `config/tasks.txt` and `config/bot.ini`.
4. Check it: `a2bot find <name>`. You want a score of 0.9+ when it's on screen and well under 0.85 when it isn't.

Templates needed:

| Where | Names |
|---|---|
| General | `home_marker` (something only on the home screen), `btn_close_x`, `btn_close`, `btn_cancel`, `btn_claim`, `btn_confirm` |
| Energy | `shop_tab`, `shop_free_energy` |
| Quick hunt | `home_hunt_chest`, `btn_quick_hunt`, `btn_quick_hunt_free`, `quick_hunt_no_free` |
| Raids | `tab_dungeons`, `dungeon_abyssal_seal`, `dungeon_shackled_jungle`, `dungeon_no_attempts`, `btn_quick_raid` |
| Chapter | `tab_battle`, `chapter_42_label`, `btn_start_run`, `not_enough_energy`, `run_pause_button`, `skill_choose_title`, `skill_*` icons, `revive_popup`, `revive_yes`, `revive_no`, `run_result_victory`, `run_result_defeat`, `btn_result_home`, `btn_quit_run`, `run_angel_heal`, `run_continue` |

The step order in `tasks.txt` is a best guess at the menus. Do each task by hand once and fix the steps to match (no rebuild needed). Missing templates show as `WARN Template missing` in the log.

## 5. Use

```
a2bot tasks                 # list tasks
a2bot task quick_hunt       # test one task
a2bot chapter 1             # test one chapter run
a2bot run                   # full loop
```

Select **chapter 42 in the game once**. The bot checks `chapter_42_label` before every run and won't start a different chapter. Everything is logged to `a2bot.log`.

## 6. Tuning chapter runs

- `skill_priority`: the order of skill icons to prefer. Anything not listed → `skill_fallback_x/y`.
- `move_pattern` / `move_every_sec`: the hero only shoots while standing, so keep the walks short. Increase `up:` if it gets stuck instead of moving to the next area.
- `joystick_x/y`: an empty spot in the lower screen where a drag moves the hero.
- `revive = true` spends whatever the game asks for on revive. Leave it off unless that's free.
- Movement is blind (no dodging), so 42 needs a hero strong enough to clear it mostly by standing and shooting.

## 7. Surviving game updates

- **Text instead of pictures.** Any template name can be `text:Some words`: the bot then looks
  for those words with OCR, e.g. `tap "text:Quick Raid"` or
  `stopif "text:Free chances left today: 0"`. Case, spaces and punctuation are ignored.
  `a|text:b` = the picture `a` or the text `b`.
- **Other sizes.** A template not found at its cropped size is tried at other sizes
  (`match_scales`). The size that works is remembered and logged with a hint to recrop.
  Not used inside battles (`match_scales_in_run`), or for `num_*` digit sets.
- **Self-test.** `a2bot selftest` visits every screen in `screens.txt`, saves screenshots to
  `screenshots/selftest/` and reports each marker / `check` template as OK, DROPPED (score
  fell since last time), RESIZED (only matches at another size) or BROKEN. Report in
  `screenshots/selftest/report.txt`. `a2bot selftest fix` also recrops RESIZED templates,
  and BROKEN ones that have their text in `config/template_text.txt`; old pictures go to
  `templates/archero2/_old/`.
- **Scan.** `a2bot scan shot.png` scores every template on a saved screenshot (all sizes) and
  prints the text on it. No phone needed.

Note: automating play is against most games' terms. Habby can flag or ban the account.
