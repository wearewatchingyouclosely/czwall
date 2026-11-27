/*
 * SPDX-License-Identifier: MIT
 */

#include "wallpaper.h"

#include "nlohmann/json.hpp"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_NO_STDIO_DEPRECATION_WARNINGS
#include "stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb/stb_image_write.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <random>
#include <unistd.h>

namespace model {
namespace {

using ojson = nlohmann::ordered_json;

std::string env_or(const char* name, const std::string& fallback) {
    const char* v = std::getenv(name);
    return v && *v ? std::string(v) : fallback;
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool is_image_name(const fs::path& p) {
    const std::string ext = lower(p.extension().string());
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga";
}

bool read_text(const fs::path& path, std::string& out, size_t max_bytes = 64 * 1024) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return out.size() <= max_bytes;
}

// Writes via a temp file in the same folder + rename, so readers never see half a file.
bool write_atomic(const fs::path& path, const std::string& data, std::string* error) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    const fs::path tmp = path.string() + ".czwall-tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out || !out.write(data.data(), static_cast<std::streamsize>(data.size())) || !out.flush()) {
            if (error) *error = "can't write " + tmp.string();
            fs::remove(tmp, ec);
            return false;
        }
    }
    fs::rename(tmp, path, ec);
    if (ec) {
        if (error) *error = "can't replace " + path.string() + ": " + ec.message();
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

std::string read_name_file(const fs::path& path) {
    std::string s;
    if (!read_text(path, s, 4096)) return {};
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    return s;
}

bool same_path(const std::string& a, const fs::path& b) {
    if (a.empty()) return false;
    std::error_code ec;
    if (fs::equivalent(a, b, ec)) return true;
    return fs::path(a).lexically_normal() == b.lexically_normal();
}

// stbi writes through a callback; collect into a string.
void append_to_string(void* ctx, void* data, int size) {
    static_cast<std::string*>(ctx)->append(static_cast<const char*>(data), static_cast<size_t>(size));
}

} // namespace

// ---- paths ---------------------------------------------------------------------------------------------

Paths default_paths() {
    const std::string home = env_or("CZWALL_HOME", env_or("HOME", "/root"));
    Paths p;
    p.pictures = fs::path(home) / "Wallpapers";
    p.data = fs::path(home) / ".local/share/czwall";
    p.config_json = fs::path(home) / ".config/APPLaunch/config.json";
    p.launcher_binary = env_or("CZWALL_LAUNCHER_BIN", "/usr/share/APPLaunch/bin/M5CardputerZero-APPLaunch");
    p.samples = env_or("CZWALL_SAMPLES", "/usr/share/APPLaunch/share/czwall/samples");
    p.system_dir = env_or("CZWALL_SYSTEM_DIR", "/var/lib/czwall");
    p.launcher_images = fs::path(env_or("CZWALL_APPLAUNCH_ROOT", "/usr/share/APPLaunch")) / "share/images";
    return p;
}

LauncherSupport detect_launcher(const fs::path& launcher_binary) {
    // The setting names are string literals in the binary. Scan it in chunks with an overlap so a match
    // across a chunk boundary isn't missed.
    LauncherSupport s;
    std::ifstream in(launcher_binary, std::ios::binary);
    if (!in) return s;
    const std::string a = "lockscreen_wallpaper";
    const std::string b = "launcher_logo";
    const size_t overlap = std::max(a.size(), b.size());
    std::string buf;
    std::vector<char> chunk(1 << 20);
    while (in) {
        in.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        const auto n = static_cast<size_t>(in.gcount());
        if (n == 0) break;
        buf.append(chunk.data(), n);
        if (!s.wallpaper && buf.find(a) != std::string::npos) s.wallpaper = true;
        if (!s.folder_and_logo && buf.find(b) != std::string::npos) s.folder_and_logo = true;
        if (s.wallpaper && s.folder_and_logo) break;
        if (buf.size() > overlap) buf.erase(0, buf.size() - overlap);
    }
    s.folder_and_logo = s.folder_and_logo && s.wallpaper;
    return s;
}

