#include "rv_settings.h"

#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "rv_settings";

#define NVS_NS "rvcfg"
#define NVS_KEY "cfg"

static rv_settings_t s_cfg;
static SemaphoreHandle_t s_lock;
static rv_settings_listener_t s_listener;

static void settings_defaults(rv_settings_t *s)
{
    memset(s, 0, sizeof(*s));
    s->schema_version = RV_SCHEMA_VERSION;
    strlcpy(s->tz, RV_DEFAULT_TZ, sizeof(s->tz));
    s->bright_day = RV_DEFAULT_BRIGHT_DAY;
    s->bright_night = RV_DEFAULT_BRIGHT_NIGHT;
    s->night_start_min = RV_DEFAULT_NIGHT_START_MIN;
    s->night_end_min = RV_DEFAULT_NIGHT_END_MIN;
    s->volume = RV_DEFAULT_VOLUME;
    s->snooze_minutes = RV_DEFAULT_SNOOZE_MIN;
    s->auto_brightness = false;
    s->presence_enabled = false;
    s->presence_timeout_s = RV_DEFAULT_PRESENCE_TIMEOUT_S;
}

static uint8_t clamp_u8(int v, int lo, int hi)
{
    if (v < lo) return (uint8_t)lo;
    if (v > hi) return (uint8_t)hi;
    return (uint8_t)v;
}

static uint16_t clamp_u16(int v, int lo, int hi)
{
    if (v < lo) return (uint16_t)lo;
    if (v > hi) return (uint16_t)hi;
    return (uint16_t)v;
}

esp_err_t rv_settings_validate(const rv_settings_t *s)
{
    if (!s) return ESP_ERR_INVALID_ARG;
    if (s->schema_version != RV_SCHEMA_VERSION) return ESP_ERR_INVALID_VERSION;
    if (s->tz[0] == '\0' || memchr(s->tz, '\0', sizeof(s->tz)) == NULL) return ESP_ERR_INVALID_ARG;
    if (s->bright_day < 1 || s->bright_day > 100) return ESP_ERR_INVALID_ARG;
    if (s->bright_night < 1 || s->bright_night > 100) return ESP_ERR_INVALID_ARG;
    if (s->night_start_min >= 24 * 60 || s->night_end_min > 24 * 60) return ESP_ERR_INVALID_ARG;
    if (s->volume > 100) return ESP_ERR_INVALID_ARG;
    if (s->snooze_minutes < 1 || s->snooze_minutes > 30) return ESP_ERR_INVALID_ARG;
    if (s->presence_timeout_s < 10 || s->presence_timeout_s > 3600) return ESP_ERR_INVALID_ARG;
    if (s->wifi_ssid[RV_SSID_LEN] != '\0') return ESP_ERR_INVALID_ARG;
    if (s->wifi_pass[RV_PASS_LEN] != '\0') return ESP_ERR_INVALID_ARG;
    return ESP_OK;
}

static void settings_sanitize(rv_settings_t *s)
{
    s->schema_version = RV_SCHEMA_VERSION;
    s->tz[sizeof(s->tz) - 1] = '\0';
    if (s->tz[0] == '\0') strlcpy(s->tz, RV_DEFAULT_TZ, sizeof(s->tz));
    s->wifi_ssid[RV_SSID_LEN] = '\0';
    s->wifi_pass[RV_PASS_LEN] = '\0';
    s->bright_day = clamp_u8(s->bright_day, 1, 100);
    s->bright_night = clamp_u8(s->bright_night, 1, 100);
    s->night_start_min = clamp_u16(s->night_start_min, 0, 24 * 60 - 1);
    s->night_end_min = clamp_u16(s->night_end_min, 0, 24 * 60);
    s->volume = clamp_u8(s->volume, 0, 100);
    s->snooze_minutes = clamp_u8(s->snooze_minutes, 1, 30);
    s->presence_timeout_s = clamp_u16(s->presence_timeout_s, 10, 3600);
}

static esp_err_t settings_load_from_nvs(rv_settings_t *out)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_ERR_NOT_FOUND;
    if (err != ESP_OK) return err;

    size_t len = sizeof(*out);
    err = nvs_get_blob(h, NVS_KEY, out, &len);
    nvs_close(h);
    if (err != ESP_OK) return err;
    if (len != sizeof(*out)) return ESP_ERR_INVALID_SIZE;
    return ESP_OK;
}

esp_err_t rv_settings_save(const rv_settings_t *s)
{
    if (!s) return ESP_ERR_INVALID_ARG;

    rv_settings_t cfg = *s;
    settings_sanitize(&cfg);
    esp_err_t err = rv_settings_validate(&cfg);
    if (err != ESP_OK) return err;

    nvs_handle_t h;
    err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, NVS_KEY, &cfg, sizeof(cfg));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS write failed: %s", esp_err_to_name(err));
        return err;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_cfg = cfg;
    xSemaphoreGive(s_lock);

    ESP_LOGI(TAG, "settings salvate (bright %u/%u, vol %u)", cfg.bright_day, cfg.bright_night, cfg.volume);
    if (s_listener) s_listener();
    return ESP_OK;
}

esp_err_t rv_settings_factory_reset(void)
{
    rv_settings_t d;
    settings_defaults(&d);
    return rv_settings_save(&d);
}

esp_err_t rv_settings_init(void)
{
    if (!s_lock) s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return ESP_ERR_NO_MEM;

    rv_settings_t loaded;
    esp_err_t err = settings_load_from_nvs(&loaded);
    if (err == ESP_OK) {
        settings_sanitize(&loaded);
        if (rv_settings_validate(&loaded) == ESP_OK) {
            s_cfg = loaded;
            ESP_LOGI(TAG, "impostazioni caricate da NVS");
            return ESP_OK;
        }
        ESP_LOGW(TAG, "impostazioni invalide in NVS: ripristino default");
    } else if (err != ESP_ERR_NOT_FOUND) {
        ESP_LOGW(TAG, "load NVS fallito (%s): default in RAM", esp_err_to_name(err));
    }

    settings_defaults(&s_cfg);
    /* Persistenza best-effort: se fallisce restiamo con i default in RAM. */
    rv_settings_t d = s_cfg;
    (void)rv_settings_save(&d);
    return ESP_OK;
}

void rv_settings_get(rv_settings_t *out)
{
    if (!out) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_cfg;
    xSemaphoreGive(s_lock);
}

const rv_settings_t *rv_settings_ptr(void)
{
    return &s_cfg;
}

bool rv_settings_in_night_window(const rv_settings_t *s, uint16_t m)
{
    if (!s) return false;
    uint16_t start = s->night_start_min;
    uint16_t end = s->night_end_min;
    if (start == end) return false;
    if (start < end) return m >= start && m < end;
    /* finestra a cavallo della mezzanotte */
    return m >= start || m < end;
}

void rv_settings_set_listener(rv_settings_listener_t cb)
{
    s_listener = cb;
}
