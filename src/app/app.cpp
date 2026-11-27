/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 *
 * Trimmed from the CardputerZero Template: display + input setup and the main loop, with the template's
 * demo pages replaced by the wallpaper picker.
 */

#include "app.h"

#include "wallpaper_screen.h"
#include "app_runner.h"
#include "asset_manager.h"

#include <csignal>
#include "linux_input.h"
#include "logger.h"
#include "theme.h"

#if USE_DESKTOP
#include "desktop_simulator_frame.h"
#include "screenshot_service.h"

#include <cstdlib>
#include <sstream>
#include <vector>
#endif

#if !USE_DESKTOP
#if APP_USE_DRM
#include "src/drivers/display/drm/lv_linux_drm.h"
#else
#include "src/drivers/display/fb/lv_linux_fbdev.h"
#endif
#endif

#ifndef APP_FRAMEBUFFER_DEVICE
#define APP_FRAMEBUFFER_DEVICE "/dev/fb0"
#endif
#ifndef APP_DRM_DEVICE
#define APP_DRM_DEVICE "/dev/dri/card0"
#endif
#ifndef APP_DRM_CONNECTOR_ID
#define APP_DRM_CONNECTOR_ID -1
#endif

namespace app {
namespace {

// The launcher's hold-ESC watchdog ends us with SIGTERM; turn that into a normal quit so a pending
// launcher restart (for new wallpaper settings) still happens.
volatile std::sig_atomic_t g_terminate = 0;
void on_terminate(int) { g_terminate = 1; }

// Restarts the launcher so it re-reads config.json. --no-block: systemd stops the whole APPLaunch unit,
// which includes us, so we must not wait for it.
void restart_launcher() {
#if USE_DESKTOP
    LOG_INFO("simulator: would restart the launcher");
#else
    LOG_INFO("restarting the launcher to apply the new images");
    const auto r = platform::run_blocking(
        "export XDG_RUNTIME_DIR=/run/user/$(id -u); systemctl --user daemon-reload; "
        "systemctl --user --no-block restart APPLaunch.service");
    // 143 = systemctl got SIGTERM as systemd stopped the unit it lives in: the restart is under way.
    if (!r.started || (r.exit_code != 0 && r.exit_code != 143))
        LOG_WARN("launcher restart failed (code {}) {}", r.exit_code, r.error);
#endif
}

#if !USE_DESKTOP
lv_display_t* init_device_display() {
#if APP_USE_DRM
    auto* display = lv_linux_drm_create();
    if (!display) return nullptr;
    if (lv_linux_drm_set_file(display, APP_DRM_DEVICE, APP_DRM_CONNECTOR_ID) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }
#else
    auto* display = lv_linux_fbdev_create();
    if (!display) return nullptr;
    if (lv_linux_fbdev_set_file(display, APP_FRAMEBUFFER_DEVICE) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }
#endif
    platform::init_key_input(display);
    return display;
}
#endif

#if USE_DESKTOP
// Simulator only: CZWALL_SIM_SCRIPT="x x enter shot p shot esc" replays keys (one every 400 ms, after the
// images are prepared) and saves a screenshot at each "shot". "esc" is a held ESC, i.e. quit.
struct SimScript {
    std::vector<std::string> steps;
    size_t next = 0;
    view::WallpaperScreen* screen = nullptr;
};

void sim_step(lv_timer_t* t) {
    auto* s = static_cast<SimScript*>(lv_timer_get_user_data(t));
    if (s->screen->busy_preparing()) return;
    if (s->next >= s->steps.size()) return;
    const std::string& k = s->steps[s->next++];
    if (k == "shot") {
        const auto r = platform::screenshot::capture_active_screen();
        LOG_INFO("sim screenshot: {}", r.success ? r.path : r.error);
    } else if (k == "esc") s->screen->press(LV_KEY_ESC, true);
    else if (k == "enter") s->screen->press(LV_KEY_ENTER);
    else if (k.size() == 1) s->screen->press(static_cast<uint32_t>(k[0]));
}
#endif

} // namespace

int Application::run() {
    logger::Logger::init();
    logger::Logger::set_tag("czwall");

    lv_init();
    AssetManager assets;

#if USE_DESKTOP
    DesktopSimulatorFrame simulator_frame(assets);
    auto* display = simulator_frame.display();
#else
    auto* display = init_device_display();
#endif
    if (!display) {
        LOG_ERROR("failed to initialize display");
        return 1;
    }
    view::apply_lvgl_theme(display, true, &lv_font_montserrat_14);

    view::WallpaperScreen screen;
    screen.build();

    LOG_INFO("Wallpaper Picker started at {}x{}", lv_display_get_horizontal_resolution(display),
             lv_display_get_vertical_resolution(display));
#if USE_DESKTOP
    SimScript script;
    if (const char* text = std::getenv("CZWALL_SIM_SCRIPT"); text && *text) {
        std::istringstream in(text);
        for (std::string w; in >> w;) script.steps.push_back(w);
        script.screen = &screen;
        lv_timer_create(sim_step, 400, &script);
    }
#endif
    std::signal(SIGTERM, on_terminate);
    while (!screen.quit_requested() && !g_terminate
#if USE_DESKTOP
           && simulator_frame.process_events()
#endif
    ) {
        lv_timer_handler();
        lv_delay_ms(5);
    }
    if (screen.launcher_restart_needed()) restart_launcher();
    return 0;
}

} // namespace app
