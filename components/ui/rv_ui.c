#include "rv_ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "lvgl.h"
#include "rv_alarm.h"
#include "rv_alarm_core.h"
#include "rv_audio.h"
#include "rv_board.h"
#include "rv_clock.h"
#include "rv_fonts.h"
#include "rv_knock.h"
#include "rv_net.h"
#include "rv_sensors.h"
#include "rv_settings.h"
#include "rv_weather.h"
#include "rv_strings.h"
#include "sdkconfig.h"

static const char *TAG = "rv_ui";

/* ---------------------------------------------------------------- tema */

#define COL_BG 0x08090B
#define COL_PANEL 0x171A1F
#define COL_PANEL_HI 0x21262E
#define COL_TEXT 0xEDEFF2
#define COL_DIM 0x8B939C
#define COL_ACCENT 0x4C8DFF
#define COL_ALARM 0xFF5252
#define COL_OK 0x4CD97B

/* Landscape 320x240 (rotazione display configurabile da menuconfig). */
#define SCR_W 320
#define SCR_H 240

#define DOUBLE_TAP_MS 450
#define TAP_POLL_MS 25
#define TAP_MIN_PRESS_MS 30

/* Icona "Wi-Fi assente" (Font Awesome ban, 0xF05E): non presente nei simboli LVGL. */
#define RV_SYMBOL_NO_WIFI "\xEF\x81\x9E"
/* La prossima sveglia si mostra solo se suona entro 24 h: una sveglia di
 * lunedì scritta "08:10" di venerdì sembra imminente e non lo è. */
#define ALARM_SHOW_WINDOW_S (24 * 3600)
/* Ingranaggio (Font Awesome gear, 0xF013): per il pulsante Impostazioni. */
#define RV_SYMBOL_GEAR "\xEF\x80\x93"
/* Freccia indietro (Font Awesome arrow-left, 0xF060). */
#define RV_SYMBOL_BACK "\xEF\x81\xA0"
/* Sole (0xF185) e luna (0xF186): indicatore dello stato dello schermo */
#define RV_SYMBOL_SUN "\xEF\x86\x85"
#define RV_SYMBOL_MOON "\xEF\x86\x86"

static lv_obj_t *s_scr_alarm_cfg;
static lv_obj_t *s_scr_home, *s_scr_alarms, *s_scr_edit, *s_scr_night, *s_scr_settings, *s_scr_wifi, *s_scr_sensors,
    *s_scr_audio, *s_scr_display, *s_scr_ring;
static lv_obj_t *s_sw_flip, *s_lbl_flip_state;
static lv_obj_t *s_lbl_knock_thr, *s_lbl_knock_peak;
static void update_display_screen(void);

/* home */
static lv_obj_t *s_lbl_time, *s_lbl_date, *s_lbl_env, *s_lbl_next, *s_lbl_bell_row;
static lv_obj_t *s_wx_box, *s_ico_wx, *s_lbl_wx, *s_lbl_wxmin;
static lv_obj_t *s_disp_pill, *s_ico_disp;
static void disp_pill_update(void);
static lv_obj_t *s_scr_citylist, *s_citylist;
static lv_obj_t *s_scr_weather, *s_wx_icon, *s_wx_temp, *s_wx_cond, *s_wx_minmax, *s_wx_updated, *s_wx_city;
#define WX_FC_ROWS 3
static lv_obj_t *s_wx_fc_ico[WX_FC_ROWS], *s_wx_fc_day[WX_FC_ROWS], *s_wx_fc_t[WX_FC_ROWS];
static lv_obj_t *s_ico_bell, *s_ico_wifi, *s_ico_ntp;
static lv_obj_t *s_btn_alarms, *s_btn_settings;
static uint32_t s_btn_shown_ms;
#define HOME_BUTTONS_TIMEOUT_MS 5000
/* elenco/modifica sveglie */
static lv_obj_t *s_lbl_cfg_snooze, *s_lbl_cfg_ring, *s_lbl_cfg_retry, *s_lbl_cfg_volmax, *s_lbl_cfg_ramp;
static lv_obj_t *s_list, *s_roller_h, *s_roller_m, *s_day_btn[RV_ALARM_DAYS], *s_sw_enabled, *s_lbl_edit_title,
    *s_btn_mode[2], *s_lbl_tone;
/* fascia notte */
static lv_obj_t *s_night_day_btn[RV_NIGHT_DAYS], *s_night_h_start, *s_night_m_start, *s_night_h_end,
    *s_night_m_end, *s_sw_auto_off;
/* impostazioni */
static lv_obj_t *s_sl_bright_day, *s_sl_bright_night, *s_sl_volume, *s_lbl_night;
static lv_obj_t *s_lbl_val_day, *s_lbl_val_night, *s_lbl_val_vol;
static lv_obj_t *s_scr_info, *s_lbl_info;
/* wifi */
static lv_obj_t *s_ta_ssid, *s_ta_pass, *s_kb, *s_lbl_wifi_status;
static lv_obj_t *s_scr_wifilist, *s_wifilist;
static rv_net_ap_t s_scan_result[RV_NET_SCAN_MAX];
static int s_scan_count;
/* test audio */
static lv_obj_t *s_lbl_at_state, *s_lbl_at_numbers, *s_lbl_at_result;
/* sensori */
static lv_obj_t *s_lbl_sens_temp, *s_lbl_sens_detail, *s_lbl_temp_corr, *s_lbl_corr_min, *s_lbl_corr_max,
    *s_lbl_temp_now;

static void temp_persist(void);
static bool s_temp_dirty;
/* sveglia attiva */
static lv_obj_t *s_ring_time, *s_ring_days, *s_lbl_ring_snooze;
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
    lv_obj_set_style_text_font(l, &rv_font_16, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT), 0);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user_data);
    return b;
}

/** Label per contenitori flex: nessun align esplicito, lo decide il layout. */
static lv_obj_t *make_label_auto(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    return l;
}

static lv_obj_t *make_icon_button(lv_obj_t *parent, const char *symbol, const lv_font_t *icon_font, int size,
                                  uint32_t bg, lv_event_cb_t cb)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, size, size);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, symbol);
    lv_obj_set_style_text_font(l, icon_font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT), 0);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

/** Pulsante grande per la sveglia attiva: icona accanto al testo, centrati. */
static lv_obj_t *make_ring_button(lv_obj_t *parent, const char *symbol, const char *text, uint32_t bg,
                                  lv_event_cb_t cb)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, 140, 66);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_pad_all(b, 0, 0);

    /* riga flex: icona + testo, centrati insieme senza offset manuali */
    lv_obj_t *row = lv_obj_create(b);
    lv_obj_set_size(row, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_column(row, 8, 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *icon = lv_label_create(row);
    lv_label_set_text(icon, symbol);
    lv_obj_set_style_text_font(icon, &rv_icons_28, 0);
    lv_obj_set_style_text_color(icon, lv_color_hex(COL_TEXT), 0);

    lv_obj_t *l = lv_label_create(row);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, &rv_font_20, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(COL_TEXT), 0);

    if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    return b;
}

/** Pulsante "indietro" con sola icona (freccia). */
static lv_obj_t *make_back_button(lv_obj_t *parent, lv_event_cb_t cb, int w, int h)
{
    lv_obj_t *b = make_icon_button(parent, RV_SYMBOL_BACK, &rv_icons_20, h, COL_PANEL_HI, cb);
    lv_obj_set_size(b, w, h);
    return b;
}

static lv_obj_t *make_roller(lv_obj_t *parent, const char *opts, int w, int h, lv_align_t align, int x, int y)
{
    lv_obj_t *r = lv_roller_create(parent);
    lv_roller_set_options(r, opts, LV_ROLLER_MODE_NORMAL);
    lv_obj_set_size(r, w, h);
    lv_obj_align(r, align, x, y);
    lv_obj_set_style_text_font(r, &rv_font_28, 0);
    lv_obj_set_style_text_font(r, &rv_font_20, LV_PART_SELECTED);
    lv_obj_set_style_bg_color(r, lv_color_hex(COL_PANEL), 0);
    lv_obj_set_style_text_color(r, lv_color_hex(COL_TEXT), 0);
    return r;
}

