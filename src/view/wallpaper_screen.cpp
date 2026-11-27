/*
 * SPDX-License-Identifier: MIT
 */

#include "wallpaper_screen.h"

#include "linux_input.h"
#include "logger.h"
#include "src/misc/cache/instance/lv_image_cache.h"

#include <cstdlib>

namespace view {
namespace {

// Measured from the stock launcher's screens (learn/04_APP_DEV_GUIDE); same set as All Apps.
constexpr uint32_t kBlack = 0x000000;
constexpr uint32_t kTitleYellow = 0xCDAA00;
constexpr uint32_t kSelectGrey = 0x292829;
constexpr uint32_t kTextWhite = 0xFFFFFF;
constexpr uint32_t kTextGrey = 0x9C9D9C;
constexpr uint32_t kOrange = 0xF6A131;
constexpr uint32_t kErrorRed = 0xFF504A;
constexpr uint32_t kLogoCyan = 0x39C5E6;

constexpr int32_t kWidth = 320;
constexpr int32_t kHeight = 170;
constexpr int32_t kTopBar = 20;
constexpr int32_t kFooter = 18;
constexpr int32_t kListWidth = 134;
constexpr int32_t kRowHeight = 22;
constexpr int kPageRows = 5;
// Preview: the 320x150 lock panel at 9/16 scale.
constexpr int32_t kPreviewW = 180;
constexpr int32_t kPreviewH = 84;
constexpr int32_t kPreviewX = kListWidth + 3;

lv_obj_t* plain_obj(lv_obj_t* parent) {
    auto* obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    return obj;
}

lv_obj_t* label(lv_obj_t* parent, const char* text, const lv_font_t* font, uint32_t color) {
    auto* l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    return l;
}

std::string stock_lockscreen() {
    const char* root = std::getenv("CZWALL_APPLAUNCH_ROOT");
    return std::string(root && *root ? root : "/usr/share/APPLaunch") + "/share/images/lockscreen.png";
}

std::string file_src(const std::string& path) { return "A:" + path; }

std::string stem(const std::string& name) {
    const auto dot = name.find_last_of('.');
    return dot != std::string::npos && dot > 0 ? name.substr(0, dot) : name;
}

} // namespace

WallpaperScreen::WallpaperScreen() = default;

WallpaperScreen::~WallpaperScreen() {
    platform::clear_global_key_listener(key_listener, this);
    if (sync_timer_) lv_timer_delete(sync_timer_);
}

void WallpaperScreen::build() {
    paths_ = model::default_paths();
    support_ = model::detect_launcher(paths_.launcher_binary);
    LOG_INFO("launcher {}: wallpaper={} folder+logo={}", paths_.launcher_binary.string(), support_.wallpaper,
             support_.folder_and_logo);

    screen_ = lv_obj_create(nullptr);
    lv_obj_remove_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(kBlack), 0);
    lv_obj_set_style_bg_opa(screen_, LV_OPA_COVER, 0);

    auto* title = label(screen_, "Wallpaper", &lv_font_montserrat_16, kTitleYellow);
    lv_obj_set_pos(title, 6, 1);
    count_label_ = label(screen_, "", &lv_font_montserrat_12, kTextGrey);
    lv_obj_align(count_label_, LV_ALIGN_TOP_RIGHT, -6, 3);

