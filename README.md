# Wallpaper Picker

A CardputerZero app for picking the **lock-screen wallpaper** and the **start-up logo** from your own pictures.
Any PNG or JPG works: it's cropped and scaled to fit the screen for you. Works with the stock launcher.

![List with preview](screenshots/listing-1.png) ![Lock and logo set](screenshots/listing-2.png)
![Lock screen](screenshots/listing-3.png)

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
| Enter | use the selected picture as the lock-screen wallpaper (**Stock** = the original, **Random** = see below) |
| L | use the selected picture as the start-up logo (**Stock** = the original) |
| P or Space | full-screen preview, the way the lock screen shows it |
| hold ESC | quit; the launcher restarts once if you changed something |

- **Random**: a different picture from `~/Wallpapers` each time the launcher starts (every boot). With a launcher
  that reads a wallpaper *folder* (see below), it changes on every lock instead.
- Badges show what's in use: **lock** (yellow) and **logo** (blue).
- New or changed pictures are prepared (fitted to 320×150) when the app opens; big photos take a moment each.
  Files it can't read (or over 12.5 MP) are named in the footer and skipped.

## How it works
- **Install** (`postinst`, root, as part of the normal package install): the launcher's own
  `/usr/share/APPLaunch/share/images/lockscreen.png` and `logo_lcd.png` are moved aside with
  `dpkg-divert --package czwall` (kept as `*.czwall-stock`, so launcher updates land there) and replaced by
  symlinks to `/var/lib/czwall/lockscreen.png` and `logo.png`, which belong to the device's user.
  **Uninstalling** (`postrm`) removes the links and puts the originals back.
- **Choosing** a picture writes a fitted PNG into `/var/lib/czwall/` (no root needed) and the launcher shows it
  after it restarts. **Stock** copies the original back.
- **Random**: while it's on, the app writes a per-user drop-in for the launcher's service,
  `~/.config/systemd/user/APPLaunch.service.d/czwall-random.conf`, with
  `ExecStartPre=-/usr/bin/czwall --at-launcher-start`. That copies a different prepared picture into place each
  time the launcher starts (never the same one twice in a row). Choosing anything else deletes the file. The
  leading `-` means it can never stop the launcher from starting.
- **Per-lock Random**: newer launcher source reads `~/.config/APPLaunch/config.json` → `lockscreen_wallpaper`. A
  launcher that accepts a folder there (a local patch, for now) gets the prepared-pictures folder, written as
  `/../../../../../../home/...` because the launcher's LVGL prefixes `/usr/share/APPLaunch/` to every path
  ([launcher#290](https://github.com/CardputerZero/launcher/issues/290)).
- **Images** (`src/model/wallpaper.*`, no LVGL): decoded with [stb_image](https://github.com/nothings/stb) (PNG,
  JPG, BMP, TGA), centre-cropped to the screen's shape, area-averaged down (bilinear up), saved as PNG. Prepared
  copies live in `~/.local/share/czwall/lock/`; the app's own state is `mode.txt`, `wallpaper.txt` and `logo.txt`
  next to it.

## Build
Needs CMake ≥ 3.31, Ninja, the template's apt packages (`build-essential libpng-dev libjpeg-dev libfmt-dev
libsdl2-dev libfreetype-dev zlib1g-dev`) and `crossbuild-essential-arm64`.
```bash
cmake --preset linux-x86-64 && cmake --build --preset linux-x86-64-rel
./build/linux-x86-64/Release/czwall_tests                       # unit tests (temp folder, generated images)
cmake --workflow --preset cp0-cross-package                     # → dist/czwall_<ver>_rev1_arm64.deb
```
Simulator: `CZWALL_HOME`, `CZWALL_SAMPLES`, `CZWALL_SYSTEM_DIR`, `CZWALL_APPLAUNCH_ROOT` (a folder with
`share/images/` laid out like an installed device) and `CZWALL_LAUNCHER_BIN` point it at test folders;
`CZWALL_SIM_SCRIPT="x x enter shot p shot esc"` replays keys and saves screenshots to `~/Pictures/Screenshots`.

## Credits
Sample photos are public domain; sources in [assets/samples/CREDITS.txt](assets/samples/CREDITS.txt).
stb by Sean Barrett (public domain / MIT), nlohmann/json (MIT).