static lv_obj_t *make_slider(lv_obj_t *parent, int32_t min, int32_t max, int32_t value, int w, lv_align_t align,
                             int x, int y)
{
    lv_obj_t *s = lv_slider_create(parent);
    lv_obj_set_size(s, w, 12);
    lv_slider_set_range(s, min, max);
    lv_slider_set_value(s, value, LV_ANIM_OFF);
    lv_obj_align(s, align, x, y);
    return s;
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

/* Colpo sul tavolo rilevato dal task audio: viene applicato nel task LVGL,
 * dove è sicuro chiamare lv_screen_active(). */
static volatile int s_pending_knock;

static const char *display_mode_name(rv_display_mode_t m)
{
    switch (m) {
    case RV_DISPLAY_OFF: return "spento";
    case RV_DISPLAY_TIMED: return "acceso 10s";
    default: return "sempre acceso";
    }
}

static void on_knock(int knocks)
{
    s_pending_knock = knocks;
}

static bool s_pressed_prev;
static uint32_t s_press_start_ms;
static uint32_t s_last_tap_ms;
static uint32_t s_knock_wake_ms; /* ultimo risveglio via colpo */

static void tap_poll_cb(lv_timer_t *t)
{
    (void)t;

    /* colpo sul comodino: stessa semantica del touch */
    const int knocks = s_pending_knock;
    if (knocks) {
        s_pending_knock = 0;
        const rv_display_mode_t before = rv_display_mode();
        if (knocks >= 2) {
            /* Con soglie basse i falsi positivi sono frequenti: un doppio colpo
             * mette "fisso" solo se lo schermo era già acceso sulla home e non
             * è appena stato svegliato da un colpo (altrimenti resta un risveglio). */
            const bool fresh_wake = (s_knock_wake_ms != 0) && (lv_tick_get() - s_knock_wake_ms < 1200);
            const bool allowed = rv_display_is_on() && (lv_screen_active() == s_scr_home) && !fresh_wake;
            if (allowed) {
                rv_display_double_tap();
                disp_pill_update();
                ESP_LOGI(TAG, "colpo doppio: %s -> %s", display_mode_name(before),
                         display_mode_name(rv_display_mode()));
            } else {
                ESP_LOGI(TAG, "colpo doppio ignorato (schermo spento o appena svegliato)");
            }
        } else {
            rv_display_tap();
            s_knock_wake_ms = lv_tick_get() ? lv_tick_get() : 1;
            ESP_LOGI(TAG, "colpo singolo: %s -> %s", display_mode_name(before),
                     display_mode_name(rv_display_mode()));
        }
    }

    lv_indev_t *indev = lv_indev_get_next(NULL);
    if (!indev) return;

    bool pressed = lv_indev_get_state(indev) == LV_INDEV_STATE_PRESSED;
    uint32_t now = lv_tick_get();

    if (pressed && !s_pressed_prev) {
        s_press_start_ms = now ? now : 1;
        lv_point_t p;
        lv_indev_get_point(indev, &p);
        ESP_LOGI(TAG, "touch %d,%d (display %dx%d)", (int)p.x, (int)p.y, (int)lv_display_get_horizontal_resolution(NULL),
                 (int)lv_display_get_vertical_resolution(NULL));
    } else if (!pressed && s_pressed_prev) {
        uint32_t dur = now - s_press_start_ms;
        if (dur >= TAP_MIN_PRESS_MS) {
            uint32_t dt = (s_last_tap_ms != 0) ? (now - s_last_tap_ms) : 0;
            bool is_double = (s_last_tap_ms != 0) && (dt <= DOUBLE_TAP_MS);
            if (is_double) {
                /* il doppio tocco è ignorato mentre si stanno cambiando le impostazioni:
                 * vale solo a schermo spento (per accenderlo fisso) o sulla home */
                bool allowed = !rv_display_is_on() || (lv_screen_active() == s_scr_home);
                s_last_tap_ms = 0;
                if (allowed) {
                    ESP_LOGI(TAG, "doppio tocco");
                    rv_display_double_tap();
                    disp_pill_update();
                } else {
                    ESP_LOGI(TAG, "doppio tocco ignorato (schermata di impostazione)");
                }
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

static void update_weather_screen(void);
static void update_weather_screen(void);

static void on_home_alarms(lv_event_t *e)
{
    (void)e;
    show_alarms();
}

static void on_home_weather(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_weather);
    update_weather_screen();
}

static void on_home_settings(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_settings);
}

/** Indicatore a destra: lo schermo resta acceso ("fisso") o si spegne ("auto").
 *  Il doppio tocco/colpo cambia lo stato, quindi va riletto a ogni cambio. */
static void disp_pill_update(void)
{
    if (!s_ico_disp) return;
    const bool always = (rv_display_mode() == RV_DISPLAY_ALWAYS);
    lv_label_set_text(s_ico_disp, always ? RV_SYMBOL_SUN : RV_SYMBOL_MOON);
    lv_obj_set_style_text_color(s_ico_disp, lv_color_hex(always ? 0xFFC94A : COL_DIM), 0);
}

/** I pulsanti-icona della home compaiono al tocco e si nascondono da soli. */
static void home_buttons_show(bool show)
{
    if (!s_btn_alarms || !s_btn_settings) return;
    lv_obj_t *btns[2] = {s_btn_alarms, s_btn_settings};
    for (int i = 0; i < 2; i++) {
        if (!btns[i]) continue;
        if (show) lv_obj_remove_flag(btns[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(btns[i], LV_OBJ_FLAG_HIDDEN);
    }
    if (s_disp_pill) {
        if (show) disp_pill_update();
        if (show) lv_obj_remove_flag(s_disp_pill, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(s_disp_pill, LV_OBJ_FLAG_HIDDEN);
    }
    s_btn_shown_ms = show ? (lv_tick_get() ? lv_tick_get() : 1) : 0;
}

static void on_home_tap(lv_event_t *e)
{
    (void)e;
    if (lv_screen_active() != s_scr_home) return;
    home_buttons_show(true);
}

static void build_home(void)
{
    s_scr_home = lv_obj_create(NULL);
    style_screen(s_scr_home);
    lv_obj_add_flag(s_scr_home, LV_OBJ_FLAG_CLICKABLE);

    /* meteo esterno in alto a destra: icona della condizione + temperatura.
     * Due label allineate con align_to (niente flex: il flex in home mandava
     * LVGL in loop di layout). */
    /* icona Wi-Fi in alto a sinistra, NTP in alto a destra (piccole) */
    s_ico_wifi = make_label(s_scr_home, &rv_icons_16, COL_DIM, LV_ALIGN_TOP_LEFT, 12, 8, RV_SYMBOL_NO_WIFI);
    s_ico_ntp = make_label(s_scr_home, &rv_icons_16, COL_DIM, LV_ALIGN_TOP_RIGHT, -12, 8, LV_SYMBOL_REFRESH);

    /* blocco centrale: ora + data + ambiente + sveglia, centrato verticalmente.
     * Con il layout flex l'intero blocco si ricentra quando una riga è nascosta. */
    lv_obj_t *stack = lv_obj_create(s_scr_home);
    lv_obj_set_size(stack, 320, LV_SIZE_CONTENT);
    lv_obj_align(stack, LV_ALIGN_CENTER, 0, -26); /* spazio al meteo in basso */
    lv_obj_set_style_bg_opa(stack, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(stack, 0, 0);
    lv_obj_set_style_pad_all(stack, 0, 0);
    lv_obj_set_style_pad_row(stack, 4, 0);
    lv_obj_remove_flag(stack, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(stack, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_flex_flow(stack, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(stack, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_lbl_time = make_label_auto(stack, &rv_font_64, COL_TEXT, "--:--");
    s_lbl_date = make_label_auto(stack, &rv_font_16, COL_DIM, "");
    s_lbl_env = make_label_auto(stack, &rv_font_20, COL_TEXT, "--");

    /* riga sveglia: campanella + orario, presente solo se c'è una sveglia attiva */
    lv_obj_t *row = lv_obj_create(stack);
    lv_obj_set_size(row, 210, 24);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_column(row, 8, 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_ico_bell = make_label_auto(row, &rv_icons_20, COL_ACCENT, LV_SYMBOL_BELL);
    s_lbl_next = make_label_auto(row, &rv_font_16, COL_TEXT, "");
    s_lbl_bell_row = row;

    /* pulsanti-icona: visibili solo dopo un tocco sullo schermo */
    s_btn_alarms = make_icon_button(s_scr_home, LV_SYMBOL_BELL, &rv_icons_28, 54, COL_PANEL_HI, on_home_alarms);
    lv_obj_align(s_btn_alarms, LV_ALIGN_BOTTOM_LEFT, 16, -8);
    s_btn_settings = make_icon_button(s_scr_home, RV_SYMBOL_GEAR, &rv_icons_28, 54, COL_PANEL_HI, on_home_settings);
    lv_obj_align(s_btn_settings, LV_ALIGN_BOTTOM_RIGHT, -16, -8);
    /* meteo in basso al centro (dove stava il pulsante nuvola): icona grande +
     * temperatura + min/max, sempre visibile e toccabile per aprire la pagina */
    s_wx_box = lv_obj_create(s_scr_home);
    lv_obj_set_size(s_wx_box, 132, 58);
    lv_obj_align(s_wx_box, LV_ALIGN_BOTTOM_MID, 0, -6);
    lv_obj_set_style_bg_opa(s_wx_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_wx_box, 0, 0);
    lv_obj_set_style_pad_all(s_wx_box, 0, 0);
    lv_obj_remove_flag(s_wx_box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_wx_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_wx_box, on_home_weather, LV_EVENT_CLICKED, NULL);
    s_lbl_wx = make_label(s_wx_box, &rv_font_28, COL_TEXT, LV_ALIGN_TOP_MID, 10, -2, "");
    s_ico_wx = make_label(s_wx_box, &rv_icons_28, COL_ACCENT, LV_ALIGN_TOP_MID, 10, 2, "");
    s_lbl_wxmin = make_label(s_wx_box, &rv_font_16, COL_DIM, LV_ALIGN_TOP_MID, 0, 34, "");
    lv_obj_add_flag(s_wx_box, LV_OBJ_FLAG_HIDDEN);

    /* indicatore dello stato schermo, sulla destra: compare con i pulsanti */
    s_disp_pill = lv_obj_create(s_scr_home);
    lv_obj_set_size(s_disp_pill, 30, 30);
    lv_obj_align(s_disp_pill, LV_ALIGN_RIGHT_MID, -12, 0);
    lv_obj_set_style_bg_color(s_disp_pill, lv_color_hex(COL_PANEL), 0);
    lv_obj_set_style_bg_opa(s_disp_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_disp_pill, 15, 0);
    lv_obj_set_style_border_width(s_disp_pill, 0, 0);
    lv_obj_set_style_pad_all(s_disp_pill, 0, 0);
    lv_obj_remove_flag(s_disp_pill, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_disp_pill, LV_OBJ_FLAG_CLICKABLE);
    s_ico_disp = make_label(s_disp_pill, &rv_icons_16, COL_DIM, LV_ALIGN_CENTER, 0, 0, RV_SYMBOL_MOON);
    lv_obj_add_flag(s_disp_pill, LV_OBJ_FLAG_HIDDEN);

    home_buttons_show(false);

    lv_obj_add_event_cb(s_scr_home, on_home_tap, LV_EVENT_CLICKED, NULL);
}

/* ---------------------------------------------------------------- elenco sveglie */

static void on_switch_changed(lv_event_t *e)
{
    uint32_t id = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    lv_obj_t *sw = lv_event_get_target_obj(e);
    (void)rv_alarm_set_enabled(id, lv_obj_has_state(sw, LV_STATE_CHECKED));
    s_list_dirty = true;
}

static void on_alarm_row_clicked(lv_event_t *e);

static void alarm_cfg_refresh(void);

static void on_alarms_cfg(lv_event_t *e)
{
    (void)e;
    alarm_cfg_refresh();
    load_screen(s_scr_alarm_cfg);
}

static void on_alarms_back(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_home);
}

static void build_alarms(void)
{
    s_scr_alarms = lv_obj_create(NULL);
    style_screen(s_scr_alarms);

    make_label(s_scr_alarms, &rv_font_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 14, 6, rv_str.alarms);
    lv_obj_t *back = make_back_button(s_scr_alarms, on_alarms_back, 40, 32);
    lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -12, 4);
    lv_obj_t *cfg = make_icon_button(s_scr_alarms, RV_SYMBOL_GEAR, &rv_icons_20, 32, COL_PANEL_HI, on_alarms_cfg);
    lv_obj_align(cfg, LV_ALIGN_TOP_RIGHT, -58, 4);

    s_list = lv_obj_create(s_scr_alarms);
    lv_obj_set_size(s_list, 296, 132);
    lv_obj_align(s_list, LV_ALIGN_TOP_MID, 0, 44);
    lv_obj_set_style_bg_opa(s_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_list, 0, 0);
    lv_obj_set_style_pad_all(s_list, 0, 0);
    lv_obj_set_style_pad_row(s_list, 6, 0);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(s_list, LV_DIR_VER);

    lv_obj_t *add = make_button(s_scr_alarms, rv_str.new_alarm, 140, 40, COL_ACCENT, on_alarm_row_clicked,
                                (void *)(uintptr_t)0);
    lv_obj_align(add, LV_ALIGN_BOTTOM_MID, 0, -10);
}

static void rebuild_alarm_list(void)
{
    if (!s_list) return;
    lv_obj_clean(s_list);

    rv_alarm_cfg_t items[RV_ALARM_MAX];
    int n = rv_alarm_list(items, RV_ALARM_MAX);
    if (n == 0) {
        lv_obj_t *l = make_label(s_list, &rv_font_16, COL_DIM, LV_ALIGN_TOP_MID, 0, 40, rv_str.no_alarms);
        (void)l;
        return;
    }

    for (int i = 0; i < n; i++) {
        lv_obj_t *row = lv_obj_create(s_list);
        lv_obj_set_size(row, 288, 50);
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
        lv_obj_set_style_text_font(tl, &rv_font_20, 0);
        lv_obj_set_style_text_color(tl, lv_color_hex(items[i].enabled ? COL_TEXT : COL_DIM), 0);
        lv_obj_align(tl, LV_ALIGN_LEFT_MID, 4, 0);

        char days[48];
        rv_alarm_days_label(&items[i], days, sizeof(days));
        lv_obj_t *dl = lv_label_create(row);
        lv_label_set_text(dl, days);
        lv_obj_set_style_text_font(dl, &rv_font_14, 0);
        lv_obj_set_style_text_color(dl,
                                    lv_color_hex(items[i].repeat_mode == RV_ALARM_REPEAT_ONCE ? COL_ACCENT : COL_DIM),
                                    0);
        lv_obj_align(dl, LV_ALIGN_LEFT_MID, 100, 0);

        lv_obj_t *sw = lv_switch_create(row);
        lv_obj_set_size(sw, 44, 24);
        lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -4, 0);
        if (items[i].enabled) lv_obj_add_state(sw, LV_STATE_CHECKED);
        lv_obj_add_event_cb(sw, on_switch_changed, LV_EVENT_VALUE_CHANGED, (void *)(uintptr_t)items[i].id);

        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(row, on_alarm_row_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)items[i].id);
    }
}

/* ---------------------------------------------------------------- comportamento sveglia */

static void alarm_cfg_refresh(void)
{
    const rv_settings_t *st = rv_settings_ptr();
    char buf[24];
    snprintf(buf, sizeof(buf), "%u min", (unsigned)st->snooze_minutes);
    lv_label_set_text(s_lbl_cfg_snooze, buf);
    snprintf(buf, sizeof(buf), "%u s", (unsigned)st->ring_timeout_s);
    lv_label_set_text(s_lbl_cfg_ring, buf);
    snprintf(buf, sizeof(buf), "%u min", (unsigned)st->retry_delay_s / 60);
    lv_label_set_text(s_lbl_cfg_retry, buf);
    snprintf(buf, sizeof(buf), "%u%%", (unsigned)st->vol_max);
    lv_label_set_text(s_lbl_cfg_volmax, buf);
    if (st->ramp_s == 0) snprintf(buf, sizeof(buf), "%s", rv_str.off);
    else snprintf(buf, sizeof(buf), "%u s", (unsigned)st->ramp_s);
    lv_label_set_text(s_lbl_cfg_ramp, buf);
}

/* user_data: campo * 10 + segno  (es. +12 = campo 1, +1; -12 = campo 1, -1) */
#define CFG_FIELD(u) ((u) / 10)
#define CFG_SIGN(u) ((u) % 10 ? 1 : -1)

static void on_alarm_cfg_step(lv_event_t *e)
{
    const int arg = (int)(intptr_t)lv_event_get_user_data(e);
    const int field = CFG_FIELD(arg < 0 ? -arg : arg);
    const bool up = arg > 0;
    rv_settings_t st;
    rv_settings_get(&st);

    switch (field) {
    case 1: { /* snooze 1..30 */
        int v = (int)st.snooze_minutes + (up ? 1 : -1);
        if (v < 1) v = 1;
        if (v > 30) v = 30;
        st.snooze_minutes = (uint8_t)v;
        break;
    }
    case 2: { /* durata suoneria 20..300, passo 10 */
        int v = (int)st.ring_timeout_s + (up ? 10 : -10);
        if (v < 20) v = 20;
        if (v > 300) v = 300;
        st.ring_timeout_s = (uint16_t)v;
        break;
    }
    case 3: { /* pausa prima del secondo tentativo 60..1800, passo 60 */
        int v = (int)st.retry_delay_s + (up ? 60 : -60);
        if (v < 60) v = 60;
        if (v > 1800) v = 1800;
        st.retry_delay_s = (uint16_t)v;
        break;
    }
    case 4: { /* volume massimo 10..100, passo 5 */
        int v = (int)st.vol_max + (up ? 5 : -5);
        if (v < 10) v = 10;
        if (v > 100) v = 100;
        st.vol_max = (uint8_t)v;
        break;
    }
    default: { /* rampa 0..60, passo 5 */
        int v = (int)st.ramp_s + (up ? 5 : -5);
        if (v < 0) v = 0;
        if (v > 60) v = 60;
        st.ramp_s = (uint8_t)v;
        break;
    }
    }
    (void)rv_settings_save(&st);
    alarm_cfg_refresh();
}

static void on_alarm_cfg_back(lv_event_t *e)
{
    (void)e;
    show_alarms();
}

/** Riga compatta: etichetta a sinistra, [−][valore][+] a destra. */
static void make_cfg_row(lv_obj_t *parent, int y, const char *label, lv_obj_t **value, int field)
{
    make_label(parent, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, y + 6, label);

    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_size(row, 150, 28);
    lv_obj_align(row, LV_ALIGN_TOP_RIGHT, -14, y);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_column(row, 8, 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *minus = make_icon_button(row, LV_SYMBOL_MINUS, &rv_icons_20, 28, COL_PANEL_HI, NULL);
    lv_obj_add_event_cb(minus, on_alarm_cfg_step, LV_EVENT_CLICKED, (void *)(intptr_t)(-field * 10));
    lv_obj_add_event_cb(minus, on_alarm_cfg_step, LV_EVENT_LONG_PRESSED_REPEAT, (void *)(intptr_t)(-field * 10));

    *value = make_label_auto(row, &rv_font_16, COL_TEXT, "-");
    lv_obj_set_style_text_align(*value, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(*value, 58);

    lv_obj_t *plus = make_icon_button(row, LV_SYMBOL_PLUS, &rv_icons_20, 28, COL_PANEL_HI, NULL);
    lv_obj_add_event_cb(plus, on_alarm_cfg_step, LV_EVENT_CLICKED, (void *)(intptr_t)(field * 10 + 1));
    lv_obj_add_event_cb(plus, on_alarm_cfg_step, LV_EVENT_LONG_PRESSED_REPEAT, (void *)(intptr_t)(field * 10 + 1));
}

static void build_alarm_cfg(void)
{
    s_scr_alarm_cfg = lv_obj_create(NULL);
    style_screen(s_scr_alarm_cfg);

    make_label(s_scr_alarm_cfg, &rv_font_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 14, 2, rv_str.alarm_cfg);
    lv_obj_t *back = make_back_button(s_scr_alarm_cfg, on_alarm_cfg_back, 40, 30);
    lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -12, 0);

    make_cfg_row(s_scr_alarm_cfg, 32, rv_str.snooze_minutes, &s_lbl_cfg_snooze, 1);
    make_cfg_row(s_scr_alarm_cfg, 64, rv_str.ring_duration, &s_lbl_cfg_ring, 2);
    make_cfg_row(s_scr_alarm_cfg, 96, rv_str.retry_after, &s_lbl_cfg_retry, 3);
    make_cfg_row(s_scr_alarm_cfg, 128, rv_str.max_volume, &s_lbl_cfg_volmax, 4);
    make_cfg_row(s_scr_alarm_cfg, 160, rv_str.ramp_duration, &s_lbl_cfg_ramp, 5);

    make_label(s_scr_alarm_cfg, &rv_font_14, COL_DIM, LV_ALIGN_BOTTOM_LEFT, 16, -6, rv_str.alarm_cfg_hint);
    alarm_cfg_refresh();
}

/* ---------------------------------------------------------------- modifica sveglia */

/** Ferma l'anteprima della suoneria, senza toccare una sveglia in corso. */
static void stop_preview(void)
{
    rv_alarm_state_t st;
    rv_alarm_get_state(&st);
    if (!st.ringing) (void)rv_audio_stop();
}

static void tone_refresh(void)
{
    char buf[48];
    snprintf(buf, sizeof(buf), "%s: %s", rv_str.tone, rv_audio_tone_name(s_edit_cfg.tone_id));
    lv_label_set_text(s_lbl_tone, buf);
}

static void on_tone_cycle(lv_event_t *e)
{
    (void)e;
    const int count = rv_audio_tone_count();
    if (count <= 0) return;
    s_edit_cfg.tone_id = (uint8_t)((s_edit_cfg.tone_id + 1) % count);
    tone_refresh();
    /* anteprima: una sola passata, max 3 s (non deve mai restare in loop) */
    (void)rv_audio_preview_tone(s_edit_cfg.tone_id, 45);
}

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
        const rv_settings_t *st = rv_settings_ptr();
        memset(&s_edit_cfg, 0, sizeof(s_edit_cfg));
        s_edit_cfg.hour = 6;
        s_edit_cfg.minute = 30;
        s_edit_cfg.weekday_mask = 0x1F;
        s_edit_cfg.repeat_mode = RV_ALARM_REPEAT_WEEKLY;
        s_edit_cfg.enabled = true;
        s_edit_cfg.volume = st->volume;
        s_edit_cfg.snooze_minutes = st->snooze_minutes;
    }
    s_day_mask = s_edit_cfg.weekday_mask & 0x7F;
    s_edit_mode = s_edit_cfg.repeat_mode;
    if (s_day_mask == 0 && s_edit_mode == RV_ALARM_REPEAT_WEEKLY) s_day_mask = 0x1F;

    lv_roller_set_selected(s_roller_h, s_edit_cfg.hour, LV_ANIM_OFF);
    lv_roller_set_selected(s_roller_m, s_edit_cfg.minute, LV_ANIM_OFF);
    if (s_edit_cfg.enabled) lv_obj_add_state(s_sw_enabled, LV_STATE_CHECKED);
    else lv_obj_remove_state(s_sw_enabled, LV_STATE_CHECKED);

    lv_label_set_text(s_lbl_edit_title, s_edit_cfg.id ? rv_str.edit_alarm : rv_str.new_alarm);
    lv_obj_set_style_text_color(s_lbl_edit_title, lv_color_hex(COL_TEXT), 0);

    for (int i = 0; i < RV_ALARM_DAYS; i++) {
        bool on = (s_day_mask >> i) & 1;
        lv_obj_set_style_bg_color(s_day_btn[i], lv_color_hex(on ? COL_ACCENT : COL_PANEL_HI), 0);
    }
    update_edit_mode_ui();
    tone_refresh();
    load_screen(s_scr_edit);
}

static void on_alarm_row_clicked(lv_event_t *e)
{
    open_edit((uint32_t)(uintptr_t)lv_event_get_user_data(e));
}

static void on_day_clicked(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= RV_ALARM_DAYS) return;
    s_day_mask ^= (uint8_t)(1u << idx);
    lv_obj_set_style_bg_color(s_day_btn[idx], lv_color_hex(((s_day_mask >> idx) & 1) ? COL_ACCENT : COL_PANEL_HI), 0);
}

static void on_mode_clicked(lv_event_t *e)
{
    s_edit_mode = (uint8_t)((int)(intptr_t)lv_event_get_user_data(e) == 0 ? RV_ALARM_REPEAT_WEEKLY : RV_ALARM_REPEAT_ONCE);
    update_edit_mode_ui();
}

static void on_edit_save(lv_event_t *e)
{
    (void)e;
    rv_alarm_cfg_t cfg = s_edit_cfg;
    cfg.hour = (uint8_t)lv_roller_get_selected(s_roller_h);
    cfg.minute = (uint8_t)lv_roller_get_selected(s_roller_m);
    cfg.repeat_mode = s_edit_mode;
    cfg.weekday_mask = (s_edit_mode == RV_ALARM_REPEAT_ONCE) ? 0 : (s_day_mask ? s_day_mask : 0x7F);
    cfg.enabled = lv_obj_has_state(s_sw_enabled, LV_STATE_CHECKED);
    cfg.snooze_minutes = rv_settings_ptr()->snooze_minutes;
    if (cfg.snooze_minutes < 1) cfg.snooze_minutes = 1;

    uint32_t id = 0;
    esp_err_t err = rv_alarm_upsert(&cfg, &id);
    if (err != ESP_OK) {
        /* non nascondere l'errore: si resta nella schermata con il messaggio */
        ESP_LOGE(TAG, "salvataggio sveglia fallito: %s", esp_err_to_name(err));
        lv_label_set_text(s_lbl_edit_title, rv_str.save_failed);
        lv_obj_set_style_text_color(s_lbl_edit_title, lv_color_hex(COL_ALARM), 0);
        return;
    }
    stop_preview();
    show_alarms();
}

static void on_edit_delete(lv_event_t *e)
{
    (void)e;
    stop_preview();
    if (s_edit_cfg.id) (void)rv_alarm_delete(s_edit_cfg.id);
    show_alarms();
}

static void on_edit_back(lv_event_t *e)
{
    (void)e;
    stop_preview(); /* ferma l'eventuale anteprima */
    show_alarms();
}

static void build_edit(void)
{
    for (int i = 0; i < 24; i++) snprintf(s_hour_opts + i * 3, 4, "%02d\n", i);
    for (int i = 0; i < 60; i++) snprintf(s_min_opts + i * 3, 4, "%02d\n", i);

    s_scr_edit = lv_obj_create(NULL);
    style_screen(s_scr_edit);

    s_lbl_edit_title = make_label(s_scr_edit, &rv_font_16, COL_TEXT, LV_ALIGN_TOP_LEFT, 14, 6, rv_str.edit_alarm);

    make_label(s_scr_edit, &rv_font_14, COL_DIM, LV_ALIGN_TOP_RIGHT, -76, 8, rv_str.enabled);
    s_sw_enabled = lv_switch_create(s_scr_edit);
    lv_obj_set_size(s_sw_enabled, 44, 24);
    lv_obj_align(s_sw_enabled, LV_ALIGN_TOP_RIGHT, -14, 2);

    s_btn_mode[0] = make_button(s_scr_edit, rv_str.mode_days, 148, 28, COL_ACCENT, on_mode_clicked, (void *)(intptr_t)0);
    lv_obj_align(s_btn_mode[0], LV_ALIGN_TOP_LEFT, 14, 30);
    s_btn_mode[1] = make_button(s_scr_edit, rv_str.mode_once, 148, 28, COL_PANEL_HI, on_mode_clicked,
                                (void *)(intptr_t)1);
    lv_obj_align(s_btn_mode[1], LV_ALIGN_TOP_RIGHT, -14, 30);

    s_roller_h = make_roller(s_scr_edit, s_hour_opts, 76, 76, LV_ALIGN_TOP_LEFT, 80, 58);
    make_label(s_scr_edit, &rv_font_28, COL_TEXT, LV_ALIGN_TOP_MID, 0, 82, ":");
    s_roller_m = make_roller(s_scr_edit, s_min_opts, 76, 76, LV_ALIGN_TOP_RIGHT, -80, 58);

    for (int i = 0; i < RV_ALARM_DAYS; i++) {
        s_day_btn[i] = make_button(s_scr_edit, rv_str.day_initial[i], 34, 26, COL_PANEL_HI, on_day_clicked,
                                   (void *)(intptr_t)i);
        lv_obj_align(s_day_btn[i], LV_ALIGN_TOP_LEFT, 26 + i * 38, 138);
    }

    /* suoneria: un tocco per scorrere, con anteprima */
    lv_obj_t *tone = make_button(s_scr_edit, "", 292, 26, COL_PANEL, on_tone_cycle, NULL);
    lv_obj_align(tone, LV_ALIGN_TOP_MID, 0, 168);
    s_lbl_tone = lv_obj_get_child(tone, 0);
    lv_obj_set_style_text_font(s_lbl_tone, &rv_font_14, 0);

    lv_obj_t *save = make_button(s_scr_edit, rv_str.save, 94, 32, COL_ACCENT, on_edit_save, NULL);
    lv_obj_align(save, LV_ALIGN_TOP_LEFT, 14, 198);
    lv_obj_t *del = make_button(s_scr_edit, rv_str.delete, 94, 32, COL_PANEL_HI, on_edit_delete, NULL);
    lv_obj_align(del, LV_ALIGN_TOP_MID, 0, 198);
    lv_obj_t *back = make_back_button(s_scr_edit, on_edit_back, 94, 32);
    lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -14, 198);
}

/* ---------------------------------------------------------------- fascia notte */

static void night_load_rollers(void)
{
    const rv_settings_t *st = rv_settings_ptr();
    int day = (s_night_day >= 0 && s_night_day < RV_NIGHT_DAYS) ? s_night_day : 0;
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
        lv_obj_set_style_bg_color(s_night_day_btn[i], lv_color_hex(i == s_night_day ? COL_ACCENT : COL_PANEL_HI), 0);
    }
}

static void night_store_from_rollers(void)
{
    rv_settings_t st;
    rv_settings_get(&st);
    if (s_night_day < 0 || s_night_day >= RV_NIGHT_DAYS) return;
    st.night_start_min[s_night_day] =
        (uint16_t)(lv_roller_get_selected(s_night_h_start) * 60 + lv_roller_get_selected(s_night_m_start) * 5);
    st.night_end_min[s_night_day] =
        (uint16_t)(lv_roller_get_selected(s_night_h_end) * 60 + lv_roller_get_selected(s_night_m_end) * 5);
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
    s_night_dirty = true; /* salvataggio nel tick: niente NVS a ogni step */
}

static void on_night_all(lv_event_t *e)
{
    (void)e;
    night_store_from_rollers();
    rv_settings_t st;
    rv_settings_get(&st);
    uint16_t s = st.night_start_min[s_night_day];
    uint16_t en = st.night_end_min[s_night_day];
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        st.night_start_min[i] = s;
        st.night_end_min[i] = en;
    }
    (void)rv_settings_save(&st);
}

static void on_auto_off_changed(lv_event_t *e)
{
    lv_obj_t *sw = lv_event_get_target_obj(e);
    (void)rv_settings_set_auto_off_night(lv_obj_has_state(sw, LV_STATE_CHECKED));
    rv_settings_t st;
    rv_settings_get(&st);
    (void)rv_settings_save(&st);
}

static void on_night_back(lv_event_t *e)
{
    (void)e;
    if (s_night_dirty) night_store_from_rollers();
    if (s_temp_dirty) temp_persist();
    load_screen(s_scr_settings);
}

static void build_night(void)
{
    for (int i = 0; i < 12; i++) snprintf(s_min5_opts + i * 3, 4, "%02d\n", i * 5);

    s_scr_night = lv_obj_create(NULL);
    style_screen(s_scr_night);

    make_label(s_scr_night, &rv_font_16, COL_TEXT, LV_ALIGN_TOP_LEFT, 14, 6, rv_str.night_window);
    lv_obj_t *all = make_button(s_scr_night, rv_str.all_days, 84, 26, COL_PANEL_HI, on_night_all, NULL);
    lv_obj_align(all, LV_ALIGN_TOP_RIGHT, -14, 2);

    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        s_night_day_btn[i] = make_button(s_scr_night, rv_str.day_initial[i], 34, 28, COL_PANEL_HI, on_night_day,
                                         (void *)(intptr_t)i);
        lv_obj_align(s_night_day_btn[i], LV_ALIGN_TOP_LEFT, 23 + i * 40, 32);
    }

    make_label(s_scr_night, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 18, 74, rv_str.from);
    make_label(s_scr_night, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 172, 74, rv_str.to);

    s_night_h_start = make_roller(s_scr_night, s_hour_opts, 56, 66, LV_ALIGN_TOP_LEFT, 26, 92);
    s_night_m_start = make_roller(s_scr_night, s_min5_opts, 56, 66, LV_ALIGN_TOP_LEFT, 88, 92);
    s_night_h_end = make_roller(s_scr_night, s_hour_opts, 56, 66, LV_ALIGN_TOP_LEFT, 180, 92);
    s_night_m_end = make_roller(s_scr_night, s_min5_opts, 56, 66, LV_ALIGN_TOP_LEFT, 242, 92);

    lv_obj_t *rollers[4] = {s_night_h_start, s_night_m_start, s_night_h_end, s_night_m_end};
    for (int i = 0; i < 4; i++) lv_obj_add_event_cb(rollers[i], on_night_changed, LV_EVENT_VALUE_CHANGED, NULL);

    /* di notte lo schermo si spegne (si accende al tocco) */
    make_label(s_scr_night, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 172, rv_str.auto_off_night);
    s_sw_auto_off = lv_switch_create(s_scr_night);
    lv_obj_set_size(s_sw_auto_off, 46, 26);
    lv_obj_align(s_sw_auto_off, LV_ALIGN_TOP_RIGHT, -20, 168);
    if (rv_settings_ptr()->auto_off_night) lv_obj_add_state(s_sw_auto_off, LV_STATE_CHECKED);
    lv_obj_add_event_cb(s_sw_auto_off, on_auto_off_changed, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *back = make_back_button(s_scr_night, on_night_back, 104, 30);
    lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -6);
}

/* ---------------------------------------------------------------- impostazioni */

static float display_temp(const rv_sensors_t *s);
static void update_sensors_screen(void);
static void update_info_screen(void);
static void flip_refresh(void);

/** Slider giorno/notte: aggiorna la RAM subito, persiste al rilascio e applica
 *  la luminosità solo se è quello il modo attivo in questo momento. */
static void on_bright_changed(lv_event_t *e)
{
    lv_obj_t *sl = lv_event_get_target_obj(e);
    const bool is_night = (sl == s_sl_bright_night);
    const int v = (int)lv_slider_get_value(sl);

    (void)rv_settings_set_brightness(is_night, (uint8_t)v);
    char buf[8];
    snprintf(buf, sizeof(buf), "%d%%", v);
    lv_label_set_text(is_night ? s_lbl_val_night : s_lbl_val_day, buf);

    if (lv_event_get_code(e) == LV_EVENT_RELEASED) {
        rv_settings_t st;
        rv_settings_get(&st);
        (void)rv_settings_save(&st);
    } else if (rv_board_night_mode_active() == is_night) {
        (void)rv_board_brightness_set(v);
    }
}

static void on_volume_changed(lv_event_t *e)
{
    lv_obj_t *sl = lv_event_get_target_obj(e);
    const int v = (int)lv_slider_get_value(sl);
    char buf[8];
    snprintf(buf, sizeof(buf), "%d%%", v);
    lv_label_set_text(s_lbl_val_vol, buf);

    if (lv_event_get_code(e) != LV_EVENT_RELEASED) return;
    rv_settings_t st;
    rv_settings_get(&st);
    st.volume = (uint8_t)v;
    (void)rv_settings_save(&st);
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

static void audio_start_test(void)
{
    lv_label_set_text(s_lbl_at_state, rv_str.at_running);
    lv_label_set_text(s_lbl_at_numbers, "");
    lv_label_set_text(s_lbl_at_result, "");
    esp_err_t err = rv_audio_selftest(rv_settings_ptr()->volume);
    if (err != ESP_OK) {
        lv_label_set_text(s_lbl_at_state, rv_str.at_busy);
        lv_label_set_text(s_lbl_at_result, esp_err_to_name(err));
    }
}

static void on_audio_retest(lv_event_t *e)
{
    (void)e;
    audio_start_test();
}

static void on_audio_back(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_settings);
}

static void on_settings_audio_test(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_audio);
    audio_start_test();
}

static void on_settings_wifi(lv_event_t *e)
{
    (void)e;
    const rv_settings_t *st = rv_settings_ptr();
    lv_textarea_set_text(s_ta_ssid, st->wifi_ssid);
    lv_textarea_set_text(s_ta_pass, st->wifi_pass);
    lv_keyboard_set_textarea(s_kb, s_ta_ssid);
    lv_label_set_text(s_lbl_wifi_status, rv_net_connected() ? rv_net_ip_str() : "");
    load_screen(s_scr_wifi);
}

static void touch_restyle(void);

static void on_settings_display(lv_event_t *e)
{
    (void)e;
    flip_refresh();
    load_screen(s_scr_display);
}

static void on_settings_display(lv_event_t *e);

static void on_settings_info(lv_event_t *e)
{
    (void)e;
    update_info_screen();
    load_screen(s_scr_info);
}

static void on_settings_sensors(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_sensors);
    update_sensors_screen();
}