std::vector<Picture> list_pictures(const Paths& paths) {
    std::vector<Picture> out;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(paths.pictures, ec)) {
        const std::string name = e.path().filename().string();
        if (name.empty() || name[0] == '.' || !is_image_name(e.path())) continue;
        std::error_code fec;
        if (!e.is_regular_file(fec)) continue;
        out.push_back({name, e.path(), paths.lock_dir() / (name + ".png")});
    }
    std::sort(out.begin(), out.end(),
              [](const Picture& x, const Picture& y) { return lower(x.name) < lower(y.name); });
    return out;
}

bool ensure_pictures_dir(const Paths& paths, std::string* error) {
    std::error_code ec;
    if (fs::exists(paths.pictures, ec)) return false;
    if (!fs::create_directories(paths.pictures, ec) && ec) {
        if (error) *error = "can't create " + paths.pictures.string() + ": " + ec.message();
        return false;
    }
    for (const auto& e : fs::directory_iterator(paths.samples, ec)) {
        if (!is_image_name(e.path())) continue;
        std::error_code cec;
        fs::copy_file(e.path(), paths.pictures / e.path().filename(), fs::copy_options::skip_existing, cec);
    }
    return true;
}

namespace detail {

bool needs_fit(const Picture& pic) {
    std::error_code ec1, ec2;
    const auto src = fs::last_write_time(pic.source, ec1);
    const auto dst = fs::last_write_time(pic.fitted, ec2);
    return ec1 || ec2 || dst < src;
}

bool remove_orphans(const Paths& paths, const std::vector<Picture>& pictures, int* removed) {
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(paths.lock_dir(), ec)) {
        const std::string name = e.path().filename().string();
        const bool keep = std::any_of(pictures.begin(), pictures.end(),
                                      [&](const Picture& p) { return p.fitted.filename() == name; });
        if (keep) continue;
        std::error_code rec;
        if (fs::remove(e.path(), rec) && removed) ++*removed;
    }
    return true;
}

} // namespace detail

SyncResult sync_lock_dir(const Paths& paths, const std::vector<Picture>& pictures) {
    return sync_lock_dir(paths, pictures, [](int, int, const std::string&) {});
}

// ---- images --------------------------------------------------------------------------------------------

Image fit_cover(const Image& src, int w, int h) {
    Image out;
    if (src.width <= 0 || src.height <= 0 || w <= 0 || h <= 0) return out;
    out.width = w;
    out.height = h;
    out.rgb.assign(static_cast<size_t>(w) * h * 3, 0);

    // Crop window in source pixels: the largest centred rectangle with the target's aspect ratio.
    double cw = src.width, ch = src.height;
    if (cw * h > ch * w) cw = ch * w / h;  // source is wider: crop the sides
    else ch = cw * h / w;                  // source is taller: crop top and bottom
    const double x0 = (src.width - cw) / 2.0;
    const double y0 = (src.height - ch) / 2.0;
    const double sx = cw / w;  // source pixels per output pixel
    const double sy = ch / h;

    auto px = [&](int x, int y, int c) -> double {
        x = std::clamp(x, 0, src.width - 1);
        y = std::clamp(y, 0, src.height - 1);
        return src.rgb[(static_cast<size_t>(y) * src.width + x) * 3 + c];
    };

    for (int oy = 0; oy < h; ++oy) {
        for (int ox = 0; ox < w; ++ox) {
            double acc[3] = {0, 0, 0};
            if (sx >= 1.0 && sy >= 1.0) {
                // Shrinking: average every source pixel the output pixel covers, weighted by overlap.
                const double fx0 = x0 + ox * sx, fx1 = fx0 + sx;
                const double fy0 = y0 + oy * sy, fy1 = fy0 + sy;
                double total = 0;
                for (int y = static_cast<int>(fy0); y < static_cast<int>(std::ceil(fy1)); ++y) {
                    const double wy = std::min<double>(y + 1, fy1) - std::max<double>(y, fy0);
                    if (wy <= 0) continue;
                    for (int x = static_cast<int>(fx0); x < static_cast<int>(std::ceil(fx1)); ++x) {
                        const double wx = std::min<double>(x + 1, fx1) - std::max<double>(x, fx0);
                        if (wx <= 0) continue;
                        const double wgt = wx * wy;
                        for (int c = 0; c < 3; ++c) acc[c] += px(x, y, c) * wgt;
                        total += wgt;
                    }
                }
                for (auto& a : acc) a = total > 0 ? a / total : 0;
            } else {
                // Enlarging (small source): bilinear between pixel centres.
                const double fx = x0 + (ox + 0.5) * sx - 0.5;
                const double fy = y0 + (oy + 0.5) * sy - 0.5;
                const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
                const double tx = fx - ix, ty = fy - iy;
                for (int c = 0; c < 3; ++c) {
                    const double top = px(ix, iy, c) * (1 - tx) + px(ix + 1, iy, c) * tx;
                    const double bot = px(ix, iy + 1, c) * (1 - tx) + px(ix + 1, iy + 1, c) * tx;
                    acc[c] = top * (1 - ty) + bot * ty;
                }
            }
            uint8_t* o = &out.rgb[(static_cast<size_t>(oy) * w + ox) * 3];
            for (int c = 0; c < 3; ++c) o[c] = static_cast<uint8_t>(std::clamp(std::lround(acc[c]), 0L, 255L));
        }
    }
    return out;
}

