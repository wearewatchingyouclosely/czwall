/*
 * SPDX-License-Identifier: MIT
 *
 * Tests for the wallpaper model. Everything runs in a temporary home folder with generated images and fake
 * launcher binaries, so no fixture files are needed.
 */

#include "wallpaper.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <unistd.h>

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
            ++failures;                                                          \
        }                                                                        \
    } while (0)
#define CHECK_EQ(a, b)                                                           \
    do {                                                                         \
        const auto va = (a);                                                     \
        const auto vb = (b);                                                     \
        if (!(va == vb)) {                                                       \
            std::printf("FAIL %s:%d  %s == %s\n", __FILE__, __LINE__, #a, #b);   \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

namespace fs = std::filesystem;
using namespace model;

static std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
static void spit(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << s;
}

// w x h image: left half red, right half blue, with a 1 px green border.
static Image make_split(int w, int h) {
    Image img{w, h, std::vector<uint8_t>(static_cast<size_t>(w) * h * 3)};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t* p = &img.rgb[(static_cast<size_t>(y) * w + x) * 3];
            const bool border = x == 0 || y == 0 || x == w - 1 || y == h - 1;
            p[0] = border ? 0 : (x < w / 2 ? 255 : 0);
            p[1] = border ? 255 : 0;
            p[2] = border ? 0 : (x < w / 2 ? 0 : 255);
        }
    return img;
}
static const uint8_t* at(const Image& img, int x, int y) {
    return &img.rgb[(static_cast<size_t>(y) * img.width + x) * 3];
}

int main() {
    const fs::path dir = fs::temp_directory_path() / ("czwall_test_" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    setenv("CZWALL_HOME", dir.c_str(), 1);
    setenv("CZWALL_SAMPLES", (dir / "samples").c_str(), 1);
    setenv("CZWALL_LAUNCHER_BIN", (dir / "launcher").c_str(), 1);
    setenv("CZWALL_SYSTEM_DIR", (dir / "var/czwall").c_str(), 1);
    setenv("CZWALL_APPLAUNCH_ROOT", (dir / "applaunch").c_str(), 1);
    const Paths paths = default_paths();
    CHECK_EQ(paths.pictures, dir / "Wallpapers");
    CHECK_EQ(paths.config_json, dir / ".config/APPLaunch/config.json");
    std::string err;

    // ---- fit_cover ---------------------------------------------------------------------------------------
    {
        // Same aspect, 4x shrink: halves stay pure red / blue away from the border and the seam.
        const Image out = fit_cover(make_split(1280, 600), kLockWidth, kLockHeight);
        CHECK_EQ(out.width, 320);
        CHECK_EQ(out.height, 150);
        CHECK_EQ(out.rgb.size(), size_t(320 * 150 * 3));
        CHECK(at(out, 80, 75)[0] == 255 && at(out, 80, 75)[2] == 0);
        CHECK(at(out, 240, 75)[0] == 0 && at(out, 240, 75)[2] == 255);
        // The 1 px border shrinks to a faint green tint on the edge pixels only.
        CHECK(at(out, 0, 75)[1] > 0 && at(out, 0, 75)[1] < 128);
        CHECK_EQ(int(at(out, 5, 75)[1]), 0);
    }
    {
        // Square source -> wide target: top and bottom are cropped, sides kept (border still at x=0).
        const Image out = fit_cover(make_split(1000, 1000), 320, 150);
        CHECK(at(out, 0, 75)[1] > 0);     // left border survives
        CHECK_EQ(int(at(out, 160, 0)[1]), 0);  // top border was cropped away
    }
    {
        // Tall-to-wide the other way: very wide source -> sides cropped, top border survives.
        const Image out = fit_cover(make_split(3000, 300), 320, 150);
        CHECK(at(out, 160, 0)[1] > 0);
        CHECK_EQ(int(at(out, 0, 75)[1]), 0);
    }
    {
        // Enlarging a tiny image still fills the whole frame with the right colours.
        const Image out = fit_cover(make_split(64, 30), 320, 150);
        CHECK_EQ(out.width, 320);
        CHECK(at(out, 80, 75)[0] > 200 && at(out, 240, 75)[2] > 200);
        CHECK(fit_cover(Image{}, 320, 150).rgb.empty());
    }

    // ---- PNG round trip, bad files ------------------------------------------------------------------------
    {
        const fs::path png = dir / "rt.png";
        CHECK(save_png(png, make_split(40, 20), &err));
        Image back;
        CHECK(load_image(png, back, &err));
        CHECK_EQ(back.width, 40);
        CHECK(at(back, 10, 10)[0] == 255 && at(back, 30, 10)[2] == 255);
        spit(dir / "junk.jpg", "not an image");
        CHECK(!load_image(dir / "junk.jpg", back, &err));
        CHECK(!fit_file(dir / "missing.png", dir / "out.png", 320, 150, &err));
        CHECK(!fs::exists(dir / "out.png"));
    }

    // ---- launcher detection -------------------------------------------------------------------------------
    {
        CHECK(!detect_launcher(dir / "launcher").wallpaper);  // missing binary
        spit(dir / "launcher", std::string(3 << 20, 'x') + "lockscreen_wallpaper" + std::string(10, '\0'));
        auto s = detect_launcher(dir / "launcher");
        CHECK(s.wallpaper && !s.folder_and_logo);
        // Straddling the 1 MiB read-chunk boundary is still found.
        spit(dir / "launcher", std::string((1 << 20) - 8, 'x') + "lockscreen_wallpaper..launcher_logo");
        s = detect_launcher(dir / "launcher");
        CHECK(s.wallpaper && s.folder_and_logo);
        spit(dir / "launcher", "stock 0.6.111 has neither");
        s = detect_launcher(dir / "launcher");
        CHECK(!s.wallpaper && !s.folder_and_logo);
    }

    // ---- first run: folder + samples ----------------------------------------------------------------------
    {
        CHECK(save_png(dir / "samples/b-sample.png", make_split(64, 30), &err));
        spit(dir / "samples/README.txt", "credits");
        CHECK(ensure_pictures_dir(paths, &err));
        CHECK(fs::exists(paths.pictures / "b-sample.png"));
        CHECK(!fs::exists(paths.pictures / "README.txt"));
        CHECK(!ensure_pictures_dir(paths, &err));  // second run: already there, nothing copied
    }

    // ---- listing + sync -----------------------------------------------------------------------------------
    {
        CHECK(save_png(paths.pictures / "A-photo.PNG", make_split(800, 600), &err));
        spit(paths.pictures / ".hidden.png", "x");
        spit(paths.pictures / "notes.txt", "x");
        spit(paths.pictures / "broken.jpg", "not a jpeg");
        auto pics = list_pictures(paths);
        CHECK_EQ(pics.size(), size_t(3));
        CHECK_EQ(pics[0].name, std::string("A-photo.PNG"));  // case-insensitive order
        CHECK_EQ(pics[1].name, std::string("b-sample.png"));
        CHECK_EQ(pics[2].name, std::string("broken.jpg"));
        CHECK_EQ(pics[1].fitted, paths.lock_dir() / "b-sample.png.png");

        int calls = 0;
        auto r = sync_lock_dir(paths, pics, [&](int, int total, const std::string&) { ++calls; CHECK_EQ(total, 3); });
        CHECK_EQ(calls, 3);
        CHECK_EQ(r.converted, 2);
        CHECK_EQ(r.failed, 1);
        CHECK(r.errors.find("broken.jpg") != std::string::npos);
        Image fitted;
        CHECK(load_image(pics[0].fitted, fitted, &err));
        CHECK(fitted.width == 320 && fitted.height == 150);

        // Up to date: nothing converted again except the broken one, which is retried.
        r = sync_lock_dir(paths, pics);
        CHECK_EQ(r.converted, 0);
        CHECK_EQ(r.failed, 1);

        // A deleted source takes its fitted copy with it.
        fs::remove(paths.pictures / "broken.jpg");
        fs::remove(paths.pictures / "A-photo.PNG");
        pics = list_pictures(paths);
        r = sync_lock_dir(paths, pics);
        CHECK_EQ(r.removed, 1);
        CHECK(!fs::exists(paths.lock_dir() / "A-photo.PNG.png"));
        CHECK(fs::exists(paths.lock_dir() / "b-sample.png.png"));
    }

    // ---- install hook -------------------------------------------------------------------------------------
    // What the package's postinst leaves behind: stock images moved aside, symlinks into the system folder.
    const fs::path imgs = dir / "applaunch/share/images";
    {
        CHECK(!images_hooked(paths));
        std::string e2;
        CHECK(!choose_stock(paths, &e2));
        CHECK(e2.find("reinstall") != std::string::npos);
        fs::create_directories(imgs);
        fs::create_directories(paths.system_dir);
        CHECK(save_png(imgs / "lockscreen.png.czwall-stock", make_split(320, 150), &err));
        CHECK(save_png(imgs / "logo_lcd.png.czwall-stock", make_split(320, 170), &err));
        fs::copy_file(imgs / "lockscreen.png.czwall-stock", paths.lock_target());
        fs::copy_file(imgs / "logo_lcd.png.czwall-stock", paths.logo_target());
        fs::create_symlink(paths.lock_target(), imgs / "lockscreen.png");
        CHECK(!images_hooked(paths));  // logo link still missing
        fs::create_symlink(paths.logo_target(), imgs / "logo_lcd.png");
        CHECK(images_hooked(paths));
        CHECK_EQ(paths.stock_lock(), imgs / "lockscreen.png.czwall-stock");
    }

    // ---- choices ------------------------------------------------------------------------------------------
    {
        CHECK(read_current(paths).lock == Current::Kind::Stock);
        CHECK(!read_current(paths).custom_logo);
        const auto pics = list_pictures(paths);
        Image img;

        // Single: fitted image lands where the launcher's lockscreen.png points.
        CHECK(choose_single(paths, pics[0], &err));
        auto cur = read_current(paths);
        CHECK(cur.lock == Current::Kind::Single);
        CHECK_EQ(cur.lock_source, std::string("b-sample.png"));
        CHECK(load_image(imgs / "lockscreen.png", img, &err) && img.width == 320 && img.height == 150);
        CHECK(slurp(paths.lock_target()) == slurp(imgs / "lockscreen.png"));
        CHECK(slurp(paths.lock_target()) != slurp(paths.stock_lock()));
        CHECK(read_setting(paths.config_json, kWallpaperKey).empty());  // stock launcher needs no setting

        // Logo.
        CHECK(choose_logo(paths, pics[0], &err));
        cur = read_current(paths);
        CHECK(cur.custom_logo && cur.logo_source == "b-sample.png");
        CHECK(load_image(imgs / "logo_lcd.png", img, &err) && img.width == 320 && img.height == 170);

        // Random, stock launcher: a prepared picture is copied in now and at every launcher start.
        CHECK(!fs::exists(paths.start_hook()));
        CHECK(choose_random(paths, false, &err));
        CHECK(read_current(paths).lock == Current::Kind::Random);
        CHECK(fs::exists(paths.start_hook()));  // per-user drop-in, only while Random is on
        CHECK(slurp(paths.start_hook()).find("ExecStartPre=-/usr/bin/czwall --at-launcher-start") != std::string::npos);
        CHECK_EQ(paths.start_hook(), dir / ".config/systemd/user/APPLaunch.service.d/czwall-random.conf");
        CHECK(slurp(paths.lock_target()) == slurp(pics[0].fitted));  // only one prepared picture
        CHECK(read_setting(paths.config_json, kWallpaperKey).empty());
        // A second picture: the start hook never repeats the previous pick.
        CHECK(save_png(paths.pictures / "c-second.png", make_split(500, 200), &err));
        auto pics2 = list_pictures(paths);
        sync_lock_dir(paths, pics2);
        for (int i = 0; i < 6; ++i) {
            const std::string before = slurp(paths.lock_target());
            CHECK(at_launcher_start(paths, &err));
            CHECK(slurp(paths.lock_target()) != before);
        }
        // Random, patched launcher: also points the per-lock folder setting at the prepared pictures.
        CHECK(choose_random(paths, true, &err));
        CHECK(!fs::exists(paths.start_hook()));  // per-lock folder needs no start hook
        const std::string written = read_setting(paths.config_json, kWallpaperKey);
        CHECK_EQ(written, launcher_path(paths.lock_dir()));
        CHECK(fs::equivalent(written, paths.lock_dir()));
        fs::create_directories(dir / "a/b/c");  // the launcher glues its root in front; must still land here
        CHECK(fs::equivalent(fs::path((dir / "a/b/c").string() + "/" + written), paths.lock_dir()));

        // Back to stock: stock bytes restored, our setting removed, the hook does nothing.
        CHECK(choose_stock(paths, &err));
        CHECK(choose_stock_logo(paths, &err));
        cur = read_current(paths);
        CHECK(cur.lock == Current::Kind::Stock && !cur.custom_logo);
        CHECK(!fs::exists(paths.start_hook()));
        CHECK(slurp(paths.lock_target()) == slurp(paths.stock_lock()));
        CHECK(slurp(paths.logo_target()) == slurp(paths.stock_logo()));
        CHECK(read_setting(paths.config_json, kWallpaperKey).empty());
        const std::string stock_bytes = slurp(paths.lock_target());
        CHECK(at_launcher_start(paths, &err));
        CHECK(slurp(paths.lock_target()) == stock_bytes);
    }

    // ---- migration from 0.1.x (config-file paths) ---------------------------------------------------------
    {
        fs::remove(paths.data / "mode.txt");
        CHECK(save_png(paths.wallpaper(), make_split(320, 150), &err));
        CHECK(save_png(paths.logo(), make_split(320, 170), &err));
        CHECK(write_setting(paths.config_json, kWallpaperKey, launcher_path(paths.lock_dir()), &err));
        CHECK(write_setting(paths.config_json, kLogoKey, paths.logo().string(), &err));
        CHECK(write_setting(paths.config_json, "zeta", "keep me", &err));
        CHECK(migrate_from_config(paths, false, &err));
        CHECK(read_current(paths).lock == Current::Kind::Random);
        CHECK(read_setting(paths.config_json, kWallpaperKey).empty());
        CHECK(read_setting(paths.config_json, kLogoKey).empty());
        CHECK_EQ(read_setting(paths.config_json, "zeta"), std::string("keep me"));
        CHECK(slurp(paths.logo_target()) == slurp(paths.logo()));
        CHECK(!migrate_from_config(paths, false, &err));  // once only

        // A hand-set value that isn't ours is never removed.
        CHECK(write_setting(paths.config_json, kWallpaperKey, "/home/pi/mine.png", &err));
        CHECK(choose_stock(paths, &err));
        CHECK_EQ(read_setting(paths.config_json, kWallpaperKey), std::string("/home/pi/mine.png"));
    }

    // ---- config file handling -----------------------------------------------------------------------------
    {
        // Other keys and their order survive.
        spit(paths.config_json, "{\n  \"zeta\": 1,\n  \"lockscreen_wallpaper\": \"/home/pi/x.png\",\n  \"alpha\": [1, 2]\n}\n");
        CHECK(write_setting(paths.config_json, kLogoKey, "/x", &err));
        const std::string text = slurp(paths.config_json);
        CHECK(text.find("zeta") < text.find("lockscreen_wallpaper"));
        CHECK(text.find("lockscreen_wallpaper") < text.find("alpha"));
        // A file that isn't a JSON object is refused and left exactly as it was.
        spit(paths.config_json, "{not json");
        CHECK(!write_setting(paths.config_json, kLogoKey, "/x", &err));
        CHECK_EQ(slurp(paths.config_json), std::string("{not json"));
        spit(paths.config_json, "[1,2]");
        CHECK(!write_setting(paths.config_json, kLogoKey, "", &err));
        CHECK_EQ(slurp(paths.config_json), std::string("[1,2]"));
        for (const auto& e : fs::directory_iterator(paths.config_json.parent_path()))
            CHECK(e.path().filename().string().find("czwall-tmp") == std::string::npos);
    }

    fs::remove_all(dir);
    std::printf("%s: %d failure(s)\n", failures ? "FAILED" : "OK", failures);
    return failures ? 1 : 0;
}