static void build_settings(void)
{
    s_scr_settings = lv_obj_create(NULL);
    style_screen(s_scr_settings);

    make_label(s_scr_settings, &rv_font_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 14, 4, rv_str.settings);
    lv_obj_t *back = make_back_button(s_scr_settings, on_settings_back, 40, 32);
    lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -12, 2);

    const rv_settings_t *st = rv_settings_ptr();

    /* due luminosità indipendenti + volume: etichetta con %, slider sotto con
     * margine sufficiente perché la manopola non copra la scritta */
    char buf[8];

    make_label(s_scr_settings, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 36, rv_str.brightness_day_short);
    snprintf(buf, sizeof(buf), "%u%%", st->bright_day);
    s_lbl_val_day = make_label(s_scr_settings, &rv_font_14, COL_TEXT, LV_ALIGN_TOP_LEFT, 164, 36, buf);
    s_sl_bright_day = make_slider(s_scr_settings, 1, 100, st->bright_day, 146, LV_ALIGN_TOP_LEFT, 16, 58);
    lv_obj_add_event_cb(s_sl_bright_day, on_bright_changed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_sl_bright_day, on_bright_changed, LV_EVENT_RELEASED, NULL);

    make_label(s_scr_settings, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 88, rv_str.brightness_night_short);
    snprintf(buf, sizeof(buf), "%u%%", st->bright_night);
    s_lbl_val_night = make_label(s_scr_settings, &rv_font_14, COL_TEXT, LV_ALIGN_TOP_LEFT, 164, 88, buf);
    s_sl_bright_night = make_slider(s_scr_settings, 1, 100, st->bright_night, 146, LV_ALIGN_TOP_LEFT, 16, 110);
    lv_obj_add_event_cb(s_sl_bright_night, on_bright_changed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_sl_bright_night, on_bright_changed, LV_EVENT_RELEASED, NULL);

    make_label(s_scr_settings, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 140, rv_str.volume);
    snprintf(buf, sizeof(buf), "%u%%", st->volume);
    s_lbl_val_vol = make_label(s_scr_settings, &rv_font_14, COL_TEXT, LV_ALIGN_TOP_LEFT, 164, 140, buf);
    s_sl_volume = make_slider(s_scr_settings, 0, 100, st->volume, 146, LV_ALIGN_TOP_LEFT, 16, 162);
    lv_obj_add_event_cb(s_sl_volume, on_volume_changed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_sl_volume, on_volume_changed, LV_EVENT_RELEASED, NULL);

    lv_obj_t *b_wifi = make_button(s_scr_settings, rv_str.wifi, 108, 28, COL_PANEL_HI, on_settings_wifi, NULL);
    lv_obj_align(b_wifi, LV_ALIGN_TOP_RIGHT, -12, 36);
    lv_obj_t *b_night = make_button(s_scr_settings, rv_str.night_short, 108, 28, COL_PANEL_HI, on_settings_night, NULL);
    lv_obj_align(b_night, LV_ALIGN_TOP_RIGHT, -12, 70);
    s_lbl_night = lv_obj_get_child(b_night, 0); /* qui mostriamo la fascia oraria */
    lv_obj_set_style_text_font(s_lbl_night, &rv_font_14, 0);
    lv_obj_t *b_audio = make_button(s_scr_settings, rv_str.audio_test, 108, 28, COL_PANEL_HI, on_settings_audio_test,
                                    NULL);
    lv_obj_align(b_audio, LV_ALIGN_TOP_RIGHT, -12, 104);
    lv_obj_t *b_sens = make_button(s_scr_settings, rv_str.sensors, 108, 28, COL_PANEL_HI, on_settings_sensors, NULL);
    lv_obj_align(b_sens, LV_ALIGN_TOP_RIGHT, -12, 138);
    lv_obj_t *b_disp = make_button(s_scr_settings, rv_str.display, 108, 30, COL_PANEL_HI, on_settings_display, NULL);
    lv_obj_align(b_disp, LV_ALIGN_TOP_RIGHT, -12, 174);
    /* Info sempre in fondo */
    lv_obj_t *b_info = make_button(s_scr_settings, rv_str.info, 108, 28, COL_PANEL_HI, on_settings_info, NULL);
    lv_obj_align(b_info, LV_ALIGN_TOP_RIGHT, -12, 208);
}