bool load_image(const fs::path& path, Image& out, std::string* error) {
    int w = 0, h = 0, comp = 0;
    if (!stbi_info(path.c_str(), &w, &h, &comp)) {
        if (error) *error = "not a readable image";
        return false;
    }
    if (w <= 0 || h <= 0 || static_cast<uint64_t>(w) * h > kMaxSourcePixels) {
        if (error) *error = "too large (" + std::to_string(w) + "x" + std::to_string(h) + ")";
        return false;
    }
    // Only images with alpha are decoded as RGBA (to flatten them); everything else straight to RGB.
    const bool alpha = comp == 2 || comp == 4;
    unsigned char* data = stbi_load(path.c_str(), &w, &h, &comp, alpha ? 4 : 3);
    if (!data) {
        if (error) *error = std::string("can't decode: ") + stbi_failure_reason();
        return false;
    }
    out.width = w;
    out.height = h;
    const size_t n = static_cast<size_t>(w) * h;
    if (alpha) {
        out.rgb.resize(n * 3);
        for (size_t i = 0; i < n; ++i) {
            const unsigned a = data[i * 4 + 3];  // transparent areas become black (the lock screen's background)
            for (int c = 0; c < 3; ++c) out.rgb[i * 3 + c] = static_cast<uint8_t>(data[i * 4 + c] * a / 255);
        }
    } else {
        out.rgb.assign(data, data + n * 3);
    }
    stbi_image_free(data);
    return true;
}

bool save_png(const fs::path& path, const Image& img, std::string* error) {
    std::string bytes;
    if (img.width <= 0 || img.height <= 0 ||
        !stbi_write_png_to_func(append_to_string, &bytes, img.width, img.height, 3, img.rgb.data(),
                                img.width * 3)) {
        if (error) *error = "PNG encode failed";
        return false;
    }
    return write_atomic(path, bytes, error);
}

bool fit_file(const fs::path& src, const fs::path& dst, int w, int h, std::string* error) {
    Image in;
    if (!load_image(src, in, error)) return false;
    return save_png(dst, fit_cover(in, w, h), error);
}

// ---- launcher setting ----------------------------------------------------------------------------------

std::string read_setting(const fs::path& config_json, const char* key) {
    std::string text;
    if (!read_text(config_json, text, 16 * 1024) || text.empty()) return {};
    const ojson j = ojson::parse(text, nullptr, false);
    if (!j.is_object() || !j.contains(key) || !j[key].is_string()) return {};
    return j[key].get<std::string>();
}

bool write_setting(const fs::path& config_json, const char* key, const std::string& value, std::string* error) {
    ojson j = ojson::object();
    std::string text;
    std::error_code ec;
    if (fs::exists(config_json, ec)) {
        if (!read_text(config_json, text, 16 * 1024)) {
            if (error) *error = "can't read " + config_json.string();
            return false;
        }
        if (!text.empty()) {
            j = ojson::parse(text, nullptr, false);
            if (!j.is_object()) {
                if (error) *error = config_json.string() + " isn't a JSON object; left untouched";
                return false;
            }
        }
    }
    if (value.empty()) j.erase(key);
    else j[key] = value;
    return write_atomic(config_json, j.dump(2) + "\n", error);
}

