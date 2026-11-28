#include "rv_board.h"

#include <stdio.h>
#include <string.h>

#include "bsp/esp-bsp.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "rv_clock.h"
#include "rv_presence.h"
#include "rv_sensors.h"
#include "rv_settings.h"

static const char *TAG = "rv_board";

#define BRIGHT_MIN 1
#define BRIGHT_MAX 100
#define RAMP_STEP 3
#define RAMP_PERIOD_MS 200

static volatile int s_applied = -1;
static volatile int s_disp_mode = RV_DISPLAY_ALWAYS;
static volatile uint64_t s_deadline_us; /* valido in RV_DISPLAY_TIMED */

static void log_status(const bsp_init_status_t *st)
{
    ESP_LOGI(TAG, "BSP: i2c=%s expander=%s display=%s touch=%s audio=%s rtc=%s imu=%s env=%s wifi=%s sd=%s",
             esp_err_to_name(st->i2c), esp_err_to_name(st->expander), esp_err_to_name(st->display),
             esp_err_to_name(st->touch), esp_err_to_name(st->audio), esp_err_to_name(st->rtc),
             esp_err_to_name(st->imu), esp_err_to_name(st->environment), esp_err_to_name(st->wifi),
             esp_err_to_name(st->sdcard));
}

/** Scan del bus I2C: serve al bring-up per verificare sensori/moduli esterni. */
static void i2c_scan(void)
{
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (!bus) return;
    char found[96] = {0};
    size_t used = 0;
    for (uint8_t addr = 0x08; addr < 0x78; addr++) {
        if (i2c_master_probe(bus, addr, 50) != ESP_OK) continue;
        int n = snprintf(found + used, sizeof(found) - used, "%s0x%02x", used ? " " : "", addr);
        if (n < 0 || (size_t)n >= sizeof(found) - used) break;
        used += (size_t)n;
    }
    ESP_LOGI(TAG, "I2C scan: %s", used ? found : "nessun dispositivo");
}

esp_err_t rv_board_init(void)
{
    esp_err_t err = bsp_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "bsp_init fallita: %s", esp_err_to_name(err));
        return err;
    }
    const bsp_init_status_t *st = bsp_get_init_status();
    if (st) log_status(st);
    if (st && st->display != ESP_OK) return st->display ? st->display : ESP_FAIL;
    i2c_scan();
    return ESP_OK;
}

const bsp_init_status_t *rv_board_status(void)
{
    return bsp_get_init_status();
}

esp_err_t rv_board_brightness_set(int percent)
{
    if (percent < BRIGHT_MIN) percent = BRIGHT_MIN;
    if (percent > BRIGHT_MAX) percent = BRIGHT_MAX;
    s_applied = percent;
    return bsp_display_brightness_set(percent);
}

int rv_board_brightness_get(void)
{
    return s_applied;
}

/* ---------------------------------------------------------------- schermo */

rv_display_mode_t rv_display_mode(void)
{
    return (rv_display_mode_t)s_disp_mode;
}

bool rv_display_is_on(void)
{
    return s_disp_mode != RV_DISPLAY_OFF;
}

void rv_display_tap(void)
{
    int mode = s_disp_mode;
    if (mode == RV_DISPLAY_ALWAYS) return; /* già sempre acceso */
    s_deadline_us = (uint64_t)esp_timer_get_time() + (uint64_t)RV_DISPLAY_TAP_SECONDS * 1000000ULL;
    s_disp_mode = RV_DISPLAY_TIMED;
    if (mode == RV_DISPLAY_OFF) ESP_LOGI(TAG, "schermo acceso per %d s", RV_DISPLAY_TAP_SECONDS);
}

void rv_display_double_tap(void)
{
    int mode = s_disp_mode;
    if (mode == RV_DISPLAY_ALWAYS) {
        s_disp_mode = RV_DISPLAY_OFF;
        s_deadline_us = 0;
        ESP_LOGI(TAG, "schermo spento (doppio tocco)");
    } else {
        s_disp_mode = RV_DISPLAY_ALWAYS;
        s_deadline_us = 0;
        ESP_LOGI(TAG, "schermo sempre acceso (doppio tocco)");
    }
}

void rv_display_wake(uint32_t seconds)
{
    if (s_disp_mode == RV_DISPLAY_ALWAYS) return;
    s_deadline_us = (uint64_t)esp_timer_get_time() + (uint64_t)seconds * 1000000ULL;
    s_disp_mode = RV_DISPLAY_TIMED;
}

/* ---------------------------------------------------------------- luminosità */

