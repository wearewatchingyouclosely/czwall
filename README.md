# Wallpaper

A CardputerZero app for picking the **lock-screen wallpaper** and, with a launcher that supports it, the
**start-up logo**. Any PNG or JPG works: it's cropped and scaled to fit the screen for you.

Built from [CardputerZero/Template](https://github.com/CardputerZero/Template) (`czdev new`, commit `477fa6d`):
LVGL 9.5, C++17, CMake. Shares its trimmed app skeleton with
[All Apps](https://github.com/wearewatchingyouclosely/allapps).

## Using it
Put images in **`~/Wallpapers`** (the app creates it on first run, with four public-domain sample photos). Copy
your own in over SSH (`scp *.jpg cardputer:Wallpapers/`) or from a USB stick.

| Key | Does |
|---|---|
| F / X | move up / down (wraps) |
| Z / C | page up / down |
| Enter | use the selected image as the lock-screen wallpaper (**Stock** = the original one) |
| L | use the selected image as the start-up logo (**Stock** = M5Stack's logo) |
| P or Space | full-screen preview, the way the lock screen shows it |
| hold ESC | quit; the launcher restarts once if you changed something |

- **Random** (top row): a different image from `~/Wallpapers` every time the screen locks.
- Badges show what's in use: **lock** (yellow) and **logo** (blue).
- New or changed images are prepared (fitted to 320×150) when the app opens; big photos take a moment each.
  Files it can't read are listed in the footer and skipped.

## What your launcher supports
The app checks the installed launcher and only offers what it can do:

| Launcher | Lock-screen wallpaper | Random | Start-up logo |
|---|---|---|---|
| applaunch **0.6.111 and older** | no: your choice is saved and used once the launcher is updated | no | no |
| newer official launchers (the setting landed in [`3126011`](https://github.com/CardputerZero/launcher/commit/3126011)) | yes (applied when the launcher restarts) | no | no |
| launcher with the local *user images* patch | yes (re-read at every lock) | yes | yes |

## How it works
- **Setting**: the launcher reads `~/.config/APPLaunch/config.json`:
  `{"lockscreen_wallpaper": "<file or folder>", "launcher_logo": "<file>"}`. A missing key means the stock image.
  The app writes only those two keys, keeps every other entry and its order, replaces the file atomically, and
  refuses to touch a file that isn't a JSON object.
- **Paths in the setting** are written as `/../../../../../../home/pi/...`. The launcher's LVGL has a single file
  drive rooted at `/usr/share/APPLaunch/` and glues that root in front of every path, so a plain `/home/pi/x.png`
  becomes `/usr/share/APPLaunch//home/pi/x.png` and silently fails (stock image on the lock screen, a black
  start-up logo). The leading `/..` steps climb back out of that root and are no-ops from `/`, so the launcher's
  own native checks see the same file. Settings written by 0.1.2 and earlier are rewritten on start.
- **Images** (`src/model/wallpaper.*`, no LVGL): decoded with [stb_image](https://github.com/nothings/stb) (PNG,
  JPG, BMP, TGA; up to 36 MP), centre-cropped to the screen's shape and area-averaged down (bilinear up), saved as
  PNG because that's what the launcher decodes. Fitted copies live in `~/.local/share/czwall/`:
  `lock/` (one per picture, the folder Random points at), `wallpaper.png` (the single choice) and `logo.png`
  (320×170).
- **Launcher detection**: looks for the setting names inside the launcher binary
  (`/usr/share/APPLaunch/bin/M5CardputerZero-APPLaunch`), so it follows launcher updates without a version table.
- **Restart on quit**: like All Apps, `systemctl --user --no-block restart APPLaunch.service`, so the launcher
  picks up the new images. SIGTERM (the launcher's hold-ESC watchdog) goes through the same path.

## Build
Needs CMake ≥ 3.31, Ninja, the template's apt packages (`build-essential libpng-dev libjpeg-dev libfmt-dev
libsdl2-dev libfreetype-dev zlib1g-dev`) and `crossbuild-essential-arm64`.
```bash
cmake --preset linux-x86-64 && cmake --build --preset linux-x86-64-rel
./build/linux-x86-64/Release/czwall_tests                       # unit tests (temp folder, generated images)
CZWALL_HOME=/tmp/czhome CZWALL_SAMPLES=$PWD/assets/samples \
  ./build/linux-x86-64/Release/czwall                           # simulator
cmake --workflow --preset cp0-cross-package                     # → dist/czwall_<ver>_rev1_arm64.deb
```
Simulator extras: `CZWALL_LAUNCHER_BIN=<file>` (a file containing `lockscreen_wallpaper` / `launcher_logo` fakes
a launcher), `CZWALL_APPLAUNCH_ROOT=<dir>` (where `share/images/lockscreen.png` is), and
`CZWALL_SIM_SCRIPT="x x enter shot p shot esc"` (replays keys; `shot` saves a screenshot to
`~/Pictures/Screenshots`).

## Credits
Sample photos are public domain; sources in [assets/samples/CREDITS.txt](assets/samples/CREDITS.txt).
stb by Sean Barrett (public domain / MIT), nlohmann/json (MIT).