std::string launcher_path(const fs::path& native) {
    const std::string p = native.lexically_normal().string();
    return p.empty() || p.front() != '/' ? p : "/../../../../../.." + p;
}

namespace {

bool copy_atomic(const fs::path& from, const fs::path& to, std::string* error) {
    std::string bytes;
    if (!read_text(from, bytes, 64u * 1024 * 1024)) {
        if (error) *error = "can't read " + from.string();
        return false;
    }
    return write_atomic(to, bytes, error);
}

bool set_name(const fs::path& file, const std::string& value, std::string* error) {
    std::error_code ec;
    if (value.empty()) {
        fs::remove(file, ec);
        return true;
    }
    return write_atomic(file, value + "\n", error);
}

// Removes `key` from config.json only if it points at something of ours (a hand-set value is left alone).
bool drop_our_setting(const Paths& paths, const char* key, std::string* error) {
    const std::string v = read_setting(paths.config_json, key);
    if (v.empty()) return true;
    if (!same_path(v, paths.lock_dir()) && !same_path(v, paths.wallpaper()) && !same_path(v, paths.logo()))
        return true;
    return write_setting(paths.config_json, key, "", error);
}

bool set_start_hook(const Paths& paths, bool on, std::string* error) {
    std::error_code ec;
    if (!on) {
        fs::remove(paths.start_hook(), ec);
        return true;
    }
    return write_atomic(paths.start_hook(),
                        "# Written by Wallpaper Picker (czwall) while Random is on; removed when you pick something\n"
                        "# else. Copies a different picture into place each time the launcher starts. The leading\n"
                        "# \"-\" means it can never stop the launcher from starting.\n"
                        "[Service]\nExecStartPre=-/usr/bin/czwall --at-launcher-start\n",
                        error);
}

bool need_hook(const Paths& paths, std::string* error) {
    if (images_hooked(paths)) return true;
    if (error) *error = "Setup incomplete: reinstall the app";
    return false;
}

} // namespace

fs::path Paths::stock_lock() const {
    std::error_code ec;
    const fs::path diverted = launcher_images / "lockscreen.png.czwall-stock";
    return fs::exists(diverted, ec) ? diverted : launcher_images / "lockscreen.png";
}

fs::path Paths::stock_logo() const {
    std::error_code ec;
    const fs::path diverted = launcher_images / "logo_lcd.png.czwall-stock";
    return fs::exists(diverted, ec) ? diverted : launcher_images / "logo_lcd.png";
}

bool images_hooked(const Paths& paths) {
    std::error_code ec;
    auto points_at = [&](const fs::path& link, const fs::path& target) {
        return fs::is_symlink(link, ec) && fs::equivalent(link, target, ec);
    };
    return points_at(paths.launcher_images / "lockscreen.png", paths.lock_target()) &&
           points_at(paths.launcher_images / "logo_lcd.png", paths.logo_target()) &&
           ::access(paths.system_dir.c_str(), W_OK) == 0;
}

Current read_current(const Paths& paths) {
    Current c;
    const std::string mode = read_name_file(paths.data / "mode.txt");
    if (mode == "single") c.lock = Current::Kind::Single;
    else if (mode == "random") c.lock = Current::Kind::Random;
    if (c.lock == Current::Kind::Single) c.lock_source = read_name_file(paths.data / "wallpaper.txt");
    c.logo_source = read_name_file(paths.data / "logo.txt");
    c.custom_logo = !c.logo_source.empty();
    return c;
}

bool choose_single(const Paths& paths, const Picture& pic, std::string* error) {
    if (!need_hook(paths, error)) return false;
    if (!fit_file(pic.source, paths.lock_target(), kLockWidth, kLockHeight, error)) return false;
    return set_name(paths.data / "wallpaper.txt", pic.name, error) &&
           set_name(paths.data / "mode.txt", "single", error) && set_start_hook(paths, false, error) &&
           drop_our_setting(paths, kWallpaperKey, error);
}

