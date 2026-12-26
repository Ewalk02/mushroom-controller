#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "board_config.h"
#include "bsp/display.h"
#include "bsp/esp32_p4_platform.h"
#include "control.h"
#include "crash_log.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "grow.h"
#include "light_cal.h"
#include "fw_version.h"
#include "logger.h"
#include "lvgl.h"
#include "ntfy.h"
#include "ota_mgr.h"
#include "outputs.h"
#include "profiles.h"
#include "sensors.h"
#include "settings.h"
#include "storage.h"
#include "thingspeak.h"
#include "time_mgr.h"
#include "ui_assets.h"
#include "wifi_mgr.h"

static const char *TAG = "ui";

#define COL_BG      0x10160F
#define COL_PANEL   0x1B2618
#define COL_ACCENT  0x3E7A3A
#define COL_TEXT    0xF2F5F8
#define COL_MUTED   0xB7C0CC
#define COL_FAULT   0xC62828
#define COL_GLASS   0x07140C
#define COL_LINE    0x2F5A32
#define COL_ON      0x3DDC6A
#define COL_GOLD    0xE0C04A
#define COL_TEAL    0x4FD2C8

typedef enum {
    PAGE_HOME = 0,
    PAGE_GROW,
    PAGE_HIST,
    PAGE_CTRL,
    PAGE_SET,
} ui_page_t;

static lv_obj_t *s_root;
static lv_obj_t *s_bg;
static lv_obj_t *s_nav;
static lv_obj_t *s_nav_btn[5];
static lv_obj_t *s_body;
static bool s_ready;
static bool s_home_active;
static bool s_ctrl_active;
static lv_obj_t *s_ctrl_tile[OUTPUT_COUNT];
static lv_obj_t *s_ctrl_state[OUTPUT_COUNT];
static lv_obj_t *s_ctrl_note[OUTPUT_COUNT];
static ui_page_t s_page;
static int s_profile_index;
static bool s_grow_detail;
static bool s_grow_edit;
static bool s_settings_restore;
static bool s_settings_restore_list;
static bool s_settings_light_cal;
static bool s_grow_backup;
static int s_restore_index;
static int s_restore_backup;
static lv_obj_t *s_backup_name;
static lv_obj_t *s_cal_live;
static lv_obj_t *s_cal_scale;
static int s_cal_edit_scale;
static bool s_hist_detail;
static char s_hist_id[24];
static char s_hist_ids[LOGGER_SESSION_MAX][24];
static char s_hist_status[96];
static char s_fw_status_seen[96];
static bool s_settings_fw;
static bool s_settings_fw_notes;
static bool s_settings_crash;
static bool s_settings_thingspeak;
static bool s_settings_ntfy;
static lv_obj_t *s_ts_status;
static lv_obj_t *s_ts_channel;
static lv_obj_t *s_ts_key;
static char s_ts_channel_edit[THINGSPEAK_CHANNEL_MAX];
static char s_ts_key_edit[THINGSPEAK_KEY_MAX];
static bool s_ts_enable_after_save;
static char s_ts_seen[256];
static lv_obj_t *s_ntfy_status;
static lv_obj_t *s_ntfy_topic;
static lv_obj_t *s_ntfy_token;
static char s_ntfy_topic_edit[NTFY_TOPIC_MAX];
static char s_ntfy_token_edit[NTFY_TOKEN_MAX];
static bool s_ntfy_enable_after_save;
static int s_ntfy_repeat_edit;
static char s_ntfy_seen[256];
static bool s_ota_prompt;
static bool s_ota_grow_confirm;
static bool s_ota_progress;
static bool s_ota_from_sd;
static lv_obj_t *s_ota_overlay;
static lv_obj_t *s_ota_progress_lab;
static lv_obj_t *s_ota_progress_bar;
static lv_obj_t *s_ota_progress_pct;
static lv_obj_t *s_confirm_overlay;
static lv_obj_t *s_dew_overlay;
static lv_obj_t *s_dew_msg;
static int64_t s_dew_low_since_us;
static int64_t s_dew_dismissed_us;
static int64_t s_dew_refresh_us;
static lv_obj_t *s_mister_overlay;
static int64_t s_mister_on_since_us;
static bool s_mister_warning_dismissed;
static lv_obj_t *s_confirm_btn;
static lv_timer_t *s_confirm_arm_timer;
static int s_confirm_action;
static int s_confirm_index;
static bool s_nav_before_kb;
static profile_t s_edit_profile;
static lv_obj_t *s_edit_name;
static lv_obj_t *s_edit_sci;
static lv_obj_t *s_edit_cat;
static lv_obj_t *s_edit_notes;
static char s_pass[65];
static char s_ssid[33];
static lv_obj_t *s_pass_ta;
static lv_obj_t *s_kb;
static lv_obj_t *s_kb_fit;
static int32_t s_kb_fit_h;
static bool s_kb_fit_saved;
static lv_obj_t *s_kb_moved;
static int32_t s_kb_moved_y;
static int32_t s_kb_body_pad;
static bool s_kb_body_padded;
static bool s_setup_from_settings;
static wifi_scan_item_t s_scan[WIFI_SCAN_MAX];
static int s_scan_count;
static bool s_connecting;
static int64_t s_connect_started_us;
static lv_obj_t *s_connect_label;
static bool s_splash_active;
static int64_t s_splash_started_us;
static lv_obj_t *s_splash_bar;
static lv_obj_t *s_splash_label;

static lv_obj_t *s_clock;
static lv_obj_t *s_date;
static lv_obj_t *s_wifi;
static lv_obj_t *s_sd;
static lv_obj_t *s_species_img;
static lv_obj_t *s_species_name;
static lv_obj_t *s_species_sci;
static lv_obj_t *s_species_meta;
static lv_obj_t *s_stage_pill;
static lv_obj_t *s_hum_card;
static lv_obj_t *s_hum_arc;
static lv_obj_t *s_hum_val;
static lv_obj_t *s_hum_tgt;
static lv_obj_t *s_tmp_card;
static lv_obj_t *s_tmp_arc;
static lv_obj_t *s_tmp_val;
static lv_obj_t *s_tmp_tgt;
static lv_obj_t *s_lux_card;
static lv_obj_t *s_lux_arc;
static lv_obj_t *s_lux_val;
static lv_timer_t *s_alert_flash_timer;
static bool s_alert_flash_on;
static bool s_hum_alert;
static bool s_tmp_alert;
static bool s_lux_alert;
static lv_obj_t *s_eq_card[4];
static lv_obj_t *s_eq_state[4];
static lv_obj_t *s_eq_note[4];
static lv_obj_t *s_prog_title;
static lv_obj_t *s_prog_seg[3];
static lv_obj_t *s_prog_lab[3];
static lv_obj_t *s_event_val[3];
static lv_obj_t *s_sys_val[5];
static lv_obj_t *s_pause_lab;
static lv_obj_t *s_pause_icon;

enum {
    CONFIRM_NONE = 0,
    CONFIRM_FACTORY,
    CONFIRM_BACKUP,
    CONFIRM_CIRC2,
    CONFIRM_RESTORE,
    CONFIRM_SKIP,
    CONFIRM_AUTOCHECK,
    CONFIRM_REMIND,
    CONFIRM_INSTALL,
    CONFIRM_INSTALL_SD,
    CONFIRM_DELETE_PROFILE,
    CONFIRM_RESTORE_BACKUP,
    CONFIRM_LIGHT_CAL,
    CONFIRM_LIGHT_RESET,
    CONFIRM_TS_SAVE,
    CONFIRM_TS_ENABLE,
    CONFIRM_TS_DISABLE,
    CONFIRM_TS_CLEAR,
    CONFIRM_TS_SEND,
    CONFIRM_NTFY_SAVE,
    CONFIRM_NTFY_ENABLE,
    CONFIRM_NTFY_DISABLE,
    CONFIRM_NTFY_CLEAR,
    CONFIRM_NTFY_TEST,
    CONFIRM_NTFY_ALL_ON,
    CONFIRM_NTFY_ALL_OFF,
    CONFIRM_NTFY_ALERT,
    CONFIRM_NTFY_REPEAT,
    CONFIRM_PAUSE,
    CONFIRM_RESUME,
    CONFIRM_STOP,
};

static void show_home(void);
static void show_grow(void);
static void show_grow_backup(void);
static void open_backup(lv_event_t *e);
static void show_manual(void);
static void show_settings(void);
static void show_setup(void);
static void show_history(void);
static void hide_ota_overlay(void);
static void show_ota_prompt(void);
static void show_ota_notes(bool from_prompt);
static void show_firmware_settings(void);
static void hide_confirm_overlay(void);
static void show_confirm_overlay(int action, int index, const char *title, const char *message);
static void hide_dew_overlay(void);
static void check_dew_point_warning(void);
static void check_mister_current_warning(void);
static void request_install_update(void);
static void request_delete_profile(lv_event_t *e);
static lv_obj_t *settings_btn(lv_obj_t *parent, const char *text, lv_event_cb_t cb, void *user, uint32_t bg);
static void restore_keyboard_fit(void);
static void format_local_hm(char *out, size_t len, int minutes);

static void stop_alert_flash(void)
{
    if (s_alert_flash_timer) {
        lv_timer_delete(s_alert_flash_timer);
        s_alert_flash_timer = NULL;
    }
    s_alert_flash_on = true;
    s_hum_alert = false;
    s_tmp_alert = false;
    s_lux_alert = false;
}

static void clear_home_refs(void)
{
    stop_alert_flash();
    s_home_active = false;
    s_ctrl_active = false;
    s_clock = NULL;
    s_date = NULL;
    s_wifi = NULL;
    s_sd = NULL;
    s_species_img = NULL;
    s_species_name = NULL;
    s_species_sci = NULL;
    s_species_meta = NULL;
    s_stage_pill = NULL;
    s_hum_card = NULL;
    s_hum_arc = NULL;
    s_hum_val = NULL;
    s_hum_tgt = NULL;
    s_tmp_card = NULL;
    s_tmp_arc = NULL;
    s_tmp_val = NULL;
    s_tmp_tgt = NULL;
    s_lux_card = NULL;
    s_lux_arc = NULL;
    s_lux_val = NULL;
    memset(s_eq_card, 0, sizeof(s_eq_card));
    memset(s_eq_state, 0, sizeof(s_eq_state));
    memset(s_eq_note, 0, sizeof(s_eq_note));
    s_prog_title = NULL;
    memset(s_prog_seg, 0, sizeof(s_prog_seg));
    memset(s_prog_lab, 0, sizeof(s_prog_lab));
    memset(s_event_val, 0, sizeof(s_event_val));
    memset(s_sys_val, 0, sizeof(s_sys_val));
    s_pause_lab = NULL;
    s_pause_icon = NULL;
    memset(s_ctrl_tile, 0, sizeof(s_ctrl_tile));
    memset(s_ctrl_state, 0, sizeof(s_ctrl_state));
    memset(s_ctrl_note, 0, sizeof(s_ctrl_note));
}

static void leave_settings_views(void)
{
    s_settings_restore = false;
    s_settings_restore_list = false;
    s_settings_light_cal = false;
    s_settings_fw = false;
    s_settings_fw_notes = false;
    s_settings_crash = false;
    s_settings_thingspeak = false;
    s_settings_ntfy = false;
    s_cal_live = NULL;
    s_cal_scale = NULL;
    s_ts_status = NULL;
    s_ts_channel = NULL;
    s_ts_key = NULL;
    s_ts_seen[0] = '\0';
    s_ntfy_status = NULL;
    s_ntfy_topic = NULL;
    s_ntfy_token = NULL;
    s_ntfy_seen[0] = '\0';
}

static void clear_body(void)
{
    clear_home_refs();
    s_connect_label = NULL;
    s_ota_progress_lab = NULL;
    s_ota_progress_bar = NULL;
    s_ota_progress_pct = NULL;
    s_cal_live = NULL;
    s_cal_scale = NULL;
    s_ts_status = NULL;
    s_ts_channel = NULL;
    s_ts_key = NULL;
    s_backup_name = NULL;
    hide_confirm_overlay();
    restore_keyboard_fit();
    if (s_body) {
        lv_obj_clean(s_body);
    }
    if (s_kb) {
        lv_keyboard_set_textarea(s_kb, NULL);
        lv_obj_add_flag(s_kb, LV_OBJ_FLAG_HIDDEN);
    }
}

static lv_obj_t *add_label(lv_obj_t *parent, const char *text, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(label, lv_pct(100));
    return label;
}

static void keep_button_color(lv_obj_t *btn)
{
    /* LVGL's default theme washes disabled buttons toward grey. Keep the
     * resting color until the user actually presses the button. */
    lv_obj_set_style_recolor_opa(btn, LV_OPA_TRANSP, LV_STATE_DISABLED);
}

static lv_obj_t *add_btn(lv_obj_t *parent, const char *text, lv_event_cb_t cb, void *user)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_height(btn, 40);
    lv_obj_set_style_bg_color(btn, lv_color_hex(COL_ACCENT), 0);
    keep_button_color(btn);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, text);
    lv_obj_center(label);
    return btn;
}

static void nav_home(lv_event_t *e)
{
    (void)e;
    leave_settings_views();
    show_home();
}
static void nav_grow(lv_event_t *e)
{
    (void)e;
    leave_settings_views();
    s_grow_detail = false;
    s_grow_edit = false;
    s_grow_backup = false;
    show_grow();
}
static void nav_hist(lv_event_t *e)
{
    (void)e;
    leave_settings_views();
    s_hist_detail = false;
    s_hist_id[0] = '\0';
    show_history();
}
static void nav_man(lv_event_t *e)
{
    (void)e;
    leave_settings_views();
    show_manual();
}
static void nav_set(lv_event_t *e)
{
    (void)e;
    leave_settings_views();
    show_settings();
}

