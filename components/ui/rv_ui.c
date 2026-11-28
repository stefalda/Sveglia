#include "rv_ui.h"

#include <stdio.h>
#include <string.h>

#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "esp_system.h"
#include "sdkconfig.h"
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

#define DOUBLE_TAP_MS 450
#define TAP_POLL_MS 25

static lv_obj_t *s_scr_home;
static lv_obj_t *s_scr_alarms;
static lv_obj_t *s_scr_edit;
static lv_obj_t *s_scr_night;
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
static lv_obj_t *s_btn_mode[2];

static lv_obj_t *s_ring_time;
static lv_obj_t *s_ring_days;

static lv_obj_t *s_sl_bright;
static lv_obj_t *s_sl_volume;
static lv_obj_t *s_lbl_info;
static lv_obj_t *s_lbl_night;

static lv_obj_t *s_night_day_btn[RV_NIGHT_DAYS];
static lv_obj_t *s_night_h_start;
static lv_obj_t *s_night_m_start;
static lv_obj_t *s_night_h_end;
static lv_obj_t *s_night_m_end;

static lv_obj_t *s_wake_layer;

static rv_alarm_cfg_t s_edit_cfg;
static uint8_t s_day_mask;
static uint8_t s_edit_mode = RV_ALARM_REPEAT_WEEKLY;
static int s_night_day;
static bool s_night_dirty;
static bool s_list_dirty = true;
static bool s_ring_shown;

static char s_hour_opts[24 * 4 + 1];
static char s_min_opts[60 * 4 + 1];
static char s_min5_opts[12 * 4 + 1];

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

static lv_obj_t *make_roller(lv_obj_t *parent, const char *opts, int w, int h, lv_align_t align, int x, int y)
{
    lv_obj_t *r = lv_roller_create(parent);
    lv_roller_set_options(r, opts, LV_ROLLER_MODE_NORMAL);
    lv_obj_set_size(r, w, h);
    lv_obj_align(r, align, x, y);
    lv_obj_set_style_text_font(r, &lv_font_montserrat_20, 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(COL_PANEL), 0);
    lv_obj_set_style_text_color(r, lv_color_hex(COL_TEXT), 0);
    return r;
}

static void load_screen(lv_obj_t *scr)
{
    if (scr) lv_screen_load(scr);
}

static void rebuild_alarm_list(void);

static void show_alarms(void)
{
    load_screen(s_scr_alarms);
    rebuild_alarm_list();
    s_list_dirty = false;
}

void rv_ui_show_home(void)
{
    load_screen(s_scr_home);
}

/* ---------------------------------------------------------------- overlay di risveglio */

/**
 * Quando lo schermo è spento, un livello trasparente sopra tutto assorbe il primo
 * tocco: si accende senza premere per caso i pulsanti invisibili sottostanti.
 */
