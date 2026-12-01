#pragma once
/*
 * Stringhe UI centralizzate (italiano).
 * Per una futura localizzazione basta aggiungere una tabella rv_strings_t
 * e selezionarla in rv_strings.c: nessuna stringa è hard-coded nelle schermate.
 */
#include <stddef.h>

typedef struct {
    const char *app_title;
    const char *alarms;
    const char *settings;
    const char *new_alarm;
    const char *edit_alarm;
    const char *no_alarms;
    const char *save;
    const char *delete;
    const char *back;
    const char *snooze;
    const char *stop;
    const char *wake_up;
    const char *enabled;
    const char *next_alarm;
    const char *no_next_alarm;
    const char *time_not_set;
    const char *offline;
    const char *ntp_ok;
    const char *ntp_wait;
    const char *brightness;
    const char *night_brightness;
    const char *volume;
    const char *snooze_minutes;
    const char *info;
    const char *none;
    const char *once;          /* "Una tantum" */
    const char *mode_days;     /* "Giorni" */
    const char *mode_once;     /* "1 volta" */
    const char *night_window;  /* "Fascia notte" */
    const char *all_days;      /* "Tutti" */
    const char *from;          /* "Inizio" */
    const char *to;            /* "Fine" */
    const char *wifi;
    const char *night_short;   /* etichetta pulsante */
    const char *audio_test;
    const char *sensors;
    const char *ssid;
    const char *password;
    const char *ssid_missing;
    const char *connecting;
    const char *connected;
    const char *temp_offset;
    const char *temp_hint;
    const char *temp_corr_min;
    const char *temp_corr_max;
    const char *temp_measured;
    const char *at_idle;
    const char *at_running;
    const char *at_pass;
    const char *at_fail;
    const char *at_busy;
    const char *at_signal;
    const char *at_floor;
    const char *at_retest;
    const char *at_hint;
    const char *rtc_ok;
    const char *rtc_missing;
    const char *scan;
    const char *scan_failed;
    const char *networks_found;
    const char *scanning;
    const char *no_networks;
    const char *networks;
    const char *touch;
    const char *touch_swap;
    const char *touch_mx;
    const char *touch_my;
    const char *touch_hint;
    const char *knock_thr;
    const char *off;
    const char *tone;
    const char *save_failed;
    const char *max_volume;
    const char *weather;
    const char *wx_none;
    const char *wx_updated;
    const char *wx_updating;
    const char *wx_refresh;
    const char *wx_city_title;
    const char *wx_next_days;
    const char *disp_fixed; /* indicatore: schermo resta acceso */
    const char *disp_auto;  /* indicatore: si spegne da solo */
    const char *knock_sens;
    const char *knock_hint;
    const char *knock_off;
    const char *knock_use;
    const char *ramp_duration;
    const char *brightness_day;
    const char *brightness_day_short;
    const char *brightness_night_short;
    const char *auto_off_night;
    const char *alarm_cfg;
    const char *ring_duration;
    const char *retry_after;
    const char *alarm_cfg_hint;
    const char *screen_flip;
    const char *display;
    const char *flip_title;
    const char *flip_on;
    const char *flip_off;
    const char *flip_hint;
    const char *weekday_short[7]; /* lun ... dom */
    const char *weekday_long[7];
    const char *month_short[12];
    const char *day_initial[7]; /* L M M G V S D */
} rv_strings_t;

extern const rv_strings_t rv_str;