bool pick_random_now(const Paths& paths, std::string* error) {
    std::vector<fs::path> pngs;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(paths.lock_dir(), ec))
        if (lower(e.path().extension().string()) == ".png") pngs.push_back(e.path());
    if (pngs.empty()) {
        if (error) *error = "no prepared pictures";
        return false;
    }
    std::sort(pngs.begin(), pngs.end());
    const std::string last = read_name_file(paths.data / "last.txt");
    static std::mt19937 rng{std::random_device{}()};
    fs::path choice = pngs[rng() % pngs.size()];
    while (pngs.size() > 1 && choice.filename().string() == last) choice = pngs[rng() % pngs.size()];
    if (!copy_atomic(choice, paths.lock_target(), error)) return false;
    return set_name(paths.data / "last.txt", choice.filename().string(), error);
}

bool choose_random(const Paths& paths, bool per_lock, std::string* error) {
    if (!need_hook(paths, error)) return false;
    if (!pick_random_now(paths, error)) return false;
    if (!set_name(paths.data / "wallpaper.txt", "", error) || !set_name(paths.data / "mode.txt", "random", error))
        return false;
    // The per-lock folder already changes on every lock; the start hook is for launchers without it.
    if (!set_start_hook(paths, !per_lock, error)) return false;
    return per_lock ? write_setting(paths.config_json, kWallpaperKey, launcher_path(paths.lock_dir()), error)
                    : drop_our_setting(paths, kWallpaperKey, error);
}

bool choose_stock(const Paths& paths, std::string* error) {
    if (!need_hook(paths, error)) return false;
    if (!copy_atomic(paths.stock_lock(), paths.lock_target(), error)) return false;
    return set_name(paths.data / "wallpaper.txt", "", error) && set_name(paths.data / "mode.txt", "stock", error) &&
           set_start_hook(paths, false, error) && drop_our_setting(paths, kWallpaperKey, error);
}

bool choose_logo(const Paths& paths, const Picture& pic, std::string* error) {
    if (!need_hook(paths, error)) return false;
    if (!fit_file(pic.source, paths.logo_target(), kLogoWidth, kLogoHeight, error)) return false;
    return set_name(paths.data / "logo.txt", pic.name, error) && drop_our_setting(paths, kLogoKey, error);
}

bool choose_stock_logo(const Paths& paths, std::string* error) {
    if (!need_hook(paths, error)) return false;
    if (!copy_atomic(paths.stock_logo(), paths.logo_target(), error)) return false;
    return set_name(paths.data / "logo.txt", "", error) && drop_our_setting(paths, kLogoKey, error);
}

bool at_launcher_start(const Paths& paths, std::string* error) {
    if (read_name_file(paths.data / "mode.txt") != "random") return true;
    if (!images_hooked(paths)) {
        if (error) *error = "images not hooked";
        return false;
    }
    return pick_random_now(paths, error);
}

bool migrate_from_config(const Paths& paths, bool per_lock, std::string* error) {
    if (!images_hooked(paths)) return false;
    std::error_code ec;
    if (fs::exists(paths.data / "mode.txt", ec)) return false;  // already on the new scheme
    bool changed = false;
    const std::string lock = read_setting(paths.config_json, kWallpaperKey);
    if (same_path(lock, paths.lock_dir())) {
        if (!choose_random(paths, per_lock, error)) return false;
        changed = true;
    } else if (same_path(lock, paths.wallpaper())) {
        if (!copy_atomic(paths.wallpaper(), paths.lock_target(), error) ||
            !set_name(paths.data / "mode.txt", "single", error) || !drop_our_setting(paths, kWallpaperKey, error))
            return false;
        changed = true;
    } else if (!set_name(paths.data / "mode.txt", "stock", error)) {
        return false;
    }
    if (same_path(read_setting(paths.config_json, kLogoKey), paths.logo())) {
        if (!copy_atomic(paths.logo(), paths.logo_target(), error) || !drop_our_setting(paths, kLogoKey, error))
            return false;
        changed = true;
    }
    return changed;
}

} // namespace model