/* ---------------------------------------------------------------- meteo */

static const char *const s_dow_it[7] = {"dom", "lun", "mar", "mer", "gio", "ven", "sab"};

static void update_weather_screen(void)
{
    rv_weather_t wx;
    const bool ok = rv_weather_get(&wx);
    char buf[80];

    if (!ok) {
        lv_label_set_text(s_wx_temp, "--");
        lv_label_set_text(s_wx_cond, rv_str.wx_none);
        lv_label_set_text(s_wx_minmax, "");
        lv_label_set_text(s_wx_updated, "");
        for (int i = 0; i < WX_FC_ROWS; i++) {
            lv_label_set_text(s_wx_fc_ico[i], "");
            lv_label_set_text(s_wx_fc_day[i], "");
            lv_label_set_text(s_wx_fc_t[i], "");
        }
    } else {
        snprintf(buf, sizeof(buf), "%.0f°C", (double)wx.temp_c);
        lv_label_set_text(s_wx_temp, buf);
        lv_label_set_text(s_wx_cond, rv_weather_code_text(wx.code));
        snprintf(buf, sizeof(buf), "min %.0f°  max %.0f°", (double)wx.tmin_c, (double)wx.tmax_c);
        lv_label_set_text(s_wx_minmax, buf);
        struct tm tm_up;
        const time_t t = wx.updated;
        localtime_r(&t, &tm_up);
        snprintf(buf, sizeof(buf), "%s%02d:%02d", rv_str.wx_updated, tm_up.tm_hour, tm_up.tm_min);
        lv_label_set_text(s_wx_updated, buf);
        lv_label_set_text(s_wx_icon, rv_weather_code_symbol(wx.code));
        lv_obj_set_style_text_color(s_wx_icon, lv_color_hex(rv_weather_code_color(wx.code)), 0);

        /* prossimi giorni: i+1 nell'array, nome del giorno dalla data locale */
        struct tm tm_now;
        const time_t now_t = time(NULL);
        localtime_r(&now_t, &tm_now);
        for (int i = 0; i < WX_FC_ROWS; i++) {
            const int d = i + 1;
            if (d >= RV_WEATHER_DAYS) {
                lv_label_set_text(s_wx_fc_ico[i], "");
                lv_label_set_text(s_wx_fc_day[i], "");
                lv_label_set_text(s_wx_fc_t[i], "");
                continue;
            }
            lv_label_set_text(s_wx_fc_ico[i], rv_weather_code_symbol(wx.day[d].code));
            lv_obj_set_style_text_color(s_wx_fc_ico[i], lv_color_hex(rv_weather_code_color(wx.day[d].code)), 0);
            lv_label_set_text(s_wx_fc_day[i], s_dow_it[(tm_now.tm_wday + d) % 7]);
            snprintf(buf, sizeof(buf), "%.0f°/%.0f°", (double)wx.day[d].tmin_c, (double)wx.day[d].tmax_c);
            lv_label_set_text(s_wx_fc_t[i], buf);
        }
    }
    snprintf(buf, sizeof(buf), "%s", rv_weather_city_name(rv_settings_ptr()->weather_city));
    lv_label_set_text(s_wx_city, buf);
    if (!ok) lv_label_set_text(s_wx_icon, rv_weather_code_symbol(-1));
}

