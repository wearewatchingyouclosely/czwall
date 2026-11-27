/*
 * SPDX-License-Identifier: MIT
 *
 * Wallpaper Picker model (no LVGL): where images live, fitting them to the screen, and handing them to the
 * launcher.
 *
 * Works with the stock launcher: at install, the package diverts the launcher's own
 *   /usr/share/APPLaunch/share/images/lockscreen.png   (lock screen, 320x150, read at launcher start)
 *   /usr/share/APPLaunch/share/images/logo_lcd.png     (start-up logo, 320x170)
 * to *.czwall-stock and puts symlinks there to /var/lib/czwall/{lockscreen,logo}.png, a folder the user owns.
 * Choosing an image writes a fitted PNG there; the launcher shows it after its next start.
 *
 * Random: a per-user launcher-start hook (~/.config/systemd/user/APPLaunch.service.d/czwall-random.conf,
 * ExecStartPre=-/usr/bin/czwall --at-launcher-start), written only while Random is on, copies a different picture
 * into place each time the launcher starts. With the locally patched launcher, which reads a folder from
 * ~/.config/APPLaunch/config.json -> "lockscreen_wallpaper", it changes on every lock instead.
 */

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace model {

namespace fs = std::filesystem;

// Lock-screen panel (below the 20 px status bar) and the full screen used by the start-up logo.
constexpr int kLockWidth = 320;
constexpr int kLockHeight = 150;
constexpr int kLogoWidth = 320;
constexpr int kLogoHeight = 170;
// Refuse sources bigger than this before decoding. Peak memory is ~6-7 bytes per source pixel (decoded copy +
// our RGB copy), so 12.5 MP (a 12 MP phone photo fits) peaks under 90 MB; the device has ~120 MB free.
constexpr uint64_t kMaxSourcePixels = 4096ull * 3072ull;

struct Paths {
    fs::path pictures;        // ~/Wallpapers: the user drops PNG/JPG files here
    fs::path data;            // ~/.local/share/czwall
    fs::path config_json;     // ~/.config/APPLaunch/config.json
    fs::path launcher_binary; // /usr/share/APPLaunch/bin/M5CardputerZero-APPLaunch
    fs::path samples;         // packaged sample images, copied into `pictures` on first run
    fs::path system_dir;      // /var/lib/czwall: what the launcher's images point at (user-owned)
    fs::path launcher_images; // /usr/share/APPLaunch/share/images

    fs::path lock_dir() const { return data / "lock"; }          // fitted 320x150 copy of every picture
    fs::path wallpaper() const { return data / "wallpaper.png"; } // the single chosen wallpaper
    fs::path logo() const { return data / "logo.png"; }           // 0.1.x only: old logo copy (migrated)
    fs::path lock_target() const { return system_dir / "lockscreen.png"; }
    fs::path logo_target() const { return system_dir / "logo.png"; }
    // Per-user drop-in for the launcher's service that runs `czwall --at-launcher-start`; only present while
    // Random is on (without the per-lock folder support). Lives in the user's own systemd config.
    fs::path start_hook() const {
        return config_json.parent_path().parent_path() / "systemd/user/APPLaunch.service.d/czwall-random.conf";
    }
    // The launcher's original images, moved aside at install (or the files themselves if not diverted).
    fs::path stock_lock() const;
    fs::path stock_logo() const;
};

// Real locations; CZWALL_HOME / CZWALL_LAUNCHER_BIN / CZWALL_SAMPLES / CZWALL_SYSTEM_DIR /
// CZWALL_APPLAUNCH_ROOT override them (simulator, tests).
Paths default_paths();

// What the installed launcher can do, found by looking for the setting names inside its binary.
struct LauncherSupport {
    bool wallpaper = false;      // reads "lockscreen_wallpaper" at all
    bool folder_and_logo = false; // the local patch: folders (random per lock) and "launcher_logo"
};
LauncherSupport detect_launcher(const fs::path& launcher_binary);

// True when the install step is in place: the launcher's images are symlinks into system_dir and we can write
// there. Without it nothing can be changed (the package's postinst sets it up).
bool images_hooked(const Paths& paths);

struct Picture {
    std::string name;      // file name, e.g. "aurora.jpg"
    fs::path source;       // ~/Wallpapers/aurora.jpg
    fs::path fitted;       // ~/.local/share/czwall/lock/aurora.png (may not exist yet)
};

// PNG/JPG/JPEG/BMP/TGA files in `pictures`, sorted by name (case-insensitive). Hidden files skipped.
std::vector<Picture> list_pictures(const Paths& paths);

// Creates `pictures` if it doesn't exist and copies the packaged samples into it. Returns true if it did.
bool ensure_pictures_dir(const Paths& paths, std::string* error);

// Brings lock_dir() in line with `pictures`: fits new or changed images, deletes ones whose source is gone.
// `progress(done, total, name)` is called before each conversion. Returns how many failed (see `errors`).
struct SyncResult {
    int converted = 0;
    int removed = 0;
    int failed = 0;
    std::string errors;
};
template <typename F> SyncResult sync_lock_dir(const Paths& paths, const std::vector<Picture>& pictures, F&& progress);
SyncResult sync_lock_dir(const Paths& paths, const std::vector<Picture>& pictures);

// ---- images --------------------------------------------------------------------------------------------

struct Image {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgb;  // width * height * 3
};

// Centre-crops `src` to the target aspect ratio, then scales it to exactly w x h (area average when
// shrinking, bilinear when enlarging). "Cover" fit: no letterboxing.
Image fit_cover(const Image& src, int w, int h);

// Loads any PNG/JPG/BMP/TGA (alpha is flattened onto black). False + error if unreadable or too big.
bool load_image(const fs::path& path, Image& out, std::string* error);
bool save_png(const fs::path& path, const Image& img, std::string* error);  // atomic (temp file + rename)
// load + fit + save in one go.
bool fit_file(const fs::path& src, const fs::path& dst, int w, int h, std::string* error);

// ---- launcher setting ----------------------------------------------------------------------------------

constexpr const char* kWallpaperKey = "lockscreen_wallpaper";
constexpr const char* kLogoKey = "launcher_logo";

// How a path is written into the setting so the launcher can open it. The launcher's LVGL has one file drive,
// rooted at /usr/share/APPLaunch/, and glues that root in front of every path, so a plain /home/pi/x.png
// becomes /usr/share/APPLaunch//home/pi/x.png and fails. Leading "/.." steps climb back out of that root
// (six of them: deeper than it is), and from "/" they are no-ops, so native checks see the real file too.
std::string launcher_path(const fs::path& native);

// Value of `key` in config.json, or "" when the file, the key or valid JSON is missing.
std::string read_setting(const fs::path& config_json, const char* key);
// Sets `key` to `value`, or removes it when `value` is empty. Keeps every other entry and its order;
// replaces the file atomically. A file that isn't a JSON object is refused (not overwritten).
bool write_setting(const fs::path& config_json, const char* key, const std::string& value, std::string* error);

// ---- high-level actions --------------------------------------------------------------------------------

// What's currently chosen (kept in ~/.local/share/czwall: mode.txt, wallpaper.txt, logo.txt).
struct Current {
    enum class Kind { Stock, Single, Random } lock = Kind::Stock;
    std::string lock_source;   // for Single: the picture name it was made from
    bool custom_logo = false;
    std::string logo_source;   // picture name the logo was made from
};
Current read_current(const Paths& paths);

// Each returns false + error on failure; nothing is half-written. All need images_hooked().
bool choose_single(const Paths& paths, const Picture& pic, std::string* error);
// per_lock: the patched launcher re-picks from the folder on every lock (config setting); otherwise a picture
// is copied into place now and again at every launcher start.
bool choose_random(const Paths& paths, bool per_lock, std::string* error);
bool choose_stock(const Paths& paths, std::string* error);
bool choose_logo(const Paths& paths, const Picture& pic, std::string* error);
bool choose_stock_logo(const Paths& paths, std::string* error);

// Copies a random fitted picture (never the previous one when there's a choice) into lock_target().
bool pick_random_now(const Paths& paths, std::string* error);
// The launcher-start hook: re-picks when Random is on. Never fails loudly: returns false only for logging.
bool at_launcher_start(const Paths& paths, std::string* error);

// Moves 0.1.0-0.1.3 state (config-file paths into ~/.local/share/czwall) to the system_dir files.
// Returns true if anything changed (the launcher then needs a restart).
bool migrate_from_config(const Paths& paths, bool per_lock, std::string* error);

// ---- template implementation ---------------------------------------------------------------------------

namespace detail {
bool needs_fit(const Picture& pic);
bool remove_orphans(const Paths& paths, const std::vector<Picture>& pictures, int* removed);
}

template <typename F>
SyncResult sync_lock_dir(const Paths& paths, const std::vector<Picture>& pictures, F&& progress) {
    SyncResult r;
    std::error_code ec;
    fs::create_directories(paths.lock_dir(), ec);
    std::vector<const Picture*> todo;
    for (const auto& p : pictures)
        if (detail::needs_fit(p)) todo.push_back(&p);
    int done = 0;
    for (const auto* p : todo) {
        progress(done++, static_cast<int>(todo.size()), p->name);
        std::string err;
        if (fit_file(p->source, p->fitted, kLockWidth, kLockHeight, &err)) {
            ++r.converted;
        } else {
            ++r.failed;
            if (!r.errors.empty()) r.errors += "; ";
            r.errors += p->name + ": " + err;
        }
    }
    detail::remove_orphans(paths, pictures, &r.removed);
    return r;
}

} // namespace model
