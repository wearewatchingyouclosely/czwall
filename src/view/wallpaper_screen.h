/*
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "lvgl.h"
#include "wallpaper.h"

#include <string>
#include <vector>

namespace view {

// One screen: list of choices on the left (Random, Stock, then every picture in ~/Wallpapers), a live
// preview of the selection on the right, key hints in the footer. Styled like the stock launcher.
class WallpaperScreen {
public:
    WallpaperScreen();
    ~WallpaperScreen();
    WallpaperScreen(const WallpaperScreen&) = delete;
    WallpaperScreen& operator=(const WallpaperScreen&) = delete;

    void build();
    bool quit_requested() const { return quit_requested_; }
    // True once a setting was written: the launcher restarts on quit so it shows the new images.
    // (Not when the launcher can't read the setting at all: the choice is only saved for a later launcher.)
    bool launcher_restart_needed() const { return changed_ && support_.wallpaper; }
    // Same as a key press on the device (used by the simulator's scripted runs).
    void press(uint32_t key, bool long_pressed = false) { handle_key(key, long_pressed); }
    bool busy_preparing() const { return sync_timer_ != nullptr; }

private:
    enum class RowKind { Random, Stock, Picture };
    struct Row {
        RowKind kind;
        int picture = -1;  // index into pictures_ for RowKind::Picture
        lv_obj_t* obj = nullptr;
        lv_obj_t* name = nullptr;
        lv_obj_t* badge = nullptr;
    };

    static bool key_listener(uint32_t key, const char* name, bool long_pressed, void* user_data);
    bool handle_key(uint32_t key, bool long_pressed);
    static void sync_tick(lv_timer_t* timer);

    void start_sync();
    void finish_sync();
    void rebuild_rows();
    int current_row() const;
    void refresh_badges();
    void refresh_status();
    void select(int index);
    void move(int delta);
    void show_preview();
    void open_fullscreen();
    void close_fullscreen();
    void choose_lock();
    void choose_logo();
    void show_hint();
    void show_message(const std::string& text, uint32_t color);
    void busy(const std::string& text);  // shows text and draws it now, before a slow step

    model::Paths paths_;
    model::LauncherSupport support_;
    model::Current current_;
    std::vector<model::Picture> pictures_;
    std::vector<Row> rows_;
    int selected_ = 0;
    bool quit_requested_ = false;
    bool changed_ = false;

    // Background preparation of fitted copies, one picture per timer tick so the screen stays live.
    lv_timer_t* sync_timer_ = nullptr;
    size_t sync_next_ = 0;
    int sync_failed_ = 0;
    std::string sync_errors_;

    lv_obj_t* screen_ = nullptr;
    lv_obj_t* count_label_ = nullptr;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* preview_box_ = nullptr;
    lv_obj_t* preview_img_ = nullptr;
    lv_obj_t* preview_text_ = nullptr;
    lv_obj_t* lock_value_ = nullptr;   // "Lock: <name>" (name cut with "...")
    lv_obj_t* logo_title_ = nullptr;
    lv_obj_t* logo_value_ = nullptr;
    lv_obj_t* launcher_note_ = nullptr;
    lv_obj_t* footer_ = nullptr;
    lv_obj_t* fullscreen_ = nullptr;
    std::string preview_src_;  // kept alive: lv_image keeps a pointer to the path string
    std::string full_src_;
};

} // namespace view
