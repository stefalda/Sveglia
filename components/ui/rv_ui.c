#include "rv_ui.h"

#include <stdio.h>
#include <string.h>

#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "lvgl.h"
#include "rv_alarm.h"
#include "rv_alarm_core.h"
#include "rv_audio.h"
#include "rv_board.h"
#include "rv_clock.h"
#include "rv_net.h"
#include "rv_sensors.h"
#include "rv_settings.h"
#include "rv_strings.h"

static const char *TAG = "rv_ui";

/* ---------------------------------------------------------------- tema */

#define COL_BG 0x08090B
#define COL_PANEL 0x171A1F
#define COL_PANEL_HI 0x21262E
#define COL_TEXT 0xEDEFF2
#define COL_DIM 0x8B939C
#define COL_ACCENT 0x4C8DFF
#define COL_ALARM 0xFF5252

#define SCR_W 240
#define SCR_H 320

static lv_obj_t *s_scr_home;
static lv_obj_t *s_scr_alarms;
static lv_obj_t *s_scr_edit;
static lv_obj_t *s_scr_settings;
static lv_obj_t *s_scr_ring;

static lv_obj_t *s_lbl_time;
static lv_obj_t *s_lbl_date;
static lv_obj_t *s_lbl_env;
static lv_obj_t *s_lbl_next;
static lv_obj_t *s_lbl_status;
static lv_obj_t *s_lbl_batt;

static lv_obj_t *s_list;
static lv_obj_t *s_roller_h;
static lv_obj_t *s_roller_m;
static lv_obj_t *s_day_btn[RV_ALARM_DAYS];
static lv_obj_t *s_sw_enabled;
static lv_obj_t *s_lbl_edit_title;
static lv_obj_t *s_sl_snooze;

static lv_obj_t *s_ring_time;
static lv_obj_t *s_ring_days;

static lv_obj_t *s_sl_bright;
static lv_obj_t *s_sl_volume;
static lv_obj_t *s_lbl_info;

static rv_alarm_cfg_t s_edit_cfg;
static uint8_t s_day_mask;
static bool s_list_dirty = true;
static bool s_ring_shown;

static char s_hour_opts[24 * 4 + 1];
static char s_min_opts[60 * 4 + 1];

/* ---------------------------------------------------------------- helper */

static void style_screen(lv_obj_t *scr)
{
    lv_obj_set_style_bg_color(scr, lv_color_hex(COL_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
}

static lv_obj_t *make_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, lv_align_t align, int x, int y,
                            const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_align(l, align, x, y);
    return l;
}

static lv_obj_t *make_button(lv_obj_t *parent, const char *text, int w, int h, uint32_t bg, lv_event_cb_t cb,
                             void *user_data)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT), 0);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user_data);
    return b;
}

static void load_screen(lv_obj_t *scr)
{
    if (scr) lv_screen_load(scr);
}

void rv_ui_show_home(void)
{
    load_screen(s_scr_home);
}

/* ---------------------------------------------------------------- home */

static void on_home_alarms(lv_event_t *e)
{
    (void)e;
    s_list_dirty = true;
    load_screen(s_scr_alarms);
}

static void on_home_settings(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_settings);
}

