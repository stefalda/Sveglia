#include "rv_board.h"

#include <stdio.h>
#include <string.h>

#include "bsp/esp-bsp.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "rv_clock.h"
#include "rv_presence.h"
#include "rv_sensors.h"
#include "rv_settings.h"

static const char *TAG = "rv_board";

#define BRIGHT_MIN 1
#define BRIGHT_MAX 100
#define RAMP_STEP 3
#define RAMP_PERIOD_MS 200

/* I simboli Kconfig booleani non sono definiti quando valgono n */
#if defined(CONFIG_RV_TOUCH_SWAP_XY)
#define RV_TOUCH_SWAP 1
#else
#define RV_TOUCH_SWAP 0
#endif
#if defined(CONFIG_RV_TOUCH_MIRROR_X)
#define RV_TOUCH_MX 1
#else
#define RV_TOUCH_MX 0
#endif
#if defined(CONFIG_RV_TOUCH_MIRROR_Y)
#define RV_TOUCH_MY 1
#else
#define RV_TOUCH_MY 0
#endif

static bsp_init_status_t s_status;

static volatile int s_applied = -1;
/* stato iniziale "auto": spento, si accende per 10 s al tocco. Lo schermo
 * resta acceso solo se lo si chiede col doppio tocco ("fisso"). */
static volatile int s_disp_mode = RV_DISPLAY_ALWAYS; /* allineato al primo giro task */
static volatile uint64_t s_deadline_us; /* valido in RV_DISPLAY_TIMED */
static int s_last_night = -1;           /* -1 = non ancora valutato */

/* ---------------------------------------------------------------- diagnostica */