static void sync_wake_layer(void)
{
    if (!s_wake_layer) {
        s_wake_layer = lv_obj_create(lv_layer_top());
        lv_obj_set_size(s_wake_layer, SCR_W, SCR_H);
        lv_obj_set_pos(s_wake_layer, 0, 0);
        lv_obj_set_style_bg_opa(s_wake_layer, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(s_wake_layer, 0, 0);
        lv_obj_set_style_radius(s_wake_layer, 0, 0);
        lv_obj_set_style_pad_all(s_wake_layer, 0, 0);
        lv_obj_remove_flag(s_wake_layer, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(s_wake_layer, LV_OBJ_FLAG_CLICKABLE);
    }
    if (rv_display_is_on()) lv_obj_add_flag(s_wake_layer, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(s_wake_layer, LV_OBJ_FLAG_HIDDEN);
}

/* ---------------------------------------------------------------- gesti tocco */

static bool s_pressed_prev;
static uint32_t s_press_start_ms;
static uint32_t s_last_tap_ms;

/* Un tocco è valido solo se la pressione dura almeno TAP_MIN_PRESS_MS: scarta i
 * rimbalzi dell'IRQ del CST3530, che altrimenti generano falsi doppi tocchi. */
#define TAP_MIN_PRESS_MS 30

static void tap_poll_cb(lv_timer_t *t)
{
    (void)t;
    lv_indev_t *indev = lv_indev_get_next(NULL); /* primo indev registrato (touch) */
    if (!indev) return;

    bool pressed = lv_indev_get_state(indev) == LV_INDEV_STATE_PRESSED;
    uint32_t now = lv_tick_get();

    if (pressed && !s_pressed_prev) {
        s_press_start_ms = now ? now : 1;
    } else if (!pressed && s_pressed_prev) { /* fine pressione: valuta il tap */
        uint32_t dur = now - s_press_start_ms;
        if (dur >= TAP_MIN_PRESS_MS) {
            uint32_t dt = (s_last_tap_ms != 0) ? (now - s_last_tap_ms) : 0;
            bool is_double = (s_last_tap_ms != 0) && (dt <= DOUBLE_TAP_MS);
            ESP_LOGI(TAG, "tap %u ms%s", (unsigned)dur, is_double ? " (doppio)" : "");
            if (is_double) {
                s_last_tap_ms = 0;
                rv_display_double_tap();
            } else {
                s_last_tap_ms = now ? now : 1;
                rv_display_tap();
            }
        }
    }
    s_pressed_prev = pressed;
    sync_wake_layer();
}

/* ---------------------------------------------------------------- home */

static void on_home_alarms(lv_event_t *e)
{
    (void)e;
    show_alarms();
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

    lv_obj_t *add = make_button(s_scr_alarms, rv_str.new_alarm, 130, 42, COL_ACCENT, on_alarm_row_clicked,
                                (void *)(uintptr_t)0);
    lv_obj_align(add, LV_ALIGN_BOTTOM_MID, 0, -8);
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
        lv_obj_set_style_text_color(dl, lv_color_hex(items[i].repeat_mode == RV_ALARM_REPEAT_ONCE ? COL_ACCENT : COL_DIM), 0);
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

static void update_edit_mode_ui(void)
{
    bool once = s_edit_mode == RV_ALARM_REPEAT_ONCE;
    lv_obj_set_style_bg_color(s_btn_mode[0], lv_color_hex(once ? COL_PANEL_HI : COL_ACCENT), 0);
    lv_obj_set_style_bg_color(s_btn_mode[1], lv_color_hex(once ? COL_ACCENT : COL_PANEL_HI), 0);
    for (int i = 0; i < RV_ALARM_DAYS; i++) {
        if (once) lv_obj_add_flag(s_day_btn[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(s_day_btn[i], LV_OBJ_FLAG_HIDDEN);
    }
}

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
        s_edit_cfg.repeat_mode = RV_ALARM_REPEAT_WEEKLY;
        s_edit_cfg.enabled = true;
        s_edit_cfg.volume = st.volume;
        s_edit_cfg.snooze_minutes = st.snooze_minutes;
        s_edit_cfg.tone_id = 0;
    }
    s_day_mask = s_edit_cfg.weekday_mask & 0x7F;
    s_edit_mode = s_edit_cfg.repeat_mode;
    if (s_day_mask == 0 && s_edit_mode == RV_ALARM_REPEAT_WEEKLY) s_day_mask = 0x1F;

    lv_roller_set_selected(s_roller_h, s_edit_cfg.hour, LV_ANIM_OFF);
    lv_roller_set_selected(s_roller_m, s_edit_cfg.minute, LV_ANIM_OFF);
    if (s_edit_cfg.enabled) lv_obj_add_state(s_sw_enabled, LV_STATE_CHECKED);
    else lv_obj_remove_state(s_sw_enabled, LV_STATE_CHECKED);

    lv_label_set_text(s_lbl_edit_title, s_edit_cfg.id ? rv_str.edit_alarm : rv_str.new_alarm);

    for (int i = 0; i < RV_ALARM_DAYS; i++) {
        bool on = (s_day_mask >> i) & 1;
        lv_obj_set_style_bg_color(s_day_btn[i], lv_color_hex(on ? COL_ACCENT : COL_PANEL_HI), 0);
    }
    update_edit_mode_ui();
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

static void on_mode_clicked(lv_event_t *e)
{
    int mode = (int)(intptr_t)lv_event_get_user_data(e);
    s_edit_mode = (uint8_t)(mode == 0 ? RV_ALARM_REPEAT_WEEKLY : RV_ALARM_REPEAT_ONCE);
    update_edit_mode_ui();
}

static void on_edit_save(lv_event_t *e)
{
    (void)e;
    rv_alarm_cfg_t cfg = s_edit_cfg;
    cfg.hour = (uint8_t)lv_roller_get_selected(s_roller_h);
    cfg.minute = (uint8_t)lv_roller_get_selected(s_roller_m);
    cfg.repeat_mode = s_edit_mode;
    if (s_edit_mode == RV_ALARM_REPEAT_ONCE) {
        cfg.weekday_mask = 0;
    } else {
        cfg.weekday_mask = s_day_mask ? s_day_mask : 0x7F;
    }
    cfg.enabled = lv_obj_has_state(s_sw_enabled, LV_STATE_CHECKED);
    cfg.snooze_minutes = rv_settings_ptr()->snooze_minutes;
    if (cfg.snooze_minutes < 1) cfg.snooze_minutes = 1;

    uint32_t id = 0;
    esp_err_t err = rv_alarm_upsert(&cfg, &id);
    if (err != ESP_OK) ESP_LOGW(TAG, "salvataggio sveglia: %s", esp_err_to_name(err));

    show_alarms();
}

static void on_edit_delete(lv_event_t *e)
{
    (void)e;
    if (s_edit_cfg.id) (void)rv_alarm_delete(s_edit_cfg.id);
    show_alarms();
}

static void on_edit_back(lv_event_t *e)
{
    (void)e;
    show_alarms();
}

static void build_edit(void)
{
    for (int i = 0; i < 24; i++) snprintf(s_hour_opts + i * 3, 4, "%02d\n", i);
    for (int i = 0; i < 60; i++) snprintf(s_min_opts + i * 3, 4, "%02d\n", i);

    s_scr_edit = lv_obj_create(NULL);
    style_screen(s_scr_edit);

    s_lbl_edit_title = make_label(s_scr_edit, &lv_font_montserrat_16, COL_TEXT, LV_ALIGN_TOP_MID, 0, 2, rv_str.edit_alarm);

    /* modalità: giorni selezionati oppure una tantum */
    s_btn_mode[0] = make_button(s_scr_edit, rv_str.mode_days, 104, 28, COL_ACCENT, on_mode_clicked, (void *)(intptr_t)0);
    lv_obj_align(s_btn_mode[0], LV_ALIGN_TOP_LEFT, 12, 24);
    s_btn_mode[1] = make_button(s_scr_edit, rv_str.mode_once, 104, 28, COL_PANEL_HI, on_mode_clicked, (void *)(intptr_t)1);
    lv_obj_align(s_btn_mode[1], LV_ALIGN_TOP_RIGHT, -12, 24);

    s_roller_h = make_roller(s_scr_edit, s_hour_opts, 68, 96, LV_ALIGN_TOP_LEFT, 36, 60);
    make_label(s_scr_edit, &lv_font_montserrat_28, COL_TEXT, LV_ALIGN_TOP_MID, 0, 88, ":");
    s_roller_m = make_roller(s_scr_edit, s_min_opts, 68, 96, LV_ALIGN_TOP_RIGHT, -36, 60);

    for (int i = 0; i < RV_ALARM_DAYS; i++) {
        s_day_btn[i] = make_button(s_scr_edit, rv_str.day_initial[i], 28, 30, COL_PANEL_HI, on_day_clicked,
                                   (void *)(intptr_t)i);
        lv_obj_align(s_day_btn[i], LV_ALIGN_TOP_LEFT, 12 + i * 31, 162);
    }

    make_label(s_scr_edit, &lv_font_montserrat_14, COL_DIM, LV_ALIGN_TOP_LEFT, 14, 202, rv_str.enabled);
    s_sw_enabled = lv_switch_create(s_scr_edit);
    lv_obj_set_size(s_sw_enabled, 46, 24);
    lv_obj_align(s_sw_enabled, LV_ALIGN_TOP_LEFT, 110, 197);

    lv_obj_t *save = make_button(s_scr_edit, rv_str.save, 96, 36, COL_ACCENT, on_edit_save, NULL);
    lv_obj_align(save, LV_ALIGN_TOP_LEFT, 12, 236);
    lv_obj_t *del = make_button(s_scr_edit, rv_str.delete, 96, 36, COL_PANEL_HI, on_edit_delete, NULL);
    lv_obj_align(del, LV_ALIGN_TOP_RIGHT, -12, 236);
    lv_obj_t *back = make_button(s_scr_edit, rv_str.back, 96, 32, COL_PANEL, on_edit_back, NULL);
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -6);
}

/* ---------------------------------------------------------------- fascia notte */

static void night_load_rollers(void)
{
    const rv_settings_t *st = rv_settings_ptr();
    int day = s_night_day;
    if (day < 0 || day >= RV_NIGHT_DAYS) day = 0;

    uint16_t s = st->night_start_min[day];
    uint16_t e = st->night_end_min[day];
    if (e > 24 * 60 - 5) e = 24 * 60 - 5; /* il roller arriva a 23:55 */

    lv_roller_set_selected(s_night_h_start, s / 60, LV_ANIM_OFF);
    lv_roller_set_selected(s_night_m_start, (s % 60) / 5, LV_ANIM_OFF);
    lv_roller_set_selected(s_night_h_end, e / 60, LV_ANIM_OFF);
    lv_roller_set_selected(s_night_m_end, (e % 60) / 5, LV_ANIM_OFF);
}

static void night_restyle_days(void)
{
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        lv_obj_set_style_bg_color(s_night_day_btn[i],
                                  lv_color_hex(i == s_night_day ? COL_ACCENT : COL_PANEL_HI), 0);
    }
}

static void night_store_from_rollers(void)
{
    rv_settings_t st;
    rv_settings_get(&st);
    int day = s_night_day;
    if (day < 0 || day >= RV_NIGHT_DAYS) return;
    st.night_start_min[day] = (uint16_t)(lv_roller_get_selected(s_night_h_start) * 60 +
                                         lv_roller_get_selected(s_night_m_start) * 5);
    st.night_end_min[day] = (uint16_t)(lv_roller_get_selected(s_night_h_end) * 60 +
                                       lv_roller_get_selected(s_night_m_end) * 5);
    (void)rv_settings_save(&st);
    s_night_dirty = false;
}

static void on_night_day(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= RV_NIGHT_DAYS) return;
    s_night_day = idx;
    night_load_rollers();
    night_restyle_days();
}

static void on_night_changed(lv_event_t *e)
{
    (void)e;
    s_night_dirty = true; /* il salvataggio avviene nel tick (evita NVS a ogni step) */
}

static void on_night_all(lv_event_t *e)
{
    (void)e;
    night_store_from_rollers(); /* allinea le impostazioni ai roller correnti */
    rv_settings_t st;
    rv_settings_get(&st);
    uint16_t s = st.night_start_min[s_night_day];
    uint16_t en = st.night_end_min[s_night_day];
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        st.night_start_min[i] = s;
        st.night_end_min[i] = en;
    }
    (void)rv_settings_save(&st);
    ESP_LOGI(TAG, "fascia notte copiata su tutti i giorni");
}

static void on_night_back(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_settings);
}