static void on_city_row(lv_event_t *e)
{
    const int idx = (int)(intptr_t)lv_event_get_user_data(e);
    rv_settings_t st;
    rv_settings_get(&st);
    if (idx >= 0 && idx < rv_weather_city_count()) {
        st.weather_city = (uint8_t)idx;
        (void)rv_settings_save(&st);
        rv_weather_refresh_now();
    }
    load_screen(s_scr_weather);
    update_weather_screen();
}

static void on_city_back(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_weather);
}

static void build_citylist(void)
{
    s_scr_citylist = lv_obj_create(NULL);
    style_screen(s_scr_citylist);

    make_label(s_scr_citylist, &rv_font_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 14, 2, rv_str.wx_city_title);
    lv_obj_t *back = make_back_button(s_scr_citylist, on_city_back, 40, 30);
    lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -12, 0);

    s_citylist = lv_obj_create(s_scr_citylist);
    lv_obj_set_size(s_citylist, 296, 176);
    lv_obj_align(s_citylist, LV_ALIGN_TOP_MID, 0, 38);
    lv_obj_set_style_bg_opa(s_citylist, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_citylist, 0, 0);
    lv_obj_set_style_pad_all(s_citylist, 0, 0);
    lv_obj_set_style_pad_row(s_citylist, 4, 0);
    lv_obj_set_flex_flow(s_citylist, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(s_citylist, LV_DIR_VER);

    for (int i = 0; i < rv_weather_city_count(); i++) {
        lv_obj_t *row = lv_button_create(s_citylist);
        lv_obj_set_size(row, 288, 30);
        lv_obj_set_style_bg_color(row, lv_color_hex(i == rv_settings_ptr()->weather_city ? COL_ACCENT : COL_PANEL), 0);
        lv_obj_set_style_radius(row, 8, 0);
        lv_obj_set_style_border_width(row, 0, 0);
        lv_obj_set_style_pad_all(row, 6, 0);
        lv_obj_t *name = lv_label_create(row);
        lv_label_set_text(name, rv_weather_city_name(i));
        lv_obj_set_style_text_font(name, &rv_font_16, 0);
        lv_obj_set_style_text_color(name, lv_color_hex(COL_TEXT), 0);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, 2, 0);
        lv_obj_add_event_cb(row, on_city_row, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
}

static void on_wx_city_open(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_citylist);
}

static void on_wx_refresh(lv_event_t *e)
{
    (void)e;
    rv_weather_refresh_now();
    lv_label_set_text(s_wx_updated, rv_str.wx_updating);
}

static void on_weather_back(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_home);
}

static void build_weather(void)
{
    s_scr_weather = lv_obj_create(NULL);
    style_screen(s_scr_weather);

    make_label(s_scr_weather, &rv_font_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 14, 2, rv_str.weather);
    lv_obj_t *back = make_back_button(s_scr_weather, on_weather_back, 40, 30);
    lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -12, 0);

    /* colonna sinistra: condizioni attuali */
    s_wx_icon = make_label(s_scr_weather, &rv_icons_28, COL_ACCENT, LV_ALIGN_TOP_LEFT, 16, 42, "");
    /* rv_font_64 contiene solo cifre e ':' (serve all'orologio): per "9°C" serve
     * un font con il Latin-1 completo */
    s_wx_temp = make_label(s_scr_weather, &rv_font_48, COL_TEXT, LV_ALIGN_TOP_LEFT, 54, 28, "--");
    s_wx_cond = make_label(s_scr_weather, &rv_font_16, COL_TEXT, LV_ALIGN_TOP_LEFT, 16, 84, "");
    s_wx_minmax = make_label(s_scr_weather, &rv_font_16, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 106, "");
    s_wx_updated = make_label(s_scr_weather, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 126, "");

    /* città: pulsante che apre la lista */
    lv_obj_t *pick = lv_button_create(s_scr_weather);
    lv_obj_set_size(pick, 138, 30);
    lv_obj_align(pick, LV_ALIGN_TOP_LEFT, 16, 148);
    lv_obj_set_style_bg_color(pick, lv_color_hex(COL_PANEL), 0);
    lv_obj_set_style_radius(pick, 8, 0);
    lv_obj_set_style_border_width(pick, 0, 0);
    lv_obj_add_event_cb(pick, on_wx_city_open, LV_EVENT_CLICKED, NULL);
    s_wx_city = lv_label_create(pick);
    lv_label_set_text(s_wx_city, "Torino");
    lv_obj_set_style_text_font(s_wx_city, &rv_font_16, 0);
    lv_obj_set_style_text_color(s_wx_city, lv_color_hex(COL_TEXT), 0);
    lv_obj_center(s_wx_city);

    lv_obj_t *refresh = make_button(s_scr_weather, rv_str.wx_refresh, 138, 32, COL_ACCENT, on_wx_refresh, NULL);
    lv_obj_align(refresh, LV_ALIGN_TOP_LEFT, 16, 184);

    /* colonna destra: prossimi giorni */
    make_label(s_scr_weather, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 168, 32, rv_str.wx_next_days);
    for (int i = 0; i < WX_FC_ROWS; i++) {
        const int y = 56 + i * 42;
        s_wx_fc_ico[i] = make_label(s_scr_weather, &rv_icons_20, COL_ACCENT, LV_ALIGN_TOP_LEFT, 168, y, "");
        s_wx_fc_day[i] = make_label(s_scr_weather, &rv_font_16, COL_TEXT, LV_ALIGN_TOP_LEFT, 194, y + 2, "");
        s_wx_fc_t[i] = make_label(s_scr_weather, &rv_font_16, COL_DIM, LV_ALIGN_TOP_RIGHT, -14, y + 2, "");
    }

    update_weather_screen();
}

/* ---------------------------------------------------------------- info */

static void on_info_back(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_settings);
}

static void update_info_screen(void)
{
    const rv_settings_t *st = rv_settings_ptr();
    const esp_app_desc_t *desc = esp_app_get_description();
    rv_sensors_t sens;
    rv_sensors_get(&sens);
    char night[32];
    rv_settings_night_summary(st, night, sizeof(night));

    const int8_t rssi = rv_net_rssi();
    char buf[512];
    snprintf(buf, sizeof(buf),
             "%s %s (IDF %s)\n"
             "Wi-Fi: %s%s%s\n"
             "NTP: %s   RTC: %s   %s\n"
             "Temp: %.1f°C (grezza %.1f, IMU %.1f)\n"
             "Umidità: %.0f%%   Batteria: %.2fV\n"
             "Luminosità: %u%% / %u%%   Volume: %u%%\n"
             "Notte: %s   Fuso: %s\n"
             "Heap: %u KB tot, %u KB interna\nUptime: %lu s",
             rv_str.app_title, desc->version, desc->idf_ver, rv_net_connected() ? "connesso" : "offline",
             rv_net_connected() ? " " : "", rv_net_connected() ? rv_net_ip_str() : "",
             rv_clock_ntp_synced() ? rv_str.ntp_ok : rv_str.ntp_wait,
             rv_clock_rtc_valid() ? rv_str.rtc_ok : rv_str.rtc_missing, rssi ? "" : "",
             (double)display_temp(&sens), (double)sens.temperature_c, (double)sens.imu_temp_c,
             (double)sens.humidity_pct, (double)rv_board_battery_voltage(), (unsigned)st->bright_day,
             (unsigned)st->bright_night, (unsigned)st->volume, night, st->tz,
             (unsigned)(esp_get_free_heap_size() / 1024), (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned long)(esp_timer_get_time() / 1000000));
    lv_label_set_text(s_lbl_info, buf);
}

static void build_info(void)
{
    s_scr_info = lv_obj_create(NULL);
    style_screen(s_scr_info);

    make_label(s_scr_info, &rv_font_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 14, 2, rv_str.info);
    lv_obj_t *back = make_back_button(s_scr_info, on_info_back, 40, 30);
    lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -12, 0);

    s_lbl_info = make_label(s_scr_info, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 38, "");
    lv_label_set_long_mode(s_lbl_info, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_lbl_info, 292);
}

/* ---------------------------------------------------------------- wifi */

static void on_wifi_back(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_settings);
}

static void on_ta_clicked(lv_event_t *e)
{
    lv_obj_t *ta = lv_event_get_target_obj(e);
    lv_keyboard_set_textarea(s_kb, ta);
    lv_label_set_text(s_lbl_wifi_status, "");
}

static void on_wifi_submit(lv_event_t *e)
{
    (void)e;
    const char *ssid = lv_textarea_get_text(s_ta_ssid);
    const char *pass = lv_textarea_get_text(s_ta_pass);
    if (!ssid || ssid[0] == '\0') {
        lv_label_set_text(s_lbl_wifi_status, rv_str.ssid_missing);
        return;
    }
    esp_err_t err = rv_net_set_credentials(ssid, pass);
    lv_label_set_text(s_lbl_wifi_status, err == ESP_OK ? rv_str.connecting : esp_err_to_name(err));
    ESP_LOGI(TAG, "Wi-Fi: credenziali per \"%s\" salvate (%s)", ssid, esp_err_to_name(err));
}

static void on_wifi_row(lv_event_t *e);
static void rebuild_wifi_list(void);

