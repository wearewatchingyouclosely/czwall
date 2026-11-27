# All Apps

A CardputerZero launcher tile that lists **every** app the launcher knows about, including the ones switched off
in Settings → Launcher. It runs any of them, and shows or hides them on the home carousel.

Built from [CardputerZero/Template](https://github.com/CardputerZero/Template) (`czdev new`, commit `477fa6d`):
LVGL 9.5, C++17, CMake. The template's demo pages were replaced by one list screen.

## Using it
| Key | Does |
|---|---|
| F / X (or Fn+F / Fn+X) | move up / down (wraps) |
| Z / C | page up / down |
| Enter | run the selected app; you come back to the list when it exits |
| Space | show/hide the selected app on the home carousel |
| hold ESC | quit (in a launched app: closes it *and* All Apps, back to home) |

- Labels say where an app comes from: **built-in** (ships with the device: M5Stack's apps like Camera or Music,
  and the launcher's own pages like Calculator or Snake), **store app** (you installed it), **always on**
  (Settings, Store, CLI). **hidden** (orange) = switched off in Settings → Launcher.
- The launcher's own pages (Calculator, Snake, Python, …) can be shown/hidden here but only opened from home;
  **terminal** apps also only run from home (the launcher gives them a terminal page).
- **Store apps can be run but not hidden**: the stock launcher always shows apps installed from the Store and
  ignores their switch. A change to let them be hidden has been proposed in
  [CardputerZero/launcher#289](https://github.com/CardputerZero/launcher/pull/289) (a 👍 there helps); once a launcher release includes it, an All Apps
  update will let you hide them too. The launcher's exact rule is mirrored in `launcher_can_switch()`.
- **Show/hide applies when you quit.** All Apps writes the change at once, and on quit it restarts the launcher so
  it reloads the file. You land on the home screen.

## How it works
- **Catalog** (`src/model/app_catalog.*`, no LVGL): reads `/usr/share/APPLaunch/applications/*.desktop` the way
  the launcher does, plus the launcher's switchable built-ins, and the on/off switches from
  `~/.config/cardputerzero/config.json`. A `.desktop` app's switch key is
  `app_desktop_<file name, non-alphanumerics → _>_<FNV-1a hash of the file name, 8 hex>`
  (same as the launcher's `desktop_app_loader.cpp`); built-ins use `app_Python`, `app_Math`, etc. Missing key = shown.
- **Writing a switch** (`set_app_enabled`): shown = key removed, hidden = `0`. Every other entry is preserved
  (ordered JSON round-trip), the file is replaced atomically, and the first change keeps
  `config.json.allapps-backup`.
- **Why the restart:** the launcher loads that file once and keeps it in memory, rewriting the whole file from
  memory whenever it saves. While All Apps runs, the launcher is blocked waiting for it, so our write is safe. On
  quit, `systemctl --user --no-block restart APPLaunch.service` makes it reload. SIGTERM (the launcher's hold-ESC
  watchdog) also goes through that quit path.
- **Running an app** (`src/platform/app_runner.*`): like the launcher's `ExecBlocking`: LVGL timers off,
  `fork` + `/bin/sh -c <Exec>`, wait, then drop any keys queued meanwhile, redraw, and reload the list. The child
  stays in our process group so the launcher's hold-ESC kill reaches it too.
- **Icons**: from `/usr/share/APPLaunch/share/images`, scaled to 22 px. Images over 256 px get a lettered
  placeholder (one Store app ships a 1254×1254 icon, about 6 MB decoded).

## Build
Needs CMake ≥ 3.31, Ninja, the template's apt packages (`build-essential libpng-dev libjpeg-dev libfmt-dev
libsdl2-dev libfreetype-dev zlib1g-dev`) and `crossbuild-essential-arm64`. On Ubuntu 24.04 `pipx install cmake ninja`
gives a new enough CMake.
```bash
cmake --preset linux-x86-64 && cmake --build --preset linux-x86-64-rel
./build/linux-x86-64/Release/allapps_tests                     # unit tests (fixture = a real device's files)
ALLAPPS_APPLAUNCH_ROOT=$PWD/tests/fixture/APPLaunch ALLAPPS_CONFIG_JSON=/tmp/cfg.json \
  ./build/linux-x86-64/Release/allapps                         # simulator (copy tests/fixture/config.json to /tmp/cfg.json first)
cmake --workflow --preset cp0-cross-package                    # → dist/allapps_<ver>_rev1_arm64.deb
scp dist/allapps_*_arm64.deb cardputer: && ssh -t cardputer 'sudo dpkg -i ~/allapps_*_arm64.deb'
```
The icon is drawn by `tools/make_icon.py`.

## Gotchas met
- The template's key layer only mapped ESC, Left/Right, Z/C and 4–8: Up/Down/Enter/Space/F/X were added in
  `linux_input.cpp`, plus `drain_key_input()` for after a child app.
- Long footer hints wrap and cover the list: the footer is fixed at one line of Montserrat 10.
- The device LVGL config had no image cache, so icons were re-decoded on every redraw: added a 2 MB cache in
  `lv_conf_cm0.h`.
- 0.3.0 offered to hide Store apps (2048): the key was written, the launcher ignored it. Store-installed
  `.desktop` apps are always-on in `desktop_app_loader.cpp`; 0.3.1 copies that rule.
- `systemctl --user restart` run from inside the APPLaunch unit exits 143: systemd stops it along with the unit.
  That's the restart working, not failing.
- Fonts are LVGL's built-in Montserrat, so app names in CJK characters would show as boxes.

## Licence
MIT (template © M5Stack). Bundles [nlohmann/json](https://github.com/nlohmann/json) 3.11.3 (MIT) in `third_party/`.