static void build_night(void)
{
    for (int i = 0; i < 12; i++) snprintf(s_min5_opts + i * 3, 4, "%02d\n", i * 5);

    s_scr_night = lv_obj_create(NULL);
    style_screen(s_scr_night);

    make_label(s_scr_night, &lv_font_montserrat_16, COL_TEXT, LV_ALIGN_TOP_MID, 0, 2, rv_str.night_window);

    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        s_night_day_btn[i] = make_button(s_scr_night, rv_str.day_initial[i], 28, 30, COL_PANEL_HI, on_night_day,
                                         (void *)(intptr_t)i);
        lv_obj_align(s_night_day_btn[i], LV_ALIGN_TOP_LEFT, 12 + i * 31, 22);
    }

    lv_obj_t *all = make_button(s_scr_night, rv_str.all_days, 90, 26, COL_PANEL_HI, on_night_all, NULL);
    lv_obj_align(all, LV_ALIGN_TOP_MID, 0, 58);

    make_label(s_scr_night, &lv_font_montserrat_14, COL_DIM, LV_ALIGN_TOP_LEFT, 14, 90, rv_str.from);
    s_night_h_start = make_roller(s_scr_night, s_hour_opts, 60, 72, LV_ALIGN_TOP_LEFT, 36, 106);
    make_label(s_scr_night, &lv_font_montserrat_20, COL_TEXT, LV_ALIGN_TOP_MID, 0, 130, ":");
    s_night_m_start = make_roller(s_scr_night, s_min5_opts, 60, 72, LV_ALIGN_TOP_RIGHT, -36, 106);

    make_label(s_scr_night, &lv_font_montserrat_14, COL_DIM, LV_ALIGN_TOP_LEFT, 14, 184, rv_str.to);
    s_night_h_end = make_roller(s_scr_night, s_hour_opts, 60, 72, LV_ALIGN_TOP_LEFT, 36, 200);
    make_label(s_scr_night, &lv_font_montserrat_20, COL_TEXT, LV_ALIGN_TOP_MID, 0, 224, ":");
    s_night_m_end = make_roller(s_scr_night, s_min5_opts, 60, 72, LV_ALIGN_TOP_RIGHT, -36, 200);

    lv_obj_t *rollers[4] = {s_night_h_start, s_night_m_start, s_night_h_end, s_night_m_end};
    for (int i = 0; i < 4; i++) lv_obj_add_event_cb(rollers[i], on_night_changed, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *back = make_button(s_scr_night, rv_str.back, 96, 30, COL_PANEL, on_night_back, NULL);
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -4);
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