static void build_home(void)
{
    s_scr_home = lv_obj_create(NULL);
    style_screen(s_scr_home);

    s_lbl_time = make_label(s_scr_home, &lv_font_montserrat_48, COL_TEXT, LV_ALIGN_TOP_MID, 0, 36, "--:--");
    s_lbl_date = make_label(s_scr_home, &lv_font_montserrat_16, COL_DIM, LV_ALIGN_TOP_MID, 0, 104, "");
    s_lbl_env = make_label(s_scr_home, &lv_font_montserrat_20, COL_TEXT, LV_ALIGN_TOP_MID, 0, 136, "--");

    lv_obj_t *card = lv_obj_create(s_scr_home);
    lv_obj_set_size(card, 208, 56);
    lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 176);
    lv_obj_set_style_bg_color(card, lv_color_hex(COL_PANEL), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 8, 0);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(card, on_home_alarms, LV_EVENT_CLICKED, NULL);

    make_label(card, &lv_font_montserrat_14, COL_DIM, LV_ALIGN_TOP_LEFT, 2, 0, rv_str.next_alarm);
    s_lbl_next = make_label(card, &lv_font_montserrat_20, COL_TEXT, LV_ALIGN_BOTTOM_LEFT, 2, 0, rv_str.no_next_alarm);
    s_lbl_batt = make_label(card, &lv_font_montserrat_14, COL_DIM, LV_ALIGN_BOTTOM_RIGHT, -2, 0, "");

    lv_obj_t *btn_alarms = make_button(s_scr_home, rv_str.alarms, 106, 46, COL_PANEL_HI, on_home_alarms, NULL);
    lv_obj_align(btn_alarms, LV_ALIGN_BOTTOM_LEFT, 10, -10);
    lv_obj_t *btn_settings = make_button(s_scr_home, rv_str.settings, 106, 46, COL_PANEL_HI, on_home_settings, NULL);
    lv_obj_align(btn_settings, LV_ALIGN_BOTTOM_RIGHT, -10, -10);

    s_lbl_status = make_label(s_scr_home, &lv_font_montserrat_14, COL_DIM, LV_ALIGN_BOTTOM_MID, 0, -64, "");
}

/* ---------------------------------------------------------------- elenco sveglie */

static void rebuild_alarm_list(void);

static void on_switch_changed(lv_event_t *e)
{
    uint32_t id = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    lv_obj_t *sw = lv_event_get_target_obj(e);
    bool enabled = lv_obj_has_state(sw, LV_STATE_CHECKED);
    (void)rv_alarm_set_enabled(id, enabled);
    s_list_dirty = true;
}

static void on_alarm_row_clicked(lv_event_t *e);

static void on_alarms_back(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_home);
}

static void build_alarms(void)
{
    s_scr_alarms = lv_obj_create(NULL);
    style_screen(s_scr_alarms);

    make_label(s_scr_alarms, &lv_font_montserrat_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 12, 8, rv_str.alarms);
    lv_obj_t *back = make_button(s_scr_alarms, rv_str.back, 84, 32, COL_PANEL_HI, on_alarms_back, NULL);
    lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -8, 6);

    s_list = lv_obj_create(s_scr_alarms);
    lv_obj_set_size(s_list, 224, 216);
    lv_obj_align(s_list, LV_ALIGN_TOP_MID, 0, 44);
    lv_obj_set_style_bg_opa(s_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_list, 0, 0);
    lv_obj_set_style_pad_all(s_list, 0, 0);
    lv_obj_set_style_pad_row(s_list, 6, 0);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(s_list, LV_DIR_VER);

    lv_obj_t *add = make_button(s_scr_alarms, rv_str.new_alarm, 130, 42, COL_ACCENT, NULL, NULL);
    lv_obj_align(add, LV_ALIGN_BOTTOM_MID, 0, -8);
    lv_obj_add_event_cb(add, on_alarm_row_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)0);
}