bool rv_board_night_mode_active(void)
{
    struct tm now;
    if (!rv_clock_get_tm(&now)) return false;
    const int weekday = (now.tm_wday + 6) % 7; /* 0 = lunedì */
    const uint16_t minutes = (uint16_t)(now.tm_hour * 60 + now.tm_min);
    return rv_settings_in_night_window(rv_settings_ptr(), weekday, minutes);
}

static int lux_to_percent(float lux, int night, int day)
{
    if (lux < 3.0f) return night;
    if (lux > 120.0f) return day;
    float t = (lux - 3.0f) / 117.0f;
    return night + (int)((day - night) * t);
}

static int compute_target(void)
{
    const rv_settings_t *st = rv_settings_ptr();
    bool night = rv_board_night_mode_active();
    int target = night ? st->bright_night : st->bright_day;

    if (st->auto_brightness) {
        rv_sensors_t s;
        rv_sensors_get(&s);
        if (s.lux_valid) {
            int lp = lux_to_percent(s.lux, st->bright_night, st->bright_day);
            if (lp < target) target = lp;
        }
    }

    if (st->presence_enabled && rv_presence_available() && rv_presence_detected()) {
        if (st->bright_day > target) target = st->bright_day;
    }

    if (target < BRIGHT_MIN) target = BRIGHT_MIN;
    if (target > BRIGHT_MAX) target = BRIGHT_MAX;
    return target;
}

/** Applica la luminosità: 0 = spento immediato, altrimenti rampa verso il target. */
static void apply_brightness(int target)
{
    if (target <= 0) {
        if (s_applied != 0) {
            s_applied = 0;
            (void)bsp_display_brightness_set(0);
        }
        return;
    }

    /* riaccensione da spento: nessuna rampa da 0, si va subito al livello */
    if (s_applied <= 0) {
        s_applied = target;
        (void)bsp_display_brightness_set(target);
        return;
    }

    if (target == s_applied) return;

    int next = s_applied;
    if (next < target) next += RAMP_STEP;
    else next -= RAMP_STEP;
    if (next < BRIGHT_MIN) next = BRIGHT_MIN;
    if (next > BRIGHT_MAX) next = BRIGHT_MAX;
    if (next > target && next - target < RAMP_STEP) next = target;
    if (next < target && target - next < RAMP_STEP) next = target;

    if (next != s_applied) {
        s_applied = next;
        (void)bsp_display_brightness_set(next);
    }
}

static void brightness_task(void *arg)
{
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(RAMP_PERIOD_MS));

        if (s_disp_mode == RV_DISPLAY_TIMED && esp_timer_get_time() >= (int64_t)s_deadline_us) {
            s_disp_mode = RV_DISPLAY_OFF;
            ESP_LOGI(TAG, "timeout schermo: spento");
        }

        if (s_disp_mode == RV_DISPLAY_OFF) {
            apply_brightness(0);
            continue;
        }
        apply_brightness(compute_target());
    }
}

static int start_brightness(void)
{
    const rv_settings_t *st = rv_settings_ptr();
    return rv_board_night_mode_active() ? st->bright_night : st->bright_day;
}

esp_err_t rv_board_brightness_prepare(void)
{
    /* il BSP memorizza il valore e lo applica in bsp_display_show() */
    int start = start_brightness();
    s_applied = start;
    esp_err_t err = bsp_display_brightness_set(start);
    if (err != ESP_OK) ESP_LOGW(TAG, "set brightness: %s", esp_err_to_name(err));
    return err;
}

esp_err_t rv_board_brightness_start(void)
{
    int start = start_brightness();
    s_applied = start;
    esp_err_t err = bsp_display_brightness_set(start);
    if (err != ESP_OK) ESP_LOGW(TAG, "set brightness: %s", esp_err_to_name(err));

    if (xTaskCreate(brightness_task, "rv_bright", 3072, NULL, 2, NULL) != pdPASS) return ESP_ERR_NO_MEM;
    ESP_LOGI(TAG, "luminosità iniziale %d%%%s", start, rv_board_night_mode_active() ? " (notte)" : "");
    return ESP_OK;
}

float rv_board_battery_voltage(void)
{
    float v = 0.0f;
    uint16_t raw = 0;
    if (bsp_battery_get_voltage(&v, &raw) != ESP_OK) return 0.0f;
    return v;
}

bool rv_board_button_pressed(void)
{
    bool pressed = false;
    if (bsp_button_get_pressed(BSP_BUTTON_ID_BOOT, &pressed) != ESP_OK) return false;
    return pressed;
}

uint32_t rv_board_button_press_count(void)
{
    return bsp_user_button_get_press_count();
}