/** La scansione blocca: gira in un task dedicato e aggiorna la UI con lock. */
static void wifi_scan_task(void *arg)
{
    (void)arg;
    rv_net_ap_t aps[RV_NET_SCAN_MAX];
    int n = rv_net_scan(aps, RV_NET_SCAN_MAX);
    if (n == 0) {
        /* il driver a volte risponde 0 mentre si sta assestando: un ritento */
        vTaskDelay(pdMS_TO_TICKS(600));
        n = rv_net_scan(aps, RV_NET_SCAN_MAX);
    }
    if (n < 0) {
        ESP_LOGW(TAG, "scansione non riuscita");
        if (bsp_display_lock(1000)) {
            lv_label_set_text(s_lbl_wifi_status, rv_str.scan_failed);
            bsp_display_unlock();
        }
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "scan: %d reti", n);
    for (int i = 0; i < n; i++) {
        ESP_LOGI(TAG, "  \"%s\" ch=%u rssi=%d auth=%u", aps[i].ssid, aps[i].channel, aps[i].rssi, aps[i].authmode);
    }

    /* La mesh espone lo stesso SSID su più nodi/bande: si tiene UNA voce per SSID
     * con il segnale più forte, ordinata per RSSI decrescente. */
    s_scan_count = 0;
    for (int i = 0; i < n; i++) {
        int found = -1;
        for (int k = 0; k < s_scan_count; k++) {
            if (strcmp(s_scan_result[k].ssid, aps[i].ssid) == 0) {
                found = k;
                break;
            }
        }
        if (found >= 0) {
            if (aps[i].rssi > s_scan_result[found].rssi) s_scan_result[found] = aps[i];
        } else if (s_scan_count < RV_NET_SCAN_MAX) {
            s_scan_result[s_scan_count++] = aps[i];
        }
    }
    for (int i = 1; i < s_scan_count; i++) { /* insertion sort per RSSI */
        rv_net_ap_t key = s_scan_result[i];
        int j = i - 1;
        while (j >= 0 && s_scan_result[j].rssi < key.rssi) {
            s_scan_result[j + 1] = s_scan_result[j];
            j--;
        }
        s_scan_result[j + 1] = key;
    }
    ESP_LOGI(TAG, "reti uniche: %d", s_scan_count);

    if (bsp_display_lock(2000)) {
        rebuild_wifi_list();
        if (s_scan_count <= 0) {
            lv_label_set_text(s_lbl_wifi_status, rv_str.no_networks);
        } else {
            char msg[32];
            snprintf(msg, sizeof(msg), "%d %s", s_scan_count, rv_str.networks_found);
            lv_label_set_text(s_lbl_wifi_status, msg);
            load_screen(s_scr_wifilist);
        }
        bsp_display_unlock();
    }
    vTaskDelete(NULL);
}

static void on_wifi_scan(lv_event_t *e);

static void on_wifi_scan(lv_event_t *e)
{
    (void)e;
    lv_label_set_text(s_lbl_wifi_status, rv_str.scanning);
    if (xTaskCreate(wifi_scan_task, "wifi_scan", 4096, NULL, 3, NULL) != pdPASS) {
        lv_label_set_text(s_lbl_wifi_status, rv_str.no_networks);
    }
}

static void on_wifilist_rescan(lv_event_t *e)
{
    (void)e;
    on_wifi_scan(e);
}

static void on_wifi_row(lv_event_t *e)
{
    const int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx < 0 || idx >= s_scan_count) return;
    lv_textarea_set_text(s_ta_ssid, s_scan_result[idx].ssid);
    lv_keyboard_set_textarea(s_kb, s_ta_pass); /* il prossimo passo è la password */
    load_screen(s_scr_wifi);
}

static void rebuild_wifi_list(void)
{
    if (!s_wifilist) return;
    lv_obj_clean(s_wifilist);

    if (s_scan_count <= 0) {
        make_label(s_wifilist, &rv_font_16, COL_DIM, LV_ALIGN_TOP_MID, 0, 30, rv_str.no_networks);
        return;
    }
    for (int i = 0; i < s_scan_count; i++) {
        lv_obj_t *row = lv_button_create(s_wifilist);
        lv_obj_set_size(row, 288, 38);
        lv_obj_set_style_bg_color(row, lv_color_hex(COL_PANEL), 0);
        lv_obj_set_style_radius(row, 8, 0);
        lv_obj_set_style_border_width(row, 0, 0);
        lv_obj_set_style_pad_all(row, 8, 0);

        lv_obj_t *name = lv_label_create(row);
        lv_label_set_text(name, s_scan_result[i].ssid);
        lv_obj_set_style_text_font(name, &rv_font_16, 0);
        lv_obj_set_style_text_color(name, lv_color_hex(COL_TEXT), 0);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, 2, 0);

        char info[24];
        snprintf(info, sizeof(info), "ch %u · %d dBm", s_scan_result[i].channel, s_scan_result[i].rssi);
        lv_obj_t *meta = lv_label_create(row);
        lv_label_set_text(meta, info);
        lv_obj_set_style_text_font(meta, &rv_font_14, 0);
        lv_obj_set_style_text_color(meta, lv_color_hex(COL_DIM), 0);
        lv_obj_align(meta, LV_ALIGN_RIGHT_MID, -2, 0);

        lv_obj_add_event_cb(row, on_wifi_row, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
}

static void on_wifilist_back(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_wifi);
}

static void on_wifilist_rescan(lv_event_t *e);

static void build_wifilist(void)
{
    s_scr_wifilist = lv_obj_create(NULL);
    style_screen(s_scr_wifilist);

    make_label(s_scr_wifilist, &rv_font_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 14, 2, rv_str.networks_found);
    lv_obj_t *back = make_back_button(s_scr_wifilist, on_wifilist_back, 40, 30);
    lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -12, 0);

    s_wifilist = lv_obj_create(s_scr_wifilist);
    lv_obj_set_size(s_wifilist, 296, 160);
    lv_obj_align(s_wifilist, LV_ALIGN_TOP_MID, 0, 36);
    lv_obj_set_style_bg_opa(s_wifilist, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_wifilist, 0, 0);
    lv_obj_set_style_pad_all(s_wifilist, 0, 0);
    lv_obj_set_style_pad_row(s_wifilist, 6, 0);
    lv_obj_set_flex_flow(s_wifilist, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(s_wifilist, LV_DIR_VER);

    lv_obj_t *rescan = make_button(s_scr_wifilist, rv_str.scan, 120, 34, COL_PANEL_HI, on_wifilist_rescan, NULL);
    lv_obj_align(rescan, LV_ALIGN_BOTTOM_MID, 0, -6);
}

static void build_wifi(void)
{
    s_scr_wifi = lv_obj_create(NULL);
    style_screen(s_scr_wifi);

    make_label(s_scr_wifi, &rv_font_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 14, 4, rv_str.wifi);
    lv_obj_t *back = make_back_button(s_scr_wifi, on_wifi_back, 40, 32);
    lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -12, 2);

    s_ta_ssid = lv_textarea_create(s_scr_wifi);
    lv_obj_set_size(s_ta_ssid, 196, 34);
    lv_obj_align(s_ta_ssid, LV_ALIGN_TOP_LEFT, 14, 38);
    lv_textarea_set_one_line(s_ta_ssid, true);
    lv_textarea_set_placeholder_text(s_ta_ssid, rv_str.ssid);
    lv_textarea_set_max_length(s_ta_ssid, RV_SSID_LEN);
    lv_obj_set_style_text_font(s_ta_ssid, &rv_font_16, 0);

    lv_obj_t *scan_btn = make_button(s_scr_wifi, rv_str.scan, 88, 34, COL_PANEL_HI, on_wifi_scan, NULL);
    lv_obj_align(scan_btn, LV_ALIGN_TOP_RIGHT, -14, 38);

    s_ta_pass = lv_textarea_create(s_scr_wifi);
    lv_obj_set_size(s_ta_pass, 292, 34);
    lv_obj_align(s_ta_pass, LV_ALIGN_TOP_LEFT, 14, 78);
    lv_textarea_set_one_line(s_ta_pass, true);
    lv_textarea_set_password_mode(s_ta_pass, true);
    lv_textarea_set_placeholder_text(s_ta_pass, rv_str.password);
    lv_textarea_set_max_length(s_ta_pass, RV_PASS_LEN);
    lv_obj_set_style_text_font(s_ta_pass, &rv_font_16, 0);

    s_lbl_wifi_status = make_label(s_scr_wifi, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 116, "");

    s_kb = lv_keyboard_create(s_scr_wifi);
    lv_obj_set_size(s_kb, SCR_W, 104);
    lv_obj_align(s_kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    /* NON impostare un font custom sui tasti: le icone della tastiera sono
     * simboli LVGL (0xF3xx) presenti solo nel font di default Montserrat. */
    lv_obj_set_style_text_font(s_ta_ssid, &rv_font_16, 0);
    lv_keyboard_set_textarea(s_kb, s_ta_ssid);
    lv_obj_add_event_cb(s_kb, on_wifi_submit, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(s_kb, on_wifi_submit, LV_EVENT_CANCEL, NULL);
    lv_obj_add_event_cb(s_ta_ssid, on_ta_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(s_ta_pass, on_ta_clicked, LV_EVENT_CLICKED, NULL);
}

/* ---------------------------------------------------------------- sensori */


static void temp_persist(void)
{
    rv_settings_t st;
    rv_settings_get(&st);
    (void)rv_settings_save(&st);
    s_temp_dirty = false;
}

static void temp_refresh(void)
{
    const rv_settings_t *st = rv_settings_ptr();
    char buf[56];

    snprintf(buf, sizeof(buf), "%+.1f °C", (double)st->temp_corr_min_dc / 10.0);
    lv_label_set_text(s_lbl_corr_min, buf);
    snprintf(buf, sizeof(buf), "%+.1f °C", (double)st->temp_corr_max_dc / 10.0);
    lv_label_set_text(s_lbl_corr_max, buf);

    rv_sensors_t s;
    rv_sensors_get(&s);
    const int bright = rv_board_brightness_get();
    snprintf(buf, sizeof(buf), "%.1f°C", (double)display_temp(&s));
    lv_label_set_text(s_lbl_temp_corr, buf);

    snprintf(buf, sizeof(buf), "ora: %+.1f °C  a luminosità %d %%",
             (double)rv_settings_temp_corr_at(st, bright) / 10.0, bright);
    lv_label_set_text(s_lbl_temp_now, buf);
}

/* user_data: ±1 = correzione a luminosità minima, ±10 = a luminosità massima */
static void on_temp_step(lv_event_t *e)
{
    const int delta = (int)(intptr_t)lv_event_get_user_data(e);
    const rv_settings_t *st = rv_settings_ptr();
    const int step = (delta < 0) ? -1 : 1;
    if (delta >= 10 || delta <= -10) {
        (void)rv_settings_set_temp_corr_max((int8_t)(st->temp_corr_max_dc + step));
    } else {
        (void)rv_settings_set_temp_corr_min((int8_t)(st->temp_corr_min_dc + step));
    }
    s_temp_dirty = true;
    temp_refresh();
}

static void on_sensors_back(lv_event_t *e)
{
    (void)e;
    if (s_temp_dirty) temp_persist();
    load_screen(s_scr_settings);
}

/** Riga [−] valore [+] con passo 0,1 °C; tenendo premuto il passo si ripete. */
static void make_corr_row(lv_obj_t *parent, int y, lv_obj_t **value_out, int which)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_size(row, 264, 36);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, y);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_column(row, 14, 0);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    const int sign = (which == 0) ? 1 : 10;
    lv_obj_t *minus = make_icon_button(row, LV_SYMBOL_MINUS, &rv_icons_20, 34, COL_PANEL_HI, NULL);
    lv_obj_add_event_cb(minus, on_temp_step, LV_EVENT_CLICKED, (void *)(intptr_t)(-sign));
    lv_obj_add_event_cb(minus, on_temp_step, LV_EVENT_LONG_PRESSED_REPEAT, (void *)(intptr_t)(-sign));

    *value_out = make_label_auto(row, &rv_font_20, COL_TEXT, "+0.0 °C");

    lv_obj_t *plus = make_icon_button(row, LV_SYMBOL_PLUS, &rv_icons_20, 34, COL_PANEL_HI, NULL);
    lv_obj_add_event_cb(plus, on_temp_step, LV_EVENT_CLICKED, (void *)(intptr_t)sign);
    lv_obj_add_event_cb(plus, on_temp_step, LV_EVENT_LONG_PRESSED_REPEAT, (void *)(intptr_t)sign);
}