static void rebuild_alarm_list(void)
{
    if (!s_list) return;
    lv_obj_clean(s_list);

    rv_alarm_cfg_t items[RV_ALARM_MAX];
    int n = rv_alarm_list(items, RV_ALARM_MAX);
    if (n == 0) {
        lv_obj_t *l = lv_label_create(s_list);
        lv_label_set_text(l, rv_str.no_alarms);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(COL_DIM), 0);
        return;
    }

    for (int i = 0; i < n; i++) {
        lv_obj_t *row = lv_obj_create(s_list);
        lv_obj_set_size(row, 216, 52);
        lv_obj_set_style_bg_color(row, lv_color_hex(COL_PANEL), 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(row, 10, 0);
        lv_obj_set_style_border_width(row, 0, 0);
        lv_obj_set_style_pad_all(row, 6, 0);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        char tbuf[8];
        snprintf(tbuf, sizeof(tbuf), "%02u:%02u", items[i].hour, items[i].minute);
        lv_obj_t *tl = lv_label_create(row);
        lv_label_set_text(tl, tbuf);
        lv_obj_set_style_text_font(tl, &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_color(tl, lv_color_hex(items[i].enabled ? COL_TEXT : COL_DIM), 0);
        lv_obj_align(tl, LV_ALIGN_LEFT_MID, 4, -8);

        char days[48];
        rv_alarm_days_label(&items[i], days, sizeof(days));
        lv_obj_t *dl = lv_label_create(row);
        lv_label_set_text(dl, days);
        lv_obj_set_style_text_font(dl, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(dl, lv_color_hex(COL_DIM), 0);
        lv_obj_align(dl, LV_ALIGN_LEFT_MID, 4, 12);

        lv_obj_t *sw = lv_switch_create(row);
        lv_obj_set_size(sw, 44, 24);
        lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -4, 0);
        if (items[i].enabled) lv_obj_add_state(sw, LV_STATE_CHECKED);
        lv_obj_add_event_cb(sw, on_switch_changed, LV_EVENT_VALUE_CHANGED, (void *)(uintptr_t)items[i].id);

        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, on_alarm_row_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)items[i].id);
    }
}

/* ---------------------------------------------------------------- modifica sveglia */

static void open_edit(uint32_t id)
{
    if (id != 0 && rv_alarm_get(id, &s_edit_cfg)) {
        /* usa la sveglia esistente */
    } else {
        rv_settings_t st;
        rv_settings_get(&st);
        memset(&s_edit_cfg, 0, sizeof(s_edit_cfg));
        s_edit_cfg.id = 0;
        s_edit_cfg.hour = 6;
        s_edit_cfg.minute = 30;
        s_edit_cfg.weekday_mask = 0x1F;
        s_edit_cfg.enabled = true;
        s_edit_cfg.volume = st.volume;
        s_edit_cfg.snooze_minutes = st.snooze_minutes;
        s_edit_cfg.tone_id = 0;
    }
    s_day_mask = s_edit_cfg.weekday_mask & 0x7F;

    lv_roller_set_selected(s_roller_h, s_edit_cfg.hour, LV_ANIM_OFF);
    lv_roller_set_selected(s_roller_m, s_edit_cfg.minute, LV_ANIM_OFF);
    lv_slider_set_value(s_sl_snooze, s_edit_cfg.snooze_minutes, LV_ANIM_OFF);
    if (s_edit_cfg.enabled) lv_obj_add_state(s_sw_enabled, LV_STATE_CHECKED);
    else lv_obj_remove_state(s_sw_enabled, LV_STATE_CHECKED);

    lv_label_set_text(s_lbl_edit_title, s_edit_cfg.id ? rv_str.edit_alarm : rv_str.new_alarm);

    for (int i = 0; i < RV_ALARM_DAYS; i++) {
        bool on = (s_day_mask >> i) & 1;
        lv_obj_set_style_bg_color(s_day_btn[i], lv_color_hex(on ? COL_ACCENT : COL_PANEL_HI), 0);
    }
    load_screen(s_scr_edit);
}

static void on_alarm_row_clicked(lv_event_t *e)
{
    uint32_t id = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    open_edit(id);
}

static void on_day_clicked(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= RV_ALARM_DAYS) return;
    s_day_mask ^= (uint8_t)(1u << idx);
    bool on = (s_day_mask >> idx) & 1;
    lv_obj_set_style_bg_color(s_day_btn[idx], lv_color_hex(on ? COL_ACCENT : COL_PANEL_HI), 0);
}