static void report(const char *name, esp_err_t err)
{
    if (err == ESP_OK) ESP_LOGI(TAG, "%s ready", name);
    else ESP_LOGW(TAG, "%s unavailable: %s", name, esp_err_to_name(err));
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

/* ---------------------------------------------------------------- touch */

/** Impulso di reset sul CST3530 (EXIO0): recupera il controller se si blocca. */
esp_err_t rv_board_touch_reset(void)
{
    esp_io_expander_handle_t ex = bsp_get_io_expander_handle();
    if (!ex) return ESP_ERR_INVALID_STATE;
    (void)esp_io_expander_set_dir(ex, IO_LCD_TOUCH_RST, IO_EXPANDER_OUTPUT);
    (void)esp_io_expander_set_level(ex, IO_LCD_TOUCH_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(12));
    esp_err_t err = esp_io_expander_set_level(ex, IO_LCD_TOUCH_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(12));
    ESP_LOGW(TAG, "reset del touch (EXIO0)");
    return err;
}

esp_err_t rv_board_apply_touch_flags(void)
{
    esp_lcd_touch_handle_t tp = bsp_touch_get_handle();
    if (!tp) return ESP_ERR_INVALID_STATE;

    /* Base FISSA nel build (Kconfig); la rotazione di 180 gradi, se attiva,
     * specchia entrambi gli assi per restare allineata al display. Nessuna delle
     * due cose e' modificabile "per sbaglio": il flip e' un solo switch dedicato. */
    const bool flip = rv_settings_ptr()->screen_flip;
    const bool mx = (RV_TOUCH_MX != 0) != flip;
    const bool my = (RV_TOUCH_MY != 0) != flip;

    esp_err_t err = esp_lcd_touch_set_swap_xy(tp, RV_TOUCH_SWAP);
    if (err == ESP_OK) err = esp_lcd_touch_set_mirror_x(tp, mx);
    if (err == ESP_OK) err = esp_lcd_touch_set_mirror_y(tp, my);
    ESP_LOGI(TAG, "touch: swap=%d mirror_x=%d mirror_y=%d (base build, flip=%d)", RV_TOUCH_SWAP, mx, my, flip);
    return err;
}

esp_err_t rv_board_apply_screen_flip(void)
{
    esp_lcd_panel_handle_t panel = NULL;
    esp_lcd_panel_io_handle_t io = NULL;
    if (bsp_display_new(NULL, &panel, &io) != ESP_OK || !panel) return ESP_ERR_INVALID_STATE;

    /* base per ROTATE_90 nel BSP: mirror_x = false, mirror_y = true */
    const bool cw = (CONFIG_RV_DISPLAY_ROTATION == 90);
    const bool flip = rv_settings_ptr()->screen_flip;
    esp_err_t err = esp_lcd_panel_mirror(panel, (!cw) != flip, cw != flip);
    if (err == ESP_OK) err = rv_board_apply_touch_flags();
    if (err == ESP_OK) ESP_LOGI(TAG, "orientamento schermo: %s", flip ? "ruotato 180" : "normale");
    return err;
}

#if CONFIG_RV_TOUCH_DEBUG
/**
 * Sonda diagnostica: legge il touch direttamente dal driver e logga le coordinate
 * native. Serve a determinare l'orientamento del pannello quando i tap non
 * arrivano alla UI. Attenzione: consuma le letture I2C, da usare solo in diagnosi.
 */
static void touch_debug_task(void *arg)
{
    (void)arg;
    esp_lcd_touch_handle_t tp = bsp_touch_get_handle();
    if (!tp) {
        ESP_LOGW(TAG, "touch debug: handle assente");
        vTaskDelete(NULL);
        return;
    }
    bool was = false;
    for (;;) {
        if (esp_lcd_touch_read_data(tp) == ESP_OK) {
            uint16_t x = 0, y = 0, strength = 0;
            uint8_t points = 0;
            const bool touched = esp_lcd_touch_get_coordinates(tp, &x, &y, &strength, &points, 1);
            if (touched && points > 0) {
                ESP_LOGI(TAG, "touch grezzo: x=%u y=%u", (unsigned)x, (unsigned)y);
                was = true;
            } else if (was) {
                ESP_LOGI(TAG, "touch grezzo: rilasciato");
                was = false;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(60));
    }
}
#endif

/**
 * Watchdog del touch: se il driver fallisce 5 letture di fila prova a recuperare
 * il controller con un impulso di reset (era successo che si bloccasse).
 */
static void touch_watchdog_task(void *arg)
{
    (void)arg;
    esp_lcd_touch_handle_t tp = bsp_touch_get_handle();
    if (!tp) {
        ESP_LOGW(TAG, "touch watchdog: handle assente");
        vTaskDelete(NULL);
        return;
    }
    int errors = 0;
    for (;;) {
        if (esp_lcd_touch_read_data(tp) == ESP_OK) {
            errors = 0;
        } else {
            errors++;
            ESP_LOGW(TAG, "lettura touch fallita (%d di fila)", errors);
        }
        if (errors >= 5) {
            errors = 0;
            (void)rv_board_touch_reset();
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

/* ---------------------------------------------------------------- init */

static esp_lv_adapter_rotation_t display_rotation(void)
{
    switch (CONFIG_RV_DISPLAY_ROTATION) {
    case 0: return ESP_LV_ADAPTER_ROTATE_0;
    case 90: return ESP_LV_ADAPTER_ROTATE_90;
    case 180: return ESP_LV_ADAPTER_ROTATE_180;
    case 270: return ESP_LV_ADAPTER_ROTATE_270;
    default: return ESP_LV_ADAPTER_ROTATE_90;
    }
}

/**
 * Inizializzazione hardware esplicita, nello stesso ordine del bsp_init() di
 * Waveshare ma con la rotazione configurabile. Non usiamo bsp_init() perché
 * impone ROTATE_0 e non permette di scegliere l'orientamento.
 */
esp_err_t rv_board_init(void)
{
    memset(&s_status, 0, sizeof(s_status));

    s_status.i2c = bsp_i2c_init();
    if (s_status.i2c != ESP_OK) return s_status.i2c;

    s_status.expander = bsp_io_expander_init();
    if (s_status.expander != ESP_OK) return s_status.expander;

    s_status.power = bsp_display_brightness_init(); /* retroilluminazione spenta */
    if (s_status.power != ESP_OK) return s_status.power;

    esp_err_t nvs = nvs_flash_init();
    if (nvs == ESP_ERR_NVS_NO_FREE_PAGES || nvs == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS da rigenerare (%s)", esp_err_to_name(nvs));
        ESP_RETURN_ON_ERROR(nvs_flash_erase(), TAG, "NVS erase");
        nvs = nvs_flash_init();
    }
    if (nvs != ESP_OK) return nvs;

    s_status.sdcard = bsp_sdcard_mount(); /* prima del traffico SPI del display */
    report("SD card", s_status.sdcard);

    bsp_display_cfg_t disp_cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
        .rotation = display_rotation(),
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_NONE,
        .touch_flags = {
            .swap_xy = RV_TOUCH_SWAP,
            .mirror_x = RV_TOUCH_MX,
            .mirror_y = RV_TOUCH_MY,
        },
    };
    lv_display_t *disp = bsp_display_start_with_config(&disp_cfg);
    s_status.display = disp ? ESP_OK : ESP_FAIL;
    s_status.touch = bsp_touch_get_handle() ? ESP_OK : ESP_FAIL;
    report("LCD/LVGL", s_status.display);
    report("CST3530", s_status.touch);
    if (s_status.display != ESP_OK || s_status.touch != ESP_OK) return ESP_FAIL;

    s_status.button = bsp_user_button_init();
    report("BOOT GPIO28", s_status.button);

    s_status.audio = bsp_board_pa_set(false);
    if (s_status.audio == ESP_OK) s_status.audio = bsp_audio_codec_speaker_init() ? ESP_OK : ESP_FAIL;
    report("ES8311", s_status.audio);

    s_status.rtc = bsp_rtc_init();
    report("PCF85063A", s_status.rtc);
    s_status.imu = bsp_imu_init();
    report("QMI8658", s_status.imu);
    s_status.environment = bsp_environment_init();
    report("SHTC3", s_status.environment);
    s_status.wifi = bsp_wifi_init();
    report("Wi-Fi driver", s_status.wifi);

    ESP_LOGI(TAG, "rotazione display %d", CONFIG_RV_DISPLAY_ROTATION);
    i2c_scan();

    if (xTaskCreateWithCaps(touch_watchdog_task, "touch_wd", 2560, NULL, 2, NULL, MALLOC_CAP_SPIRAM) != pdPASS) {
        ESP_LOGW(TAG, "watchdog touch non creato");
    }
#if CONFIG_RV_TOUCH_DEBUG
    if (xTaskCreate(touch_debug_task, "touch_dbg", 3072, NULL, 4, NULL) != pdPASS) {
        ESP_LOGW(TAG, "sonda touch non creata");
    }
#endif
    return ESP_OK;
}

const bsp_init_status_t *rv_board_status(void)
{
    return &s_status;
}

/* ---------------------------------------------------------------- luminosità */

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

        /* Con "spegnimento notturno" lo stato di partenza è "auto" sia di notte sia
         * di giorno: schermo spento, si accende 10 s al tocco. Al confine giorno/notte
         * una scelta manuale ("fisso") viene annullata e si torna a "auto".
         * Il doppio tocco resta sempre possibile. */
        const int night = rv_board_night_mode_active() ? 1 : 0;
        if (night != s_last_night) {
            const bool first = (s_last_night < 0);
            s_last_night = night;
            if (rv_settings_ptr()->auto_off_night) {
                s_disp_mode = RV_DISPLAY_OFF;
                s_deadline_us = 0;
                ESP_LOGI(TAG, "%s: schermo spento (auto: si accende al tocco)%s",
                         night ? "notte" : "giorno", first ? " [primo giro]" : "");
            } else if (!first) {
                ESP_LOGI(TAG, "%s: spegnimento automatico disattivato", night ? "notte" : "giorno");
            }
        }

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

    if (xTaskCreateWithCaps(brightness_task, "rv_bright", 3072, NULL, 2, NULL, MALLOC_CAP_SPIRAM) != pdPASS) return ESP_ERR_NO_MEM;
    ESP_LOGI(TAG, "luminosità iniziale %d%%%s", start, rv_board_night_mode_active() ? " (notte)" : "");
    return ESP_OK;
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

/* ---------------------------------------------------------------- altro */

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