static void build_sensors(void)
{
    s_scr_sensors = lv_obj_create(NULL);
    style_screen(s_scr_sensors);

    make_label(s_scr_sensors, &rv_font_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 14, 2, rv_str.sensors);
    lv_obj_t *back = make_button(s_scr_sensors, rv_str.back, 84, 30, COL_PANEL_HI, on_sensors_back, NULL);
    lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -12, 0);

    s_lbl_sens_temp = make_label(s_scr_sensors, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 30, "");
    s_lbl_temp_corr = make_label(s_scr_sensors, &rv_font_28, COL_OK, LV_ALIGN_TOP_LEFT, 16, 48, "--");
    s_lbl_sens_detail = make_label(s_scr_sensors, &rv_font_14, COL_DIM, LV_ALIGN_TOP_RIGHT, -16, 58,
                                   rv_str.temp_measured);

    make_label(s_scr_sensors, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 88, rv_str.temp_corr_min);
    make_corr_row(s_scr_sensors, 104, &s_lbl_corr_min, 0);

    make_label(s_scr_sensors, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 144, rv_str.temp_corr_max);
    make_corr_row(s_scr_sensors, 160, &s_lbl_corr_max, 1);

    s_lbl_temp_now = make_label(s_scr_sensors, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 200, "");
    make_label(s_scr_sensors, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 218, rv_str.temp_hint);
}

/* ---------------------------------------------------------------- schermo */

/* Sensibilità colpi in milli-g (0 = gesti spenti). Misure sul campo con
 * l'enclosure di cartone: rumore di fondo 0,001-0,003 g; tap leggeri sul tavolo
 * 0,004-0,007 g; colpi sul coperchio 0,011-0,05 g. Con l'enclosure stampata
 * l'accoppiamento migliora e questi valori saliranno. */
/* milli-g: 0 = spento, 3 = 0,003 g ... 1000 = 1,000 g */
static const uint16_t s_knock_steps[] = {0, 3, 4, 5, 6, 8, 10, 12, 15, 20, 30, 50, 80, 120, 200, 500, 1000};
#define KNOCK_STEPS ((int)(sizeof(s_knock_steps) / sizeof(s_knock_steps[0])))

static int knock_step_index(uint16_t cg)
{
    int best = 0;
    for (int i = 1; i < KNOCK_STEPS; i++) {
        if (abs((int)s_knock_steps[i] - (int)cg) < abs((int)s_knock_steps[best] - (int)cg)) best = i;
    }
    return best;
}

static void knock_thr_refresh(void)
{
    if (!s_lbl_knock_thr) return;
    const uint16_t mg = rv_settings_ptr()->knock_thr_mg;
    char buf[24];
    if (mg == 0) snprintf(buf, sizeof(buf), "%s", rv_str.knock_off);
    else snprintf(buf, sizeof(buf), "%.3f g", (double)mg / 1000.0);
    lv_label_set_text(s_lbl_knock_thr, buf);
}

static void on_knock_thr_step(lv_event_t *e)
{
    const int dir = (int)(intptr_t)lv_event_get_user_data(e);
    int idx = knock_step_index(rv_settings_ptr()->knock_thr_mg) + dir;
    if (idx < 0) idx = 0;
    if (idx >= KNOCK_STEPS) idx = KNOCK_STEPS - 1;

    rv_settings_t st;
    rv_settings_get(&st);
    st.knock_thr_mg = s_knock_steps[idx];
    (void)rv_settings_save(&st);
    knock_thr_refresh();
    ESP_LOGI(TAG, "soglia colpi: %.3f g", (double)s_knock_steps[idx] / 1000.0);
}

static float s_knock_seen_peak;   /* picco massimo visto di recente */
static uint32_t s_knock_seen_ms;

/** Imposta la soglia a metà del picco appena battuto (un tocco invece di dieci). */
static void on_knock_use_peak(lv_event_t *e)
{
    (void)e;
    if (s_knock_seen_peak <= 0.0f) {
        ESP_LOGW(TAG, "usa picco: nessun picco misurato (batti prima sul mobile)");
        return;
    }
    /* Metà del picco in milli-g: un tap da 0,010 g dà 0,005 g. */
    uint16_t mg = (uint16_t)(s_knock_seen_peak * 500.0f + 0.5f);
    if (mg < 3) mg = 3;
    int idx = knock_step_index(mg);
    if (s_knock_steps[idx] == 0) idx = 1; /* mai 0 qui: "usa picco" deve attivare */
    rv_settings_t st;
    rv_settings_get(&st);
    st.knock_thr_mg = s_knock_steps[idx];
    (void)rv_settings_save(&st);
    knock_thr_refresh();
    ESP_LOGI(TAG, "soglia colpi da picco %.3f g: %.3f g", (double)s_knock_seen_peak,
             (double)s_knock_steps[idx] / 1000.0);
}

static void update_display_screen(void)
{
    /* Il picco da mostrare è il MASSIMO recente (20 s), non quello dell'ultimo
     * secondo: altrimenti un tap forte (verde) veniva sovrascritto dopo un
     * secondo dal rumore di fondo e sembrava "sparire". */
    const float inst = rv_knock_peak_take();
    const uint32_t now = lv_tick_get();

    if (inst > s_knock_seen_peak) {
        s_knock_seen_peak = inst;
        s_knock_seen_ms = now;
    }
    if (s_knock_seen_ms != 0 && (now - s_knock_seen_ms) > 20000) {
        s_knock_seen_peak = 0.0f;
        s_knock_seen_ms = 0;
    }

    char buf[32];
    if (s_knock_seen_peak > 0.0f) snprintf(buf, sizeof(buf), "picco %.3f g", (double)s_knock_seen_peak);
    else snprintf(buf, sizeof(buf), "picco --");
    lv_label_set_text(s_lbl_knock_peak, buf);

    const bool over = (s_knock_seen_peak * 1000.0f) >= (float)rv_settings_ptr()->knock_thr_mg;
    lv_obj_set_style_text_color(s_lbl_knock_peak, lv_color_hex(over ? COL_OK : COL_DIM), 0);
}

static void flip_refresh(void)
{
    lv_label_set_text(s_lbl_flip_state, rv_settings_ptr()->screen_flip ? rv_str.flip_on : rv_str.flip_off);
}

static void on_flip_changed(lv_event_t *e)
{
    lv_obj_t *sw = lv_event_get_target_obj(e);
    const bool flip = lv_obj_has_state(sw, LV_STATE_CHECKED);
    (void)rv_settings_set_screen_flip(flip);
    rv_settings_t st;
    rv_settings_get(&st);
    (void)rv_settings_save(&st);
    (void)rv_board_apply_screen_flip();
    lv_obj_invalidate(lv_screen_active());
    flip_refresh();
}

static void on_display_back(lv_event_t *e)
{
    (void)e;
    load_screen(s_scr_settings);
}

static void build_display(void)
{
    s_scr_display = lv_obj_create(NULL);
    style_screen(s_scr_display);

    make_label(s_scr_display, &rv_font_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 14, 2, rv_str.display);
    lv_obj_t *back = make_back_button(s_scr_display, on_display_back, 40, 30);
    lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -12, 0);

    /* riga con switch grande e stato testuale, impossibile da non vedere */
    lv_obj_t *card = lv_obj_create(s_scr_display);
    lv_obj_set_size(card, 292, 68);
    lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 60);
    lv_obj_set_style_bg_color(card, lv_color_hex(COL_PANEL), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 10, 0);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    make_label(card, &rv_font_16, COL_TEXT, LV_ALIGN_TOP_LEFT, 4, 2, rv_str.flip_title);
    s_lbl_flip_state = make_label(card, &rv_font_14, COL_DIM, LV_ALIGN_BOTTOM_LEFT, 4, -2, "");
    s_sw_flip = lv_switch_create(card);
    lv_obj_set_size(s_sw_flip, 60, 32);
    lv_obj_align(s_sw_flip, LV_ALIGN_RIGHT_MID, -4, 0);
    if (rv_settings_ptr()->screen_flip) lv_obj_add_state(s_sw_flip, LV_STATE_CHECKED);
    lv_obj_add_event_cb(s_sw_flip, on_flip_changed, LV_EVENT_VALUE_CHANGED, NULL);

    make_label(s_scr_display, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 140, rv_str.flip_hint);

    make_label(s_scr_display, &rv_font_14, COL_TEXT, LV_ALIGN_TOP_LEFT, 16, 156, rv_str.knock_sens);
    s_lbl_knock_peak = make_label(s_scr_display, &rv_font_16, COL_DIM, LV_ALIGN_TOP_RIGHT, -14, 154, "picco --");
    lv_obj_t *minus = make_button(s_scr_display, "-", 34, 32, COL_PANEL_HI, on_knock_thr_step, (void *)(intptr_t)-1);
    lv_obj_align(minus, LV_ALIGN_TOP_LEFT, 16, 176);
    s_lbl_knock_thr = make_label(s_scr_display, &rv_font_16, COL_TEXT, LV_ALIGN_TOP_LEFT, 56, 182, "-");
    lv_obj_t *plus = make_button(s_scr_display, "+", 34, 32, COL_PANEL_HI, on_knock_thr_step, (void *)(intptr_t)+1);
    lv_obj_align(plus, LV_ALIGN_TOP_LEFT, 122, 176);
    lv_obj_t *use = make_button(s_scr_display, rv_str.knock_use, 68, 32, COL_ACCENT, on_knock_use_peak, NULL);
    lv_obj_align(use, LV_ALIGN_TOP_LEFT, 164, 176);
    make_label(s_scr_display, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 214, rv_str.knock_hint);
    flip_refresh();
    knock_thr_refresh();
}

/* ---------------------------------------------------------------- test audio */

static void build_audio_test(void)
{
    s_scr_audio = lv_obj_create(NULL);
    style_screen(s_scr_audio);

    make_label(s_scr_audio, &rv_font_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 14, 2, rv_str.audio_test);
    lv_obj_t *back = make_back_button(s_scr_audio, on_audio_back, 40, 30);
    lv_obj_align(back, LV_ALIGN_TOP_RIGHT, -12, 0);

    s_lbl_at_state = make_label(s_scr_audio, &rv_font_20, COL_TEXT, LV_ALIGN_TOP_LEFT, 16, 44, "");
    s_lbl_at_numbers = make_label(s_scr_audio, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 84, "");
    s_lbl_at_result = make_label(s_scr_audio, &rv_font_28, COL_TEXT, LV_ALIGN_TOP_LEFT, 16, 120, "");

    make_label(s_scr_audio, &rv_font_14, COL_DIM, LV_ALIGN_TOP_LEFT, 16, 162, rv_str.at_hint);

    lv_obj_t *retest = make_button(s_scr_audio, rv_str.at_retest, 160, 42, COL_ACCENT, on_audio_retest, NULL);
    lv_obj_align(retest, LV_ALIGN_BOTTOM_MID, 0, -10);
}