static void on_edit_save(lv_event_t *e)
{
    (void)e;
    rv_alarm_cfg_t cfg = s_edit_cfg;
    cfg.hour = (uint8_t)lv_roller_get_selected(s_roller_h);
    cfg.minute = (uint8_t)lv_roller_get_selected(s_roller_m);
    cfg.weekday_mask = s_day_mask ? s_day_mask : 0x7F;
    cfg.enabled = lv_obj_has_state(s_sw_enabled, LV_STATE_CHECKED);
    cfg.snooze_minutes = (uint8_t)lv_slider_get_value(s_sl_snooze);

    uint32_t id = 0;
    esp_err_t err = rv_alarm_upsert(&cfg, &id);
    if (err != ESP_OK) ESP_LOGW(TAG, "salvataggio sveglia: %s", esp_err_to_name(err));

    s_list_dirty = true;
    load_screen(s_scr_alarms);
}

static void on_edit_delete(lv_event_t *e)
{
    (void)e;
    if (s_edit_cfg.id) (void)rv_alarm_delete(s_edit_cfg.id);
    s_list_dirty = true;
    load_screen(s_scr_alarms);
}

static void on_edit_back(lv_event_t *e)
{
    (void)e;
    s_list_dirty = true;
    load_screen(s_scr_alarms);
}

static void build_edit(void)
{
    for (int i = 0; i < 24; i++) snprintf(s_hour_opts + i * 3, 4, "%02d\n", i);
    for (int i = 0; i < 60; i++) snprintf(s_min_opts + i * 3, 4, "%02d\n", i);

    s_scr_edit = lv_obj_create(NULL);
    style_screen(s_scr_edit);

    s_lbl_edit_title = make_label(s_scr_edit, &lv_font_montserrat_16, COL_TEXT, LV_ALIGN_TOP_MID, 0, 6, rv_str.edit_alarm);

    s_roller_h = lv_roller_create(s_scr_edit);
    lv_roller_set_options(s_roller_h, s_hour_opts, LV_ROLLER_MODE_NORMAL);
    lv_obj_set_size(s_roller_h, 68, 96);
    lv_obj_align(s_roller_h, LV_ALIGN_TOP_LEFT, 36, 30);
    lv_obj_set_style_text_font(s_roller_h, &lv_font_montserrat_20, 0);
    lv_obj_set_style_bg_color(s_roller_h, lv_color_hex(COL_PANEL), 0);
    lv_obj_set_style_text_color(s_roller_h, lv_color_hex(COL_TEXT), 0);

    make_label(s_scr_edit, &lv_font_montserrat_28, COL_TEXT, LV_ALIGN_TOP_MID, 0, 58, ":");

    s_roller_m = lv_roller_create(s_scr_edit);
    lv_roller_set_options(s_roller_m, s_min_opts, LV_ROLLER_MODE_NORMAL);
    lv_obj_set_size(s_roller_m, 68, 96);
    lv_obj_align(s_roller_m, LV_ALIGN_TOP_RIGHT, -36, 30);
    lv_obj_set_style_text_font(s_roller_m, &lv_font_montserrat_20, 0);
    lv_obj_set_style_bg_color(s_roller_m, lv_color_hex(COL_PANEL), 0);
    lv_obj_set_style_text_color(s_roller_m, lv_color_hex(COL_TEXT), 0);

    /* giorni */
    for (int i = 0; i < RV_ALARM_DAYS; i++) {
        s_day_btn[i] = make_button(s_scr_edit, rv_str.day_initial[i], 28, 30, COL_PANEL_HI, on_day_clicked,
                                   (void *)(intptr_t)i);
        lv_obj_align(s_day_btn[i], LV_ALIGN_TOP_LEFT, 12 + i * 31, 134);
    }

    make_label(s_scr_edit, &lv_font_montserrat_14, COL_DIM, LV_ALIGN_TOP_LEFT, 14, 174, rv_str.enabled);
    s_sw_enabled = lv_switch_create(s_scr_edit);
    lv_obj_set_size(s_sw_enabled, 46, 24);
    lv_obj_align(s_sw_enabled, LV_ALIGN_TOP_LEFT, 110, 170);

    make_label(s_scr_edit, &lv_font_montserrat_14, COL_DIM, LV_ALIGN_TOP_LEFT, 14, 200, rv_str.snooze_minutes);
    s_sl_snooze = lv_slider_create(s_scr_edit);
    lv_obj_set_size(s_sl_snooze, 180, 12);
    lv_slider_set_range(s_sl_snooze, 1, 30);
    lv_obj_align(s_sl_snooze, LV_ALIGN_TOP_MID, 0, 222);

    lv_obj_t *save = make_button(s_scr_edit, rv_str.save, 96, 36, COL_ACCENT, on_edit_save, NULL);
    lv_obj_align(save, LV_ALIGN_TOP_LEFT, 12, 248);
    lv_obj_t *del = make_button(s_scr_edit, rv_str.delete, 96, 36, COL_PANEL_HI, on_edit_delete, NULL);
    lv_obj_align(del, LV_ALIGN_TOP_RIGHT, -12, 248);
    lv_obj_t *back = make_button(s_scr_edit, rv_str.back, 96, 32, COL_PANEL, on_edit_back, NULL);
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -8);
}