    list_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(list_);
    lv_obj_set_pos(list_, 0, kTopBar);
    lv_obj_set_size(list_, kListWidth, kHeight - kTopBar - kFooter);
    lv_obj_set_flex_flow(list_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollbar_mode(list_, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_set_style_bg_color(list_, lv_color_hex(0x737573), LV_PART_SCROLLBAR);
    lv_obj_set_style_width(list_, 2, LV_PART_SCROLLBAR);

    // Preview frame on the right, with a thin grey outline like the launcher's cards.
    preview_box_ = plain_obj(screen_);
    lv_obj_set_pos(preview_box_, kPreviewX - 1, kTopBar + 3);
    lv_obj_set_size(preview_box_, kPreviewW + 2, kPreviewH + 2);
    lv_obj_set_style_border_color(preview_box_, lv_color_hex(0x414441), 0);
    lv_obj_set_style_border_width(preview_box_, 1, 0);
    lv_obj_set_style_bg_color(preview_box_, lv_color_hex(0x101010), 0);
    lv_obj_set_style_bg_opa(preview_box_, LV_OPA_COVER, 0);
    preview_img_ = lv_image_create(preview_box_);
    lv_obj_set_size(preview_img_, kPreviewW, kPreviewH);
    lv_obj_set_pos(preview_img_, 1, 1);
    lv_image_set_inner_align(preview_img_, LV_IMAGE_ALIGN_TOP_LEFT);
    lv_image_set_pivot(preview_img_, 0, 0);  // scale towards the top-left corner, not the centre
    lv_image_set_scale(preview_img_, 256 * kPreviewW / model::kLockWidth);  // 144 = 9/16
    preview_text_ = label(preview_box_, "", &lv_font_montserrat_12, kTextGrey);
    lv_obj_set_width(preview_text_, kPreviewW - 12);
    lv_obj_set_style_text_align(preview_text_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(preview_text_, LV_LABEL_LONG_WRAP);
    lv_obj_center(preview_text_);

    // What's set now, and what the launcher can do.
    // One line each; values are plain labels cut with "..." (file names can be very long). No recolor here:
    // LVGL's dot truncation and recolor tags don't mix well.
    const int32_t sx = kPreviewX - 1, sy = kTopBar + kPreviewH + 6;
    auto value_label = [&](int32_t y) {
        auto* v = label(screen_, "", &lv_font_montserrat_10, kTextGrey);
        lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
        lv_obj_set_size(v, kPreviewW + 2 - 32, 13);
        lv_obj_set_pos(v, sx + 32, y);
        return v;
    };
    lv_obj_set_pos(label(screen_, "Lock:", &lv_font_montserrat_10, kTitleYellow), sx, sy);
    lock_value_ = value_label(sy);
    logo_title_ = label(screen_, "Logo:", &lv_font_montserrat_10, kLogoCyan);
    lv_obj_set_pos(logo_title_, sx, sy + 13);
    logo_value_ = value_label(sy + 13);
    launcher_note_ = label(screen_, "Your launcher can't show wallpapers yet.", &lv_font_montserrat_10, kOrange);
    lv_label_set_long_mode(launcher_note_, LV_LABEL_LONG_DOT);
    lv_obj_set_size(launcher_note_, kPreviewW + 2, 13);
    lv_obj_set_pos(launcher_note_, sx, sy + 13);

    footer_ = label(screen_, "", &lv_font_montserrat_10, kTextGrey);
    lv_label_set_recolor(footer_, true);
    lv_obj_set_size(footer_, kWidth - 12, 13);
    lv_label_set_long_mode(footer_, LV_LABEL_LONG_DOT);
    lv_obj_align(footer_, LV_ALIGN_BOTTOM_LEFT, 6, -2);

    lv_screen_load(screen_);
    platform::set_global_key_listener(key_listener, this);

    std::string error;
    if (model::ensure_pictures_dir(paths_, &error)) LOG_INFO("created {} with the samples", paths_.pictures.string());
    if (!error.empty()) LOG_WARN("{}", error);
    start_sync();
}

// ---- preparing fitted copies ---------------------------------------------------------------------------

void WallpaperScreen::start_sync() {
    std::string upgrade_error;
    if (model::upgrade_settings(paths_, &upgrade_error)) {
        LOG_INFO("rewrote settings from an older version so the launcher can open them");
        changed_ = true;  // restart on quit so the launcher picks them up
    } else if (!upgrade_error.empty()) {
        LOG_WARN("settings upgrade: {}", upgrade_error);
    }
    pictures_ = model::list_pictures(paths_);
    current_ = model::read_current(paths_);
    rebuild_rows();
    select(current_row());
    std::error_code ec;
    std::filesystem::create_directories(paths_.lock_dir(), ec);
    sync_next_ = 0;
    sync_failed_ = 0;
    sync_errors_.clear();
    sync_timer_ = lv_timer_create(sync_tick, 1, this);
}

void WallpaperScreen::sync_tick(lv_timer_t* timer) {
    auto* self = static_cast<WallpaperScreen*>(lv_timer_get_user_data(timer));
    // Skip pictures that are already up to date, then fit at most one per tick.
    while (self->sync_next_ < self->pictures_.size() &&
           !model::detail::needs_fit(self->pictures_[self->sync_next_]))
        ++self->sync_next_;
    if (self->sync_next_ >= self->pictures_.size()) {
        self->finish_sync();
        return;
    }
    const auto& pic = self->pictures_[self->sync_next_];
    lv_label_set_text_fmt(self->footer_, "Preparing %d/%d: %s", static_cast<int>(self->sync_next_) + 1,
                          static_cast<int>(self->pictures_.size()), pic.name.c_str());
    lv_obj_set_style_text_color(self->footer_, lv_color_hex(kTitleYellow), 0);
    lv_refr_now(nullptr);
    std::string err;
    if (!model::fit_file(pic.source, pic.fitted, model::kLockWidth, model::kLockHeight, &err)) {
        LOG_WARN("{}: {}", pic.name, err);
        ++self->sync_failed_;
        if (self->sync_errors_.empty()) self->sync_errors_ = pic.name + ": " + err;
    }
    lv_image_cache_drop(nullptr);
    ++self->sync_next_;
    if (self->rows_.size() > static_cast<size_t>(self->selected_) &&
        self->rows_[self->selected_].picture == static_cast<int>(self->sync_next_) - 1)
        self->show_preview();
}

void WallpaperScreen::finish_sync() {
    lv_timer_delete(sync_timer_);
    sync_timer_ = nullptr;
    int removed = 0;
    model::detail::remove_orphans(paths_, pictures_, &removed);
    lv_image_cache_drop(nullptr);
    show_preview();
    if (sync_failed_ > 0) {
        show_message(sync_failed_ == 1 ? "Can't use " + sync_errors_
                                       : std::to_string(sync_failed_) + " images can't be used (" + sync_errors_ + ")",
                     kOrange);
    } else {
        show_hint();
    }
    LOG_INFO("{} pictures, {} failed, {} stale copies removed", pictures_.size(), sync_failed_, removed);
}

// Row of the current lock-screen choice, so the list opens on it.
int WallpaperScreen::current_row() const {
    using Kind = model::Current::Kind;
    for (size_t i = 0; i < rows_.size(); ++i) {
        const Row& r = rows_[i];
        if ((r.kind == RowKind::Random && current_.lock == Kind::Random) ||
            (r.kind == RowKind::Stock && current_.lock == Kind::Stock) ||
            (r.kind == RowKind::Picture && current_.lock == Kind::Single &&
             pictures_[r.picture].name == current_.lock_source))
            return static_cast<int>(i);
    }
    return 0;
}

// ---- list ----------------------------------------------------------------------------------------------

void WallpaperScreen::rebuild_rows() {
    lv_obj_clean(list_);
    rows_.clear();
    auto add = [&](RowKind kind, int picture, const std::string& text) {
        Row row{kind, picture};
        row.obj = plain_obj(list_);
        lv_obj_set_size(row.obj, kListWidth, kRowHeight);
        lv_obj_set_style_bg_color(row.obj, lv_color_hex(kSelectGrey), 0);
        lv_obj_set_style_bg_opa(row.obj, LV_OPA_TRANSP, 0);
        const bool special = kind != RowKind::Picture;
        row.name = label(row.obj, text.c_str(), &lv_font_montserrat_12, special ? kTitleYellow : kTextWhite);
        lv_label_set_long_mode(row.name, LV_LABEL_LONG_DOT);
        lv_obj_set_size(row.name, kListWidth - 12, 15);  // fixed height: one line, cut with "..."
        lv_obj_align(row.name, LV_ALIGN_LEFT_MID, 6, 0);
        row.badge = label(row.obj, "", &lv_font_montserrat_10, kTextGrey);
        lv_label_set_recolor(row.badge, true);
        lv_obj_align(row.badge, LV_ALIGN_RIGHT_MID, -5, 0);
        rows_.push_back(row);
    };
    if (support_.folder_and_logo) add(RowKind::Random, -1, "Random");
    add(RowKind::Stock, -1, "Stock");
    for (size_t i = 0; i < pictures_.size(); ++i) add(RowKind::Picture, static_cast<int>(i), stem(pictures_[i].name));
    refresh_badges();
    refresh_status();
}

void WallpaperScreen::refresh_badges() {
    using Kind = model::Current::Kind;
    for (auto& row : rows_) {
        bool lock = false, logo = false;
        switch (row.kind) {
            case RowKind::Random: lock = current_.lock == Kind::Random; break;
            case RowKind::Stock:
                lock = current_.lock == Kind::Stock;
                logo = !current_.custom_logo;
                break;
            case RowKind::Picture: {
                const auto& name = pictures_[row.picture].name;
                lock = current_.lock == Kind::Single && current_.lock_source == name;
                logo = current_.custom_logo && current_.logo_source == name;
                break;
            }
        }
        // Without logo support the stock logo is the only one, so don't badge it.
        if (!support_.folder_and_logo) logo = false;
        std::string text;
        if (lock) text += "#cdaa00 lock#";
        if (logo) text += std::string(text.empty() ? "" : " ") + "#39c5e6 logo#";
        lv_label_set_text(row.badge, text.c_str());
        // Name gets whatever the badge leaves free.
        lv_obj_update_layout(row.badge);
        const int32_t badge_w = text.empty() ? 0 : lv_obj_get_width(row.badge) + 4;
        lv_obj_set_width(row.name, kListWidth - 11 - badge_w);
    }
}

void WallpaperScreen::refresh_status() {
    using Kind = model::Current::Kind;
    std::string lock;
    switch (current_.lock) {
        case Kind::Stock: lock = "stock"; break;
        case Kind::Random: lock = "random"; break;
        case Kind::Single: lock = current_.lock_source.empty() ? "custom" : stem(current_.lock_source); break;
        case Kind::Other: lock = "set by hand"; break;
    }
    lv_label_set_text(lock_value_, lock.c_str());
    const std::string logo = current_.custom_logo
                                 ? (current_.logo_source.empty() ? std::string("custom") : stem(current_.logo_source))
                                 : std::string("stock");
    lv_label_set_text(logo_value_, logo.c_str());
    // Logo line only when the launcher can use one; the warning takes its place when it can't show wallpapers.
    auto show = [](lv_obj_t* o, bool on) { on ? lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN) : lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); };
    show(logo_title_, support_.folder_and_logo);
    show(logo_value_, support_.folder_and_logo);
    show(launcher_note_, !support_.wallpaper);
}

void WallpaperScreen::select(int index) {
    if (rows_.empty()) return;
    const int count = static_cast<int>(rows_.size());
    index = ((index % count) + count) % count;
    if (selected_ >= 0 && selected_ < count) lv_obj_set_style_bg_opa(rows_[selected_].obj, LV_OPA_TRANSP, 0);
    selected_ = index;
    lv_obj_set_style_bg_opa(rows_[selected_].obj, LV_OPA_COVER, 0);
    lv_obj_scroll_to_view(rows_[selected_].obj, LV_ANIM_OFF);
    if (pictures_.empty()) lv_label_set_text(count_label_, "no images");
    else lv_label_set_text_fmt(count_label_, "%d images", static_cast<int>(pictures_.size()));
    show_preview();
}

void WallpaperScreen::move(int delta) {
    const int last = static_cast<int>(rows_.size()) - 1;
    int target = selected_ + delta;
    if (delta > 1 || delta < -1) target = target < 0 ? 0 : (target > last ? last : target);
    select(target);
}

// ---- preview -------------------------------------------------------------------------------------------

void WallpaperScreen::show_preview() {
    if (rows_.empty()) return;
    const Row& row = rows_[selected_];
    std::string path, text;
    switch (row.kind) {
        case RowKind::Random:
            text = pictures_.empty() ? "Add images to\n~/Wallpapers first"
                                     : "A different image from\n~/Wallpapers on every lock";
            break;
        case RowKind::Stock: path = stock_lockscreen(); break;
        case RowKind::Picture: {
            const auto& pic = pictures_[row.picture];
            std::error_code ec;
            if (std::filesystem::exists(pic.fitted, ec) && !model::detail::needs_fit(pic)) path = pic.fitted.string();
            else text = sync_timer_ ? "Preparing..." : "Can't read this image";
            break;
        }
    }
    if (!path.empty()) {
        preview_src_ = file_src(path);
        lv_image_set_src(preview_img_, preview_src_.c_str());
        lv_obj_remove_flag(preview_img_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(preview_text_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(preview_img_, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(preview_text_, text.c_str());
        lv_obj_remove_flag(preview_text_, LV_OBJ_FLAG_HIDDEN);
    }
}

void WallpaperScreen::open_fullscreen() {
    const Row& row = rows_[selected_];
    std::string path;
    if (row.kind == RowKind::Stock) path = stock_lockscreen();
    else if (row.kind == RowKind::Picture && !lv_obj_has_flag(preview_img_, LV_OBJ_FLAG_HIDDEN))
        path = pictures_[row.picture].fitted.string();
    if (path.empty()) return;
    // Same geometry as the lock screen: 20 px bar on top, the 320x150 image below.
    fullscreen_ = plain_obj(screen_);
    lv_obj_set_size(fullscreen_, kWidth, kHeight);
    lv_obj_set_style_bg_color(fullscreen_, lv_color_hex(kBlack), 0);
    lv_obj_set_style_bg_opa(fullscreen_, LV_OPA_COVER, 0);
    full_src_ = file_src(path);
    auto* img = lv_image_create(fullscreen_);
    lv_image_set_src(img, full_src_.c_str());
    lv_obj_set_pos(img, 0, kTopBar);
    auto* hint = label(fullscreen_, "Preview  -  any key to go back", &lv_font_montserrat_10, kTextGrey);
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 4);
}

void WallpaperScreen::close_fullscreen() {
    lv_obj_delete(fullscreen_);
    fullscreen_ = nullptr;
}

// ---- actions -------------------------------------------------------------------------------------------

void WallpaperScreen::choose_lock() {
    const Row& row = rows_[selected_];
    std::string error, done;
    bool ok = false;
    switch (row.kind) {
        case RowKind::Random:
            if (pictures_.empty()) {
                show_message("Add images to ~/Wallpapers first", kOrange);
                return;
            }
            ok = model::choose_random(paths_, &error);
            done = "Lock screen: a random image each time";
            break;
        case RowKind::Stock:
            ok = model::choose_stock(paths_, &error);
            done = "Lock screen: stock wallpaper";
            break;
        case RowKind::Picture: {
            const auto& pic = pictures_[row.picture];
            busy("Setting " + pic.name + "...");
            ok = model::choose_single(paths_, pic, &error);
            done = "Lock screen: " + stem(pic.name);
            break;
        }
    }
    if (!ok) {
        LOG_WARN("lock choice failed: {}", error);
        show_message(error, kErrorRed);
        return;
    }
    changed_ = true;
    current_ = model::read_current(paths_);
    refresh_badges();
    refresh_status();
    show_message(done + (support_.wallpaper ? ": applies when you quit" : " (saved for a launcher update)"),
                 kTitleYellow);
}

void WallpaperScreen::choose_logo() {
    if (!support_.folder_and_logo) {
        show_message("This launcher can't change its start-up logo", kOrange);
        return;
    }
    const Row& row = rows_[selected_];
    std::string error, done;
    bool ok = false;
    switch (row.kind) {
        case RowKind::Random:
            show_message("Pick one image for the logo", kOrange);
            return;
        case RowKind::Stock:
            ok = model::choose_stock_logo(paths_, &error);
            done = "Start-up logo: stock";
            break;
        case RowKind::Picture: {
            const auto& pic = pictures_[row.picture];
            busy("Setting " + pic.name + "...");
            ok = model::choose_logo(paths_, pic, &error);
            done = "Start-up logo: " + stem(pic.name);
            break;
        }
    }
    if (!ok) {
        LOG_WARN("logo choice failed: {}", error);
        show_message(error, kErrorRed);
        return;
    }
    changed_ = true;
    current_ = model::read_current(paths_);
    refresh_badges();
    refresh_status();
    show_message(done + ": shows when you quit", kTitleYellow);
}

void WallpaperScreen::show_hint() {
    lv_label_set_recolor(footer_, true);
    if (support_.folder_and_logo)
        lv_label_set_text(footer_, "#31ce31 Enter# lock  #31ce31 L# logo  #31ce31 P# preview  #31ce31 F/X# move  "
                                   "#31ce31 hold ESC# quit");
    else
        lv_label_set_text(footer_, "#31ce31 Enter# set  #31ce31 P# preview  #31ce31 F/X# move  #31ce31 hold ESC# quit");
    lv_obj_set_style_text_color(footer_, lv_color_hex(kTextGrey), 0);
}

void WallpaperScreen::show_message(const std::string& text, uint32_t color) {
    lv_label_set_recolor(footer_, false);  // plain text (may hold long file names) + "..." cut: no recolor
    lv_label_set_text(footer_, text.c_str());
    lv_obj_set_style_text_color(footer_, lv_color_hex(color), 0);
}

void WallpaperScreen::busy(const std::string& text) {
    show_message(text, kTitleYellow);
    lv_refr_now(nullptr);
}

// ---- keys ----------------------------------------------------------------------------------------------

bool WallpaperScreen::key_listener(uint32_t key, const char*, bool long_pressed, void* user_data) {
    auto* self = static_cast<WallpaperScreen*>(user_data);
    return self && self->handle_key(key, long_pressed);
}

bool WallpaperScreen::handle_key(uint32_t key, bool long_pressed) {
    if (fullscreen_) {
        if (!long_pressed) close_fullscreen();
        return true;
    }
    if (key == LV_KEY_ESC) {
        if (long_pressed) quit_requested_ = true;
        else show_message("Hold ESC to exit", kTitleYellow);
        return true;
    }
    if (long_pressed) return true;
    if (sync_timer_ && (key == LV_KEY_ENTER || key == 'l' || key == 'p')) {
        show_message("Still preparing images...", kTitleYellow);
        return true;
    }
    switch (key) {
        case LV_KEY_UP:
        case 'f': move(-1); return true;
        case LV_KEY_DOWN:
        case 'x': move(1); return true;
        case LV_KEY_LEFT:
        case 'z': move(-kPageRows); return true;
        case LV_KEY_RIGHT:
        case 'c': move(kPageRows); return true;
        case LV_KEY_ENTER: choose_lock(); return true;
        case 'l': choose_logo(); return true;
        case 'p':
        case ' ': open_fullscreen(); return true;
        default: return false;
    }
}

} // namespace view