static void on_settings_night(lv_event_t *e)
{
    (void)e;
    s_night_day = 0;
    night_load_rollers();
    night_restyle_days();
    load_screen(s_scr_night);
}

static void build_settings(void)
{
    s_scr_settings = lv_obj_create(NULL);
    style_screen(s_scr_settings);

    make_label(s_scr_settings, &lv_font_montserrat_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 12, 6, rv_str.settings);

    rv_settings_t st;
    rv_settings_get(&st);
    bool night = rv_board_night_mode_active();

    make_label(s_scr_settings, &lv_font_montserrat_14, COL_DIM, LV_ALIGN_TOP_LEFT, 14, 40,
               night ? rv_str.night_brightness : rv_str.brightness);
    s_sl_bright = lv_slider_create(s_scr_settings);
    lv_obj_set_size(s_sl_bright, 200, 12);
    lv_slider_set_range(s_sl_bright, 1, 100);
    lv_slider_set_value(s_sl_bright, night ? st.bright_night : st.bright_day, LV_ANIM_OFF);
    lv_obj_align(s_sl_bright, LV_ALIGN_TOP_MID, 0, 62);
    lv_obj_add_event_cb(s_sl_bright, on_bright_changed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_sl_bright, on_bright_changed, LV_EVENT_RELEASED, NULL);

    make_label(s_scr_settings, &lv_font_montserrat_14, COL_DIM, LV_ALIGN_TOP_LEFT, 14, 90, rv_str.volume);
    s_sl_volume = lv_slider_create(s_scr_settings);
    lv_obj_set_size(s_sl_volume, 200, 12);
    lv_slider_set_range(s_sl_volume, 0, 100);
    lv_slider_set_value(s_sl_volume, st.volume, LV_ANIM_OFF);
    lv_obj_align(s_sl_volume, LV_ALIGN_TOP_MID, 0, 112);
    lv_obj_add_event_cb(s_sl_volume, on_volume_changed, LV_EVENT_RELEASED, NULL);

    lv_obj_t *night_btn = make_button(s_scr_settings, rv_str.night_window, 208, 36, COL_PANEL_HI, on_settings_night, NULL);
    lv_obj_align(night_btn, LV_ALIGN_TOP_MID, 0, 142);
    s_lbl_night = lv_obj_get_child(night_btn, 0);
    lv_obj_set_style_text_font(s_lbl_night, &lv_font_montserrat_14, 0);

    s_lbl_info = make_label(s_scr_settings, &lv_font_montserrat_14, COL_DIM, LV_ALIGN_TOP_LEFT, 14, 186, "");

    lv_obj_t *back = make_button(s_scr_settings, rv_str.back, 130, 40, COL_PANEL_HI, on_settings_back, NULL);
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -8);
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

    /* schermata sveglia attiva + schermo acceso finché suona */
    if (st.ringing) {
        rv_display_wake(RV_DISPLAY_ALARM_SECONDS);
        if (!s_ring_shown) {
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
        }
    } else if (s_ring_shown) {
        s_ring_shown = false;
        load_screen(s_scr_home);
    }
}

