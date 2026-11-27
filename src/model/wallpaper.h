/*
 * SPDX-License-Identifier: MIT
 *
 * Wallpaper model (no LVGL): where images live, fitting them to the screen, and the launcher setting.
 *
 * The launcher reads ~/.config/APPLaunch/config.json:
 *   { "lockscreen_wallpaper": "<file>" }   official launcher (after 0.6.111): one PNG, read at launcher start
 *   { "lockscreen_wallpaper": "<folder>" } locally patched launcher: a random PNG from the folder on every lock
 *   { "launcher_logo": "<file>" }          locally patched launcher: the start-up logo
 * A missing key means the packaged image. Both launchers only decode PNG, so every pick is converted.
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

    fs::path lock_dir() const { return data / "lock"; }          // fitted 320x150 copy of every picture
    fs::path wallpaper() const { return data / "wallpaper.png"; } // the single chosen wallpaper
    fs::path logo() const { return data / "logo.png"; }           // the chosen start-up logo (320x170)
};

// Real locations; CZWALL_HOME / CZWALL_LAUNCHER_BIN / CZWALL_SAMPLES override them (simulator, tests).
Paths default_paths();

// What the installed launcher can do, found by looking for the setting names inside its binary.
struct LauncherSupport {
    bool wallpaper = false;      // reads "lockscreen_wallpaper" at all
    bool folder_and_logo = false; // the local patch: folders (random per lock) and "launcher_logo"
};
LauncherSupport detect_launcher(const fs::path& launcher_binary);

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

// Rewrites settings this app wrote before 0.1.3 (plain absolute paths) in launcher_path() form.
// Returns true if the file changed.
bool upgrade_settings(const Paths& paths, std::string* error);

// Value of `key` in config.json, or "" when the file, the key or valid JSON is missing.
std::string read_setting(const fs::path& config_json, const char* key);
// Sets `key` to `value`, or removes it when `value` is empty. Keeps every other entry and its order;
// replaces the file atomically. A file that isn't a JSON object is refused (not overwritten).
bool write_setting(const fs::path& config_json, const char* key, const std::string& value, std::string* error);

// ---- high-level actions --------------------------------------------------------------------------------

// What's currently chosen, decoded from the setting.
struct Current {
    enum class Kind { Stock, Single, Random, Other } lock = Kind::Stock;
    std::string lock_source;   // for Single: the picture name it was made from (from data/source.txt)
    bool custom_logo = false;
    std::string logo_source;   // picture name the logo was made from
};
Current read_current(const Paths& paths);

// Each returns false + error on failure; nothing is half-written.
bool choose_single(const Paths& paths, const Picture& pic, std::string* error);
bool choose_random(const Paths& paths, std::string* error);   // needs LauncherSupport::folder_and_logo
bool choose_stock(const Paths& paths, std::string* error);
bool choose_logo(const Paths& paths, const Picture& pic, std::string* error);
bool choose_stock_logo(const Paths& paths, std::string* error);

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