/* ---------------------------------------------------------------- impostazioni */

static void on_bright_changed(lv_event_t *e)
{
    lv_obj_t *sl = lv_event_get_target_obj(e);
    int v = (int)lv_slider_get_value(sl);
    bool night = rv_board_night_mode_active();
    (void)rv_board_brightness_set(v);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) {
        rv_settings_t st;
        rv_settings_get(&st);
        if (night) st.bright_night = (uint8_t)v;
        else st.bright_day = (uint8_t)v;
        (void)rv_settings_save(&st);
    }
}

static void on_volume_changed(lv_event_t *e)
{
    lv_obj_t *sl = lv_event_get_target_obj(e);
    int v = (int)lv_slider_get_value(sl);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) {
        rv_settings_t st;
        rv_settings_get(&st);
        st.volume = (uint8_t)v;
        (void)rv_settings_save(&st);
    }
}

static void on_settings_back(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_home);
}

static void build_settings(void)
{
    s_scr_settings = lv_obj_create(NULL);
    style_screen(s_scr_settings);

    make_label(s_scr_settings, &lv_font_montserrat_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 12, 8, rv_str.settings);

    rv_settings_t st;
    rv_settings_get(&st);

    bool night = rv_board_night_mode_active();
    make_label(s_scr_settings, &lv_font_montserrat_14, COL_DIM, LV_ALIGN_TOP_LEFT, 14, 44,
               night ? rv_str.night_brightness : rv_str.brightness);
    s_sl_bright = lv_slider_create(s_scr_settings);
    lv_obj_set_size(s_sl_bright, 200, 12);
    lv_slider_set_range(s_sl_bright, 1, 100);
    lv_slider_set_value(s_sl_bright, night ? st.bright_night : st.bright_day, LV_ANIM_OFF);
    lv_obj_align(s_sl_bright, LV_ALIGN_TOP_MID, 0, 66);
    lv_obj_add_event_cb(s_sl_bright, on_bright_changed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_sl_bright, on_bright_changed, LV_EVENT_RELEASED, NULL);

    make_label(s_scr_settings, &lv_font_montserrat_14, COL_DIM, LV_ALIGN_TOP_LEFT, 14, 96, rv_str.volume);
    s_sl_volume = lv_slider_create(s_scr_settings);
    lv_obj_set_size(s_sl_volume, 200, 12);
    lv_slider_set_range(s_sl_volume, 0, 100);
    lv_slider_set_value(s_sl_volume, st.volume, LV_ANIM_OFF);
    lv_obj_align(s_sl_volume, LV_ALIGN_TOP_MID, 0, 118);
    lv_obj_add_event_cb(s_sl_volume, on_volume_changed, LV_EVENT_RELEASED, NULL);

    s_lbl_info = make_label(s_scr_settings, &lv_font_montserrat_14, COL_DIM, LV_ALIGN_TOP_LEFT, 14, 152, "");

    lv_obj_t *back = make_button(s_scr_settings, rv_str.back, 130, 42, COL_PANEL_HI, on_settings_back, NULL);
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -10);
}

