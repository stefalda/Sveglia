#include "rv_clock.h"

#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "bsp/esp-bsp.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "rv_settings.h"

static const char *TAG = "rv_clock";

/* 2024-01-01T00:00:00Z: sotto questa soglia l'ora non è credibile. */
#define RV_MIN_PLAUSIBLE_EPOCH 1704067200
#define RTC_RESYNC_PERIOD_S 300

static volatile bool s_ntp_synced;
static volatile bool s_rtc_ok;

esp_err_t rv_clock_set_epoch(time_t epoch, bool write_rtc);

static void apply_tz(const char *tz)
{
    const char *use = (tz && tz[0]) ? tz : RV_DEFAULT_TZ;
    setenv("TZ", use, 1);
    tzset();
}

void rv_clock_apply_timezone(const char *tz)
{
    apply_tz(tz);
    ESP_LOGI(TAG, "timezone applicata: %s", tz ? tz : RV_DEFAULT_TZ);
}

static esp_err_t bsp_to_tm(const bsp_sensor_datetime_t *dt, struct tm *out)
{
    if (!dt || !out) return ESP_ERR_INVALID_ARG;
    if (dt->year < 2024 || dt->month < 1 || dt->month > 12 || dt->day < 1 || dt->day > 31) {
        return ESP_ERR_INVALID_STATE;
    }
    if (dt->hour > 23 || dt->minute > 59 || dt->second > 59) {
        ESP_LOGW(TAG, "RTC con ora non valida (%02u:%02u:%02u): scartato", dt->hour, dt->minute, dt->second);
        return ESP_ERR_INVALID_STATE;
    }
    memset(out, 0, sizeof(*out));
    out->tm_year = dt->year - 1900;
    out->tm_mon = dt->month - 1;
    out->tm_mday = dt->day;
    out->tm_hour = dt->hour;
    out->tm_min = dt->minute;
    out->tm_sec = dt->second;
    out->tm_isdst = -1; /* mktime deduce l'ora legale dalla TZ */
    return ESP_OK;
}

esp_err_t rv_clock_set_epoch(time_t epoch, bool write_rtc)
{
    if (epoch < RV_MIN_PLAUSIBLE_EPOCH) return ESP_ERR_INVALID_ARG;

    struct timeval tv = {.tv_sec = epoch, .tv_usec = 0};
    if (settimeofday(&tv, NULL) != 0) return ESP_FAIL;
    if (write_rtc) return rv_clock_sync_rtc();
    return ESP_OK;
}

esp_err_t rv_clock_sync_rtc(void)
{
    time_t now = time(NULL);
    if (now < RV_MIN_PLAUSIBLE_EPOCH) return ESP_ERR_INVALID_STATE;

    struct tm now_tm;
    localtime_r(&now, &now_tm);

    bsp_sensor_datetime_t dt = {
        .year = (uint16_t)(now_tm.tm_year + 1900),
        .month = (uint8_t)(now_tm.tm_mon + 1),
        .day = (uint8_t)now_tm.tm_mday,
        .hour = (uint8_t)now_tm.tm_hour,
        .minute = (uint8_t)now_tm.tm_min,
        .second = (uint8_t)now_tm.tm_sec,
        .weekday = (uint8_t)now_tm.tm_wday,
    };
    esp_err_t err = bsp_rtc_set_datetime(&dt);
    if (err != ESP_OK) ESP_LOGW(TAG, "scrittura RTC fallita: %s", esp_err_to_name(err));
    return err;
}

static esp_err_t bootstrap_from_rtc(void)
{
    bsp_sensor_datetime_t dt;
    esp_err_t err = bsp_rtc_get_datetime(&dt);
    if (err != ESP_OK) return err;

    struct tm rtc_tm;
    if (bsp_to_tm(&dt, &rtc_tm) != ESP_OK) return ESP_ERR_INVALID_STATE;

    time_t epoch = mktime(&rtc_tm);
    if (epoch < RV_MIN_PLAUSIBLE_EPOCH) return ESP_ERR_INVALID_STATE;

    s_rtc_ok = true;
    /* Se il sistema ha già un'ora plausibile (es. SNTP rapidissimo) non la sovrascriviamo. */
    time_t sys_now = time(NULL);
    if (sys_now >= RV_MIN_PLAUSIBLE_EPOCH && sys_now > epoch) {
        ESP_LOGI(TAG, "ora di sistema già valida, RTC non usato come sorgente");
        return ESP_OK;
    }
    rv_clock_set_epoch(epoch, false);
    ESP_LOGI(TAG, "ora inizializzata da RTC: %04d-%02d-%02d %02d:%02d:%02d", dt.year, dt.month, dt.day, dt.hour,
             dt.minute, dt.second);
    return ESP_OK;
}

void rv_clock_mark_ntp_synced(void)
{
    s_ntp_synced = true;
    rv_clock_sync_rtc();
    ESP_LOGI(TAG, "ora sincronizzata via NTP, RTC aggiornato");
}

bool rv_clock_ntp_synced(void)
{
    return s_ntp_synced;
}

bool rv_clock_rtc_valid(void)
{
    return s_rtc_ok;
}

time_t rv_clock_now(void)
{
    return time(NULL);
}

bool rv_clock_time_valid(void)
{
    return time(NULL) >= RV_MIN_PLAUSIBLE_EPOCH;
}

bool rv_clock_get_tm(struct tm *out)
{
    if (!out) return false;
    time_t now = time(NULL);
    if (now < RV_MIN_PLAUSIBLE_EPOCH) return false;
    localtime_r(&now, out);
    return true;
}

static void clock_task(void *arg)
{
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(RTC_RESYNC_PERIOD_S * 1000));
        if (s_ntp_synced && rv_clock_time_valid()) {
            (void)rv_clock_sync_rtc();
        }
    }
}

esp_err_t rv_clock_init(void)
{
    rv_clock_apply_timezone(rv_settings_ptr()->tz);

    esp_err_t err = bootstrap_from_rtc();
    if (err != ESP_OK) {
        s_rtc_ok = false;
        ESP_LOGW(TAG, "RTC non disponibile/valido (%s): attendo NTP", esp_err_to_name(err));
    }

    if (xTaskCreateWithCaps(clock_task, "rv_clock", 3072, NULL, 2, NULL, MALLOC_CAP_SPIRAM) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