static void highlight_nav(ui_page_t page)
{
    s_page = page;
    for (int i = 0; i < 5; i++) {
        if (s_nav_btn[i] == NULL) {
            continue;
        }
        const bool on = (int)page == i;
        lv_obj_set_style_bg_opa(s_nav_btn[i], on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(s_nav_btn[i], lv_color_hex(on ? 0x1F6B32 : 0x000000), 0);
        lv_obj_t *label = lv_obj_get_child(s_nav_btn[i], 0);
        if (label) {
            lv_obj_set_style_text_color(label, lv_color_hex(on ? 0xF4FFF4 : 0xC5D0C4), 0);
        }
    }
}

static lv_obj_t *make_nav_btn(const char *icon, const char *text, lv_event_cb_t cb)
{
    lv_obj_t *btn = lv_button_create(s_nav);
    lv_obj_set_flex_grow(btn, 1);
    lv_obj_set_height(btn, 46);
    lv_obj_set_style_radius(btn, 12, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_border_width(btn, 0, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text_fmt(label, "%s\n%s", icon, text);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_12, 0);
    lv_obj_center(label);
    return btn;
}

static void add_nav(void)
{
    s_nav = lv_obj_create(s_root);
    lv_obj_set_size(s_nav, lv_pct(100), 54);
    lv_obj_set_style_bg_color(s_nav, lv_color_hex(0x08110A), 0);
    lv_obj_set_style_bg_opa(s_nav, LV_OPA_90, 0);
    lv_obj_set_style_border_width(s_nav, 0, 0);
    lv_obj_set_style_radius(s_nav, 0, 0);
    lv_obj_set_flex_flow(s_nav, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_all(s_nav, 4, 0);
    lv_obj_set_style_pad_column(s_nav, 6, 0);
    lv_obj_clear_flag(s_nav, LV_OBJ_FLAG_SCROLLABLE);
    s_nav_btn[0] = make_nav_btn(LV_SYMBOL_HOME, "Home", nav_home);
    s_nav_btn[1] = make_nav_btn(LV_SYMBOL_TINT, "Grow", nav_grow);
    s_nav_btn[2] = make_nav_btn(LV_SYMBOL_LIST, "History", nav_hist);
    s_nav_btn[3] = make_nav_btn(LV_SYMBOL_EDIT, "Controls", nav_man);
    s_nav_btn[4] = make_nav_btn(LV_SYMBOL_SETTINGS, "Settings", nav_set);
}

static void set_nav_visible(bool visible)
{
    if (s_nav == NULL) {
        return;
    }
    if (visible) {
        lv_obj_clear_flag(s_nav, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_nav, LV_OBJ_FLAG_HIDDEN);
    }
}

static void use_plain_screen(ui_page_t page)
{
    control_set_manual(page == PAGE_CTRL);
    s_connecting = false;
    set_nav_visible(true);
    highlight_nav(page);
    clear_body();
    if (s_bg) {
        lv_obj_add_flag(s_bg, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(s_body, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_body, lv_color_hex(COL_BG), 0);
    lv_obj_set_layout(s_body, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(s_body, 8, 0);
    lv_obj_set_style_pad_row(s_body, 6, 0);
    lv_obj_set_scroll_dir(s_body, LV_DIR_VER);
}

static void use_forest_screen(ui_page_t page)
{
    control_set_manual(false);
    s_connecting = false;
    set_nav_visible(true);
    highlight_nav(page);
    clear_body();
    if (s_bg) {
        lv_obj_clear_flag(s_bg, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_style_bg_opa(s_root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(s_body, LV_OPA_TRANSP, 0);
    lv_obj_set_layout(s_body, LV_LAYOUT_NONE);
    lv_obj_set_style_pad_all(s_body, 0, 0);
    lv_obj_clear_flag(s_body, LV_OBJ_FLAG_SCROLLABLE);
}

static lv_obj_t *glass_card(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_pos(card, x, y);
    lv_obj_set_size(card, w, h);
    lv_obj_set_style_bg_color(card, lv_color_hex(COL_GLASS), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_80, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_pad_all(card, 8, 0);
    lv_obj_set_style_shadow_width(card, 0, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_clip_corner(card, true, 0);
    return card;
}

static lv_obj_t *place_photo(lv_obj_t *parent, const lv_image_dsc_t *src, int size, int radius)
{
    lv_obj_t *img = lv_image_create(parent);
    lv_image_set_src(img, src);
    lv_obj_set_size(img, size, size);
    lv_image_set_inner_align(img, LV_IMAGE_ALIGN_COVER);
    lv_obj_set_style_radius(img, radius, 0);
    lv_obj_set_style_clip_corner(img, true, 0);
    lv_obj_clear_flag(img, LV_OBJ_FLAG_CLICKABLE);
    return img;
}

static lv_obj_t *plain_label(lv_obj_t *parent, const char *text, uint32_t color, const lv_font_t *font)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    if (font) {
        lv_obj_set_style_text_font(label, font, 0);
    }
    return label;
}

static lv_obj_t *make_arc(lv_obj_t *parent, uint32_t color)
{
    lv_obj_t *arc = lv_arc_create(parent);
    lv_obj_set_size(arc, 72, 72);
    lv_arc_set_rotation(arc, 135);
    lv_arc_set_bg_angles(arc, 0, 270);
    lv_arc_set_range(arc, 0, 100);
    lv_arc_set_value(arc, 0);
    lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
    lv_obj_clear_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(arc, 7, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 7, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(0x1C3320), LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, lv_color_hex(color), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, 0);
    return arc;
}

static void format_clock_pair(char *clock, size_t clock_len, char *date, size_t date_len)
{
    if (!time_mgr_valid()) {
        snprintf(clock, clock_len, "--:--");
        snprintf(date, date_len, "Clock not synced");
        return;
    }
    const time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    strftime(clock, clock_len, "%I:%M %p", &tm_now);
    if (clock[0] == '0') {
        memmove(clock, clock + 1, strlen(clock));
    }
    strftime(date, date_len, "%a, %b %d, %Y", &tm_now);
}

static void format_countdown(int seconds, bool active_now, char *out, size_t len)
{
    if (active_now) {
        snprintf(out, len, "now");
        return;
    }
    if (seconds < 0) {
        snprintf(out, len, "--");
        return;
    }
    snprintf(out, len, "in %d min %02d s", seconds / 60, seconds % 60);
}

static int grow_day_number(const grow_session_t *grow)
{
    if (grow->run == GROW_IDLE || !grow->start_clock_valid || !time_mgr_valid()) {
        return 0;
    }
    const time_t now = time(NULL);
    if (now < (time_t)grow->start_epoch) {
        return 1;
    }
    return (int)((now - (time_t)grow->start_epoch) / 86400) + 1;
}

static void set_tile_alert(lv_obj_t *card, bool alert)
{
    if (card == NULL) {
        return;
    }
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_outline_pad(card, 0, 0);
    if (alert && s_alert_flash_on) {
        lv_obj_set_style_border_color(card, lv_color_hex(COL_GOLD), 0);
        lv_obj_set_style_outline_width(card, 2, 0);
        lv_obj_set_style_outline_color(card, lv_color_hex(COL_GOLD), 0);
        lv_obj_set_style_outline_opa(card, LV_OPA_COVER, 0);
        return;
    }
    lv_obj_set_style_border_color(card, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_outline_width(card, 0, 0);
    lv_obj_set_style_outline_opa(card, LV_OPA_TRANSP, 0);
}

static void apply_tile_alerts(void)
{
    set_tile_alert(s_hum_card, s_hum_alert);
    set_tile_alert(s_tmp_card, s_tmp_alert);
    set_tile_alert(s_lux_card, s_lux_alert);
}

static void alert_flash_tick(lv_timer_t *timer)
{
    (void)timer;
    if (!s_home_active) {
        return;
    }
    s_alert_flash_on = !s_alert_flash_on;
    apply_tile_alerts();
}

static void start_alert_flash(void)
{
    s_alert_flash_on = true;
    if (s_alert_flash_timer == NULL) {
        s_alert_flash_timer = lv_timer_create(alert_flash_tick, 500, NULL);
    } else {
        lv_timer_set_period(s_alert_flash_timer, 500);
        lv_timer_reset(s_alert_flash_timer);
    }
}

static void environment_status(char *out, size_t len, uint32_t *color,
                              const sensor_reading_t *sensors, const settings_t *settings,
                              const grow_session_t *grow, const control_status_t *control)
{
    if (control->fault[0]) {
        snprintf(out, len, "%s", control->fault);
        *color = COL_FAULT;
        return;
    }
    if (!sensors->sht_valid) {
        snprintf(out, len, "No sensor");
        *color = COL_GOLD;
        return;
    }
    if (sensors->humidity_rh < (float)settings->rh_low) {
        snprintf(out, len, "RH low");
        *color = COL_GOLD;
        return;
    }
    if (sensors->humidity_rh > (float)settings->rh_high) {
        snprintf(out, len, "RH high");
        *color = COL_GOLD;
        return;
    }
    if (grow->run != GROW_IDLE) {
        const float temp_f = sensors_c_to_f(sensors->temperature_c);
        if (temp_f < (float)grow->profile.temp_low_f) {
            snprintf(out, len, "Temp low");
            *color = COL_GOLD;
            return;
        }
        if (temp_f > (float)grow->profile.temp_high_f) {
            snprintf(out, len, "Temp high");
            *color = COL_GOLD;
            return;
        }
    }
    snprintf(out, len, "Normal");
    *color = COL_ON;
}

static void led_event_text(char *out, size_t len)
{
    const settings_t settings = settings_get();
    const int now = time_mgr_minutes_now();
    if (now < 0) {
        snprintf(out, len, "clock needed");
        return;
    }
    const int on = settings.led_on_min;
    const int off = settings.led_off_min;
    const bool lit = (on < off) ? (now >= on && now < off) : (now >= on || now < off);
    const int target = lit ? off : on;
    int hour = (target / 60) % 24;
    const int minute = target % 60;
    const char *ampm = hour >= 12 ? "PM" : "AM";
    int hour12 = hour % 12;
    if (hour12 == 0) {
        hour12 = 12;
    }
    snprintf(out, len, "%s %d:%02d %s", lit ? "Until" : "On at", hour12, minute, ampm);
}

static void refresh_home(void)
{
    if (!s_home_active || s_hum_val == NULL) {
        return;
    }

    sensor_reading_t sensors;
    output_status_t outputs;
    sensors_get(&sensors);
    outputs_get_status(&outputs);
    const grow_session_t grow = grow_get();
    const control_status_t control = control_get();
    const settings_t settings = settings_get();

    char clock[16];
    char date[28];
    format_clock_pair(clock, sizeof(clock), date, sizeof(date));
    lv_label_set_text(s_clock, clock);
    lv_label_set_text(s_date, date);

    if (wifi_mgr_connected()) {
        lv_label_set_text(s_wifi, LV_SYMBOL_WIFI "  Wi-Fi");
        lv_obj_set_style_text_color(s_wifi, lv_color_hex(COL_ON), 0);
    } else if (settings.wifi_configured) {
        lv_label_set_text(s_wifi, LV_SYMBOL_WIFI "  ...");
        lv_obj_set_style_text_color(s_wifi, lv_color_hex(COL_GOLD), 0);
    } else {
        lv_label_set_text(s_wifi, LV_SYMBOL_WIFI "  Off");
        lv_obj_set_style_text_color(s_wifi, lv_color_hex(COL_MUTED), 0);
    }

    const bool sd_ok = storage_sd_mounted();
    const int free_mb = sd_ok ? storage_sd_free_mb() : -1;
    if (sd_ok && free_mb >= 0) {
        lv_label_set_text_fmt(s_sd, LV_SYMBOL_SD_CARD "  %d MB\nFree", free_mb);
        lv_obj_set_style_text_color(s_sd, lv_color_hex(COL_TEXT), 0);
    } else if (sd_ok) {
        lv_label_set_text(s_sd, LV_SYMBOL_SD_CARD "  SD\nOK");
        lv_obj_set_style_text_color(s_sd, lv_color_hex(COL_ON), 0);
    } else {
        lv_label_set_text(s_sd, LV_SYMBOL_SD_CARD "  SD\nmissing");
        lv_obj_set_style_text_color(s_sd, lv_color_hex(COL_GOLD), 0);
    }

    const bool growing = grow.run != GROW_IDLE;
    const int day = grow_day_number(&grow);
    lv_image_set_src(s_species_img, ui_assets_thumb(growing ? grow.profile.id : "lions_mane"));
    lv_obj_set_size(s_species_img, 90, 90);
    lv_image_set_inner_align(s_species_img, LV_IMAGE_ALIGN_COVER);
    lv_obj_align(s_species_img, LV_ALIGN_LEFT_MID, 0, 0);
    if (growing) {
        lv_label_set_text(s_species_name, grow.profile.name);
        lv_label_set_text(s_species_sci, grow.profile.scientific);
        if (grow.run == GROW_PAUSED) {
            if (day > 0) {
                lv_label_set_text_fmt(s_species_meta, "Paused  Day %d", day);
            } else {
                lv_label_set_text(s_species_meta, "Paused");
            }
        } else if (day > 0) {
            lv_label_set_text_fmt(s_species_meta, "Grow Active  Day %d", day);
        } else {
            lv_label_set_text(s_species_meta, "Grow Active");
        }
        lv_label_set_text(s_stage_pill, grow_stage_name(grow.stage));
    } else {
        lv_label_set_text(s_species_name, "No Active Grow");
        lv_label_set_text(s_species_sci, "Choose a species to begin");
        lv_label_set_text(s_species_meta, "Chamber idle");
        lv_label_set_text(s_stage_pill, "Idle");
    }

    bool rh_alert = false;
    bool temp_alert = false;
    bool light_alert = false;
    if (sensors.sht_valid) {
        const int rh = (int)(sensors.humidity_rh + 0.5f);
        const bool rh_ok = sensors.humidity_rh >= (float)settings.rh_low &&
                           sensors.humidity_rh <= (float)settings.rh_high;
        rh_alert = !rh_ok;
        lv_arc_set_value(s_hum_arc, rh < 0 ? 0 : (rh > 100 ? 100 : rh));
        lv_label_set_text_fmt(s_hum_val, "%.1f%%", sensors.humidity_rh);
        lv_obj_set_style_text_color(s_hum_val, lv_color_hex(rh_ok ? COL_TEXT : COL_GOLD), 0);
        lv_obj_set_style_arc_color(s_hum_arc, lv_color_hex(rh_ok ? COL_ON : COL_GOLD), LV_PART_INDICATOR);
        const float temp_f = sensors_c_to_f(sensors.temperature_c);
        int temp_pct = (int)(((temp_f - 40.0f) * 100.0f) / 50.0f);
        if (temp_pct < 0) {
            temp_pct = 0;
        }
        if (temp_pct > 100) {
            temp_pct = 100;
        }
        lv_arc_set_value(s_tmp_arc, temp_pct);
        lv_label_set_text_fmt(s_tmp_val, "%.1f F", temp_f);
        const bool temp_ok = !growing ||
                             (temp_f >= (float)grow.profile.temp_low_f &&
                              temp_f <= (float)grow.profile.temp_high_f);
        temp_alert = !temp_ok;
        lv_obj_set_style_text_color(s_tmp_val, lv_color_hex(temp_ok ? COL_TEXT : COL_GOLD), 0);
        lv_obj_set_style_arc_color(s_tmp_arc, lv_color_hex(temp_ok ? COL_TEAL : COL_GOLD), LV_PART_INDICATOR);
    } else {
        lv_arc_set_value(s_hum_arc, 0);
        lv_arc_set_value(s_tmp_arc, 0);
        lv_label_set_text(s_hum_val, "--");
        lv_label_set_text(s_tmp_val, "--");
        lv_obj_set_style_text_color(s_hum_val, lv_color_hex(COL_TEXT), 0);
        lv_obj_set_style_text_color(s_tmp_val, lv_color_hex(COL_TEXT), 0);
    }
    lv_label_set_text_fmt(s_hum_tgt, "%d-%d%%", settings.rh_low, settings.rh_high);
    if (growing) {
        lv_label_set_text_fmt(s_tmp_tgt, "%d-%d F", grow.profile.temp_low_f, grow.profile.temp_high_f);
    } else {
        lv_label_set_text(s_tmp_tgt, "Ambient");
    }

    lv_arc_set_value(s_lux_arc, sensors.light_percent);
    lv_label_set_text_fmt(s_lux_val, "%d%%", sensors.light_percent);
    if (sensors.light_present && control.light_setpoint > 0) {
        const int delta = sensors.light_percent - control.light_setpoint;
        light_alert = delta > 5 || delta < -5;
    }
    s_hum_alert = rh_alert;
    s_tmp_alert = temp_alert;
    s_lux_alert = light_alert;
    apply_tile_alerts();

    const bool eq_on[4] = {
        outputs.on[OUTPUT_MISTER],
        outputs.on[OUTPUT_INTAKE],
        outputs.on[OUTPUT_CIRCULATION],
        outputs.on[OUTPUT_LED],
    };
    for (int i = 0; i < 4; i++) {
        lv_label_set_text(s_eq_state[i], eq_on[i] ? "ON" : "OFF");
        lv_obj_set_style_text_color(s_eq_state[i], lv_color_hex(eq_on[i] ? COL_ON : COL_TEXT), 0);
        lv_obj_set_style_border_color(s_eq_card[i], lv_color_hex(eq_on[i] ? COL_ON : COL_LINE), 0);
        lv_obj_set_style_border_width(s_eq_card[i], eq_on[i] ? 2 : 1, 0);
        lv_obj_set_style_bg_color(s_eq_card[i], lv_color_hex(eq_on[i] ? 0x12351A : COL_GLASS), 0);
    }
    if (outputs.on[OUTPUT_CIRCULATION] && control.circ_remain_s > 0) {
        lv_label_set_text_fmt(s_eq_note[2], "%ds left", control.circ_remain_s);
    } else {
        lv_label_set_text(s_eq_note[2], "");
    }
    lv_label_set_text_fmt(s_eq_state[3], "Set %d%%", control.light_setpoint);
    if (control.led_override && control.led_override_remain_s > 0) {
        lv_label_set_text_fmt(s_eq_note[3], "%ds then auto", control.led_override_remain_s);
    } else {
        lv_label_set_text_fmt(s_eq_note[3], "PWM %d%%", control.led_pwm);
    }

    if (growing) {
        const int stage_day = day > 0 ? day : 1;
        const int stage_len = grow.stage == GROW_STAGE_PINNING ? grow.profile.pin_days :
                              grow.stage == GROW_STAGE_FRUITING ? grow.profile.fruit_days : 3;
        lv_label_set_text_fmt(s_prog_title, "%s  (Day %d of ~%d)",
                              grow_stage_name(grow.stage), stage_day, stage_len);
        lv_label_set_text_fmt(s_prog_lab[0], "Pinning\n%d days", grow.profile.pin_days);
        lv_label_set_text_fmt(s_prog_lab[1], "Fruiting\nDay %d", grow.stage == GROW_STAGE_FRUITING ? stage_day : grow.profile.fruit_days);
        lv_label_set_text(s_prog_lab[2], "Recovery\n~3 days");
    } else {
        lv_label_set_text(s_prog_title, "No grow in progress");
        lv_label_set_text(s_prog_lab[0], "Pinning");
        lv_label_set_text(s_prog_lab[1], "Fruiting");
        lv_label_set_text(s_prog_lab[2], "Recovery");
    }
    for (int i = 0; i < 3; i++) {
        const bool current = growing && (int)grow.stage == i;
        lv_obj_set_style_bg_color(s_prog_seg[i], lv_color_hex(current ? 0x2FBF55 : 0x16301A), 0);
        lv_obj_set_style_text_color(s_prog_lab[i], lv_color_hex(current ? 0x06210C : COL_TEXT), 0);
    }

    char event[32];
    if (grow.run == GROW_ACTIVE) {
        format_countdown(control.intake_next_s, outputs.on[OUTPUT_INTAKE], event, sizeof(event));
        lv_label_set_text(s_event_val[0], event);
        format_countdown(control.circ_next_s, outputs.on[OUTPUT_CIRCULATION], event, sizeof(event));
        lv_label_set_text(s_event_val[1], event);
    } else {
        lv_label_set_text(s_event_val[0], grow.run == GROW_PAUSED ? "paused" : "idle");
        lv_label_set_text(s_event_val[1], grow.run == GROW_PAUSED ? "paused" : "idle");
    }
    led_event_text(event, sizeof(event));
    lv_label_set_text(s_event_val[2], event);

    char env_status[24];
    uint32_t env_color = COL_ON;
    environment_status(env_status, sizeof(env_status), &env_color, &sensors, &settings, &grow, &control);
    lv_label_set_text(s_sys_val[0], env_status);
    lv_obj_set_style_text_color(s_sys_val[0], lv_color_hex(env_color), 0);
    lv_label_set_text(s_sys_val[1], sensors.sht_valid ? "Online" : "Offline");
    lv_obj_set_style_text_color(s_sys_val[1], lv_color_hex(sensors.sht_valid ? COL_ON : COL_GOLD), 0);
    if (sensors.ina_valid) {
        lv_label_set_text_fmt(s_sys_val[2], "%.0f mA", sensors.current_ma);
    } else {
        lv_label_set_text(s_sys_val[2], sensors.ina_present ? "INA219" : "no INA219");
    }
    if (sd_ok && free_mb >= 0) {
        lv_label_set_text_fmt(s_sys_val[3], "OK (%d MB free)", free_mb);
        lv_obj_set_style_text_color(s_sys_val[3], lv_color_hex(COL_ON), 0);
    } else if (sd_ok) {
        lv_label_set_text(s_sys_val[3], "OK");
        lv_obj_set_style_text_color(s_sys_val[3], lv_color_hex(COL_ON), 0);
    } else {
        lv_label_set_text(s_sys_val[3], "Missing");
        lv_obj_set_style_text_color(s_sys_val[3], lv_color_hex(COL_GOLD), 0);
    }
    lv_label_set_text(s_sys_val[4], time_mgr_synced() ? "Synced (NTP)" :
                                   time_mgr_valid() ? "Manual" : "Not synced");
    lv_obj_set_style_text_color(s_sys_val[4], lv_color_hex(time_mgr_valid() ? COL_ON : COL_GOLD), 0);

    if (grow.run == GROW_ACTIVE) {
        lv_label_set_text(s_pause_icon, LV_SYMBOL_PAUSE);
        lv_label_set_text(s_pause_lab, "Pause Grow");
    } else if (grow.run == GROW_PAUSED) {
        lv_label_set_text(s_pause_icon, LV_SYMBOL_PLAY);
        lv_label_set_text(s_pause_lab, "Resume Grow");
    } else {
        lv_label_set_text(s_pause_icon, LV_SYMBOL_PLAY);
        lv_label_set_text(s_pause_lab, "Start Grow");
    }
}

static void home_pause(lv_event_t *e)
{
    (void)e;
    if (s_confirm_overlay) {
        return;
    }
    const grow_session_t grow = grow_get();
    if (grow.run == GROW_ACTIVE) {
        show_confirm_overlay(CONFIRM_PAUSE, 0, "Confirm Pause",
                             "Pause the active grow? Chamber outputs will turn off until you resume.");
    } else if (grow.run == GROW_PAUSED) {
        show_confirm_overlay(CONFIRM_RESUME, 0, "Confirm Resume",
                             "Resume the paused grow and restore automatic chamber control?");
    } else {
        show_grow();
    }
}

static void home_edit(lv_event_t *e)
{
    (void)e;
    show_settings();
}

static void home_open_grow(lv_event_t *e)
{
    (void)e;
    show_grow();
}

static void home_led_toggle(lv_event_t *e)
{
    (void)e;
    control_toggle_home_led();
    refresh_home();
}

static void show_home(void)
{
    leave_settings_views();
    control_set_manual(false);
    s_connecting = false;
    set_nav_visible(true);
    highlight_nav(PAGE_HOME);
    clear_body();
    if (s_bg) {
        lv_obj_clear_flag(s_bg, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_style_bg_opa(s_root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(s_body, LV_OPA_TRANSP, 0);
    lv_obj_set_layout(s_body, LV_LAYOUT_NONE);
    lv_obj_set_style_pad_all(s_body, 0, 0);
    lv_obj_clear_flag(s_body, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *logo = lv_image_create(s_body);
    lv_image_set_src(logo, ui_assets_logo());
    lv_obj_set_pos(logo, 10, 6);
    lv_obj_set_style_radius(logo, 8, 0);
    lv_obj_set_style_clip_corner(logo, true, 0);

    lv_obj_t *title = plain_label(s_body, "MYCO CHAMBER", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_set_pos(title, 56, 6);
    lv_obj_t *sub = plain_label(s_body, "Intelligent Fruiting Environment", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(sub, 56, 28);

    s_wifi = plain_label(s_body, LV_SYMBOL_WIFI "  Wi-Fi", COL_ON, &lv_font_montserrat_12);
    lv_obj_set_pos(s_wifi, 500, 14);
    s_sd = plain_label(s_body, LV_SYMBOL_SD_CARD "  SD", COL_TEXT, &lv_font_montserrat_12);
    lv_obj_set_pos(s_sd, 568, 6);
    lv_obj_set_width(s_sd, 110);
    lv_obj_set_style_text_align(s_sd, LV_TEXT_ALIGN_RIGHT, 0);
    s_clock = plain_label(s_body, "--:--", COL_TEXT, &lv_font_montserrat_18);
    lv_obj_set_pos(s_clock, 690, 4);
    lv_obj_set_width(s_clock, 100);
    lv_obj_set_style_text_align(s_clock, LV_TEXT_ALIGN_RIGHT, 0);
    s_date = plain_label(s_body, "", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(s_date, 640, 26);
    lv_obj_set_width(s_date, 150);
    lv_obj_set_style_text_align(s_date, LV_TEXT_ALIGN_RIGHT, 0);

    lv_obj_t *species = glass_card(s_body, 8, 50, 292, 112);
    lv_obj_set_style_pad_all(species, 10, 0);
    lv_obj_add_flag(species, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(species, home_open_grow, LV_EVENT_CLICKED, NULL);
    s_species_img = place_photo(species, ui_assets_thumb("lions_mane"), 90, 8);
    lv_obj_align(s_species_img, LV_ALIGN_LEFT_MID, 0, 0);
    s_species_name = plain_label(species, "No Active Grow", COL_TEXT, &lv_font_montserrat_18);
    lv_obj_set_pos(s_species_name, 102, 4);
    lv_obj_set_width(s_species_name, 166);
    lv_label_set_long_mode(s_species_name, LV_LABEL_LONG_DOT);
    s_species_sci = plain_label(species, "", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(s_species_sci, 102, 28);
    lv_obj_set_width(s_species_sci, 166);
    lv_label_set_long_mode(s_species_sci, LV_LABEL_LONG_DOT);
    s_species_meta = plain_label(species, "", COL_ON, &lv_font_montserrat_12);
    lv_obj_set_pos(s_species_meta, 102, 50);
    lv_obj_t *stage_cap = plain_label(species, "Stage:", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(stage_cap, 102, 74);
    s_stage_pill = plain_label(species, "Idle", 0x06210C, &lv_font_montserrat_12);
    lv_obj_set_pos(s_stage_pill, 148, 72);
    lv_obj_set_style_bg_color(s_stage_pill, lv_color_hex(COL_ON), 0);
    lv_obj_set_style_bg_opa(s_stage_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_stage_pill, 10, 0);
    lv_obj_set_style_pad_hor(s_stage_pill, 8, 0);
    lv_obj_set_style_pad_ver(s_stage_pill, 2, 0);

    lv_obj_t *hum = glass_card(s_body, 306, 50, 158, 112);
    s_hum_card = hum;
    s_hum_arc = make_arc(hum, COL_ON);
    lv_obj_set_pos(s_hum_arc, -6, 14);
    lv_obj_t *hum_cap = plain_label(hum, "Humidity", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_align(hum_cap, LV_ALIGN_TOP_RIGHT, 0, 0);
    s_hum_val = plain_label(hum, "--", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_set_pos(s_hum_val, 76, 28);
    s_hum_tgt = plain_label(hum, "Target", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(s_hum_tgt, 76, 56);
    lv_obj_t *hum_note = plain_label(hum, "Target RH", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(hum_note, 76, 72);

    lv_obj_t *tmp = glass_card(s_body, 470, 50, 158, 112);
    s_tmp_card = tmp;
    s_tmp_arc = make_arc(tmp, COL_TEAL);
    lv_obj_set_pos(s_tmp_arc, -6, 14);
    lv_obj_t *tmp_cap = plain_label(tmp, "Temp", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_align(tmp_cap, LV_ALIGN_TOP_RIGHT, 0, 0);
    s_tmp_val = plain_label(tmp, "--", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_set_pos(s_tmp_val, 76, 28);
    s_tmp_tgt = plain_label(tmp, "Target", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(s_tmp_tgt, 76, 56);
    lv_obj_t *tmp_note = plain_label(tmp, "Target F", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(tmp_note, 76, 72);

    lv_obj_t *lux = glass_card(s_body, 634, 50, 158, 112);
    s_lux_card = lux;
    s_lux_arc = make_arc(lux, COL_GOLD);
    lv_obj_set_pos(s_lux_arc, -6, 14);
    lv_obj_t *lux_cap = plain_label(lux, "Light", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_align(lux_cap, LV_ALIGN_TOP_RIGHT, 0, 0);
    s_lux_val = plain_label(lux, "--", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_set_pos(s_lux_val, 76, 28);
    lv_obj_t *lux_note = plain_label(lux, "Calibrated", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(lux_note, 76, 56);

    static const char *eq_name[4] = {"Mister", "Intake", "Circ Fan", "LED Lights"};
    static const char *eq_icon[4] = {LV_SYMBOL_TINT, LV_SYMBOL_REFRESH, LV_SYMBOL_LOOP, LV_SYMBOL_CHARGE};
    const int eq_x[4] = {8, 90, 172, 262};
    const int eq_w[4] = {78, 78, 86, 100};
    for (int i = 0; i < 4; i++) {
        s_eq_card[i] = glass_card(s_body, eq_x[i], 168, eq_w[i], 88);
        lv_obj_set_style_pad_all(s_eq_card[i], 4, 0);
        lv_obj_t *icon = plain_label(s_eq_card[i], eq_icon[i], COL_ON, &lv_font_montserrat_16);
        lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 2);
        lv_obj_t *name = plain_label(s_eq_card[i], eq_name[i], COL_TEXT, &lv_font_montserrat_12);
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(name, LV_ALIGN_TOP_MID, 0, 22);
        s_eq_state[i] = plain_label(s_eq_card[i], "OFF", COL_TEXT, &lv_font_montserrat_14);
        lv_obj_align(s_eq_state[i], LV_ALIGN_BOTTOM_MID, 0, i >= 2 ? -16 : -4);
        s_eq_note[i] = plain_label(s_eq_card[i], "", COL_MUTED, &lv_font_montserrat_12);
        lv_obj_align(s_eq_note[i], LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_obj_set_style_text_align(s_eq_state[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_align(s_eq_note[i], LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_obj_add_flag(s_eq_card[3], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_eq_card[3], home_led_toggle, LV_EVENT_CLICKED, NULL);

    lv_obj_t *prog = glass_card(s_body, 368, 168, 424, 88);
    lv_obj_t *prog_cap = plain_label(prog, "Grow Progress", COL_TEXT, &lv_font_montserrat_14);
    lv_obj_set_pos(prog_cap, 0, 0);
    s_prog_title = plain_label(prog, "", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_align(s_prog_title, LV_ALIGN_TOP_RIGHT, 0, 2);
    for (int i = 0; i < 3; i++) {
        s_prog_seg[i] = lv_obj_create(prog);
        lv_obj_set_pos(s_prog_seg[i], i * 134, 28);
        lv_obj_set_size(s_prog_seg[i], 128, 44);
        lv_obj_set_style_radius(s_prog_seg[i], 8, 0);
        lv_obj_set_style_border_width(s_prog_seg[i], 0, 0);
        lv_obj_set_style_pad_all(s_prog_seg[i], 4, 0);
        lv_obj_clear_flag(s_prog_seg[i], LV_OBJ_FLAG_SCROLLABLE);
        s_prog_lab[i] = plain_label(s_prog_seg[i], "", COL_TEXT, &lv_font_montserrat_12);
        lv_obj_set_style_text_align(s_prog_lab[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(s_prog_lab[i]);
    }

    lv_obj_t *events = glass_card(s_body, 8, 262, 268, 154);
    plain_label(events, LV_SYMBOL_BELL "  Next Events", COL_TEXT, &lv_font_montserrat_14);
    static const char *event_name[3] = {"Fresh Air Exchange", "Circulation Cycle", "Lights"};
    for (int i = 0; i < 3; i++) {
        lv_obj_t *name = plain_label(events, event_name[i], COL_MUTED, &lv_font_montserrat_12);
        lv_obj_set_pos(name, 0, 32 + i * 36);
        s_event_val[i] = plain_label(events, "--", COL_TEXT, &lv_font_montserrat_12);
        lv_obj_set_pos(s_event_val[i], 140, 32 + i * 36);
        lv_obj_set_width(s_event_val[i], 112);
        lv_obj_set_style_text_align(s_event_val[i], LV_TEXT_ALIGN_RIGHT, 0);
    }

    lv_obj_t *status = glass_card(s_body, 282, 262, 250, 154);
    plain_label(status, LV_SYMBOL_OK "  System Status", COL_TEXT, &lv_font_montserrat_14);
    static const char *sys_name[5] = {"Environment", "Sensors", "Current (Mister)", "Storage", "Clock"};
    for (int i = 0; i < 5; i++) {
        lv_obj_t *name = plain_label(status, sys_name[i], COL_MUTED, &lv_font_montserrat_12);
        lv_obj_set_pos(name, 0, 28 + i * 22);
        s_sys_val[i] = plain_label(status, "--", COL_ON, &lv_font_montserrat_12);
        lv_obj_set_pos(s_sys_val[i], 118, 28 + i * 22);
        lv_obj_set_width(s_sys_val[i], 116);
        lv_obj_set_style_text_align(s_sys_val[i], LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_long_mode(s_sys_val[i], LV_LABEL_LONG_DOT);
    }

    lv_obj_t *pause = lv_button_create(s_body);
    lv_obj_set_pos(pause, 538, 262);
    lv_obj_set_size(pause, 254, 72);
    lv_obj_set_style_bg_color(pause, lv_color_hex(0x145C28), 0);
    lv_obj_set_style_radius(pause, 14, 0);
    lv_obj_set_style_shadow_width(pause, 0, 0);
    lv_obj_add_event_cb(pause, home_pause, LV_EVENT_CLICKED, NULL);
    s_pause_icon = plain_label(pause, LV_SYMBOL_PAUSE, COL_TEXT, &lv_font_montserrat_20);
    lv_obj_align(s_pause_icon, LV_ALIGN_LEFT_MID, 18, 0);
    s_pause_lab = plain_label(pause, "Pause Grow", COL_TEXT, &lv_font_montserrat_18);
    lv_obj_align(s_pause_lab, LV_ALIGN_LEFT_MID, 56, 0);

    lv_obj_t *edit = lv_button_create(s_body);
    lv_obj_set_pos(edit, 538, 342);
    lv_obj_set_size(edit, 254, 74);
    lv_obj_set_style_bg_color(edit, lv_color_hex(0x1F7A34), 0);
    lv_obj_set_style_radius(edit, 14, 0);
    lv_obj_set_style_shadow_width(edit, 0, 0);
    lv_obj_add_event_cb(edit, home_edit, LV_EVENT_CLICKED, NULL);
    lv_obj_t *edit_icon = plain_label(edit, LV_SYMBOL_EDIT, COL_TEXT, &lv_font_montserrat_20);
    lv_obj_align(edit_icon, LV_ALIGN_LEFT_MID, 18, 0);
    lv_obj_t *edit_lab = plain_label(edit, "Edit Settings", COL_TEXT, &lv_font_montserrat_18);
    lv_obj_align(edit_lab, LV_ALIGN_LEFT_MID, 56, 0);

    s_home_active = true;
    start_alert_flash();
    refresh_home();
}

static void start_selected(lv_event_t *e)
{
    (void)e;
    const profile_t *profile = profiles_get(s_profile_index);
    if (profile && grow_start(profile)) {
        s_grow_detail = false;
        s_grow_edit = false;
        show_home();
    }
}

static void pause_grow(lv_event_t *e)
{
    (void)e;
    if (s_confirm_overlay) {
        return;
    }
    show_confirm_overlay(CONFIRM_PAUSE, 1, "Confirm Pause",
                         "Pause the active grow? Chamber outputs will turn off until you resume.");
}
static void resume_grow(lv_event_t *e)
{
    (void)e;
    if (s_confirm_overlay) {
        return;
    }
    show_confirm_overlay(CONFIRM_RESUME, 1, "Confirm Resume",
                         "Resume the paused grow and restore automatic chamber control?");
}
static void stop_grow(lv_event_t *e)
{
    (void)e;
    if (s_confirm_overlay) {
        return;
    }
    show_confirm_overlay(CONFIRM_STOP, 1, "Confirm Stop Grow",
                         "Stop this grow and return the chamber to idle?");
}
static void stage_fruit(lv_event_t *e) { (void)e; grow_set_stage(GROW_STAGE_FRUITING); show_grow(); }
static void harvest(lv_event_t *e) { (void)e; grow_add_harvest(0); show_grow(); }
static void next_flush(lv_event_t *e) { (void)e; grow_next_flush(); show_grow(); }

static void open_profile(lv_event_t *e)
{
    s_profile_index = (int)(intptr_t)lv_event_get_user_data(e);
    s_grow_detail = true;
    show_grow();
}

static void back_to_grid(lv_event_t *e)
{
    (void)e;
    s_grow_detail = false;
    s_grow_edit = false;
    show_grow();
}

static void open_edit(lv_event_t *e)
{
    (void)e;
    const profile_t *profile = profiles_get(s_profile_index);
    if (profile == NULL) {
        return;
    }
    s_edit_profile = *profile;
    s_grow_edit = true;
    s_grow_detail = true;
    show_grow();
}

static void create_profile(lv_event_t *e)
{
    (void)e;
    const int index = profiles_create_user();
    if (index < 0) {
        return;
    }
    s_profile_index = index;
    open_edit(NULL);
}

static lv_obj_t *grow_action_btn(lv_obj_t *parent, int x, int y, int w, int h,
                                const char *text, uint32_t color, lv_event_cb_t cb)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, lv_color_hex(color), 0);
    keep_button_color(btn);
    lv_obj_set_style_radius(btn, 12, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_16, 0);
    lv_obj_center(label);
    return btn;
}

static void add_profile_row(lv_obj_t *parent, int y, const char *label, const char *value)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_pos(row, 0, y);
    lv_obj_set_size(row, 440, 34);
    lv_obj_set_style_bg_color(row, lv_color_hex(0x0C1C10), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_80, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_radius(row, 10, 0);
    lv_obj_set_style_pad_hor(row, 12, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *left = plain_label(row, label, COL_MUTED, &lv_font_montserrat_14);
    lv_obj_align(left, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *right = plain_label(row, value, COL_TEXT, &lv_font_montserrat_14);
    lv_obj_align(right, LV_ALIGN_RIGHT_MID, 0, 0);
}

static void show_grow_grid(void)
{
    lv_obj_t *title = plain_label(s_body, "Choose a Species", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_set_pos(title, 16, 8);
    lv_obj_t *hint = plain_label(s_body, "Scroll to see every profile", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(hint, 560, 14);

    lv_obj_t *grid = lv_obj_create(s_body);
    lv_obj_set_pos(grid, 8, 40);
    lv_obj_set_size(grid, 784, 376);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_style_pad_all(grid, 4, 0);
    lv_obj_set_style_pad_row(grid, 10, 0);
    lv_obj_set_style_pad_column(grid, 10, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_scroll_dir(grid, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(grid, LV_SCROLLBAR_MODE_AUTO);

    for (int i = 0; i < profiles_count(); i++) {
        const profile_t *profile = profiles_get(i);
        lv_obj_t *tile = lv_button_create(grid);
        lv_obj_set_size(tile, 248, 168);
        lv_obj_set_style_bg_color(tile, lv_color_hex(COL_GLASS), 0);
        lv_obj_set_style_bg_opa(tile, LV_OPA_80, 0);
        lv_obj_set_style_border_color(tile, lv_color_hex(i == s_profile_index ? COL_ON : COL_LINE), 0);
        lv_obj_set_style_border_width(tile, i == s_profile_index ? 2 : 1, 0);
        lv_obj_set_style_radius(tile, 14, 0);
        lv_obj_set_style_shadow_width(tile, 0, 0);
        lv_obj_set_style_pad_all(tile, 8, 0);
        lv_obj_set_style_clip_corner(tile, true, 0);
        lv_obj_add_event_cb(tile, open_profile, LV_EVENT_CLICKED, (void *)(intptr_t)i);

        lv_obj_t *img = place_photo(tile, ui_assets_thumb(profile->id), 104, 10);
        lv_obj_align(img, LV_ALIGN_TOP_MID, 0, 0);

        lv_obj_t *name = plain_label(tile, profile->name, COL_TEXT, &lv_font_montserrat_16);
        lv_obj_align(name, LV_ALIGN_BOTTOM_MID, 0, -18);
        lv_obj_t *sci = plain_label(tile, profile->scientific, COL_MUTED, &lv_font_montserrat_12);
        lv_obj_align(sci, LV_ALIGN_BOTTOM_MID, 0, 0);
        lv_label_set_long_mode(sci, LV_LABEL_LONG_DOT);
        lv_obj_set_width(sci, 220);
        lv_obj_set_style_text_align(sci, LV_TEXT_ALIGN_CENTER, 0);
    }

    lv_obj_t *add = lv_button_create(grid);
    lv_obj_set_size(add, 248, 168);
    lv_obj_set_style_bg_color(add, lv_color_hex(0x12351A), 0);
    lv_obj_set_style_bg_opa(add, LV_OPA_80, 0);
    lv_obj_set_style_border_color(add, lv_color_hex(COL_ON), 0);
    lv_obj_set_style_border_width(add, 1, 0);
    lv_obj_set_style_radius(add, 14, 0);
    lv_obj_set_style_shadow_width(add, 0, 0);
    lv_obj_set_style_pad_all(add, 8, 0);
    lv_obj_set_style_clip_corner(add, true, 0);
    lv_obj_add_event_cb(add, create_profile, LV_EVENT_CLICKED, NULL);
    lv_obj_t *add_img = place_photo(add, ui_assets_thumb("user"), 104, 10);
    lv_obj_align(add_img, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_t *add_name = plain_label(add, "New Profile", COL_TEXT, &lv_font_montserrat_16);
    lv_obj_align(add_name, LV_ALIGN_BOTTOM_MID, 0, -8);
}

static void show_grow_detail(void)
{
    const profile_t *profile = profiles_get(s_profile_index);
    if (profile == NULL) {
        s_grow_detail = false;
        show_grow_grid();
        return;
    }

    lv_obj_t *photo_card = glass_card(s_body, 12, 8, 292, 292);
    lv_obj_set_style_pad_all(photo_card, 12, 0);
    lv_obj_t *photo = place_photo(photo_card, ui_assets_photo(profile->id), 266, 12);
    lv_obj_center(photo);

    lv_obj_t *info = glass_card(s_body, 316, 8, 472, 292);
    lv_obj_t *accent = lv_obj_create(info);
    lv_obj_set_pos(accent, 0, 4);
    lv_obj_set_size(accent, 6, 52);
    lv_obj_set_style_bg_color(accent, lv_color_hex(COL_ON), 0);
    lv_obj_set_style_border_width(accent, 0, 0);
    lv_obj_set_style_radius(accent, 3, 0);
    lv_obj_clear_flag(accent, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *name = plain_label(info, profile->name, COL_TEXT, &lv_font_montserrat_28);
    lv_obj_set_pos(name, 16, 0);
    lv_obj_t *sci = plain_label(info, profile->scientific, COL_MUTED, &lv_font_montserrat_14);
    lv_obj_set_pos(sci, 16, 34);

    lv_obj_t *cat = plain_label(info, profile->category, 0x06210C, &lv_font_montserrat_12);
    lv_obj_set_pos(cat, 16, 58);
    lv_obj_set_style_bg_color(cat, lv_color_hex(COL_ON), 0);
    lv_obj_set_style_bg_opa(cat, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(cat, 10, 0);
    lv_obj_set_style_pad_hor(cat, 10, 0);
    lv_obj_set_style_pad_ver(cat, 3, 0);

    char line[48];
    snprintf(line, sizeof(line), "%d-%d F", profile->temp_low_f, profile->temp_high_f);
    add_profile_row(info, 86, "Fruiting Temp", line);
    snprintf(line, sizeof(line), "%d-%d%% RH", profile->rh_low, profile->rh_high);
    add_profile_row(info, 124, "Humidity", line);
    char light_start[16];
    format_local_hm(light_start, sizeof(light_start), profile->light_start_min);
    snprintf(line, sizeof(line), "%s, %dh", light_start, profile->light_hours);
    add_profile_row(info, 162, "Light", line);
    snprintf(line, sizeof(line), "%d sec every %d min", profile->intake_on_s, profile->intake_every_s / 60);
    add_profile_row(info, 200, "Fresh Air", line);
    snprintf(line, sizeof(line), "%d sec every %d min", profile->circ_on_s, profile->circ_every_s / 60);
    add_profile_row(info, 238, "Circulation", line);

    lv_obj_t *notes = glass_card(s_body, 12, 308, 776, 64);
    lv_obj_t *notes_title = plain_label(notes, "Stage Notes", COL_ON, &lv_font_montserrat_14);
    lv_obj_set_pos(notes_title, 0, 0);
    lv_obj_t *notes_body = plain_label(notes, profile->notes, COL_TEXT, &lv_font_montserrat_12);
    lv_obj_set_pos(notes_body, 110, 0);
    lv_obj_set_width(notes_body, 640);
    lv_label_set_long_mode(notes_body, LV_LABEL_LONG_WRAP);

    grow_action_btn(s_body, 12, 380, 100, 38, "Back", 0x1A3320, back_to_grid);
    grow_action_btn(s_body, 118, 380, 100, 38, "Edit", 0x1A4A28, open_edit);
    grow_action_btn(s_body, 224, 380, 150, 38, "Save Backup", 0x1A4A28, open_backup);
    if (profiles_is_user(s_profile_index)) {
        grow_action_btn(s_body, 380, 380, 110, 38, "Delete", 0x6B2424, request_delete_profile);
    }
    grow_action_btn(s_body, 548, 380, 240, 38, "Start Grow", 0x1F7A34, start_selected);
}

typedef enum {
    EDIT_TEMP_LOW = 0,
    EDIT_TEMP_HIGH,
    EDIT_RH_LOW,
    EDIT_RH_HIGH,
    EDIT_LIGHT,
    EDIT_LIGHT_START,
    EDIT_LED,
    EDIT_INTAKE_ON,
    EDIT_INTAKE_EVERY,
    EDIT_CIRC_ON,
    EDIT_CIRC_EVERY,
    EDIT_PIN_DAYS,
    EDIT_FRUIT_DAYS,
} edit_field_t;

static int *edit_field_ptr(edit_field_t field)
{
    switch (field) {
    case EDIT_TEMP_LOW: return &s_edit_profile.temp_low_f;
    case EDIT_TEMP_HIGH: return &s_edit_profile.temp_high_f;
    case EDIT_RH_LOW: return &s_edit_profile.rh_low;
    case EDIT_RH_HIGH: return &s_edit_profile.rh_high;
    case EDIT_LIGHT: return &s_edit_profile.light_hours;
    case EDIT_LIGHT_START: return &s_edit_profile.light_start_min;
    case EDIT_LED: return &s_edit_profile.led_brightness;
    case EDIT_INTAKE_ON: return &s_edit_profile.intake_on_s;
    case EDIT_INTAKE_EVERY: return &s_edit_profile.intake_every_s;
    case EDIT_CIRC_ON: return &s_edit_profile.circ_on_s;
    case EDIT_CIRC_EVERY: return &s_edit_profile.circ_every_s;
    case EDIT_PIN_DAYS: return &s_edit_profile.pin_days;
    case EDIT_FRUIT_DAYS: return &s_edit_profile.fruit_days;
    default: return NULL;
    }
}

static void format_local_hm(char *out, size_t len, int minutes)
{
    if (out == NULL || len == 0) {
        return;
    }
    if (minutes < 0 || minutes >= 24 * 60) {
        minutes = 7 * 60;
    }
    int hour = minutes / 60;
    const int minute = minutes % 60;
    const char *ampm = hour >= 12 ? "PM" : "AM";
    int hour12 = hour % 12;
    if (hour12 == 0) {
        hour12 = 12;
    }
    snprintf(out, len, "%d:%02d %s", hour12, minute, ampm);
}

static void refresh_edit_value(lv_obj_t *label, edit_field_t field)
{
    const int *value = edit_field_ptr(field);
    if (label == NULL || value == NULL) {
        return;
    }
    if (field == EDIT_INTAKE_EVERY || field == EDIT_CIRC_EVERY) {
        lv_label_set_text_fmt(label, "%d min", *value / 60);
    } else if (field == EDIT_TEMP_LOW || field == EDIT_TEMP_HIGH) {
        lv_label_set_text_fmt(label, "%d F", *value);
    } else if (field == EDIT_RH_LOW || field == EDIT_RH_HIGH || field == EDIT_LED) {
        lv_label_set_text_fmt(label, "%d%%", *value);
    } else if (field == EDIT_LIGHT) {
        lv_label_set_text_fmt(label, "%d h", *value);
    } else if (field == EDIT_LIGHT_START) {
        char stamp[16];
        format_local_hm(stamp, sizeof(stamp), *value);
        lv_label_set_text(label, stamp);
    } else if (field == EDIT_PIN_DAYS || field == EDIT_FRUIT_DAYS) {
        lv_label_set_text_fmt(label, "%d d", *value);
    } else {
        lv_label_set_text_fmt(label, "%d s", *value);
    }
}

static void bump_edit(lv_event_t *e)
{
    const int packed = (int)(intptr_t)lv_event_get_user_data(e);
    const edit_field_t field = (edit_field_t)(packed >> 8);
    const int delta = (packed & 0xFF) == 1 ? 1 : -1;
    int *value = edit_field_ptr(field);
    if (value == NULL) {
        return;
    }
    int step = 1;
    if (field == EDIT_INTAKE_EVERY || field == EDIT_CIRC_EVERY) {
        step = 60;
    } else if (field == EDIT_LED) {
        step = 5;
    } else if (field == EDIT_LIGHT_START) {
        step = 15;
    }
    *value += delta * step;
    if (field == EDIT_LIGHT_START) {
        while (*value < 0) {
            *value += 24 * 60;
        }
        while (*value >= 24 * 60) {
            *value -= 24 * 60;
        }
    }
    lv_obj_t *btn = lv_event_get_target(e);
    lv_obj_t *row = lv_obj_get_parent(btn);
    lv_obj_t *label = lv_obj_get_child(row, 1);
    refresh_edit_value(label, field);
}

static void restore_keyboard_fit(void)
{
    if (s_kb_fit_saved && s_kb_fit) {
        lv_obj_set_height(s_kb_fit, s_kb_fit_h);
    }
    s_kb_fit = NULL;
    s_kb_fit_saved = false;
    if (s_kb_moved) {
        lv_obj_set_y(s_kb_moved, s_kb_moved_y);
    }
    s_kb_moved = NULL;
    if (s_kb_body_padded && s_body) {
        lv_obj_set_style_pad_bottom(s_body, s_kb_body_pad, 0);
    }
    s_kb_body_padded = false;
}

static lv_obj_t *keyboard_scroll_parent(lv_obj_t *obj)
{
    lv_obj_t *found = NULL;
    obj = obj != NULL ? lv_obj_get_parent(obj) : NULL;
    while (obj != NULL && obj != s_root) {
        if (lv_obj_has_flag(obj, LV_OBJ_FLAG_SCROLLABLE)) {
            found = obj;
        }
        obj = lv_obj_get_parent(obj);
    }
    return found != NULL ? found : s_body;
}

static void fit_field_above_keyboard(lv_obj_t *ta)
{
    if (s_kb == NULL || ta == NULL || s_body == NULL) {
        return;
    }

    lv_obj_update_layout(s_root);
    lv_area_t kb_area;
    lv_obj_get_coords(s_kb, &kb_area);
    const int32_t limit = kb_area.y1 - 8;

    if (!s_kb_fit_saved && !s_kb_body_padded) {
        s_kb_body_pad = lv_obj_get_style_pad_bottom(s_body, LV_PART_MAIN);
        lv_obj_set_style_pad_bottom(s_body, s_kb_body_pad + lv_obj_get_height(s_kb), 0);
        s_kb_body_padded = true;

        lv_obj_t *scroll = keyboard_scroll_parent(ta);
        if (scroll != NULL && scroll != s_body) {
            lv_area_t scroll_area;
            lv_obj_get_coords(scroll, &scroll_area);
            if (scroll_area.y2 > limit) {
                int32_t fitted = limit - scroll_area.y1;
                if (fitted < 96) {
                    fitted = 96;
                }
                s_kb_fit = scroll;
                s_kb_fit_h = lv_obj_get_height(scroll);
                s_kb_fit_saved = true;
                lv_obj_set_height(scroll, fitted);
            }
        } else if (s_body != NULL) {
            lv_area_t body_area;
            lv_obj_get_coords(s_body, &body_area);
            if (body_area.y2 > limit && !lv_obj_has_flag(s_body, LV_OBJ_FLAG_SCROLLABLE)) {
                lv_obj_t *child = ta;
                while (child != NULL && lv_obj_get_parent(child) != s_body) {
                    child = lv_obj_get_parent(child);
                }
                lv_area_t ta_area;
                lv_obj_get_coords(ta, &ta_area);
                if (child != NULL && ta_area.y2 > limit) {
                    s_kb_moved = child;
                    s_kb_moved_y = lv_obj_get_y(child);
                    lv_obj_set_y(child, s_kb_moved_y - (ta_area.y2 - limit));
                }
            }
        }
    }

    lv_obj_update_layout(s_root);
    lv_obj_t *row = lv_obj_get_parent(ta);
    lv_obj_scroll_to_view_recursive(row != NULL ? row : ta, LV_ANIM_OFF);

    lv_area_t ta_area;
    lv_obj_get_coords(ta, &ta_area);
    lv_obj_t *scroll = keyboard_scroll_parent(ta);
    if (scroll != NULL && ta_area.y2 > limit) {
        lv_obj_scroll_by(scroll, 0, limit - ta_area.y2, LV_ANIM_OFF);
        lv_obj_update_layout(s_root);
        lv_obj_get_coords(ta, &ta_area);
    }
    if (scroll != NULL && ta_area.y1 < 8) {
        lv_obj_scroll_by(scroll, 0, 8 - ta_area.y1, LV_ANIM_OFF);
    }
}

static void hide_keyboard(void)
{
    restore_keyboard_fit();
    if (s_kb) {
        lv_keyboard_set_textarea(s_kb, NULL);
        lv_obj_add_flag(s_kb, LV_OBJ_FLAG_HIDDEN);
    }
    set_nav_visible(s_nav_before_kb);
}

static void keyboard_done(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY || code == LV_EVENT_CANCEL) {
        hide_keyboard();
    }
}

static void show_keyboard_for(lv_obj_t *ta)
{
    if (s_kb == NULL || ta == NULL) {
        return;
    }
    const bool keyboard_was_hidden = lv_obj_has_flag(s_kb, LV_OBJ_FLAG_HIDDEN);
    if (keyboard_was_hidden) {
        s_nav_before_kb = s_nav != NULL && !lv_obj_has_flag(s_nav, LV_OBJ_FLAG_HIDDEN);
    }
    set_nav_visible(false);
    lv_keyboard_set_textarea(s_kb, ta);
    lv_obj_clear_flag(s_kb, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_kb);
    fit_field_above_keyboard(ta);
}

static void edit_text_focused(lv_event_t *e)
{
    show_keyboard_for(lv_event_get_target(e));
}

static lv_obj_t *add_edit_text(lv_obj_t *parent, const char *label, const char *value, bool notes)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_height(row, notes ? 108 : 78);
    lv_obj_set_style_bg_color(row, lv_color_hex(COL_GLASS), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_80, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 8, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *cap = plain_label(row, label, COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(cap, 0, 0);
    lv_obj_t *ta = lv_textarea_create(row);
    lv_textarea_set_one_line(ta, !notes);
    lv_textarea_set_max_length(ta, notes ? 127 : 31);
    lv_textarea_set_text(ta, value);
    lv_obj_set_width(ta, lv_pct(100));
    lv_obj_set_height(ta, notes ? 68 : 44);
    lv_obj_align(ta, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_text_font(ta, &lv_font_montserrat_16, 0);
    lv_obj_set_style_pad_ver(ta, 8, 0);
    lv_obj_set_style_pad_hor(ta, 10, 0);
    lv_obj_add_event_cb(ta, edit_text_focused, LV_EVENT_FOCUSED, NULL);
    lv_obj_add_event_cb(ta, keyboard_done, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(ta, keyboard_done, LV_EVENT_CANCEL, NULL);
    return ta;
}

static void add_edit_stepper(lv_obj_t *parent, const char *label, edit_field_t field)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_height(row, 42);
    lv_obj_set_style_bg_color(row, lv_color_hex(COL_GLASS), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_80, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 4, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *cap = plain_label(row, label, COL_TEXT, &lv_font_montserrat_14);
    lv_obj_set_width(cap, 220);
    lv_obj_t *val = plain_label(row, "", COL_ON, &lv_font_montserrat_16);
    lv_obj_set_width(val, field == EDIT_LIGHT_START ? 110 : 90);
    lv_obj_set_style_text_align(val, LV_TEXT_ALIGN_CENTER, 0);
    refresh_edit_value(val, field);

    lv_obj_t *minus = lv_button_create(row);
    lv_obj_set_size(minus, 48, 32);
    lv_obj_set_style_bg_color(minus, lv_color_hex(0x1A3320), 0);
    lv_obj_add_event_cb(minus, bump_edit, LV_EVENT_CLICKED, (void *)(intptr_t)((field << 8) | 0));
    lv_obj_t *minus_lab = lv_label_create(minus);
    lv_label_set_text(minus_lab, "-");
    lv_obj_center(minus_lab);

    lv_obj_t *plus = lv_button_create(row);
    lv_obj_set_size(plus, 48, 32);
    lv_obj_set_style_bg_color(plus, lv_color_hex(0x1F7A34), 0);
    lv_obj_add_event_cb(plus, bump_edit, LV_EVENT_CLICKED, (void *)(intptr_t)((field << 8) | 1));
    lv_obj_t *plus_lab = lv_label_create(plus);
    lv_label_set_text(plus_lab, "+");
    lv_obj_center(plus_lab);
}

static void cancel_edit(lv_event_t *e)
{
    (void)e;
    s_grow_edit = false;
    show_grow();
}

static void save_edit(lv_event_t *e)
{
    (void)e;
    if (s_edit_name) {
        strncpy(s_edit_profile.name, lv_textarea_get_text(s_edit_name), sizeof(s_edit_profile.name) - 1);
    }
    if (s_edit_sci) {
        strncpy(s_edit_profile.scientific, lv_textarea_get_text(s_edit_sci), sizeof(s_edit_profile.scientific) - 1);
    }
    if (s_edit_cat) {
        strncpy(s_edit_profile.category, lv_textarea_get_text(s_edit_cat), sizeof(s_edit_profile.category) - 1);
    }
    if (s_edit_notes) {
        strncpy(s_edit_profile.notes, lv_textarea_get_text(s_edit_notes), sizeof(s_edit_profile.notes) - 1);
    }
    profiles_save(s_profile_index, &s_edit_profile);
    s_grow_edit = false;
    s_grow_detail = true;
    show_grow();
}

static void show_grow_edit(void)
{
    s_edit_name = NULL;
    s_edit_sci = NULL;
    s_edit_cat = NULL;
    s_edit_notes = NULL;
    set_nav_visible(false);
    s_nav_before_kb = false;

    lv_obj_t *title = plain_label(s_body, "Edit Profile", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_set_pos(title, 16, 6);
    grow_action_btn(s_body, 430, 4, 160, 34, "Cancel", 0x1A3320, cancel_edit);
    grow_action_btn(s_body, 604, 4, 180, 34, "Save", 0x1F7A34, save_edit);

    lv_obj_t *form = lv_obj_create(s_body);
    lv_obj_set_pos(form, 8, 44);
    lv_obj_set_size(form, 784, 428);
    lv_obj_set_style_bg_opa(form, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(form, 0, 0);
    lv_obj_set_style_pad_all(form, 4, 0);
    lv_obj_set_style_pad_row(form, 6, 0);
    lv_obj_set_flex_flow(form, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(form, LV_DIR_VER);

    s_edit_name = add_edit_text(form, "Name", s_edit_profile.name, false);
    s_edit_sci = add_edit_text(form, "Scientific name", s_edit_profile.scientific, false);
    s_edit_cat = add_edit_text(form, "Category", s_edit_profile.category, false);
    add_edit_stepper(form, "Temp low", EDIT_TEMP_LOW);
    add_edit_stepper(form, "Temp high", EDIT_TEMP_HIGH);
    add_edit_stepper(form, "Humidity low", EDIT_RH_LOW);
    add_edit_stepper(form, "Humidity high", EDIT_RH_HIGH);
    add_edit_stepper(form, "Light hours", EDIT_LIGHT);
    add_edit_stepper(form, "Light starts", EDIT_LIGHT_START);
    add_edit_stepper(form, "Light target", EDIT_LED);
    add_edit_stepper(form, "Fresh air on", EDIT_INTAKE_ON);
    add_edit_stepper(form, "Fresh air every", EDIT_INTAKE_EVERY);
    add_edit_stepper(form, "Circ fan on", EDIT_CIRC_ON);
    add_edit_stepper(form, "Circ fan every", EDIT_CIRC_EVERY);
    add_edit_stepper(form, "Pinning days", EDIT_PIN_DAYS);
    add_edit_stepper(form, "Fruiting days", EDIT_FRUIT_DAYS);
    s_edit_notes = add_edit_text(form, "Stage notes", s_edit_profile.notes, true);
}

static void show_grow_active(const grow_session_t *grow)
{
    lv_obj_t *card = glass_card(s_body, 12, 12, 776, 168);
    lv_obj_set_style_pad_all(card, 12, 0);
    lv_obj_t *photo = place_photo(card, ui_assets_photo(grow->profile.id), 142, 10);
    lv_obj_align(photo, LV_ALIGN_LEFT_MID, 0, 0);

    lv_obj_t *name = plain_label(card, grow->profile.name, COL_TEXT, &lv_font_montserrat_28);
    lv_obj_set_pos(name, 158, 8);
    lv_obj_t *sci = plain_label(card, grow->profile.scientific, COL_MUTED, &lv_font_montserrat_14);
    lv_obj_set_pos(sci, 158, 44);
    char meta[80];
    snprintf(meta, sizeof(meta), "%s   Flush %d   Harvests %d",
             grow_stage_name(grow->stage), grow->flush, grow->harvests);
    lv_obj_t *stage = plain_label(card, meta, COL_ON, &lv_font_montserrat_16);
    lv_obj_set_pos(stage, 158, 72);
    lv_obj_t *state = plain_label(card, grow->run == GROW_PAUSED ? "Paused" : "Grow Active",
                                  grow->run == GROW_PAUSED ? COL_GOLD : COL_ON, &lv_font_montserrat_16);
    lv_obj_set_pos(state, 158, 100);

    grow_action_btn(s_body, 12, 196, 248, 64,
                    grow->run == GROW_PAUSED ? "Resume" : "Pause", 0x1F6B32,
                    grow->run == GROW_PAUSED ? resume_grow : pause_grow);
    grow_action_btn(s_body, 276, 196, 248, 64, "Fruiting Stage", 0x1A4A28, stage_fruit);
    grow_action_btn(s_body, 540, 196, 248, 64, "Record Harvest", 0x1A4A28, harvest);
    grow_action_btn(s_body, 12, 276, 380, 64, "Next Flush", 0x1A4A28, next_flush);
    grow_action_btn(s_body, 408, 276, 380, 64, "Stop Grow", 0x6B2424, stop_grow);
}

static void cancel_backup(lv_event_t *e)
{
    (void)e;
    s_grow_backup = false;
    s_grow_detail = true;
    show_grow();
}

static void save_backup_now(lv_event_t *e)
{
    (void)e;
    const char *name = s_backup_name ? lv_textarea_get_text(s_backup_name) : "";
    if (name == NULL || name[0] == '\0') {
        name = "Backup";
    }
    if (profiles_backup_save(s_profile_index, name)) {
        s_grow_backup = false;
        s_grow_detail = true;
        show_grow();
    }
}

static void open_backup(lv_event_t *e)
{
    (void)e;
    s_grow_backup = true;
    s_grow_edit = false;
    s_grow_detail = true;
    show_grow();
}

static void show_grow_backup(void)
{
    const profile_t *profile = profiles_get(s_profile_index);
    if (profile == NULL) {
        s_grow_backup = false;
        show_grow_grid();
        return;
    }

    lv_obj_t *title = plain_label(s_body, "Save Profile Backup", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_set_pos(title, 16, 12);
    lv_obj_t *hint = plain_label(s_body, "Name this backup so you can restore it later.",
                                 COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(hint, 16, 42);

    lv_obj_t *card = glass_card(s_body, 16, 72, 768, 120);
    lv_obj_t *label = plain_label(card, profile->name, COL_ON, &lv_font_montserrat_16);
    lv_obj_set_pos(label, 0, 0);
    s_backup_name = lv_textarea_create(card);
    lv_obj_set_pos(s_backup_name, 0, 36);
    lv_obj_set_size(s_backup_name, 740, 56);
    lv_textarea_set_one_line(s_backup_name, true);
    lv_textarea_set_max_length(s_backup_name, PROFILE_BACKUP_NAME - 1);
    lv_textarea_set_placeholder_text(s_backup_name, "Backup name");
    lv_textarea_set_text(s_backup_name, profile->name);
    lv_obj_add_event_cb(s_backup_name, edit_text_focused, LV_EVENT_FOCUSED, NULL);
    lv_obj_add_event_cb(s_backup_name, keyboard_done, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(s_backup_name, keyboard_done, LV_EVENT_CANCEL, NULL);

    grow_action_btn(s_body, 16, 220, 180, 44, "Cancel", 0x1A3320, cancel_backup);
    grow_action_btn(s_body, 212, 220, 220, 44, "Save Backup", 0x1F7A34, save_backup_now);
}

static void show_grow(void)
{
    leave_settings_views();
    use_forest_screen(PAGE_GROW);
    const grow_session_t grow = grow_get();
    if (grow.run != GROW_IDLE) {
        s_grow_detail = false;
        s_grow_edit = false;
        show_grow_active(&grow);
        return;
    }
    if (s_grow_backup) {
        show_grow_backup();
    } else if (s_grow_edit) {
        show_grow_edit();
    } else if (s_grow_detail) {
        show_grow_detail();
    } else {
        show_grow_grid();
    }
}

static void hist_set_status(const char *text)
{
    strncpy(s_hist_status, text ? text : "", sizeof(s_hist_status) - 1);
}

static void dump_all_sessions(lv_event_t *e)
{
    (void)e;
    char dest[96];
    if (logger_dump_all(dest, sizeof(dest))) {
        hist_set_status("Full log dump saved to the SD card exports folder.");
    } else {
        hist_set_status("Full dump failed. Check that the SD card is mounted.");
    }
    show_history();
}

static void dump_one_session(lv_event_t *e)
{
    const char *id = (const char *)lv_event_get_user_data(e);
    char dest[96];
    if (id && logger_dump_session(id, dest, sizeof(dest))) {
        hist_set_status("Session dump saved to the SD card exports folder.");
    } else {
        hist_set_status("Session dump failed.");
    }
    show_history();
}

static void open_session(lv_event_t *e)
{
    const char *id = (const char *)lv_event_get_user_data(e);
    if (id == NULL) {
        return;
    }
    strncpy(s_hist_id, id, sizeof(s_hist_id) - 1);
    s_hist_detail = true;
    show_history();
}

static void back_from_session(lv_event_t *e)
{
    (void)e;
    s_hist_detail = false;
    s_hist_id[0] = '\0';
    show_history();
}

static lv_obj_t *hist_card(lv_obj_t *parent, int h)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_width(card, lv_pct(100));
    lv_obj_set_height(card, h);
    lv_obj_set_style_bg_color(card, lv_color_hex(COL_GLASS), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_80, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_pad_all(card, 10, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_clip_corner(card, true, 0);
    return card;
}

static void show_history_detail(void)
{
    logger_session_info_t info;
    if (!logger_read_session(s_hist_id, &info)) {
        s_hist_detail = false;
        show_history();
        return;
    }

    lv_obj_t *head = hist_card(s_body, 86);
    lv_obj_t *thumb = place_photo(head, ui_assets_thumb(info.species), 64, 8);
    lv_obj_align(thumb, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *name = plain_label(head, info.name[0] ? info.name : info.species, COL_TEXT, &lv_font_montserrat_20);
    lv_obj_align(name, LV_ALIGN_TOP_LEFT, 76, 4);
    char meta[80];
    snprintf(meta, sizeof(meta), "%s   %s", info.active ? "ACTIVE" : "COMPLETE",
             info.stage[0] ? info.stage : "SESSION");
    lv_obj_t *stage = plain_label(head, meta, COL_ON, &lv_font_montserrat_14);
    lv_obj_align(stage, LV_ALIGN_TOP_LEFT, 76, 34);

    lv_obj_t *dates = hist_card(s_body, 148);
    char line[220];
    snprintf(line, sizeof(line),
             "Start: %s\nEnd: %s\nPinning: %s\nFruiting: %s\nRecovery: %s",
             info.start[0] ? info.start : "--",
             info.end[0] ? info.end : (info.active ? "in progress" : "--"),
             info.pinning[0] ? info.pinning : "--",
             info.fruiting[0] ? info.fruiting : "--",
             info.recovery[0] ? info.recovery : "--");
    lv_obj_t *dates_lab = plain_label(dates, line, COL_TEXT, &lv_font_montserrat_14);
    lv_obj_set_width(dates_lab, lv_pct(100));

    lv_obj_t *note = hist_card(s_body, 72);
    plain_label(note, "This session folder stores the starting profile, minute-by-minute temperature, humidity and light, and any mid-grow setting changes.",
                COL_MUTED, &lv_font_montserrat_12);

    add_btn(s_body, "DUMP THIS SESSION", dump_one_session, s_hist_id);
    add_btn(s_body, "BACK TO HISTORY", back_from_session, NULL);
}

static void show_history(void)
{
    leave_settings_views();
    use_forest_screen(PAGE_HIST);
    lv_obj_set_layout(s_body, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(s_body, 10, 0);
    lv_obj_set_style_pad_row(s_body, 8, 0);
    lv_obj_set_scroll_dir(s_body, LV_DIR_VER);
    lv_obj_add_flag(s_body, LV_OBJ_FLAG_SCROLLABLE);

    if (s_hist_detail && s_hist_id[0]) {
        show_history_detail();
        return;
    }

    lv_obj_t *title = plain_label(s_body, "Grow History", COL_TEXT, &lv_font_montserrat_20);
    (void)title;
    lv_obj_t *sub = plain_label(s_body,
                                "Each grow keeps its own session file with start and end dates, stage changes, and minute samples.",
                                COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_width(sub, lv_pct(100));

    sensor_reading_t sensors;
    sensors_get(&sensors);
    lv_obj_t *now = hist_card(s_body, 58);
    char live[96];
    snprintf(live, sizeof(live), "Live  %.1f F    %.1f%% RH    Light %d%%",
             sensors.sht_valid ? sensors_c_to_f(sensors.temperature_c) : 0.0f,
             sensors.sht_valid ? sensors.humidity_rh : 0.0f,
             sensors.light_percent);
    plain_label(now, live, COL_TEXT, &lv_font_montserrat_16);
    char sd[64];
    snprintf(sd, sizeof(sd), "SD card %s", storage_sd_mounted() ? "ready" : "missing");
    lv_obj_t *sd_lab = plain_label(now, sd, COL_MUTED, &lv_font_montserrat_12);
    lv_obj_align(sd_lab, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    add_btn(s_body, "DUMP FULL SD LOGS", dump_all_sessions, NULL);
    if (s_hist_status[0]) {
        add_label(s_body, s_hist_status, COL_GOLD);
    }

    logger_session_info_t *sessions = heap_caps_calloc(LOGGER_SESSION_MAX, sizeof(logger_session_info_t),
                                                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (sessions == NULL) {
        sessions = calloc(LOGGER_SESSION_MAX, sizeof(logger_session_info_t));
    }
    int count = 0;
    if (sessions) {
        count = logger_list_sessions(sessions, LOGGER_SESSION_MAX);
    }
    if (count == 0) {
        lv_obj_t *empty = hist_card(s_body, 72);
        plain_label(empty, "No grow sessions have been logged yet.", COL_MUTED, &lv_font_montserrat_14);
    }
    for (int i = 0; i < count; i++) {
        lv_obj_t *card = hist_card(s_body, 92);
        lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
        strncpy(s_hist_ids[i], sessions[i].id, sizeof(s_hist_ids[i]) - 1);
        lv_obj_add_event_cb(card, open_session, LV_EVENT_CLICKED, s_hist_ids[i]);
        lv_obj_t *thumb = place_photo(card, ui_assets_thumb(sessions[i].species), 70, 8);
        lv_obj_align(thumb, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_t *name = plain_label(card, sessions[i].name[0] ? sessions[i].name : sessions[i].species,
                                     COL_TEXT, &lv_font_montserrat_16);
        lv_obj_align(name, LV_ALIGN_TOP_LEFT, 82, 2);
        char meta[96];
        snprintf(meta, sizeof(meta), "%s   %s",
                 sessions[i].start[0] ? sessions[i].start : "start unknown",
                 sessions[i].active ? "Active" : (sessions[i].end[0] ? sessions[i].end : "Ended"));
        lv_obj_t *meta_lab = plain_label(card, meta, COL_MUTED, &lv_font_montserrat_12);
        lv_obj_align(meta_lab, LV_ALIGN_TOP_LEFT, 82, 28);
        lv_obj_t *stage = plain_label(card, sessions[i].stage[0] ? sessions[i].stage : "SESSION",
                                      COL_ON, &lv_font_montserrat_12);
        lv_obj_align(stage, LV_ALIGN_BOTTOM_LEFT, 82, 0);

        lv_obj_t *dump = lv_button_create(card);
        lv_obj_set_size(dump, 92, 36);
        lv_obj_align(dump, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_set_style_bg_color(dump, lv_color_hex(0x1F7A34), 0);
        lv_obj_set_style_radius(dump, 10, 0);
        lv_obj_add_event_cb(dump, dump_one_session, LV_EVENT_CLICKED, s_hist_ids[i]);
        lv_obj_t *dump_lab = lv_label_create(dump);
        lv_label_set_text(dump_lab, "DUMP");
        lv_obj_center(dump_lab);
    }
    free(sessions);
}

static void open_setup(lv_event_t *e)
{
    (void)e;
    s_setup_from_settings = true;
    show_setup();
}

static const char *ctrl_short_name(output_id_t id)
{
    switch (id) {
    case OUTPUT_MISTER: return "Mister";
    case OUTPUT_LED: return "LED Lights";
    case OUTPUT_INTAKE: return "Intake";
    case OUTPUT_CIRCULATION: return "Circ Fan";
    case OUTPUT_CIRCULATION2: return "Circ Fan 2";
    case OUTPUT_SPARE1: return "Spare 1";
    default: return "Output";
    }
}

static void refresh_manual(void)
{
    if (!s_ctrl_active) {
        return;
    }
    output_status_t outputs;
    outputs_get_status(&outputs);
    const settings_t settings = settings_get();
    sensor_reading_t sensors;
    sensors_get(&sensors);
    for (int i = 0; i < OUTPUT_COUNT; i++) {
        if (s_ctrl_tile[i] == NULL || s_ctrl_state[i] == NULL) {
            continue;
        }
        const bool on = outputs.on[i];
        lv_obj_set_style_border_color(s_ctrl_tile[i], lv_color_hex(on ? COL_ON : COL_LINE), 0);
        lv_obj_set_style_border_width(s_ctrl_tile[i], on ? 2 : 1, 0);
        lv_label_set_text(s_ctrl_state[i], on ? "ON" : "OFF");
        lv_obj_set_style_text_color(s_ctrl_state[i], lv_color_hex(on ? COL_ON : COL_MUTED), 0);
        if (s_ctrl_note[i] == NULL) {
            continue;
        }
        if (i == OUTPUT_MISTER && !outputs.mister_allowed) {
            lv_label_set_text(s_ctrl_note[i], "Blocked: no INA219");
        } else if (i == OUTPUT_MISTER && on) {
            if (sensors.ina_valid) {
                lv_label_set_text_fmt(s_ctrl_note[i], "%.0f mA", sensors.current_ma);
            } else {
                lv_label_set_text(s_ctrl_note[i], "No current reading");
            }
        } else if (i == OUTPUT_CIRCULATION2 && !settings.circ2_installed) {
            lv_label_set_text(s_ctrl_note[i], "Not marked installed");
        } else if (i == OUTPUT_LED) {
            lv_label_set_text_fmt(s_ctrl_note[i], "PWM %u%%", (unsigned)outputs.led_percent);
        } else {
            lv_label_set_text_fmt(s_ctrl_note[i], "GPIO %d", outputs_gpio_number((output_id_t)i));
        }
    }
}

static void manual_toggle(lv_event_t *e)
{
    const output_id_t id = (output_id_t)(intptr_t)lv_event_get_user_data(e);
    if (id == OUTPUT_SPARE1) {
        outputs_set_spare_allowed(true);
    }
    if (id == OUTPUT_CIRCULATION2 && !settings_get().circ2_installed) {
        return;
    }
    outputs_toggle(id);
    refresh_manual();
}

static void manual_all_off(lv_event_t *e)
{
    (void)e;
    outputs_all_off(OUTPUT_STOP_USER);
    refresh_manual();
}

static void show_manual(void)
{
    leave_settings_views();
    use_forest_screen(PAGE_CTRL);
    control_set_manual(true);
    s_ctrl_active = true;

    lv_obj_t *title = plain_label(s_body, "Manual Controls", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_set_pos(title, 16, 8);
    lv_obj_t *hint = plain_label(s_body, "Tap a tile to toggle. Mister and intake run independently.",
                                 COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(hint, 250, 14);

    static const char *icons[OUTPUT_COUNT] = {
        LV_SYMBOL_TINT, LV_SYMBOL_CHARGE, LV_SYMBOL_REFRESH,
        LV_SYMBOL_LOOP, LV_SYMBOL_LOOP, LV_SYMBOL_SETTINGS,
    };
    for (int i = 0; i < OUTPUT_COUNT; i++) {
        const int col = i % 3;
        const int row = i / 3;
        lv_obj_t *tile = lv_button_create(s_body);
        lv_obj_set_pos(tile, 16 + col * 256, 44 + row * 168);
        lv_obj_set_size(tile, 244, 156);
        lv_obj_set_style_bg_color(tile, lv_color_hex(COL_GLASS), 0);
        lv_obj_set_style_bg_opa(tile, LV_OPA_80, 0);
        lv_obj_set_style_border_color(tile, lv_color_hex(COL_LINE), 0);
        lv_obj_set_style_border_width(tile, 1, 0);
        lv_obj_set_style_radius(tile, 14, 0);
        lv_obj_set_style_shadow_width(tile, 0, 0);
        lv_obj_set_style_pad_all(tile, 10, 0);
        lv_obj_add_event_cb(tile, manual_toggle, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        s_ctrl_tile[i] = tile;

        lv_obj_t *icon = plain_label(tile, icons[i], COL_ON, &lv_font_montserrat_20);
        lv_obj_align(icon, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_t *name = plain_label(tile, ctrl_short_name((output_id_t)i), COL_TEXT, &lv_font_montserrat_18);
        lv_obj_align(name, LV_ALIGN_TOP_LEFT, 36, 2);
        s_ctrl_state[i] = plain_label(tile, "OFF", COL_MUTED, &lv_font_montserrat_20);
        lv_obj_align(s_ctrl_state[i], LV_ALIGN_LEFT_MID, 0, 8);
        s_ctrl_note[i] = plain_label(tile, "", COL_MUTED, &lv_font_montserrat_12);
        lv_obj_align(s_ctrl_note[i], LV_ALIGN_BOTTOM_LEFT, 0, 0);
    }

    lv_obj_t *all_off = lv_button_create(s_body);
    lv_obj_set_pos(all_off, 528, 380);
    lv_obj_set_size(all_off, 244, 36);
    lv_obj_set_style_bg_color(all_off, lv_color_hex(0x1A3320), 0);
    lv_obj_set_style_radius(all_off, 12, 0);
    lv_obj_add_event_cb(all_off, manual_all_off, LV_EVENT_CLICKED, NULL);
    lv_obj_t *all_lab = lv_label_create(all_off);
    lv_label_set_text(all_lab, "ALL OFF");
    lv_obj_center(all_lab);

    refresh_manual();
}

static void hide_confirm_overlay(void)
{
    if (s_confirm_arm_timer) {
        lv_timer_delete(s_confirm_arm_timer);
        s_confirm_arm_timer = NULL;
    }
    if (s_confirm_overlay) {
        lv_obj_delete(s_confirm_overlay);
        s_confirm_overlay = NULL;
    }
    s_confirm_btn = NULL;
    s_confirm_action = CONFIRM_NONE;
}

static void arm_confirm_button(lv_timer_t *timer)
{
    (void)timer;
    s_confirm_arm_timer = NULL;
    if (s_confirm_btn) {
        lv_obj_clear_state(s_confirm_btn, LV_STATE_DISABLED);
        lv_obj_add_flag(s_confirm_btn, LV_OBJ_FLAG_CLICKABLE);
    }
}

static void apply_circ2_toggle(void)
{
    settings_t settings = settings_get();
    settings.circ2_installed = !settings.circ2_installed;
    settings_save(&settings);
    outputs_set_circ2_allowed(settings.circ2_installed);
    show_settings();
}

static void apply_backup(void)
{
    light_cal_backup();
    settings_t settings = settings_get();
    settings_save(&settings);
    show_settings();
}

static void apply_factory_reset(void)
{
    settings_factory_reset();
    show_settings();
}

static void confirm_cancel(lv_event_t *e)
{
    (void)e;
    hide_confirm_overlay();
}

static void confirm_accept(lv_event_t *e)
{
    (void)e;
    const int action = s_confirm_action;
    const int index = s_confirm_index;
    hide_confirm_overlay();
    switch (action) {
    case CONFIRM_FACTORY:
        apply_factory_reset();
        break;
    case CONFIRM_BACKUP:
        apply_backup();
        break;
    case CONFIRM_CIRC2:
        apply_circ2_toggle();
        break;
    case CONFIRM_RESTORE:
        profiles_restore(index);
        s_settings_restore = true;
        s_settings_restore_list = true;
        show_settings();
        break;
    case CONFIRM_RESTORE_BACKUP:
        profiles_backup_restore(s_restore_index, index);
        s_settings_restore = true;
        s_settings_restore_list = true;
        show_settings();
        break;
    case CONFIRM_LIGHT_CAL:
        light_cal_set_full_scale(s_cal_edit_scale);
        s_settings_light_cal = true;
        show_settings();
        break;
    case CONFIRM_LIGHT_RESET:
        light_cal_reset_default();
        s_cal_edit_scale = light_cal_full_scale();
        s_settings_light_cal = true;
        show_settings();
        break;
    case CONFIRM_TS_SAVE:
        thingspeak_save(s_ts_enable_after_save, s_ts_channel_edit, s_ts_key_edit);
        s_settings_thingspeak = true;
        show_settings();
        break;
    case CONFIRM_TS_ENABLE:
        thingspeak_set_enabled(true);
        s_settings_thingspeak = true;
        show_settings();
        break;
    case CONFIRM_TS_DISABLE:
        thingspeak_set_enabled(false);
        s_settings_thingspeak = true;
        show_settings();
        break;
    case CONFIRM_TS_CLEAR:
        thingspeak_clear();
        s_settings_thingspeak = true;
        show_settings();
        break;
    case CONFIRM_TS_SEND:
        thingspeak_request_now();
        s_settings_thingspeak = true;
        show_settings();
        break;
    case CONFIRM_NTFY_SAVE:
        ntfy_save(s_ntfy_enable_after_save, s_ntfy_topic_edit, s_ntfy_token_edit);
        s_settings_ntfy = true;
        show_settings();
        break;
    case CONFIRM_NTFY_ENABLE:
        ntfy_set_enabled(true);
        s_settings_ntfy = true;
        show_settings();
        break;
    case CONFIRM_NTFY_DISABLE:
        ntfy_set_enabled(false);
        s_settings_ntfy = true;
        show_settings();
        break;
    case CONFIRM_NTFY_CLEAR:
        ntfy_clear();
        s_settings_ntfy = true;
        show_settings();
        break;
    case CONFIRM_NTFY_TEST:
        ntfy_request_test();
        s_settings_ntfy = true;
        show_settings();
        break;
    case CONFIRM_NTFY_ALL_ON:
        ntfy_set_all_alerts(true);
        s_settings_ntfy = true;
        show_settings();
        break;
    case CONFIRM_NTFY_ALL_OFF:
        ntfy_set_all_alerts(false);
        s_settings_ntfy = true;
        show_settings();
        break;
    case CONFIRM_NTFY_ALERT: {
        const ntfy_config_t cfg = ntfy_get();
        if (index >= 0 && index < NTFY_ALERT_COUNT) {
            ntfy_set_alert((ntfy_alert_t)index, !cfg.alert_on[index]);
        }
        s_settings_ntfy = true;
        show_settings();
        break;
    }
    case CONFIRM_NTFY_REPEAT:
        ntfy_set_repeat_min(s_ntfy_repeat_edit);
        s_settings_ntfy = true;
        show_settings();
        break;
    case CONFIRM_SKIP:
        ota_mgr_skip_version();
        hide_ota_overlay();
        if (s_settings_fw) {
            show_settings();
        }
        break;
    case CONFIRM_AUTOCHECK: {
        const ota_status_t ota = ota_mgr_status();
        ota_mgr_set_auto_check(!ota.auto_check);
        show_settings();
        break;
    }
    case CONFIRM_REMIND:
        ota_mgr_remind_later();
        hide_ota_overlay();
        if (s_settings_fw) {
            show_settings();
        }
        break;
    case CONFIRM_INSTALL:
        s_ota_from_sd = false;
        request_install_update();
        break;
    case CONFIRM_INSTALL_SD:
        s_ota_from_sd = true;
        request_install_update();
        break;
    case CONFIRM_DELETE_PROFILE:
        if (profiles_delete(index)) {
            if (s_profile_index >= profiles_count()) {
                s_profile_index = profiles_count() - 1;
            }
            s_grow_detail = false;
            s_grow_edit = false;
            show_grow();
        }
        break;
    case CONFIRM_PAUSE:
        grow_pause();
        if (index == 0) {
            refresh_home();
        } else {
            show_grow();
        }
        break;
    case CONFIRM_RESUME:
        grow_resume();
        if (index == 0) {
            refresh_home();
        } else {
            show_grow();
        }
        break;
    case CONFIRM_STOP:
        grow_stop();
        s_grow_detail = false;
        s_grow_edit = false;
        show_home();
        break;
    default:
        break;
    }
}

static float dew_point_c(float temp_c, float rh)
{
    if (rh < 1.0f) {
        rh = 1.0f;
    }
    if (rh > 100.0f) {
        rh = 100.0f;
    }
    const float gamma = logf(rh / 100.0f) + (17.62f * temp_c) / (243.12f + temp_c);
    return (243.12f * gamma) / (17.62f - gamma);
}

static float dew_point_f(float temp_c, float rh)
{
    return sensors_c_to_f(dew_point_c(temp_c, rh));
}

static float humidity_from_dew_point(float temp_c, float dew_c)
{
    const float gamma_d = (17.62f * dew_c) / (243.12f + dew_c);
    const float gamma_t = (17.62f * temp_c) / (243.12f + temp_c);
    float rh = 100.0f * expf(gamma_d - gamma_t);
    if (rh < 0.0f) {
        rh = 0.0f;
    }
    if (rh > 100.0f) {
        rh = 100.0f;
    }
    return rh;
}

static void hide_dew_overlay(void)
{
    if (s_dew_overlay) {
        lv_obj_delete(s_dew_overlay);
        s_dew_overlay = NULL;
    }
    s_dew_msg = NULL;
}

static void set_dew_warning_text(float max_rh, float dew_f)
{
    if (s_dew_msg == NULL) {
        return;
    }
    char message[280];
    snprintf(message, sizeof(message),
             "Temperature too low to reach humidity setpoint. Either increase the chamber temperature or decrease the humidity setpoint. At this temperature the highest humidity achievable is %.1f%% (dew point %.1f F).",
             max_rh, dew_f);
    lv_label_set_text(s_dew_msg, message);
}

static void dew_warning_dismiss(lv_event_t *e)
{
    (void)e;
    hide_dew_overlay();
    s_dew_dismissed_us = esp_timer_get_time();
}

static void show_dew_warning(float max_rh, float dew_f)
{
    if (s_dew_overlay || s_root == NULL) {
        return;
    }
    s_dew_overlay = lv_obj_create(s_root);
    lv_obj_set_size(s_dew_overlay, 560, 320);
    lv_obj_center(s_dew_overlay);
    lv_obj_set_style_bg_color(s_dew_overlay, lv_color_hex(COL_GLASS), 0);
    lv_obj_set_style_bg_opa(s_dew_overlay, LV_OPA_90, 0);
    lv_obj_set_style_border_color(s_dew_overlay, lv_color_hex(COL_GOLD), 0);
    lv_obj_set_style_border_width(s_dew_overlay, 2, 0);
    lv_obj_set_style_radius(s_dew_overlay, 16, 0);
    lv_obj_set_style_pad_all(s_dew_overlay, 16, 0);
    lv_obj_set_flex_flow(s_dew_overlay, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_dew_overlay, 10, 0);
    lv_obj_add_flag(s_dew_overlay, LV_OBJ_FLAG_FLOATING);
    lv_obj_clear_flag(s_dew_overlay, LV_OBJ_FLAG_SCROLLABLE);

    plain_label(s_dew_overlay, "Dew Point Warning", COL_GOLD, &lv_font_montserrat_20);
    s_dew_msg = plain_label(s_dew_overlay, "", COL_TEXT, &lv_font_montserrat_14);
    lv_obj_set_width(s_dew_msg, lv_pct(100));
    lv_label_set_long_mode(s_dew_msg, LV_LABEL_LONG_WRAP);
    set_dew_warning_text(max_rh, dew_f);
    settings_btn(s_dew_overlay, "DISMISS", dew_warning_dismiss, NULL, 0x1A3320);
    s_dew_refresh_us = esp_timer_get_time();
}

static void check_dew_point_warning(void)
{
    const grow_session_t grow = grow_get();
    sensor_reading_t sensors;
    sensors_get(&sensors);
    const settings_t settings = settings_get();
    const int64_t now = esp_timer_get_time();

    if (grow.run != GROW_ACTIVE || !sensors.sht_valid) {
        s_dew_low_since_us = 0;
        hide_dew_overlay();
        return;
    }

    const float temp_f = sensors_c_to_f(sensors.temperature_c);
    const float dew_c = dew_point_c(sensors.temperature_c, sensors.humidity_rh);
    const float dew_f = sensors_c_to_f(dew_c);
    const float need_dew_f = dew_point_f(sensors.temperature_c, (float)settings.rh_high);
    const float max_rh = humidity_from_dew_point(sensors.temperature_c, dew_c);
    const bool temp_too_low = temp_f < (float)grow.profile.temp_low_f;
    const bool humidity_short = sensors.humidity_rh < (float)settings.rh_low;
    const bool dew_too_low = dew_f + 0.5f < need_dew_f;
    const bool limited = temp_too_low && humidity_short && dew_too_low;

    if (s_dew_overlay) {
        if ((now - s_dew_refresh_us) < 60000000) {
            return;
        }
        s_dew_refresh_us = now;
        if (!limited) {
            hide_dew_overlay();
            s_dew_low_since_us = 0;
            return;
        }
        set_dew_warning_text(max_rh, dew_f);
        return;
    }

    if (!limited) {
        s_dew_low_since_us = 0;
        return;
    }
    if (s_dew_low_since_us == 0) {
        s_dew_low_since_us = now;
        return;
    }
    if ((now - s_dew_low_since_us) < 180000000) {
        return;
    }
    if (s_dew_overlay || s_confirm_overlay || s_ota_prompt || s_ota_progress || s_splash_active) {
        return;
    }
    if (s_dew_dismissed_us > 0 && (now - s_dew_dismissed_us) < 900000000) {
        return;
    }
    show_dew_warning(max_rh, dew_f);
}

static void hide_mister_overlay(void)
{
    if (s_mister_overlay) {
        lv_obj_delete(s_mister_overlay);
        s_mister_overlay = NULL;
    }
}

static void mister_warning_dismiss(lv_event_t *e)
{
    (void)e;
    hide_mister_overlay();
    s_mister_warning_dismissed = true;
}

static void show_mister_warning(void)
{
    if (s_mister_overlay || s_root == NULL) {
        return;
    }
    s_mister_overlay = lv_obj_create(s_root);
    lv_obj_set_size(s_mister_overlay, 560, 240);
    lv_obj_center(s_mister_overlay);
    lv_obj_set_style_bg_color(s_mister_overlay, lv_color_hex(COL_GLASS), 0);
    lv_obj_set_style_bg_opa(s_mister_overlay, LV_OPA_90, 0);
    lv_obj_set_style_border_color(s_mister_overlay, lv_color_hex(COL_GOLD), 0);
    lv_obj_set_style_border_width(s_mister_overlay, 2, 0);
    lv_obj_set_style_radius(s_mister_overlay, 16, 0);
    lv_obj_set_style_pad_all(s_mister_overlay, 16, 0);
    lv_obj_set_flex_flow(s_mister_overlay, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_mister_overlay, 10, 0);
    lv_obj_add_flag(s_mister_overlay, LV_OBJ_FLAG_FLOATING);
    lv_obj_clear_flag(s_mister_overlay, LV_OBJ_FLAG_SCROLLABLE);

    plain_label(s_mister_overlay, "Mister Warning", COL_GOLD, &lv_font_montserrat_20);
    lv_obj_t *msg = plain_label(s_mister_overlay, "Mister malfunction, check water level",
                                COL_TEXT, &lv_font_montserrat_16);
    lv_obj_set_width(msg, lv_pct(100));
    lv_label_set_long_mode(msg, LV_LABEL_LONG_WRAP);
    settings_btn(s_mister_overlay, "DISMISS", mister_warning_dismiss, NULL, 0x1A3320);
}

static void check_mister_current_warning(void)
{
    output_status_t outputs;
    sensor_reading_t sensors;
    outputs_get_status(&outputs);
    sensors_get(&sensors);
    const int64_t now = esp_timer_get_time();

    if (!outputs.on[OUTPUT_MISTER]) {
        s_mister_on_since_us = 0;
        s_mister_warning_dismissed = false;
        hide_mister_overlay();
        return;
    }
    if (s_mister_on_since_us == 0) {
        s_mister_on_since_us = now;
    }
    if (!sensors.ina_valid || sensors.current_ma >= (float)BOARD_MISTER_LOW_CURRENT_MA) {
        hide_mister_overlay();
        return;
    }
    if ((now - s_mister_on_since_us) < 3000000) {
        return;
    }
    if (s_mister_warning_dismissed || s_mister_overlay || s_confirm_overlay ||
        s_dew_overlay || s_ota_prompt || s_ota_progress || s_splash_active) {
        return;
    }
    show_mister_warning();
}

static void show_confirm_overlay(int action, int index, const char *title, const char *message)
{
    hide_confirm_overlay();
    s_confirm_action = action;
    s_confirm_index = index;
    s_confirm_overlay = lv_obj_create(s_root);
    lv_obj_set_size(s_confirm_overlay, 560, 280);
    lv_obj_center(s_confirm_overlay);
    lv_obj_set_style_bg_color(s_confirm_overlay, lv_color_hex(COL_GLASS), 0);
    lv_obj_set_style_bg_opa(s_confirm_overlay, LV_OPA_90, 0);
    lv_obj_set_style_border_color(s_confirm_overlay, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_border_width(s_confirm_overlay, 2, 0);
    lv_obj_set_style_radius(s_confirm_overlay, 16, 0);
    lv_obj_set_style_pad_all(s_confirm_overlay, 16, 0);
    lv_obj_set_flex_flow(s_confirm_overlay, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_confirm_overlay, 10, 0);
    lv_obj_add_flag(s_confirm_overlay, LV_OBJ_FLAG_FLOATING);
    lv_obj_clear_flag(s_confirm_overlay, LV_OBJ_FLAG_SCROLLABLE);

    plain_label(s_confirm_overlay, title, COL_GOLD, &lv_font_montserrat_20);
    lv_obj_t *msg = plain_label(s_confirm_overlay, message, COL_TEXT, &lv_font_montserrat_14);
    lv_obj_set_width(msg, lv_pct(100));
    lv_label_set_long_mode(msg, LV_LABEL_LONG_WRAP);

    s_confirm_btn = settings_btn(s_confirm_overlay, "CONFIRM", confirm_accept, NULL, 0x1F7A34);
    lv_obj_add_state(s_confirm_btn, LV_STATE_DISABLED);
    lv_obj_clear_flag(s_confirm_btn, LV_OBJ_FLAG_CLICKABLE);
    keep_button_color(s_confirm_btn);
    lv_obj_set_style_bg_color(s_confirm_btn, lv_color_hex(0x1F7A34), LV_STATE_DISABLED);
    lv_obj_set_style_bg_opa(s_confirm_btn, LV_OPA_80, LV_STATE_DISABLED);
    settings_btn(s_confirm_overlay, "CANCEL", confirm_cancel, NULL, 0x1A3320);
    s_confirm_arm_timer = lv_timer_create(arm_confirm_button, 900, NULL);
    lv_timer_set_repeat_count(s_confirm_arm_timer, 1);
}

static void request_delete_profile(lv_event_t *e)
{
    (void)e;
    const profile_t *profile = profiles_get(s_profile_index);
    if (profile == NULL || !profiles_is_user(s_profile_index)) {
        return;
    }
    char message[128];
    snprintf(message, sizeof(message), "Delete user profile %s? This cannot be undone.",
             profile->name[0] ? profile->name : "this profile");
    show_confirm_overlay(CONFIRM_DELETE_PROFILE, s_profile_index, "Confirm Profile Delete", message);
}

static void toggle_circ2(lv_event_t *e)
{
    (void)e;
    const settings_t settings = settings_get();
    show_confirm_overlay(CONFIRM_CIRC2, 0, "Confirm Circ Fan 2",
                         settings.circ2_installed
                             ? "Mark Circ Fan 2 as not installed? The controller will stop using that output."
                             : "Mark Circ Fan 2 as installed? The controller will allow that output to run.");
}

static void backup_now(lv_event_t *e)
{
    (void)e;
    show_confirm_overlay(CONFIRM_BACKUP, 0, "Confirm Backup",
                         "Save the current settings and photoresistor calibration to backup storage?");
}

static void factory_reset(lv_event_t *e)
{
    (void)e;
    show_confirm_overlay(CONFIRM_FACTORY, 0, "Confirm Factory Reset",
                         "Restore default chamber settings and clear Wi-Fi? Photoresistor calibration is kept.");
}

static void open_restore_profiles(lv_event_t *e)
{
    (void)e;
    s_settings_restore = true;
    show_settings();
}

static void back_from_restore(lv_event_t *e)
{
    (void)e;
    if (s_settings_restore_list) {
        s_settings_restore_list = false;
        show_settings();
        return;
    }
    s_settings_restore = false;
    show_settings();
}

static void restore_one_profile(lv_event_t *e)
{
    s_restore_index = (int)(intptr_t)lv_event_get_user_data(e);
    s_settings_restore_list = true;
    show_settings();
}

static void restore_default_profile(lv_event_t *e)
{
    (void)e;
    const profile_t *profile = profiles_get(s_restore_index);
    char message[128];
    snprintf(message, sizeof(message), "Restore %s to the default profile?",
             profile && profile->name[0] ? profile->name : "this profile");
    show_confirm_overlay(CONFIRM_RESTORE, s_restore_index, "Confirm Default Restore", message);
}

static void restore_named_backup(lv_event_t *e)
{
    const int backup = (int)(intptr_t)lv_event_get_user_data(e);
    char name[PROFILE_BACKUP_NAME];
    if (!profiles_backup_name(s_restore_index, backup, name, sizeof(name))) {
        strncpy(name, "this backup", sizeof(name) - 1);
    }
    char message[128];
    snprintf(message, sizeof(message), "Restore the saved backup \"%s\"?", name);
    s_restore_backup = backup;
    show_confirm_overlay(CONFIRM_RESTORE_BACKUP, backup, "Confirm Backup Restore", message);
}

static void use_settings_screen(void)
{
    use_forest_screen(PAGE_SET);
    lv_obj_set_layout(s_body, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(s_body, 10, 0);
    lv_obj_set_style_pad_row(s_body, 8, 0);
    lv_obj_set_scroll_dir(s_body, LV_DIR_VER);
    lv_obj_add_flag(s_body, LV_OBJ_FLAG_SCROLLABLE);
}

static lv_obj_t *settings_card(lv_obj_t *parent, int h)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_width(card, lv_pct(100));
    lv_obj_set_height(card, h);
    lv_obj_set_style_bg_color(card, lv_color_hex(COL_GLASS), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_80, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_pad_all(card, 10, 0);
    lv_obj_set_style_shadow_width(card, 0, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    return card;
}

static lv_obj_t *settings_btn(lv_obj_t *parent, const char *text, lv_event_cb_t cb, void *user, uint32_t bg)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_width(btn, lv_pct(100));
    lv_obj_set_height(btn, 44);
    lv_obj_set_style_bg_color(btn, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_80, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(bg), LV_STATE_DISABLED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_80, LV_STATE_DISABLED);
    keep_button_color(btn);
    lv_obj_set_style_border_color(btn, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_radius(btn, 12, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, user);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, lv_color_hex(COL_TEXT), 0);
    lv_obj_center(label);
    return btn;
}

static lv_obj_t *settings_tile(lv_obj_t *parent, const char *icon, const char *title, const char *note,
                               lv_event_cb_t cb, void *user)
{
    lv_obj_t *tile = lv_button_create(parent);
    lv_obj_set_size(tile, 378, 72);
    lv_obj_set_style_bg_color(tile, lv_color_hex(COL_GLASS), 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_80, 0);
    keep_button_color(tile);
    lv_obj_set_style_border_color(tile, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_border_width(tile, 1, 0);
    lv_obj_set_style_radius(tile, 14, 0);
    lv_obj_set_style_shadow_width(tile, 0, 0);
    lv_obj_set_style_pad_all(tile, 10, 0);
    lv_obj_add_event_cb(tile, cb, LV_EVENT_CLICKED, user);
    lv_obj_t *icon_lab = plain_label(tile, icon, COL_ON, &lv_font_montserrat_18);
    lv_obj_align(icon_lab, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *name = plain_label(tile, title, COL_TEXT, &lv_font_montserrat_16);
    lv_obj_align(name, LV_ALIGN_TOP_LEFT, 36, 4);
    lv_obj_t *hint = plain_label(tile, note, COL_MUTED, &lv_font_montserrat_12);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_LEFT, 36, -2);
    return tile;
}

static void show_restore_choices(void)
{
    const profile_t *profile = profiles_get(s_restore_index);
    lv_obj_t *title = plain_label(s_body, "Restore Profile", COL_TEXT, &lv_font_montserrat_20);
    (void)title;
    char hint_text[80];
    snprintf(hint_text, sizeof(hint_text), "Choose default profile or a saved backup for %s.",
             profile && profile->name[0] ? profile->name : "this profile");
    lv_obj_t *hint = plain_label(s_body, hint_text, COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_width(hint, lv_pct(100));
    settings_btn(s_body, "BACK", back_from_restore, NULL, 0x1A3320);

    lv_obj_t *def = settings_card(s_body, 64);
    lv_obj_add_flag(def, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(def, restore_default_profile, LV_EVENT_CLICKED, NULL);
    lv_obj_t *def_name = plain_label(def, "Default profile", COL_TEXT, &lv_font_montserrat_16);
    lv_obj_align(def_name, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_t *def_note = plain_label(def, "Factory or original starting values", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_align(def_note, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_t *def_act = plain_label(def, "RESTORE", COL_ON, &lv_font_montserrat_12);
    lv_obj_align(def_act, LV_ALIGN_RIGHT_MID, 0, 0);

    const int count = profiles_backup_count(s_restore_index);
    if (count == 0) {
        lv_obj_t *empty = settings_card(s_body, 56);
        plain_label(empty, "No named backups have been saved for this profile.", COL_MUTED, &lv_font_montserrat_12);
    }
    for (int i = 0; i < count; i++) {
        char name[PROFILE_BACKUP_NAME];
        profiles_backup_name(s_restore_index, i, name, sizeof(name));
        lv_obj_t *card = settings_card(s_body, 64);
        lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(card, restore_named_backup, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *lab = plain_label(card, name, COL_TEXT, &lv_font_montserrat_16);
        lv_obj_align(lab, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_t *act = plain_label(card, "RESTORE", COL_ON, &lv_font_montserrat_12);
        lv_obj_align(act, LV_ALIGN_RIGHT_MID, 0, 0);
    }
}

static void show_restore_profiles(void)
{
    if (s_settings_restore_list) {
        show_restore_choices();
        return;
    }
    lv_obj_t *title = plain_label(s_body, "Restore Profiles", COL_TEXT, &lv_font_montserrat_20);
    (void)title;
    lv_obj_t *hint = plain_label(s_body, "Choose a profile, then restore the default or a named backup.",
                                 COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_width(hint, lv_pct(100));
    settings_btn(s_body, "BACK", back_from_restore, NULL, 0x1A3320);
    for (int i = 0; i < profiles_count(); i++) {
        const profile_t *profile = profiles_get(i);
        lv_obj_t *card = settings_card(s_body, 64);
        lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(card, restore_one_profile, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *name = plain_label(card, profile->name, COL_TEXT, &lv_font_montserrat_16);
        lv_obj_align(name, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_t *sci = plain_label(card, profile->scientific, COL_MUTED, &lv_font_montserrat_12);
        lv_obj_align(sci, LV_ALIGN_BOTTOM_LEFT, 0, 0);
        lv_obj_t *action = plain_label(card, "OPEN", COL_ON, &lv_font_montserrat_12);
        lv_obj_align(action, LV_ALIGN_RIGHT_MID, 0, 0);
    }
}

static void refresh_light_cal(void)
{
    if (!s_settings_light_cal) {
        return;
    }
    sensor_reading_t sensors;
    sensors_get(&sensors);
    if (s_cal_live) {
        lv_label_set_text_fmt(s_cal_live, "Live sensor  raw %d    %d%%",
                              sensors.light_raw, light_cal_raw_to_percent(sensors.light_raw));
    }
    if (s_cal_scale) {
        lv_label_set_text_fmt(s_cal_scale, "100%% light = ADC %d", s_cal_edit_scale);
    }
}

static void back_from_light_cal(lv_event_t *e)
{
    (void)e;
    s_settings_light_cal = false;
    s_cal_live = NULL;
    s_cal_scale = NULL;
    show_settings();
}

static void open_light_cal(lv_event_t *e)
{
    (void)e;
    s_settings_light_cal = true;
    s_cal_edit_scale = light_cal_full_scale();
    show_settings();
}

static void cal_nudge(lv_event_t *e)
{
    const int delta = (int)(intptr_t)lv_event_get_user_data(e);
    s_cal_edit_scale += delta;
    if (s_cal_edit_scale < 200) {
        s_cal_edit_scale = 200;
    }
    if (s_cal_edit_scale > 4095) {
        s_cal_edit_scale = 4095;
    }
    refresh_light_cal();
}

static void cal_use_current(lv_event_t *e)
{
    (void)e;
    sensor_reading_t sensors;
    sensors_get(&sensors);
    if (sensors.light_raw > 0) {
        s_cal_edit_scale = sensors.light_raw;
        refresh_light_cal();
    }
}

static void cal_save(lv_event_t *e)
{
    (void)e;
    char message[96];
    snprintf(message, sizeof(message), "Set 100%% light to ADC %d?", s_cal_edit_scale);
    show_confirm_overlay(CONFIRM_LIGHT_CAL, 0, "Confirm Light Calibration", message);
}

static void cal_reset(lv_event_t *e)
{
    (void)e;
    show_confirm_overlay(CONFIRM_LIGHT_RESET, 0, "Reset Light Calibration",
                         "Restore the factory 100% light value of 3358?");
}

static void show_light_cal(void)
{
    plain_label(s_body, "Light Calibration", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_t *hint = plain_label(s_body,
                                 "Set the sensor reading that should display as 100% light.",
                                 COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_width(hint, lv_pct(100));

    lv_obj_t *card = settings_card(s_body, 110);
    s_cal_live = plain_label(card, "Live sensor", COL_TEXT, &lv_font_montserrat_16);
    lv_obj_align(s_cal_live, LV_ALIGN_TOP_LEFT, 0, 0);
    s_cal_scale = plain_label(card, "100% light", COL_ON, &lv_font_montserrat_18);
    lv_obj_align(s_cal_scale, LV_ALIGN_LEFT_MID, 0, 8);
    lv_obj_t *note = plain_label(card, "Shine the brightest normal light on the sensor, then capture it or nudge the value.",
                                 COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_width(note, lv_pct(100));
    lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
    lv_obj_align(note, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    settings_btn(s_body, "USE CURRENT LIGHT AS 100%", cal_use_current, NULL, 0x1F7A34);
    settings_btn(s_body, "LOWER 100% VALUE", cal_nudge, (void *)(intptr_t)-10, 0x1A3320);
    settings_btn(s_body, "RAISE 100% VALUE", cal_nudge, (void *)(intptr_t)10, 0x1A3320);
    settings_btn(s_body, "SAVE CALIBRATION", cal_save, NULL, 0x1F7A34);
    settings_btn(s_body, "RESET TO FACTORY 3358", cal_reset, NULL, 0x1A3320);
    settings_btn(s_body, "BACK", back_from_light_cal, NULL, 0x1A3320);
    refresh_light_cal();
}

static void hide_ota_overlay(void)
{
    if (s_ota_overlay) {
        lv_obj_delete(s_ota_overlay);
        s_ota_overlay = NULL;
    }
    s_ota_prompt = false;
}

static void ota_prompt_install(lv_event_t *e);
static void ota_prompt_later(lv_event_t *e);
static void ota_prompt_skip(lv_event_t *e);
static void ota_prompt_notes(lv_event_t *e);

static void show_ota_prompt(void)
{
    if (s_ota_prompt || s_root == NULL || s_splash_active) {
        return;
    }
    const ota_status_t ota = ota_mgr_status();
    hide_ota_overlay();
    s_ota_overlay = lv_obj_create(s_root);
    lv_obj_set_size(s_ota_overlay, 560, 440);
    lv_obj_add_flag(s_ota_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_center(s_ota_overlay);
    lv_obj_set_style_bg_color(s_ota_overlay, lv_color_hex(COL_GLASS), 0);
    lv_obj_set_style_bg_opa(s_ota_overlay, LV_OPA_90, 0);
    lv_obj_set_style_border_color(s_ota_overlay, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_border_width(s_ota_overlay, 2, 0);
    lv_obj_set_style_radius(s_ota_overlay, 16, 0);
    lv_obj_set_style_pad_all(s_ota_overlay, 16, 0);
    lv_obj_set_flex_flow(s_ota_overlay, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_ota_overlay, 8, 0);
    lv_obj_add_flag(s_ota_overlay, LV_OBJ_FLAG_FLOATING);

    plain_label(s_ota_overlay, "MYCO CHAMBER", COL_GOLD, &lv_font_montserrat_18);
    plain_label(s_ota_overlay, "Firmware Update Available", COL_TEXT, &lv_font_montserrat_20);
    char line[96];
    snprintf(line, sizeof(line), "Current Version: v%s", ota.installed_version);
    plain_label(s_ota_overlay, line, COL_MUTED, &lv_font_montserrat_16);
    snprintf(line, sizeof(line), "Available Version: v%s", ota.available_version);
    plain_label(s_ota_overlay, line, COL_ON, &lv_font_montserrat_16);
    lv_obj_t *notes = plain_label(s_ota_overlay, ota.notes[0] ? ota.notes : "See release notes for details.",
                                  COL_TEXT, &lv_font_montserrat_14);
    lv_label_set_long_mode(notes, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(notes, lv_pct(100));

    settings_btn(s_ota_overlay, "INSTALL UPDATE", ota_prompt_install, NULL, 0x1F7A34);
    settings_btn(s_ota_overlay, "REMIND ME LATER", ota_prompt_later, NULL, 0x1A3320);
    settings_btn(s_ota_overlay, "SKIP THIS VERSION", ota_prompt_skip, NULL, 0x1A3320);
    settings_btn(s_ota_overlay, "VIEW RELEASE NOTES", ota_prompt_notes, NULL, 0x1A3320);
    s_ota_prompt = true;
}

static void begin_approved_install(void)
{
    const ota_status_t ota = ota_mgr_status();
    hide_ota_overlay();
    hide_confirm_overlay();
    s_ota_grow_confirm = false;
    s_ota_progress = true;
    use_forest_screen(PAGE_SET);
    set_nav_visible(false);

    lv_obj_t *title = plain_label(s_body, "Installing Firmware", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_set_pos(title, 24, 28);
    lv_obj_t *sub = plain_label(s_body, s_ota_from_sd ? "Installing the signed update from microSD."
                                                     : "Downloading and verifying the signed GitHub release.",
                                COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(sub, 24, 58);

    lv_obj_t *card = glass_card(s_body, 80, 100, 640, 250);
    char versions[80];
    snprintf(versions, sizeof(versions), "v%s   to   v%s",
             ota.installed_version[0] ? ota.installed_version : FW_VERSION,
             ota.available_version[0] ? ota.available_version : "update");
    lv_obj_t *ver = plain_label(card, versions, COL_ON, &lv_font_montserrat_18);
    lv_obj_align(ver, LV_ALIGN_TOP_MID, 0, 8);

    s_ota_progress_lab = plain_label(card, "Preparing update", COL_TEXT, &lv_font_montserrat_16);
    lv_obj_align(s_ota_progress_lab, LV_ALIGN_TOP_MID, 0, 52);

    s_ota_progress_bar = lv_bar_create(card);
    lv_obj_set_size(s_ota_progress_bar, 560, 18);
    lv_obj_align(s_ota_progress_bar, LV_ALIGN_CENTER, 0, 10);
    lv_bar_set_range(s_ota_progress_bar, 0, 100);
    lv_bar_set_value(s_ota_progress_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_ota_progress_bar, lv_color_hex(0x12301A), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ota_progress_bar, LV_OPA_80, LV_PART_MAIN);
    lv_obj_set_style_radius(s_ota_progress_bar, 9, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_ota_progress_bar, lv_color_hex(COL_ON), LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_ota_progress_bar, 9, LV_PART_INDICATOR);

    s_ota_progress_pct = plain_label(card, "0%", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_align(s_ota_progress_pct, LV_ALIGN_BOTTOM_MID, 0, -36);

    lv_obj_t *warn = plain_label(card, "Outputs stay OFF. Do not remove power.", COL_GOLD, &lv_font_montserrat_14);
    lv_obj_align(warn, LV_ALIGN_BOTTOM_MID, 0, -8);

    if (s_ota_from_sd) {
        ota_mgr_install_from_sd();
    } else {
        ota_mgr_install_approved();
    }
    s_ota_from_sd = false;
}

static void ota_confirm_grow(lv_event_t *e)
{
    (void)e;
    begin_approved_install();
}

static void ota_cancel_grow(lv_event_t *e)
{
    (void)e;
    s_ota_grow_confirm = false;
    show_settings();
}

static void request_install_update(void)
{
    if (grow_is_controlling() || grow_get().run == GROW_PAUSED) {
        s_ota_grow_confirm = true;
        hide_ota_overlay();
        use_settings_screen();
        plain_label(s_body, "A grow is active", COL_GOLD, &lv_font_montserrat_20);
        lv_obj_t *card = settings_card(s_body, 96);
        lv_obj_t *msg = plain_label(card,
                                    s_ota_from_sd
                                        ? "Environmental controls will pause briefly while the controller saves the grow, turns outputs OFF, and installs the SD update."
                                        : "Environmental controls will pause briefly while the controller saves the grow, turns outputs OFF, and installs the update.",
                                    COL_TEXT, &lv_font_montserrat_14);
        lv_obj_set_width(msg, lv_pct(100));
        lv_label_set_long_mode(msg, LV_LABEL_LONG_WRAP);
        settings_btn(s_body, "CONFIRM UPDATE", ota_confirm_grow, NULL, 0x1F7A34);
        settings_btn(s_body, "CANCEL", ota_cancel_grow, NULL, 0x1A3320);
        return;
    }
    begin_approved_install();
}

static void ota_prompt_install(lv_event_t *e)
{
    (void)e;
    const ota_status_t ota = ota_mgr_status();
    char message[128];
    snprintf(message, sizeof(message), "Install firmware v%s now? Outputs will turn OFF during the update.",
             ota.available_version[0] ? ota.available_version : "the new release");
    show_confirm_overlay(CONFIRM_INSTALL, 0, "Confirm Firmware Update", message);
}

static void ota_prompt_later(lv_event_t *e)
{
    (void)e;
    show_confirm_overlay(CONFIRM_REMIND, 0, "Remind Me Later",
                         "Hide this update prompt and check again later?");
}

static void ota_prompt_skip(lv_event_t *e)
{
    (void)e;
    show_confirm_overlay(CONFIRM_SKIP, 0, "Skip This Version",
                         "Skip this firmware version until a newer release is published?");
}

static void back_from_fw_notes(lv_event_t *e)
{
    (void)e;
    s_settings_fw_notes = false;
    if (s_ota_prompt) {
        show_settings();
        show_ota_prompt();
        return;
    }
    s_settings_fw = true;
    show_settings();
}

static void show_ota_notes(bool from_prompt)
{
    const ota_status_t ota = ota_mgr_status();
    s_settings_fw_notes = true;
    use_settings_screen();
    plain_label(s_body, "Release Notes", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_t *card = settings_card(s_body, 180);
    lv_obj_t *notes = plain_label(card, ota.notes[0] ? ota.notes : "No release notes were published.",
                                  COL_MUTED, &lv_font_montserrat_14);
    lv_obj_set_width(notes, lv_pct(100));
    lv_label_set_long_mode(notes, LV_LABEL_LONG_WRAP);
    settings_btn(s_body, "BACK", back_from_fw_notes, NULL, 0x1A3320);
    if (from_prompt) {
        s_ota_prompt = true;
    }
}

static void ota_prompt_notes(lv_event_t *e)
{
    (void)e;
    hide_ota_overlay();
    show_ota_notes(true);
}

static void open_firmware_settings(lv_event_t *e)
{
    (void)e;
    s_settings_fw = true;
    s_settings_fw_notes = false;
    show_settings();
}

static void back_from_firmware(lv_event_t *e)
{
    (void)e;
    s_settings_fw = false;
    s_settings_fw_notes = false;
    show_settings();
}

static void back_from_crash_logs(lv_event_t *e)
{
    (void)e;
    s_settings_crash = false;
    show_settings();
}

static void open_crash_logs(lv_event_t *e)
{
    (void)e;
    s_settings_crash = true;
    show_settings();
}

static void show_crash_logs(void)
{
    use_settings_screen();
    plain_label(s_body, "Crash Logs", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_t *hint = plain_label(s_body,
                                 storage_sd_mounted()
                                     ? "Unexpected restarts saved to the microSD card."
                                     : "microSD is missing. Crash logs are kept on the controller until the card returns.",
                                 COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_width(hint, lv_pct(100));

    const int count = crash_log_count();
    if (count == 0) {
        lv_obj_t *card = settings_card(s_body, 72);
        plain_label(card, "No crash logs recorded.", COL_ON, &lv_font_montserrat_16);
    } else {
        for (int i = 0; i < count; i++) {
            crash_log_item_t item;
            if (!crash_log_get(i, &item)) {
                continue;
            }
            lv_obj_t *card = settings_card(s_body, 56);
            char title[32];
            snprintf(title, sizeof(title), "Crash %d", item.number);
            lv_obj_t *name = plain_label(card, title, COL_TEXT, &lv_font_montserrat_16);
            lv_obj_align(name, LV_ALIGN_LEFT_MID, 0, 0);
            lv_obj_t *when = plain_label(card, item.time, COL_GOLD, &lv_font_montserrat_14);
            lv_obj_align(when, LV_ALIGN_RIGHT_MID, 0, 0);
        }
    }
    settings_btn(s_body, "BACK", back_from_crash_logs, NULL, 0x1A3320);
}

static void fw_check_now(lv_event_t *e)
{
    (void)e;
    ota_mgr_request_check();
    show_settings();
}

static void fw_install_now(lv_event_t *e)
{
    (void)e;
    const ota_status_t ota = ota_mgr_status();
    char message[128];
    snprintf(message, sizeof(message), "Install firmware v%s now? Outputs will turn OFF during the update.",
             ota.available_version[0] ? ota.available_version : "the new release");
    show_confirm_overlay(CONFIRM_INSTALL, 0, "Confirm Firmware Update", message);
}

static void fw_remind_now(lv_event_t *e)
{
    (void)e;
    show_confirm_overlay(CONFIRM_REMIND, 0, "Remind Me Later",
                         "Hide this update prompt and check again later?");
}

static void fw_skip_now(lv_event_t *e)
{
    (void)e;
    show_confirm_overlay(CONFIRM_SKIP, 0, "Skip This Version",
                         "Skip this firmware version until a newer release is published?");
}

static void fw_notes_now(lv_event_t *e)
{
    (void)e;
    show_ota_notes(false);
}

static void fw_toggle_auto(lv_event_t *e)
{
    (void)e;
    const ota_status_t ota = ota_mgr_status();
    show_confirm_overlay(CONFIRM_AUTOCHECK, 0, "Confirm Automatic Checks",
                         ota.auto_check
                             ? "Turn automatic firmware checks OFF?"
                             : "Turn automatic firmware checks ON?");
}

static void fw_install_sd(lv_event_t *e)
{
    (void)e;
    show_confirm_overlay(CONFIRM_INSTALL_SD, 0, "Confirm microSD Update",
                         "Install the signed firmware from microSD? Outputs will turn OFF during the update.");
}

static void show_firmware_settings(void)
{
    const ota_status_t ota = ota_mgr_status();
    plain_label(s_body, "Firmware Update", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_t *sub = plain_label(s_body, "Check GitHub for a signed release, then approve the install.",
                                COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_width(sub, lv_pct(100));

    lv_obj_t *card = settings_card(s_body, 168);
    char line[768];
    snprintf(line, sizeof(line),
             "Installed  v%s\nLatest  %s\nLast check  %s\nWi-Fi  %s     Time  %s\n"
             "Status  %s\nSource  %s/%s\nAuto check  %s     Auto install  OFF\n"
             "Rollback  %s\nHistory  %s",
             ota.installed_version,
             ota.available_version[0] ? ota.available_version : "unknown",
             ota.last_check[0] ? ota.last_check : "never",
             ota.wifi_connected ? "connected" : "offline",
             ota.time_trusted ? "trusted" : "waiting",
             ota.status[0] ? ota.status : ota_mgr_state_name(ota.state),
             ota.github_owner, ota.github_repo,
             ota.auto_check ? "ON" : "OFF",
             ota.pending_verify ? "pending validation" : (ota.rollback_possible ? "available" : "not available"),
             ota.history[0] ? ota.history : "none");
    lv_obj_t *info = plain_label(card, line, COL_TEXT, &lv_font_montserrat_12);
    lv_obj_set_width(info, lv_pct(100));
    lv_label_set_long_mode(info, LV_LABEL_LONG_WRAP);

    settings_btn(s_body, "CHECK FOR UPDATES", fw_check_now, NULL, 0x1F7A34);
    if (ota.update_available) {
        settings_btn(s_body, "INSTALL UPDATE", fw_install_now, NULL, 0x1F7A34);
        settings_btn(s_body, "REMIND LATER", fw_remind_now, NULL, 0x1A3320);
        settings_btn(s_body, "SKIP THIS VERSION", fw_skip_now, NULL, 0x1A3320);
        settings_btn(s_body, "VIEW RELEASE NOTES", fw_notes_now, NULL, 0x1A3320);
    }
    settings_btn(s_body, ota.auto_check ? "DISABLE AUTOMATIC CHECKS" : "ENABLE AUTOMATIC CHECKS",
                 fw_toggle_auto, NULL, 0x1A3320);
    settings_btn(s_body, "INSTALL FROM MICROSD", fw_install_sd, NULL, 0x1A3320);
    settings_btn(s_body, "BACK", back_from_firmware, NULL, 0x1A3320);
}

static void refresh_thingspeak_status(void)
{
    if (!s_settings_thingspeak || s_ts_status == NULL) {
        return;
    }
    const thingspeak_config_t ts = thingspeak_get();
    char wifi[64];
    wifi_mgr_status(wifi, sizeof(wifi));
    char stamp[256];
    snprintf(stamp, sizeof(stamp), "%s|%s|%d|%s",
             ts.last_status, ts.last_time, ts.enabled ? 1 : 0, wifi);
    if (strcmp(s_ts_seen, stamp) == 0) {
        return;
    }
    strncpy(s_ts_seen, stamp, sizeof(s_ts_seen) - 1);
    s_ts_seen[sizeof(s_ts_seen) - 1] = '\0';

    char line[360];
    snprintf(line, sizeof(line),
             "Reporting  %s\nChannel  %s\nWrite key  %s\nWi-Fi  %s\n"
             "Last report  %s\nStatus  %s\n"
             "Field 1  Humidity %%RH\nField 2  Temperature F\nField 3  Light %%",
             ts.enabled ? "ON, every 30 min" : "OFF",
             ts.channel_id[0] ? ts.channel_id : "not set",
             ts.key_saved ? "saved" : "not set",
             wifi,
             ts.last_time[0] ? ts.last_time : "never",
             ts.last_status[0] ? ts.last_status : "idle");
    lv_label_set_text(s_ts_status, line);
}

static void snapshot_thingspeak_fields(void)
{
    s_ts_channel_edit[0] = '\0';
    s_ts_key_edit[0] = '\0';
    if (s_ts_channel) {
        strncpy(s_ts_channel_edit, lv_textarea_get_text(s_ts_channel), sizeof(s_ts_channel_edit) - 1);
        s_ts_channel_edit[sizeof(s_ts_channel_edit) - 1] = '\0';
    }
    if (s_ts_key) {
        strncpy(s_ts_key_edit, lv_textarea_get_text(s_ts_key), sizeof(s_ts_key_edit) - 1);
        s_ts_key_edit[sizeof(s_ts_key_edit) - 1] = '\0';
    }
}

static void back_from_thingspeak(lv_event_t *e)
{
    (void)e;
    s_settings_thingspeak = false;
    s_ts_status = NULL;
    s_ts_channel = NULL;
    s_ts_key = NULL;
    show_settings();
}

static void open_thingspeak(lv_event_t *e)
{
    (void)e;
    s_settings_thingspeak = true;
    show_settings();
}

static void ts_toggle_key(lv_event_t *e)
{
    if (s_ts_key == NULL) {
        return;
    }
    lv_obj_t *btn = lv_event_get_target(e);
    const bool hidden = lv_textarea_get_password_mode(s_ts_key);
    lv_textarea_set_password_mode(s_ts_key, !hidden);
    lv_obj_t *label = lv_obj_get_child(btn, 0);
    if (label) {
        lv_label_set_text(label, hidden ? "Hide" : "Show");
    }
}

static void ts_save(lv_event_t *e)
{
    (void)e;
    snapshot_thingspeak_fields();
    hide_keyboard();
    const thingspeak_config_t ts = thingspeak_get();
    if (!thingspeak_valid_channel(s_ts_channel_edit)) {
        if (s_ts_status) {
            lv_label_set_text(s_ts_status, "Channel ID must be numbers only.");
        }
        return;
    }
    if (s_ts_key_edit[0] && !thingspeak_valid_key(s_ts_key_edit)) {
        if (s_ts_status) {
            lv_label_set_text(s_ts_status, "Write API key must be 8-32 letters or numbers.");
        }
        return;
    }
    if (!s_ts_key_edit[0] && !ts.key_saved) {
        if (s_ts_status) {
            lv_label_set_text(s_ts_status, "Enter the ThingSpeak write API key.");
        }
        return;
    }
    s_ts_enable_after_save = ts.enabled;
    show_confirm_overlay(CONFIRM_TS_SAVE, 0, "Confirm ThingSpeak Setup",
                         "Save this ThingSpeak channel and write API key?");
}

static void ts_toggle_reporting(lv_event_t *e)
{
    (void)e;
    hide_keyboard();
    const thingspeak_config_t ts = thingspeak_get();
    if (ts.enabled) {
        show_confirm_overlay(CONFIRM_TS_DISABLE, 0, "Confirm ThingSpeak Reporting",
                             "Stop sending humidity, temperature, and light to ThingSpeak?");
        return;
    }
    if (!ts.key_saved) {
        if (s_ts_status) {
            lv_label_set_text(s_ts_status, "Save a write API key before turning reporting on.");
        }
        return;
    }
    show_confirm_overlay(CONFIRM_TS_ENABLE, 0, "Confirm ThingSpeak Reporting",
                         "Send humidity, temperature, and light to ThingSpeak every 30 minutes?");
}

static void ts_send_now(lv_event_t *e)
{
    (void)e;
    hide_keyboard();
    const thingspeak_config_t ts = thingspeak_get();
    if (!ts.key_saved) {
        if (s_ts_status) {
            lv_label_set_text(s_ts_status, "Save a write API key before sending a reading.");
        }
        return;
    }
    show_confirm_overlay(CONFIRM_TS_SEND, 0, "Confirm ThingSpeak Report",
                         "Send the current humidity, temperature, and light readings now?");
}

static void ts_clear(lv_event_t *e)
{
    (void)e;
    hide_keyboard();
    show_confirm_overlay(CONFIRM_TS_CLEAR, 0, "Confirm Clear ThingSpeak",
                         "Remove the saved ThingSpeak channel and write API key?");
}

static lv_obj_t *add_thingspeak_field(lv_obj_t *parent, const char *label, const char *value,
                                      const char *placeholder, int max_len, bool password)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_height(row, 78);
    lv_obj_set_style_bg_color(row, lv_color_hex(COL_GLASS), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_80, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_radius(row, 12, 0);
    lv_obj_set_style_pad_all(row, 8, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *cap = plain_label(row, label, COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(cap, 0, 0);

    lv_obj_t *ta = lv_textarea_create(row);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_max_length(ta, max_len);
    lv_textarea_set_placeholder_text(ta, placeholder);
    lv_textarea_set_text(ta, value ? value : "");
    lv_textarea_set_password_mode(ta, password);
    lv_obj_set_height(ta, 44);
    lv_obj_set_style_text_font(ta, &lv_font_montserrat_16, 0);
    lv_obj_set_style_pad_ver(ta, 8, 0);
    lv_obj_set_style_pad_hor(ta, 10, 0);
    lv_obj_add_event_cb(ta, edit_text_focused, LV_EVENT_FOCUSED, NULL);
    lv_obj_add_event_cb(ta, keyboard_done, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(ta, keyboard_done, LV_EVENT_CANCEL, NULL);

    if (password) {
        lv_obj_set_width(ta, lv_pct(78));
        lv_obj_align(ta, LV_ALIGN_BOTTOM_LEFT, 0, 0);
        lv_obj_t *show = lv_button_create(row);
        lv_obj_set_size(show, 72, 36);
        lv_obj_align(show, LV_ALIGN_BOTTOM_RIGHT, 0, -4);
        lv_obj_set_style_bg_color(show, lv_color_hex(0x1A3320), 0);
        lv_obj_set_style_radius(show, 10, 0);
        lv_obj_set_style_shadow_width(show, 0, 0);
        lv_obj_add_event_cb(show, ts_toggle_key, LV_EVENT_CLICKED, NULL);
        lv_obj_t *show_lab = lv_label_create(show);
        lv_label_set_text(show_lab, "Show");
        lv_obj_set_style_text_color(show_lab, lv_color_hex(COL_TEXT), 0);
        lv_obj_center(show_lab);
    } else {
        lv_obj_set_width(ta, lv_pct(100));
        lv_obj_align(ta, LV_ALIGN_BOTTOM_MID, 0, 0);
    }
    return ta;
}

static void show_thingspeak(void)
{
    const thingspeak_config_t ts = thingspeak_get();
    plain_label(s_body, "ThingSpeak Reporting", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_t *hint = plain_label(s_body,
                                 "Enter the channel ID and write API key from thingspeak.com. "
                                 "The chamber posts humidity, temperature, and light every 30 minutes.",
                                 COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_width(hint, lv_pct(100));

    lv_obj_t *card = settings_card(s_body, 188);
    s_ts_status = plain_label(card, "", COL_TEXT, &lv_font_montserrat_12);
    lv_obj_set_width(s_ts_status, lv_pct(100));
    lv_label_set_long_mode(s_ts_status, LV_LABEL_LONG_WRAP);
    s_ts_seen[0] = '\0';
    refresh_thingspeak_status();

    s_ts_channel = add_thingspeak_field(s_body, "Channel ID", ts.channel_id, "Optional channel number",
                                        THINGSPEAK_CHANNEL_MAX - 1, false);
    s_ts_key = add_thingspeak_field(s_body, "Write API Key", "",
                                    ts.key_saved ? "Saved - leave blank to keep" : "Write API key",
                                    THINGSPEAK_KEY_MAX - 1, true);

    settings_btn(s_body, "SAVE API INFO", ts_save, NULL, 0x1F7A34);
    settings_btn(s_body, ts.enabled ? "TURN REPORTING OFF" : "TURN REPORTING ON",
                 ts_toggle_reporting, NULL, 0x1A3320);
    settings_btn(s_body, "SEND A READING NOW", ts_send_now, NULL, 0x1A3320);
    settings_btn(s_body, "CLEAR API INFO", ts_clear, NULL, 0x1A3320);
    settings_btn(s_body, "BACK", back_from_thingspeak, NULL, 0x1A3320);
}

static void refresh_ntfy_status(void)
{
    if (!s_settings_ntfy || s_ntfy_status == NULL) {
        return;
    }
    const ntfy_config_t cfg = ntfy_get();
    char wifi[64];
    wifi_mgr_status(wifi, sizeof(wifi));
    char stamp[256];
    snprintf(stamp, sizeof(stamp), "%s|%s|%d|%d|%d|%s",
             cfg.last_status, cfg.last_time, cfg.enabled ? 1 : 0,
             ntfy_alerts_enabled_count(&cfg), cfg.repeat_min, wifi);
    if (strcmp(s_ntfy_seen, stamp) == 0) {
        return;
    }
    strncpy(s_ntfy_seen, stamp, sizeof(s_ntfy_seen) - 1);
    s_ntfy_seen[sizeof(s_ntfy_seen) - 1] = '\0';

    char line[360];
    snprintf(line, sizeof(line),
             "Alerts  %s\nTopic  %s\nAccess token  %s\nWi-Fi  %s\n"
             "Alert types  %d of %d on\nSame alert wait  %d min\n"
             "Last alert  %s\nStatus  %s",
             cfg.enabled ? "ON" : "OFF",
             cfg.topic[0] ? cfg.topic : "not set",
             cfg.token_saved ? "saved" : "not set",
             wifi,
             ntfy_alerts_enabled_count(&cfg), NTFY_ALERT_COUNT, cfg.repeat_min,
             cfg.last_time[0] ? cfg.last_time : "never",
             cfg.last_status[0] ? cfg.last_status : "idle");
    lv_label_set_text(s_ntfy_status, line);
}

static void snapshot_ntfy_fields(void)
{
    s_ntfy_topic_edit[0] = '\0';
    s_ntfy_token_edit[0] = '\0';
    if (s_ntfy_topic) {
        strncpy(s_ntfy_topic_edit, lv_textarea_get_text(s_ntfy_topic), sizeof(s_ntfy_topic_edit) - 1);
        s_ntfy_topic_edit[sizeof(s_ntfy_topic_edit) - 1] = '\0';
    }
    if (s_ntfy_token) {
        strncpy(s_ntfy_token_edit, lv_textarea_get_text(s_ntfy_token), sizeof(s_ntfy_token_edit) - 1);
        s_ntfy_token_edit[sizeof(s_ntfy_token_edit) - 1] = '\0';
    }
}

static void back_from_ntfy(lv_event_t *e)
{
    (void)e;
    s_settings_ntfy = false;
    s_ntfy_status = NULL;
    s_ntfy_topic = NULL;
    s_ntfy_token = NULL;
    show_settings();
}

static void open_ntfy(lv_event_t *e)
{
    (void)e;
    s_settings_ntfy = true;
    s_ntfy_repeat_edit = ntfy_get().repeat_min;
    show_settings();
}

static void ntfy_toggle_token(lv_event_t *e)
{
    if (s_ntfy_token == NULL) {
        return;
    }
    lv_obj_t *btn = lv_event_get_target(e);
    const bool hidden = lv_textarea_get_password_mode(s_ntfy_token);
    lv_textarea_set_password_mode(s_ntfy_token, !hidden);
    lv_obj_t *label = lv_obj_get_child(btn, 0);
    if (label) {
        lv_label_set_text(label, hidden ? "Hide" : "Show");
    }
}

static void ntfy_save_ui(lv_event_t *e)
{
    (void)e;
    snapshot_ntfy_fields();
    hide_keyboard();
    if (!ntfy_valid_topic(s_ntfy_topic_edit)) {
        if (s_ntfy_status) {
            lv_label_set_text(s_ntfy_status, "Topic must be 4-47 letters, numbers, - or _.");
        }
        return;
    }
    if (s_ntfy_token_edit[0] && !ntfy_valid_token(s_ntfy_token_edit)) {
        if (s_ntfy_status) {
            lv_label_set_text(s_ntfy_status, "Access token must be 8-64 visible characters.");
        }
        return;
    }
    s_ntfy_enable_after_save = ntfy_get().enabled;
    show_confirm_overlay(CONFIRM_NTFY_SAVE, 0, "Confirm ntfy Setup",
                         "Save this ntfy topic and optional access token?");
}

static void ntfy_toggle_alerts(lv_event_t *e)
{
    (void)e;
    hide_keyboard();
    const ntfy_config_t cfg = ntfy_get();
    if (cfg.enabled) {
        show_confirm_overlay(CONFIRM_NTFY_DISABLE, 0, "Confirm ntfy Alerts",
                             "Stop sending chamber alerts to ntfy?");
        return;
    }
    if (!cfg.topic_saved) {
        if (s_ntfy_status) {
            lv_label_set_text(s_ntfy_status, "Save a topic before turning alerts on.");
        }
        return;
    }
    show_confirm_overlay(CONFIRM_NTFY_ENABLE, 0, "Confirm ntfy Alerts",
                         "Send chamber warnings to this ntfy topic?");
}

static void ntfy_send_test(lv_event_t *e)
{
    (void)e;
    hide_keyboard();
    const ntfy_config_t cfg = ntfy_get();
    if (!cfg.topic_saved) {
        if (s_ntfy_status) {
            lv_label_set_text(s_ntfy_status, "Save a topic before sending a test alert.");
        }
        return;
    }
    show_confirm_overlay(CONFIRM_NTFY_TEST, 0, "Confirm ntfy Test",
                         "Send a test notification to this ntfy topic?");
}

static void ntfy_clear_ui(lv_event_t *e)
{
    (void)e;
    hide_keyboard();
    show_confirm_overlay(CONFIRM_NTFY_CLEAR, 0, "Confirm Clear ntfy",
                         "Clear the saved ntfy topic and access token?");
}

static void ntfy_all_on(lv_event_t *e)
{
    (void)e;
    hide_keyboard();
    show_confirm_overlay(CONFIRM_NTFY_ALL_ON, 0, "Confirm All Alerts",
                         "Turn on every ntfy alert type?");
}

static void ntfy_all_off(lv_event_t *e)
{
    (void)e;
    hide_keyboard();
    show_confirm_overlay(CONFIRM_NTFY_ALL_OFF, 0, "Confirm All Alerts",
                         "Turn off every ntfy alert type?");
}

static void ntfy_toggle_one(lv_event_t *e)
{
    hide_keyboard();
    const int alert = (int)(intptr_t)lv_event_get_user_data(e);
    const ntfy_config_t cfg = ntfy_get();
    if (alert < 0 || alert >= NTFY_ALERT_COUNT) {
        return;
    }
    char message[96];
    snprintf(message, sizeof(message), "%s %s alerts?",
             cfg.alert_on[alert] ? "Turn off" : "Turn on",
             ntfy_alert_name((ntfy_alert_t)alert));
    show_confirm_overlay(CONFIRM_NTFY_ALERT, alert, "Confirm Alert Type", message);
}

static void ntfy_repeat_minus(lv_event_t *e)
{
    (void)e;
    hide_keyboard();
    if (s_ntfy_repeat_edit > NTFY_REPEAT_MIN_MIN) {
        s_ntfy_repeat_edit -= 5;
        if (s_ntfy_repeat_edit < NTFY_REPEAT_MIN_MIN) {
            s_ntfy_repeat_edit = NTFY_REPEAT_MIN_MIN;
        }
    }
    s_settings_ntfy = true;
    show_settings();
}

static void ntfy_repeat_plus(lv_event_t *e)
{
    (void)e;
    hide_keyboard();
    if (s_ntfy_repeat_edit < NTFY_REPEAT_MIN_MAX) {
        s_ntfy_repeat_edit += 5;
        if (s_ntfy_repeat_edit > NTFY_REPEAT_MIN_MAX) {
            s_ntfy_repeat_edit = NTFY_REPEAT_MIN_MAX;
        }
    }
    s_settings_ntfy = true;
    show_settings();
}

static void ntfy_save_repeat(lv_event_t *e)
{
    (void)e;
    hide_keyboard();
    if (!ntfy_valid_repeat_min(s_ntfy_repeat_edit)) {
        s_ntfy_repeat_edit = ntfy_get().repeat_min;
    }
    char message[96];
    snprintf(message, sizeof(message),
             "Wait %d minutes before sending the same alert again?", s_ntfy_repeat_edit);
    show_confirm_overlay(CONFIRM_NTFY_REPEAT, 0, "Confirm Alert Wait Time", message);
}

static lv_obj_t *add_ntfy_toggle_row(lv_obj_t *parent, const char *label, bool on, ntfy_alert_t alert)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_height(row, 56);
    lv_obj_set_style_bg_color(row, lv_color_hex(COL_GLASS), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_80, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_radius(row, 12, 0);
    lv_obj_set_style_pad_all(row, 8, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *name = plain_label(row, label, COL_TEXT, &lv_font_montserrat_16);
    lv_obj_align(name, LV_ALIGN_LEFT_MID, 4, 0);

    lv_obj_t *btn = lv_button_create(row);
    lv_obj_set_size(btn, 88, 36);
    lv_obj_align(btn, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(on ? 0x1F7A34 : 0x1A3320), 0);
    lv_obj_set_style_radius(btn, 10, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_add_event_cb(btn, ntfy_toggle_one, LV_EVENT_CLICKED, (void *)(intptr_t)alert);
    lv_obj_t *btn_lab = lv_label_create(btn);
    lv_label_set_text(btn_lab, on ? "ON" : "OFF");
    lv_obj_set_style_text_color(btn_lab, lv_color_hex(COL_TEXT), 0);
    lv_obj_center(btn_lab);
    return row;
}

static lv_obj_t *add_ntfy_field(lv_obj_t *parent, const char *label, const char *value,
                                const char *placeholder, int max_len, bool password)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_width(row, lv_pct(100));
    lv_obj_set_height(row, 78);
    lv_obj_set_style_bg_color(row, lv_color_hex(COL_GLASS), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_80, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_radius(row, 12, 0);
    lv_obj_set_style_pad_all(row, 8, 0);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *cap = plain_label(row, label, COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_pos(cap, 0, 0);

    lv_obj_t *ta = lv_textarea_create(row);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_max_length(ta, max_len);
    lv_textarea_set_placeholder_text(ta, placeholder);
    lv_textarea_set_text(ta, value ? value : "");
    lv_textarea_set_password_mode(ta, password);
    lv_obj_set_height(ta, 44);
    lv_obj_set_style_text_font(ta, &lv_font_montserrat_16, 0);
    lv_obj_set_style_pad_ver(ta, 8, 0);
    lv_obj_set_style_pad_hor(ta, 10, 0);
    lv_obj_add_event_cb(ta, edit_text_focused, LV_EVENT_FOCUSED, NULL);
    lv_obj_add_event_cb(ta, keyboard_done, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(ta, keyboard_done, LV_EVENT_CANCEL, NULL);

    if (password) {
        lv_obj_set_width(ta, lv_pct(78));
        lv_obj_align(ta, LV_ALIGN_BOTTOM_LEFT, 0, 0);
        lv_obj_t *show = lv_button_create(row);
        lv_obj_set_size(show, 72, 36);
        lv_obj_align(show, LV_ALIGN_BOTTOM_RIGHT, 0, -4);
        lv_obj_set_style_bg_color(show, lv_color_hex(0x1A3320), 0);
        lv_obj_set_style_radius(show, 10, 0);
        lv_obj_set_style_shadow_width(show, 0, 0);
        lv_obj_add_event_cb(show, ntfy_toggle_token, LV_EVENT_CLICKED, NULL);
        lv_obj_t *show_lab = lv_label_create(show);
        lv_label_set_text(show_lab, "Show");
        lv_obj_set_style_text_color(show_lab, lv_color_hex(COL_TEXT), 0);
        lv_obj_center(show_lab);
    } else {
        lv_obj_set_width(ta, lv_pct(100));
        lv_obj_align(ta, LV_ALIGN_BOTTOM_MID, 0, 0);
    }
    return ta;
}

static void show_ntfy(void)
{
    const ntfy_config_t cfg = ntfy_get();
    if (!ntfy_valid_repeat_min(s_ntfy_repeat_edit)) {
        s_ntfy_repeat_edit = cfg.repeat_min;
    }
    plain_label(s_body, "ntfy Alerts", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_t *hint = plain_label(s_body,
                                 "Install the free ntfy app, subscribe to this topic, then turn alerts on. "
                                 "Choose all alerts or only the ones you want, and set how long to wait before sending the same alert again.",
                                 COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_width(hint, lv_pct(100));

    lv_obj_t *card = settings_card(s_body, 188);
    s_ntfy_status = plain_label(card, "", COL_TEXT, &lv_font_montserrat_12);
    lv_obj_set_width(s_ntfy_status, lv_pct(100));
    lv_label_set_long_mode(s_ntfy_status, LV_LABEL_LONG_WRAP);
    s_ntfy_seen[0] = '\0';
    refresh_ntfy_status();

    s_ntfy_topic = add_ntfy_field(s_body, "Topic", cfg.topic, "myco-chamber",
                                  NTFY_TOPIC_MAX - 1, false);
    s_ntfy_token = add_ntfy_field(s_body, "Access Token", "",
                                  cfg.token_saved ? "Saved - leave blank to keep" : "Optional for private topics",
                                  NTFY_TOKEN_MAX - 1, true);

    settings_btn(s_body, "SAVE ALERT INFO", ntfy_save_ui, NULL, 0x1F7A34);
    settings_btn(s_body, cfg.enabled ? "TURN ALERTS OFF" : "TURN ALERTS ON",
                 ntfy_toggle_alerts, NULL, 0x1A3320);

    plain_label(s_body, "Alert Types", COL_TEXT, &lv_font_montserrat_16);
    settings_btn(s_body, "TURN ALL ALERTS ON", ntfy_all_on, NULL, 0x1F7A34);
    settings_btn(s_body, "TURN ALL ALERTS OFF", ntfy_all_off, NULL, 0x1A3320);
    for (int i = 0; i < NTFY_ALERT_COUNT; i++) {
        add_ntfy_toggle_row(s_body, ntfy_alert_name((ntfy_alert_t)i), cfg.alert_on[i], (ntfy_alert_t)i);
    }

    lv_obj_t *repeat = lv_obj_create(s_body);
    lv_obj_set_width(repeat, lv_pct(100));
    lv_obj_set_height(repeat, 72);
    lv_obj_set_style_bg_color(repeat, lv_color_hex(COL_GLASS), 0);
    lv_obj_set_style_bg_opa(repeat, LV_OPA_80, 0);
    lv_obj_set_style_border_color(repeat, lv_color_hex(COL_LINE), 0);
    lv_obj_set_style_border_width(repeat, 1, 0);
    lv_obj_set_style_radius(repeat, 12, 0);
    lv_obj_set_style_pad_all(repeat, 8, 0);
    lv_obj_clear_flag(repeat, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *repeat_lab = plain_label(repeat, "Wait between same alerts", COL_MUTED, &lv_font_montserrat_12);
    lv_obj_align(repeat_lab, LV_ALIGN_TOP_LEFT, 4, 0);
    lv_obj_t *minus = lv_button_create(repeat);
    lv_obj_set_size(minus, 48, 32);
    lv_obj_align(minus, LV_ALIGN_BOTTOM_LEFT, 4, 0);
    lv_obj_set_style_bg_color(minus, lv_color_hex(0x1A3320), 0);
    lv_obj_add_event_cb(minus, ntfy_repeat_minus, LV_EVENT_CLICKED, NULL);
    lv_obj_t *minus_lab = lv_label_create(minus);
    lv_label_set_text(minus_lab, "-");
    lv_obj_center(minus_lab);
    lv_obj_t *value = plain_label(repeat, "", COL_TEXT, &lv_font_montserrat_16);
    lv_label_set_text_fmt(value, "%d min", s_ntfy_repeat_edit);
    lv_obj_align(value, LV_ALIGN_BOTTOM_MID, 0, -4);
    lv_obj_t *plus = lv_button_create(repeat);
    lv_obj_set_size(plus, 48, 32);
    lv_obj_align(plus, LV_ALIGN_BOTTOM_RIGHT, -4, 0);
    lv_obj_set_style_bg_color(plus, lv_color_hex(0x1F7A34), 0);
    lv_obj_add_event_cb(plus, ntfy_repeat_plus, LV_EVENT_CLICKED, NULL);
    lv_obj_t *plus_lab = lv_label_create(plus);
    lv_label_set_text(plus_lab, "+");
    lv_obj_center(plus_lab);
    settings_btn(s_body, "SAVE ALERT WAIT TIME", ntfy_save_repeat, NULL, 0x1F7A34);

    settings_btn(s_body, "SEND A TEST ALERT", ntfy_send_test, NULL, 0x1A3320);
    settings_btn(s_body, "CLEAR ALERT INFO", ntfy_clear_ui, NULL, 0x1A3320);
    settings_btn(s_body, "BACK", back_from_ntfy, NULL, 0x1A3320);
}

static void show_settings(void)
{
    if (s_settings_fw_notes) {
        show_ota_notes(false);
        return;
    }
    use_settings_screen();
    if (s_settings_restore) {
        show_restore_profiles();
        return;
    }
    if (s_settings_light_cal) {
        show_light_cal();
        return;
    }
    if (s_settings_fw) {
        show_firmware_settings();
        return;
    }
    if (s_settings_crash) {
        show_crash_logs();
        return;
    }
    if (s_settings_thingspeak) {
        show_thingspeak();
        return;
    }
    if (s_settings_ntfy) {
        show_ntfy();
        return;
    }

    const settings_t settings = settings_get();
    const light_cal_info_t cal = light_cal_info();
    char wifi[64];
    wifi_mgr_status(wifi, sizeof(wifi));

    plain_label(s_body, "Settings", COL_TEXT, &lv_font_montserrat_20);
    lv_obj_t *sub = plain_label(s_body, "Chamber status, network, firmware, and saved defaults.",
                                COL_MUTED, &lv_font_montserrat_12);
    lv_obj_set_width(sub, lv_pct(100));

    lv_obj_t *status = settings_card(s_body, 136);
    char line[360];
    snprintf(line, sizeof(line),
             "%s\nClock  %s\nSD card  %s\nHumidity  %d-%d%% RH, cutoff %d%%\n"
             "LED  %02d:%02d-%02d:%02d   %d%%\nLight sensor  GPIO%d, full scale %d\n"
             "API token  %s",
             wifi, time_mgr_status(), storage_sd_mounted() ? "mounted" : "missing",
             settings.rh_low, settings.rh_high, settings.rh_cutoff,
             settings.led_on_min / 60, settings.led_on_min % 60,
             settings.led_off_min / 60, settings.led_off_min % 60, settings.led_brightness,
             cal.gpio, cal.full_scale_raw, settings_api_token());
    lv_obj_t *info = plain_label(status, line, COL_TEXT, &lv_font_montserrat_12);
    lv_obj_set_width(info, lv_pct(100));
    lv_label_set_long_mode(info, LV_LABEL_LONG_WRAP);

    lv_obj_t *grid = lv_obj_create(s_body);
    lv_obj_set_width(grid, lv_pct(100));
    lv_obj_set_height(grid, 392);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_style_pad_all(grid, 0, 0);
    lv_obj_set_style_pad_row(grid, 8, 0);
    lv_obj_set_style_pad_column(grid, 8, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_clear_flag(grid, LV_OBJ_FLAG_SCROLLABLE);

    settings_tile(grid, LV_SYMBOL_WIFI, "Wi-Fi Setup", "Change the chamber network", open_setup, NULL);
    settings_tile(grid, LV_SYMBOL_DOWNLOAD, "Firmware Update", "Check GitHub or microSD",
                  open_firmware_settings, NULL);
    settings_tile(grid, LV_SYMBOL_LIST, "Restore Profiles", "Reset a species to defaults",
                  open_restore_profiles, NULL);
    settings_tile(grid, LV_SYMBOL_LOOP, "Circ Fan 2",
                  settings.circ2_installed ? "Marked installed" : "Mark as installed",
                  toggle_circ2, NULL);
    settings_tile(grid, LV_SYMBOL_SAVE, "Backup", "Save settings and light calibration",
                  backup_now, NULL);
    settings_tile(grid, LV_SYMBOL_EYE_OPEN, "Light Calibration", "Set what 100% light means",
                  open_light_cal, NULL);
    const thingspeak_config_t ts = thingspeak_get();
    settings_tile(grid, LV_SYMBOL_UPLOAD, "ThingSpeak",
                  ts.enabled ? "Reporting every 30 min" : (ts.key_saved ? "API saved, reporting off" : "Set channel and API key"),
                  open_thingspeak, NULL);
    const ntfy_config_t ntfy = ntfy_get();
    settings_tile(grid, LV_SYMBOL_BELL, "ntfy Alerts",
                  ntfy.enabled ? "Phone alerts on" : "Set topic for phone alerts",
                  open_ntfy, NULL);
    settings_tile(grid, LV_SYMBOL_WARNING, "Factory Reset", "Restore chamber defaults",
                  factory_reset, NULL);
    char crash_note[32];
    const int crashes = crash_log_count();
    if (crashes == 0) {
        snprintf(crash_note, sizeof(crash_note), "No crashes recorded");
    } else if (crashes == 1) {
        snprintf(crash_note, sizeof(crash_note), "1 crash recorded");
    } else {
        snprintf(crash_note, sizeof(crash_note), "%d crashes recorded", crashes);
    }
    settings_tile(grid, LV_SYMBOL_WARNING, "Crash Logs", crash_note, open_crash_logs, NULL);
}

static void finish_setup(void)
{
    settings_mark_setup_done();
    s_setup_from_settings = false;
    show_home();
}

static void skip_wifi(lv_event_t *e)
{
    (void)e;
    finish_setup();
}

static void back_from_setup(lv_event_t *e)
{
    (void)e;
    s_setup_from_settings = false;
    show_settings();
}

static void show_connecting(void);

static void begin_connect(void)
{
    settings_set_wifi(s_ssid, s_pass);
    wifi_mgr_connect(s_ssid, s_pass);
    show_connecting();
}

static void connect_wifi(lv_event_t *e)
{
    (void)e;
    if (s_pass_ta) {
        strncpy(s_pass, lv_textarea_get_text(s_pass_ta), sizeof(s_pass) - 1);
    }
    if (s_ssid[0] == '\0') {
        return;
    }
    begin_connect();
}

static void toggle_password(lv_event_t *e)
{
    lv_obj_t *btn = lv_event_get_target(e);
    const bool hidden = lv_textarea_get_password_mode(s_pass_ta);
    lv_textarea_set_password_mode(s_pass_ta, !hidden);
    lv_obj_t *label = lv_obj_get_child(btn, 0);
    lv_label_set_text(label, hidden ? "Hide" : "Show");
}

static void show_password(void);
static void show_setup(void);

static void back_to_networks(lv_event_t *e)
{
    (void)e;
    show_setup();
}

static void pick_ssid(lv_event_t *e)
{
    const int index = (int)(intptr_t)lv_event_get_user_data(e);
    if (index < 0 || index >= s_scan_count) {
        return;
    }
    strncpy(s_ssid, s_scan[index].ssid, sizeof(s_ssid) - 1);
    s_pass[0] = '\0';
    if (s_scan[index].open) {
        begin_connect();
        return;
    }
    show_password();
}

static lv_obj_t *setup_text_btn(lv_obj_t *parent, const char *text, lv_event_cb_t cb)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_height(btn, 36);
    lv_obj_set_style_bg_opa(btn, LV_OPA_TRANSP, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, lv_color_hex(0x0A64FF), 0);
    lv_obj_center(label);
    return btn;
}

static void add_signal_bars(lv_obj_t *parent, int rssi)
{
    int level = 1;
    if (rssi >= -55) {
        level = 4;
    } else if (rssi >= -67) {
        level = 3;
    } else if (rssi >= -75) {
        level = 2;
    }
    lv_obj_t *bars = lv_obj_create(parent);
    lv_obj_set_size(bars, 28, 18);
    lv_obj_set_style_bg_opa(bars, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(bars, 0, 0);
    lv_obj_set_style_pad_all(bars, 0, 0);
    lv_obj_set_flex_flow(bars, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bars, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_column(bars, 2, 0);
    lv_obj_clear_flag(bars, LV_OBJ_FLAG_CLICKABLE);
    for (int i = 1; i <= 4; i++) {
        lv_obj_t *bar = lv_obj_create(bars);
        lv_obj_set_size(bar, 4, 4 + i * 3);
        lv_obj_set_style_radius(bar, 1, 0);
        lv_obj_set_style_border_width(bar, 0, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(i <= level ? 0x1C1C1E : 0xC7C7CC), 0);
        lv_obj_clear_flag(bar, LV_OBJ_FLAG_CLICKABLE);
    }
}

static void dedup_scan(void)
{
    for (int i = 0; i < s_scan_count; i++) {
        for (int j = i + 1; j < s_scan_count; j++) {
            if (s_scan[j].rssi > s_scan[i].rssi) {
                wifi_scan_item_t tmp = s_scan[i];
                s_scan[i] = s_scan[j];
                s_scan[j] = tmp;
            }
        }
    }
    int kept = 0;
    for (int i = 0; i < s_scan_count; i++) {
        if (s_scan[i].ssid[0] == '\0') {
            continue;
        }
        bool seen = false;
        for (int j = 0; j < kept; j++) {
            if (strcmp(s_scan[j].ssid, s_scan[i].ssid) == 0) {
                seen = true;
                break;
            }
        }
        if (!seen) {
            s_scan[kept++] = s_scan[i];
        }
    }
    s_scan_count = kept;
}

static void prepare_setup_body(void)
{
    s_connecting = false;
    set_nav_visible(false);
    clear_body();
    if (s_bg) {
        lv_obj_add_flag(s_bg, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(0xF2F2F7), 0);
    lv_obj_set_style_bg_opa(s_body, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_body, lv_color_hex(0xF2F2F7), 0);
    lv_obj_set_layout(s_body, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
}

static void show_password(void)
{
    prepare_setup_body();
    lv_obj_set_style_pad_all(s_body, 10, 0);

    lv_obj_t *top = lv_obj_create(s_body);
    lv_obj_set_width(top, lv_pct(100));
    lv_obj_set_height(top, 40);
    lv_obj_set_style_bg_opa(top, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(top, 0, 0);
    lv_obj_set_style_pad_all(top, 0, 0);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    setup_text_btn(top, "Back", back_to_networks);
    lv_obj_t *title = lv_label_create(top);
    lv_label_set_text(title, s_ssid);
    lv_obj_set_style_text_color(title, lv_color_hex(0x1C1C1E), 0);
    setup_text_btn(top, "Skip", skip_wifi);

    lv_obj_t *card = lv_obj_create(s_body);
    lv_obj_set_width(card, lv_pct(100));
    lv_obj_set_height(card, 52);
    lv_obj_set_style_bg_color(card, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_pad_hor(card, 12, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_pass_ta = lv_textarea_create(card);
    lv_textarea_set_password_mode(s_pass_ta, true);
    lv_textarea_set_one_line(s_pass_ta, true);
    lv_textarea_set_placeholder_text(s_pass_ta, "Password");
    lv_obj_set_flex_grow(s_pass_ta, 1);
    lv_obj_set_style_border_width(s_pass_ta, 0, 0);

    lv_obj_t *show = lv_button_create(card);
    lv_obj_set_style_bg_opa(show, LV_OPA_TRANSP, 0);
    lv_obj_set_style_shadow_width(show, 0, 0);
    lv_obj_add_event_cb(show, toggle_password, LV_EVENT_CLICKED, NULL);
    lv_obj_t *show_label = lv_label_create(show);
    lv_label_set_text(show_label, "Show");
    lv_obj_set_style_text_color(show_label, lv_color_hex(0x0A64FF), 0);

    lv_obj_t *connect = lv_button_create(s_body);
    lv_obj_set_width(connect, lv_pct(100));
    lv_obj_set_height(connect, 42);
    lv_obj_set_style_bg_color(connect, lv_color_hex(0x0A64FF), 0);
    lv_obj_set_style_radius(connect, 12, 0);
    lv_obj_add_event_cb(connect, connect_wifi, LV_EVENT_CLICKED, NULL);
    lv_obj_t *connect_label = lv_label_create(connect);
    lv_label_set_text(connect_label, "Connect");
    lv_obj_center(connect_label);

    show_keyboard_for(s_pass_ta);
}

static void cancel_connect(lv_event_t *e)
{
    (void)e;
    s_connecting = false;
    show_setup();
}

static void show_connecting(void)
{
    s_connecting = true;
    s_connect_started_us = esp_timer_get_time();
    set_nav_visible(false);
    clear_body();
    if (s_bg) {
        lv_obj_add_flag(s_bg, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(0xF2F2F7), 0);
    lv_obj_set_style_bg_opa(s_body, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_body, lv_color_hex(0xF2F2F7), 0);
    lv_obj_set_layout(s_body, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(s_body, 16, 0);
    lv_obj_set_flex_align(s_body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *spinner = lv_spinner_create(s_body);
    lv_obj_set_size(spinner, 48, 48);
    lv_spinner_set_anim_params(spinner, 1000, 60);

    s_connect_label = lv_label_create(s_body);
    lv_label_set_text_fmt(s_connect_label, "Connecting to %s...", s_ssid);
    lv_obj_set_style_text_color(s_connect_label, lv_color_hex(0x1C1C1E), 0);
    lv_obj_set_style_text_font(s_connect_label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_align(s_connect_label, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *hint = lv_label_create(s_body);
    lv_label_set_text(hint, "Waiting for the network and an IP address.");
    lv_obj_set_style_text_color(hint, lv_color_hex(0x6C6C70), 0);

    setup_text_btn(s_body, "Cancel", cancel_connect);
    s_connecting = true;
}

static void show_connect_failed(void)
{
    s_connecting = false;
    set_nav_visible(false);
    clear_body();
    if (s_bg) {
        lv_obj_add_flag(s_bg, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_root, lv_color_hex(0xF2F2F7), 0);
    lv_obj_set_style_bg_opa(s_body, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_body, lv_color_hex(0xF2F2F7), 0);
    lv_obj_set_layout(s_body, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(s_body, 16, 0);
    lv_obj_set_flex_align(s_body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *title = lv_label_create(s_body);
    lv_label_set_text_fmt(title, "Could not connect to %s", s_ssid);
    lv_obj_set_style_text_color(title, lv_color_hex(0x1C1C1E), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);

    lv_obj_t *hint = lv_label_create(s_body);
    lv_label_set_text(hint, "Check the password and try again.");
    lv_obj_set_style_text_color(hint, lv_color_hex(0x6C6C70), 0);

    setup_text_btn(s_body, "Back to Networks", cancel_connect);
    setup_text_btn(s_body, "Skip", skip_wifi);
}

static void rescan_wifi(lv_event_t *e)
{
    (void)e;
    show_setup();
}

static void show_setup(void)
{
    prepare_setup_body();
    lv_obj_set_style_pad_all(s_body, 10, 0);

    lv_obj_t *top = lv_obj_create(s_body);
    lv_obj_set_width(top, lv_pct(100));
    lv_obj_set_height(top, 36);
    lv_obj_set_style_bg_opa(top, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(top, 0, 0);
    lv_obj_set_style_pad_all(top, 0, 0);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    if (s_setup_from_settings) {
        setup_text_btn(top, "Back", back_from_setup);
    } else {
        lv_obj_t *spacer = lv_obj_create(top);
        lv_obj_set_size(spacer, 64, 10);
        lv_obj_set_style_bg_opa(spacer, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(spacer, 0, 0);
    }
    lv_obj_t *title = lv_label_create(top);
    lv_label_set_text(title, "Wi-Fi");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0x1C1C1E), 0);
    setup_text_btn(top, "Skip", skip_wifi);

    lv_obj_t *hint = lv_label_create(s_body);
    lv_label_set_text(hint, "Choose a network. The chamber can run without internet.");
    lv_obj_set_style_text_color(hint, lv_color_hex(0x6C6C70), 0);

    lv_obj_t *list = lv_obj_create(s_body);
    lv_obj_set_width(list, lv_pct(100));
    lv_obj_set_flex_grow(list, 1);
    lv_obj_set_style_bg_color(list, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_radius(list, 12, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_all(list, 0, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);

    s_scan_count = 0;
    if (!wifi_mgr_scan(s_scan, &s_scan_count)) {
        lv_obj_t *fail = lv_label_create(list);
        lv_label_set_text(fail, "  Could not scan. Skip to continue.");
        lv_obj_set_style_text_color(fail, lv_color_hex(0x6C6C70), 0);
    } else {
        dedup_scan();
        if (s_scan_count == 0) {
            lv_obj_t *none = lv_label_create(list);
            lv_label_set_text(none, "  No networks found.");
            lv_obj_set_style_text_color(none, lv_color_hex(0x6C6C70), 0);
        }
        for (int i = 0; i < s_scan_count; i++) {
            lv_obj_t *row = lv_button_create(list);
            lv_obj_set_width(row, lv_pct(100));
            lv_obj_set_height(row, 44);
            lv_obj_set_style_bg_color(row, lv_color_hex(0xFFFFFF), 0);
            lv_obj_set_style_radius(row, 0, 0);
            lv_obj_set_style_shadow_width(row, 0, 0);
            lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
            lv_obj_set_style_border_width(row, 1, 0);
            lv_obj_set_style_border_color(row, lv_color_hex(0xE5E5EA), 0);
            lv_obj_set_style_pad_hor(row, 14, 0);
            lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_add_event_cb(row, pick_ssid, LV_EVENT_CLICKED, (void *)(intptr_t)i);

            lv_obj_t *name = lv_label_create(row);
            lv_label_set_text(name, s_scan[i].ssid);
            lv_obj_set_style_text_color(name, lv_color_hex(0x1C1C1E), 0);
            lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
            lv_obj_set_flex_grow(name, 1);

            lv_obj_t *meta = lv_obj_create(row);
            lv_obj_set_size(meta, 168, 22);
            lv_obj_set_style_bg_opa(meta, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(meta, 0, 0);
            lv_obj_set_style_pad_all(meta, 0, 0);
            lv_obj_set_flex_flow(meta, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(meta, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_pad_column(meta, 8, 0);
            lv_obj_clear_flag(meta, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_t *strength = lv_label_create(meta);
            lv_label_set_text(strength, "Signal Strength");
            lv_obj_set_style_text_color(strength, lv_color_hex(0x8E8E93), 0);
            add_signal_bars(meta, s_scan[i].rssi);
        }
    }

    lv_obj_t *footer = lv_obj_create(s_body);
    lv_obj_set_width(footer, lv_pct(100));
    lv_obj_set_height(footer, 40);
    lv_obj_set_style_bg_opa(footer, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(footer, 0, 0);
    lv_obj_set_style_pad_all(footer, 0, 0);
    lv_obj_set_flex_flow(footer, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(footer, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    setup_text_btn(footer, "Scan Again", rescan_wifi);
}

static void attach_background(void)
{
    s_bg = lv_image_create(s_root);
    lv_image_set_src(s_bg, ui_assets_bg());
    lv_obj_set_size(s_bg, 800, 480);
    lv_obj_set_pos(s_bg, 0, 0);
    lv_obj_add_flag(s_bg, LV_OBJ_FLAG_FLOATING);
    lv_obj_clear_flag(s_bg, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_move_background(s_bg);
}

static void splash_finish(void)
{
    s_splash_active = false;
    s_splash_bar = NULL;
    s_splash_label = NULL;
    lv_obj_clean(s_root);
    lv_obj_set_layout(s_root, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(s_root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(s_root, 0, 0);
    s_bg = NULL;
    attach_background();
    s_body = lv_obj_create(s_root);
    lv_obj_set_width(s_body, lv_pct(100));
    lv_obj_set_flex_grow(s_body, 1);
    lv_obj_set_style_bg_color(s_body, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_border_width(s_body, 0, 0);
    lv_obj_set_style_radius(s_body, 0, 0);
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(s_body, 8, 0);
    add_nav();
    s_kb = lv_keyboard_create(s_root);
    lv_obj_set_size(s_kb, 800, 220);
    lv_obj_align(s_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_add_flag(s_kb, LV_OBJ_FLAG_FLOATING);
    lv_obj_add_event_cb(s_kb, keyboard_done, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(s_kb, keyboard_done, LV_EVENT_CANCEL, NULL);
    lv_obj_add_flag(s_kb, LV_OBJ_FLAG_HIDDEN);
    if (!settings_get().setup_done) {
        s_setup_from_settings = false;
        show_setup();
    } else {
        show_home();
    }
}

static bool splash_wifi_ready(void)
{
    const settings_t settings = settings_get();
    if (!settings.setup_done || !settings.wifi_configured) {
        return true;
    }
    return wifi_mgr_connected();
}

static void splash_update(void)
{
    if (!s_splash_active || s_splash_bar == NULL) {
        return;
    }

    const int64_t elapsed_ms = (esp_timer_get_time() - s_splash_started_us) / 1000;
    const bool min_time_done = elapsed_ms >= 3000;
    const bool wifi_ready = splash_wifi_ready();
    const bool wifi_timeout = elapsed_ms >= 15000;
    int progress = (int)((elapsed_ms * 90) / 3000);
    if (progress > 90) {
        progress = 90;
    }
    if (min_time_done && (wifi_ready || wifi_timeout)) {
        progress = 100;
    }
    lv_bar_set_value(s_splash_bar, progress, LV_ANIM_OFF);

    if (!min_time_done) {
        lv_label_set_text(s_splash_label, "Loading");
    } else if (!wifi_ready && !wifi_timeout) {
        lv_label_set_text(s_splash_label, "Connecting Wi-Fi");
    } else {
        lv_label_set_text(s_splash_label, "Ready");
    }

    if (min_time_done && (wifi_ready || wifi_timeout)) {
        splash_finish();
    }
}

bool ui_create(void)
{
    if (bsp_display_lock(UINT32_MAX) != ESP_OK) {
        return false;
    }
    ui_assets_init();
    s_root = lv_screen_active();
    lv_obj_set_style_bg_color(s_root, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_pad_all(s_root, 0, 0);
    lv_obj_set_layout(s_root, LV_LAYOUT_NONE);

    lv_obj_t *splash = lv_image_create(s_root);
    lv_image_set_src(splash, ui_assets_splash());
    lv_obj_set_pos(splash, 0, 0);

    s_splash_bar = lv_bar_create(s_root);
    lv_obj_set_size(s_splash_bar, 360, 14);
    lv_obj_set_pos(s_splash_bar, 220, 332);
    lv_bar_set_range(s_splash_bar, 0, 100);
    lv_bar_set_value(s_splash_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_splash_bar, lv_color_hex(0x12301A), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_splash_bar, LV_OPA_80, LV_PART_MAIN);
    lv_obj_set_style_radius(s_splash_bar, 7, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_splash_bar, lv_color_hex(COL_ON), LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_splash_bar, 7, LV_PART_INDICATOR);

    s_splash_label = lv_label_create(s_root);
    lv_label_set_text(s_splash_label, "Loading");
    lv_obj_set_style_text_color(s_splash_label, lv_color_hex(COL_TEXT), 0);
    lv_obj_set_style_text_font(s_splash_label, &lv_font_montserrat_14, 0);
    lv_obj_set_width(s_splash_label, 360);
    lv_obj_set_style_text_align(s_splash_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_splash_label, 220, 352);

    s_splash_active = true;
    s_splash_started_us = esp_timer_get_time();
    s_ready = true;
    bsp_display_unlock();
    ESP_LOGI(TAG, "Splash started");
    return true;
}

void ui_refresh(void)
{
    if (!s_ready) {
        return;
    }
    if (bsp_display_lock(150) != ESP_OK) {
        return;
    }
    if (s_splash_active) {
        splash_update();
        bsp_display_unlock();
        return;
    }
    if (s_body == NULL) {
        bsp_display_unlock();
        return;
    }
    if (s_connecting && s_connect_label != NULL && lv_obj_get_screen(s_connect_label) != NULL) {
        if (wifi_mgr_connected()) {
            s_connecting = false;
            finish_setup();
        } else if ((esp_timer_get_time() - s_connect_started_us) > 20000000) {
            show_connect_failed();
        } else {
            lv_label_set_text_fmt(s_connect_label, "Connecting to %s...", s_ssid);
        }
        bsp_display_unlock();
        return;
    }
    if (s_ota_progress) {
        const ota_status_t ota = ota_mgr_status();
        if (s_ota_progress_lab) {
            lv_label_set_text(s_ota_progress_lab, ota.status[0] ? ota.status : "Working");
        }
        if (s_ota_progress_bar) {
            lv_bar_set_value(s_ota_progress_bar, ota.progress_pct, LV_ANIM_OFF);
        }
        if (s_ota_progress_pct) {
            lv_label_set_text_fmt(s_ota_progress_pct, "%d%%", ota.progress_pct);
        }
        if (ota.state == OTA_STATE_FAILED) {
            s_ota_progress = false;
            s_ota_progress_lab = NULL;
            s_ota_progress_bar = NULL;
            s_ota_progress_pct = NULL;
            s_settings_fw = true;
            show_settings();
        }
        bsp_display_unlock();
        return;
    }
    if (s_home_active) {
        refresh_home();
    }
    if (s_ctrl_active) {
        refresh_manual();
    }
    if (s_page == PAGE_SET && s_settings_light_cal) {
        refresh_light_cal();
    }
    if (s_page == PAGE_SET && s_settings_thingspeak) {
        refresh_thingspeak_status();
    }
    if (s_page == PAGE_SET && s_settings_ntfy) {
        refresh_ntfy_status();
    }
    if (s_page == PAGE_SET && s_settings_fw && !s_settings_fw_notes && !s_ota_grow_confirm) {
        const ota_status_t ota = ota_mgr_status();
        if (strcmp(s_fw_status_seen, ota.status) != 0) {
            strncpy(s_fw_status_seen, ota.status, sizeof(s_fw_status_seen) - 1);
            show_settings();
        }
    }
    check_dew_point_warning();
    check_mister_current_warning();
    if (!s_ota_prompt && !s_settings_fw_notes && !s_ota_grow_confirm && !s_confirm_overlay &&
        !s_dew_overlay && !s_mister_overlay && ota_mgr_should_prompt()) {
        show_ota_prompt();
    }
    bsp_display_unlock();
}