/* ---------------------------------------------------------------- sveglia attiva */

static void on_ring_snooze(lv_event_t *e)
{
    (void)e;
    (void)rv_alarm_snooze();
    s_ring_shown = false;
    load_screen(s_scr_home);
}

static void on_ring_stop(lv_event_t *e)
{
    (void)e;
    (void)rv_alarm_stop();
    s_ring_shown = false;
    load_screen(s_scr_home);
}

static void build_ring(void)
{
    s_scr_ring = lv_obj_create(NULL);
    style_screen(s_scr_ring);
    lv_obj_set_style_bg_color(s_scr_ring, lv_color_hex(0x1A0A0A), 0);

    make_label(s_scr_ring, &lv_font_montserrat_20, COL_ALARM, LV_ALIGN_TOP_MID, 0, 24, rv_str.wake_up);
    s_ring_time = make_label(s_scr_ring, &lv_font_montserrat_48, COL_TEXT, LV_ALIGN_TOP_MID, 0, 62, "00:00");
    s_ring_days = make_label(s_scr_ring, &lv_font_montserrat_16, COL_DIM, LV_ALIGN_TOP_MID, 0, 128, "");

    lv_obj_t *snooze = make_button(s_scr_ring, rv_str.snooze, 200, 70, COL_PANEL_HI, on_ring_snooze, NULL);
    lv_obj_align(snooze, LV_ALIGN_TOP_MID, 0, 160);
    lv_obj_t *stop = make_button(s_scr_ring, rv_str.stop, 200, 70, COL_ALARM, on_ring_stop, NULL);
    lv_obj_align(stop, LV_ALIGN_TOP_MID, 0, 238);
}

/* ---------------------------------------------------------------- tick */