static void update_settings_info(void)
{
    char buf[192];
    rv_sensors_t sens;
    rv_sensors_get(&sens);

    const rv_settings_t *st = rv_settings_ptr();
    char night[32];
    rv_settings_night_summary(st, night, sizeof(night));
    snprintf(buf, sizeof(buf), "%s · %s", rv_str.night_window, night);
    lv_label_set_text(s_lbl_night, buf);

    const char *wifi = rv_net_connected() ? "Wi-Fi ok" : "Wi-Fi off";
    int8_t rssi = rv_net_rssi();
    float vbat = rv_board_battery_voltage();

    snprintf(buf, sizeof(buf), "%s\nNTP: %s   RTC: %s\nBatteria: %.2fV   RSSI: %d dBm\nT: %.1f°C  H: %.0f%%\n1 tap: 10s  2 tap: fisso/off",
             wifi, rv_clock_ntp_synced() ? "ok" : "--", rv_clock_rtc_valid() ? "ok" : "n/d", (double)vbat, rssi,
             (double)sens.temperature_c, (double)sens.humidity_pct);
    lv_label_set_text(s_lbl_info, buf);
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    static uint32_t counter;
    update_home();
    sync_wake_layer();

    /* il resto è più costoso (I2C/ADC): una volta ogni ~2 s */
    if (++counter % 8) return;

    if (s_night_dirty) night_store_from_rollers();

#if CONFIG_RV_LOG_HEARTBEAT
    {
        static uint32_t hb;
        if (++hb % 30 == 0) { /* 30 x 2 s = 60 s */
            struct tm tm_now;
            char clock_txt[24] = "--:--";
            if (rv_clock_get_tm(&tm_now)) snprintf(clock_txt, sizeof(clock_txt), "%02d:%02d", tm_now.tm_hour, tm_now.tm_min);
            rv_sensors_t s;
            rv_sensors_get(&s);
            rv_alarm_state_t as;
            rv_alarm_get_state(&as);
            ESP_LOGI(TAG, "hb %s T=%.1f H=%.0f next=%ld ring=%d bright=%d disp=%d heap=%u", clock_txt,
                     (double)s.temperature_c, (double)s.humidity_pct, (long)as.next_at, (int)as.ringing,
                     rv_board_brightness_get(), (int)rv_display_mode(),
                     (unsigned)esp_get_free_heap_size());
        }
    }
#endif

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
    build_night();
    build_settings();
    build_ring();

    rebuild_alarm_list();
    s_list_dirty = false;
    update_home();
    update_settings_info();

    lv_screen_load(s_scr_home);
    sync_wake_layer();
    lv_timer_create(tick_cb, 250, NULL);
    lv_timer_create(tap_poll_cb, TAP_POLL_MS, NULL);

    bsp_display_unlock();
    ESP_LOGI(TAG, "UI pronta (240x320, tema scuro)");
    return ESP_OK;
}