static void update_audio_screen(void)
{
    rv_audio_selftest_report_t r;
    rv_audio_selftest_report(&r);
    char buf[80];

    switch (r.state) {
    case RV_AUDIO_ST_RUNNING:
        lv_label_set_text(s_lbl_at_state, rv_str.at_running);
        lv_obj_set_style_text_color(s_lbl_at_state, lv_color_hex(COL_TEXT), 0);
        break;
    case RV_AUDIO_ST_PASS:
    case RV_AUDIO_ST_FAIL: {
        bool pass = r.state == RV_AUDIO_ST_PASS;
        lv_label_set_text(s_lbl_at_state, pass ? rv_str.at_pass : rv_str.at_fail);
        lv_obj_set_style_text_color(s_lbl_at_state, lv_color_hex(pass ? COL_OK : COL_ALARM), 0);
        snprintf(buf, sizeof(buf), "%s %.1f dBFS\n%s %.1f dBFS", rv_str.at_signal, (double)r.signal_dbfs,
                 rv_str.at_floor, (double)r.floor_dbfs);
        lv_label_set_text(s_lbl_at_numbers, buf);
        snprintf(buf, sizeof(buf), "delta %.1f dB", (double)r.delta_db);
        lv_label_set_text(s_lbl_at_result, buf);
        lv_obj_set_style_text_color(s_lbl_at_result, lv_color_hex(pass ? COL_OK : COL_ALARM), 0);
        break;
    }
    default:
        lv_label_set_text(s_lbl_at_state, rv_str.at_idle);
        lv_obj_set_style_text_color(s_lbl_at_state, lv_color_hex(COL_DIM), 0);
        break;
    }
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

    /* pillola "SVEGLIA" */
    lv_obj_t *pill = lv_obj_create(s_scr_ring);
    lv_obj_set_size(pill, 108, 26);
    lv_obj_align(pill, LV_ALIGN_TOP_MID, 0, 6);
    lv_obj_set_style_bg_color(pill, lv_color_hex(COL_ALARM), 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(pill, 13, 0);
    lv_obj_set_style_border_width(pill, 0, 0);
    lv_obj_set_style_pad_all(pill, 0, 0);
    lv_obj_remove_flag(pill, LV_OBJ_FLAG_SCROLLABLE);
    make_label(pill, &rv_font_14, 0xFFFFFF, LV_ALIGN_CENTER, 0, 0, rv_str.wake_up);

    /* ora grande, poi giorni e suoneria */
    s_ring_time = make_label(s_scr_ring, &rv_font_64, COL_TEXT, LV_ALIGN_TOP_MID, 0, 34, "00:00");
    s_ring_days = make_label(s_scr_ring, &rv_font_16, COL_DIM, LV_ALIGN_TOP_MID, 0, 100, "");

    lv_obj_t *snooze = make_ring_button(s_scr_ring, LV_SYMBOL_REFRESH, rv_str.snooze, COL_PANEL_HI, on_ring_snooze);
    lv_obj_align(snooze, LV_ALIGN_BOTTOM_LEFT, 16, -12);
    s_lbl_ring_snooze = lv_obj_get_child(lv_obj_get_child(snooze, 0), 1); /* row -> label testo */

    /* altoparlante barrato = "ferma l'audio" (glifo 0xF026 presente nel font icone) */
    lv_obj_t *stop = make_ring_button(s_scr_ring, LV_SYMBOL_MUTE, rv_str.stop, COL_ALARM, on_ring_stop);
    lv_obj_align(stop, LV_ALIGN_BOTTOM_RIGHT, -16, -12);
}

/* ---------------------------------------------------------------- tick */

/**
 * Temperatura mostrata all'utente:
 *   corretta = grezza + offset - riscaldamento_display * luminosità/100
 * la luminosità è quella applicata davvero (quindi segue la fascia notte).
 */
static float display_temp(const rv_sensors_t *s)
{
    /* correzione interpolata fra luminosità 0 % e 100 %, con la luminosità reale */
    const int bright = rv_board_brightness_get();
    const float t = s->temperature_c + (float)rv_settings_temp_corr_at(rv_settings_ptr(), bright) / 10.0f;
    return fabsf(t) < 0.05f ? 0.0f : t; /* "%.1f" di -0.04 stampa "-0.0" */
}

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
        snprintf(buf, sizeof(buf), "%.1f°C   %.0f%%", (double)display_temp(&sens), (double)sens.humidity_pct);
    } else {
        snprintf(buf, sizeof(buf), "%s", rv_str.none);
    }
    lv_label_set_text(s_lbl_env, buf);

    /* meteo esterno: "est 9°" in alto a destra + pulsante disponibile */
    rv_weather_t wx;
    const bool wx_ok = rv_weather_get(&wx);
    if (wx_ok && s_wx_box) {
        snprintf(buf, sizeof(buf), "%.0f°", (double)wx.temp_c);
        lv_label_set_text(s_lbl_wx, buf);
        snprintf(buf, sizeof(buf), "%.0f°/%.0f°", (double)wx.tmin_c, (double)wx.tmax_c);
        lv_label_set_text(s_lbl_wxmin, buf);
        lv_label_set_text(s_ico_wx, rv_weather_code_symbol(wx.code));
        lv_obj_set_style_text_color(s_ico_wx, lv_color_hex(rv_weather_code_color(wx.code)), 0);
        lv_obj_align_to(s_ico_wx, s_lbl_wx, LV_ALIGN_OUT_LEFT_MID, -5, 0);
        lv_obj_remove_flag(s_wx_box, LV_OBJ_FLAG_HIDDEN);
    } else if (s_wx_box) {
        lv_obj_add_flag(s_wx_box, LV_OBJ_FLAG_HIDDEN);
    }

    /* sveglia: riga con icona + orario solo se suona entro 24 h */
    rv_alarm_state_t as;
    rv_alarm_get_state(&as);
    const time_t now_s = rv_clock_now();
    bool armed = as.ringing || as.snoozed ||
                 (as.has_next && as.next_at - now_s <= ALARM_SHOW_WINDOW_S);
    if (armed) {
        lv_obj_remove_flag(s_lbl_bell_row, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_text_color(s_ico_bell, lv_color_hex(as.ringing ? COL_ALARM : COL_ACCENT), 0);
        if (as.ringing) {
            lv_label_set_text(s_lbl_next, rv_str.wake_up);
        } else if (as.snoozed) {
            struct tm snz;
            time_t t = as.snooze_until;
            localtime_r(&t, &snz);
            snprintf(buf, sizeof(buf), "%02d:%02d", snz.tm_hour, snz.tm_min);
            lv_label_set_text(s_lbl_next, buf);
        } else {
            struct tm nx;
            localtime_r(&as.next_at, &nx);
            snprintf(buf, sizeof(buf), "%02d:%02d", nx.tm_hour, nx.tm_min);
            lv_label_set_text(s_lbl_next, buf);
        }
    } else {
        lv_obj_add_flag(s_lbl_bell_row, LV_OBJ_FLAG_HIDDEN);
    }

    /* connettività: icona piena se OK, icona di "assente" se manca */
    bool net = rv_net_connected();
    lv_label_set_text(s_ico_wifi, net ? LV_SYMBOL_WIFI : RV_SYMBOL_NO_WIFI);
    lv_obj_set_style_text_color(s_ico_wifi, lv_color_hex(net ? COL_TEXT : COL_DIM), 0);

    bool ntp = rv_clock_ntp_synced();
    lv_label_set_text(s_ico_ntp, ntp ? LV_SYMBOL_OK : LV_SYMBOL_REFRESH);
    lv_obj_set_style_text_color(s_ico_ntp, lv_color_hex(ntp ? COL_OK : COL_DIM), 0);

    if (as.ringing) {
        rv_display_wake(RV_DISPLAY_ALARM_SECONDS);
        if (!s_ring_shown) {
            rv_alarm_cfg_t a;
            if (rv_alarm_get(as.ringing_id, &a)) {
                char days[48];
                rv_alarm_days_label(&a, days, sizeof(days));
                /* ora attuale, non quella programmata: dopo uno snooze differiscono */
                struct tm tm_ring;
                const time_t t_ring = time(NULL);
                localtime_r(&t_ring, &tm_ring);
                snprintf(buf, sizeof(buf), "%02d:%02d", tm_ring.tm_hour, tm_ring.tm_min);
                lv_label_set_text(s_ring_time, buf);
                lv_label_set_text(s_ring_days, days);
                snprintf(buf, sizeof(buf), "%u min", (unsigned)rv_settings_ptr()->snooze_minutes);
                lv_label_set_text(s_lbl_ring_snooze, buf);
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
    const rv_settings_t *st = rv_settings_ptr();
    char night[32];
    rv_settings_night_summary(st, night, sizeof(night));
    lv_label_set_text(s_lbl_night, night);

    char buf[8];
    snprintf(buf, sizeof(buf), "%u%%", st->bright_day);
    lv_label_set_text(s_lbl_val_day, buf);
    snprintf(buf, sizeof(buf), "%u%%", st->bright_night);
    lv_label_set_text(s_lbl_val_night, buf);
    snprintf(buf, sizeof(buf), "%u%%", st->volume);
    lv_label_set_text(s_lbl_val_vol, buf);
}

static void update_wifi_status(void)
{
    if (rv_net_connected()) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%s %s", rv_str.connected, rv_net_ip_str());
        lv_label_set_text(s_lbl_wifi_status, buf);
    } else if (rv_net_has_credentials()) {
        lv_label_set_text(s_lbl_wifi_status, rv_str.connecting);
    } else {
        lv_label_set_text(s_lbl_wifi_status, rv_str.ssid_missing);
    }
}

static void update_sensors_screen(void)
{
    rv_sensors_t s;
    rv_sensors_get(&s);
    char buf[96];

    if (s.env_valid) {
        snprintf(buf, sizeof(buf), "SHTC3 %.1f°C   %.0f %%   ·   die IMU %.1f°C   ·   lux %.0f",
                 (double)s.temperature_c, (double)s.humidity_pct, (double)s.imu_temp_c, (double)s.lux);
    } else {
        snprintf(buf, sizeof(buf), "SHTC3 %s", rv_str.none);
    }
    lv_label_set_text(s_lbl_sens_temp, buf);
    temp_refresh();
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    static uint32_t counter;
    update_home();
    sync_wake_layer();

    if (++counter % 8) return; /* il resto a ~0,5 Hz */

    if (s_night_dirty) night_store_from_rollers();
    if (s_temp_dirty) temp_persist();

    lv_obj_t *active = lv_screen_active();
    if (active == s_scr_settings) update_settings_info();
    else if (active == s_scr_wifi) update_wifi_status();
    else if (active == s_scr_sensors) update_sensors_screen();
    else if (active == s_scr_audio) update_audio_screen();
    else if (active == s_scr_info) update_info_screen();
    else if (active == s_scr_weather) update_weather_screen();
    else if (active == s_scr_display) update_display_screen();

    /* i pulsanti-icona della home spariscono dopo 5 s o quando si cambia schermata */
    if (active == s_scr_home) {
        if (s_btn_shown_ms != 0 && lv_tick_get() - s_btn_shown_ms > HOME_BUTTONS_TIMEOUT_MS) home_buttons_show(false);
    } else if (s_btn_shown_ms != 0) {
        home_buttons_show(false);
    }

    /* il tasto BOOT (GPIO28) suona un beep di test: utile se il touch è da calibrare */
    {
        static uint32_t last_btn;
        uint32_t cnt = rv_board_button_press_count();
        if (cnt != last_btn) {
            last_btn = cnt;
            ESP_LOGI(TAG, "tasto BOOT premuto: test audio");
            (void)rv_audio_test_beep(rv_settings_ptr()->volume);
        }
    }

    if (s_list_dirty && active == s_scr_alarms) {
        rebuild_alarm_list();
        s_list_dirty = false;
    }

#if CONFIG_RV_LOG_HEARTBEAT
    {
        static uint32_t hb;
        if (++hb % 30 == 0) {
            struct tm tm_now;
            char clock_txt[24] = "--:--";
            if (rv_clock_get_tm(&tm_now))
                snprintf(clock_txt, sizeof(clock_txt), "%02d:%02d", tm_now.tm_hour, tm_now.tm_min);
            rv_sensors_t s;
            rv_sensors_get(&s);
            rv_alarm_state_t as;
            rv_alarm_get_state(&as);
            ESP_LOGI(TAG, "hb %s T=%.1f (raw %.1f) H=%.0f next=%ld ring=%d snoozed=%d bright=%d disp=%d heapT=%u heapI=%u",
                     clock_txt, (double)display_temp(&s), (double)s.temperature_c, (double)s.humidity_pct,
                     (long)as.next_at, (int)as.ringing, (int)as.snoozed, rv_board_brightness_get(),
                     (int)rv_display_mode(), (unsigned)(esp_get_free_heap_size() / 1024),
                     (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
        }
    }
#endif
}

/* ---------------------------------------------------------------- init */

esp_err_t rv_ui_init(void)
{
    if (!bsp_display_lock(UINT32_MAX)) return ESP_FAIL;

    build_home();
    build_alarms();
    build_alarm_cfg();
    build_edit();
    build_night();
    build_settings();
    build_wifi();
    build_wifilist();
    build_sensors();
    build_weather();
    build_citylist();
    build_display();
    build_audio_test();
    build_info();
    build_ring();

    rebuild_alarm_list();
    s_list_dirty = false;
    update_home();
    update_settings_info();

    lv_screen_load(s_scr_home);
    sync_wake_layer();
    lv_timer_create(tick_cb, 250, NULL);
    lv_timer_create(tap_poll_cb, TAP_POLL_MS, NULL);

    /* I gesti da colpo usano l'accelerometro: sente la vibrazione meccanica del
     * piano e ignora l'audio (che col microfono era indistinguibile). */
    rv_knock_set_cb(on_knock);
    if (rv_knock_init() == ESP_OK) {
        ESP_LOGI(TAG, "gesti da colpo: accelerometro");
    } else {
        ESP_LOGW(TAG, "accelerometro non disponibile: nessun gesto da colpo");
    }

    bsp_display_unlock();
    ESP_LOGI(TAG, "UI pronta (%dx%d, tema scuro, font Latin-1)", SCR_W, SCR_H);
    return ESP_OK;
}