static void update_home(void)
{
    struct tm tm_now;
    char buf[64];

    if (rv_clock_get_tm(&tm_now)) {
        snprintf(buf, sizeof(buf), "%02d:%02d", tm_now.tm_hour, tm_now.tm_min);
        lv_label_set_text(s_lbl_time, buf);

        int wd = rv_alarm_weekday_index(&tm_now);
        snprintf(buf, sizeof(buf), "%s %d %s", rv_str.weekday_short[wd], tm_now.tm_mday,
                 rv_str.month_short[tm_now.tm_mon]);
        lv_label_set_text(s_lbl_date, buf);
    } else {
        lv_label_set_text(s_lbl_time, "--:--");
        lv_label_set_text(s_lbl_date, rv_str.time_not_set);
    }

    rv_sensors_t sens;
    rv_sensors_get(&sens);
    if (sens.env_valid) {
        snprintf(buf, sizeof(buf), "%.1f°C   %.0f%%", (double)sens.temperature_c, (double)sens.humidity_pct);
    } else {
        snprintf(buf, sizeof(buf), "%s", rv_str.none);
    }
    lv_label_set_text(s_lbl_env, buf);

    rv_alarm_state_t st;
    rv_alarm_get_state(&st);
    if (st.ringing) {
        lv_label_set_text(s_lbl_next, rv_str.wake_up);
    } else if (st.snoozed) {
        struct tm snz;
        time_t t = st.snooze_until;
        localtime_r(&t, &snz);
        snprintf(buf, sizeof(buf), "%s %02d:%02d", rv_str.snooze, snz.tm_hour, snz.tm_min);
        lv_label_set_text(s_lbl_next, buf);
    } else if (st.has_next) {
        rv_alarm_cfg_t a;
        struct tm nx;
        localtime_r(&st.next_at, &nx);
        if (rv_alarm_get(st.next_id, &a)) {
            char days[48];
            rv_alarm_days_label(&a, days, sizeof(days));
            snprintf(buf, sizeof(buf), "%02d:%02d · %s", nx.tm_hour, nx.tm_min, days);
        } else {
            snprintf(buf, sizeof(buf), "%02d:%02d", nx.tm_hour, nx.tm_min);
        }
        lv_label_set_text(s_lbl_next, buf);
    } else {
        lv_label_set_text(s_lbl_next, rv_str.no_next_alarm);
    }

    snprintf(buf, sizeof(buf), "%s  %s", rv_net_connected() ? "Wi-Fi" : rv_str.offline,
             rv_clock_ntp_synced() ? rv_str.ntp_ok : rv_str.ntp_wait);
    lv_label_set_text(s_lbl_status, buf);

    /* schermata sveglia attiva */
    if (st.ringing && !s_ring_shown) {
        rv_alarm_cfg_t a;
        if (rv_alarm_get(st.ringing_id, &a)) {
            char days[48];
            rv_alarm_days_label(&a, days, sizeof(days));
            snprintf(buf, sizeof(buf), "%02u:%02u", a.hour, a.minute);
            lv_label_set_text(s_ring_time, buf);
            lv_label_set_text(s_ring_days, days);
        }
        s_ring_shown = true;
        load_screen(s_scr_ring);
    } else if (!st.ringing && s_ring_shown) {
        s_ring_shown = false;
        load_screen(s_scr_home);
    }
}

static void update_settings_info(void)
{
    char buf[160];
    rv_sensors_t sens;
    rv_sensors_get(&sens);

    const char *wifi = rv_net_connected() ? "Wi-Fi ok" : "Wi-Fi off";
    int8_t rssi = rv_net_rssi();
    float vbat = rv_board_battery_voltage();

    snprintf(buf, sizeof(buf), "%s\nNTP: %s\nRTC: %s\nBatteria: %.2fV\nRSSI: %d dBm\nT: %.1f°C  H: %.0f%%", wifi,
             rv_clock_ntp_synced() ? "sincronizzato" : "in attesa", rv_clock_rtc_valid() ? "ok" : "n/d", (double)vbat,
             rssi, (double)sens.temperature_c, (double)sens.humidity_pct);
    lv_label_set_text(s_lbl_info, buf);
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    static uint32_t counter;
    update_home();

    /* il resto è più costoso (I2C/ADC): una volta ogni ~2 s */
    if (++counter % 8) return;

    /* letture "costose" (ADC/I2C) a 0,5 Hz */
    float vbat = rv_board_battery_voltage();
    char buf[16];
    if (vbat > 2.5f) snprintf(buf, sizeof(buf), "%.2fV", (double)vbat);
    else buf[0] = '\0';
    lv_label_set_text(s_lbl_batt, buf);

    if (lv_screen_active() == s_scr_settings) update_settings_info();
    if (s_list_dirty && lv_screen_active() == s_scr_alarms) {
        rebuild_alarm_list();
        s_list_dirty = false;
    }
}

/* ---------------------------------------------------------------- init */

esp_err_t rv_ui_init(void)
{
    if (!bsp_display_lock(UINT32_MAX)) return ESP_FAIL;

    build_home();
    build_alarms();
    build_edit();
    build_settings();
    build_ring();

    rebuild_alarm_list();
    s_list_dirty = false;
    update_home();

    lv_screen_load(s_scr_home);
    lv_timer_create(tick_cb, 250, NULL);

    bsp_display_unlock();
    ESP_LOGI(TAG, "UI pronta (240x320, tema scuro)");
    return ESP_OK;
}
