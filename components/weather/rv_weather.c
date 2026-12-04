#include "rv_weather.h"

#include <math.h>
#include <string.h>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "nvs.h"
#include "rv_clock.h"
#include "rv_net.h"
#include "rv_settings.h"

static const char *TAG = "rv_weather";

/* Città: aggiungere in coda (l'indice è salvato in NVS, non riordinare la lista
 * senza migrare il dato). */
typedef struct {
    const char *name;
    float lat;
    float lon;
} city_t;

static const city_t s_cities[] = {
    {"Roma", 41.9028f, 12.4964f},
    {"Milano", 45.4642f, 9.1900f},
    {"Torino", 45.0703f, 7.6869f},
    {"Napoli", 40.8518f, 14.2681f},
    {"Bologna", 44.4949f, 11.3426f},
    {"Firenze", 43.7696f, 11.2558f},
    {"Venezia", 45.4408f, 12.3155f},
    {"Genova", 44.4056f, 8.9463f},
    {"Palermo", 38.1157f, 13.3615f},
    {"Bari", 41.1171f, 16.8719f},
    {"Cagliari", 39.2238f, 9.1217f},
    {"Trieste", 45.6495f, 13.7768f},
};
#define CITY_COUNT ((int)(sizeof(s_cities) / sizeof(s_cities[0])))

#define NVS_NS "rvwx"
#define NVS_KEY "last"
#define HTTP_TIMEOUT_MS 12000
#define BUF_SIZE 2048

static rv_weather_t s_wx;
static char *s_http_buf; /* in PSRAM: la RAM interna serve ai task */
static int s_http_len;
static TaskHandle_t s_task;

typedef struct {
    bool valid;
    float temp_c;
    int8_t code;
    float tmin_c;
    float tmax_c;
    uint32_t updated;
    uint8_t city;
    rv_weather_day_t day[RV_WEATHER_DAYS];
} wx_cache_t;

int rv_weather_city_count(void)
{
    return CITY_COUNT;
}

const char *rv_weather_city_name(int idx)
{
    if (idx < 0 || idx >= CITY_COUNT) return s_cities[0].name;
    return s_cities[idx].name;
}

/* ---------------------------------------------------------------- WMO -> testo/icona */

const char *rv_weather_code_text(int code)
{
    if (code == 0) return "sereno";
    if (code <= 2) return "poco nuvoloso";
    if (code == 3) return "coperto";
    if (code == 45 || code == 48) return "nebbia";
    if (code >= 51 && code <= 57) return "pioviggine";
    if (code >= 61 && code <= 67) return "pioggia";
    if (code >= 71 && code <= 77) return "neve";
    if (code >= 80 && code <= 82) return "rovesci";
    if (code >= 85 && code <= 86) return "neve";
    if (code >= 95) return "temporale";
    return "n/d";
}

/* Codepoint Font Awesome (presenti nei font icone del progetto) */
#define ICON_SUN "\xEF\x86\x85"        /* 0xF185 */
#define ICON_MOON "\xEF\x86\x86"       /* 0xF186 */
#define ICON_CLOUD "\xEF\x83\x82"      /* 0xF0C2 */
#define ICON_CLOUD_SUN "\xEF\x9B\x84"  /* 0xF6C4 */
#define ICON_RAIN "\xEF\x9C\xBD"       /* 0xF73D */
#define ICON_SNOW "\xEF\x8B\x9C"       /* 0xF2DC */
#define ICON_BOLT "\xEF\x83\xA7"       /* 0xF0E7 */
#define ICON_FOG "\xEF\x9C\xAE"        /* 0xF72E */

uint32_t rv_weather_code_color(int code)
{
    if (code == 0) return 0xFFC94A;                   /* sereno: giallo */
    if (code <= 2) return 0xFFD98A;                   /* poco nuvoloso: giallo chiaro */
    if (code == 3) return 0xB0BEC5;                   /* coperto: grigio */
    if (code == 45 || code == 48) return 0xCFD8DC;    /* nebbia: grigio chiaro */
    if (code >= 51 && code <= 67) return 0x64B5F6;    /* pioggia: azzurro */
    if (code >= 71 && code <= 86) return 0xE1F5FE;    /* neve: bianco azzurro */
    if (code >= 95) return 0xFFCA28;                  /* temporale: giallo */
    return 0xB0BEC5;
}

const char *rv_weather_code_symbol(int code)
{
    if (code == 0) return ICON_SUN;
    if (code <= 2) return ICON_CLOUD_SUN;
    if (code == 3) return ICON_CLOUD;
    if (code == 45 || code == 48) return ICON_FOG;
    if (code >= 51 && code <= 67) return ICON_RAIN;
    if (code >= 71 && code <= 86) return ICON_SNOW;
    if (code >= 95) return ICON_BOLT;
    return ICON_CLOUD;
}

/* ---------------------------------------------------------------- HTTP */

static esp_err_t http_event(esp_http_client_event_t *ev)
{
    if (ev->event_id == HTTP_EVENT_ON_DATA) {
        const int space = BUF_SIZE - 1 - s_http_len;
        if (space > 0 && ev->data_len > 0) {
            const int n = ev->data_len < space ? ev->data_len : space;
            memcpy(s_http_buf + s_http_len, ev->data, (size_t)n);
            s_http_len += n;
            s_http_buf[s_http_len] = '\0';
        }
    }
    return ESP_OK;
}

static bool parse_json(const char *json, wx_cache_t *out)
{
    cJSON *root = cJSON_Parse(json);
    if (!root) return false;

    bool ok = false;
    const cJSON *cur = cJSON_GetObjectItem(root, "current");
    if (cJSON_IsObject(cur)) {
        const cJSON *t = cJSON_GetObjectItem(cur, "temperature_2m");
        const cJSON *c = cJSON_GetObjectItem(cur, "weather_code");
        if (cJSON_IsNumber(t) && cJSON_IsNumber(c)) {
            out->temp_c = (float)t->valuedouble;
            out->code = (int8_t)c->valueint;
            ok = true;
        }
    }
    const cJSON *daily = cJSON_GetObjectItem(root, "daily");
    if (ok && cJSON_IsObject(daily)) {
        const cJSON *tmin = cJSON_GetObjectItem(daily, "temperature_2m_min");
        const cJSON *tmax = cJSON_GetObjectItem(daily, "temperature_2m_max");
        const cJSON *dcode = cJSON_GetObjectItem(daily, "weather_code");
        const int n = cJSON_IsArray(tmin) ? cJSON_GetArraySize(tmin) : 0;
        for (int i = 0; i < n && i < RV_WEATHER_DAYS; i++) {
            const cJSON *a = cJSON_GetArrayItem(tmin, i);
            const cJSON *b = cJSON_IsArray(tmax) ? cJSON_GetArrayItem(tmax, i) : NULL;
            const cJSON *c = cJSON_IsArray(dcode) ? cJSON_GetArrayItem(dcode, i) : NULL;
            if (cJSON_IsNumber(a)) out->day[i].tmin_c = (float)a->valuedouble;
            if (cJSON_IsNumber(b)) out->day[i].tmax_c = (float)b->valuedouble;
            if (cJSON_IsNumber(c)) out->day[i].code = (int8_t)c->valueint;
        }
        if (n > 0) { /* oggi comodo: min/max di day[0] */
            out->tmin_c = out->day[0].tmin_c;
            out->tmax_c = out->day[0].tmax_c;
        }
    }
    cJSON_Delete(root);
    return ok;
}

static void cache_save(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    wx_cache_t c = {
        .valid = s_wx.valid,
        .temp_c = s_wx.temp_c,
        .code = s_wx.code,
        .tmin_c = s_wx.tmin_c,
        .tmax_c = s_wx.tmax_c,
        .updated = s_wx.updated,
        .city = s_wx.city,
        .day = {s_wx.day[0], s_wx.day[1], s_wx.day[2], s_wx.day[3]},
    };
    (void)nvs_set_blob(h, NVS_KEY, &c, sizeof(c));
    (void)nvs_commit(h);
    nvs_close(h);
}

static void cache_load(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return;
    wx_cache_t c;
    size_t len = sizeof(c);
    if (nvs_get_blob(h, NVS_KEY, &c, &len) == ESP_OK && len == sizeof(c) && c.valid) {
        s_wx.valid = true;
        s_wx.temp_c = c.temp_c;
        s_wx.code = c.code;
        s_wx.tmin_c = c.tmin_c;
        s_wx.tmax_c = c.tmax_c;
        s_wx.updated = c.updated;
        s_wx.city = c.city;
        for (int i = 0; i < RV_WEATHER_DAYS; i++) s_wx.day[i] = c.day[i];
        ESP_LOGI(TAG, "cache: %.1f°C \"%s\" (%s)", (double)s_wx.temp_c, rv_weather_code_text(s_wx.code),
                 rv_weather_city_name(s_wx.city));
    }
    nvs_close(h);
}

static bool fetch(void)
{
    const rv_settings_t *st = rv_settings_ptr();
    const int idx = (st->weather_city < CITY_COUNT) ? st->weather_city : 0;
    char url[224];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,weather_code"
             "&daily=temperature_2m_min,temperature_2m_max,weather_code"
             "&forecast_days=4&timezone=auto",
             (double)s_cities[idx].lat, (double)s_cities[idx].lon);

    s_http_len = 0;
    s_http_buf[0] = '\0';
    esp_http_client_config_t cfg = {
        .url = url,
        .event_handler = http_event,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .buffer_size = 1024,
        .addr_type = IPADDR_TYPE_V4, /* niente tentativi IPv6 inutili */
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return false;

    esp_err_t err = esp_http_client_perform(client);
    const int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    if (err != ESP_OK || status != 200) {
        ESP_LOGW(TAG, "richiesta meteo fallita (%s, HTTP %d) heapI=%u dma=%u maxblk=%u", esp_err_to_name(err), status,
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA) / 1024),
                 (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA)));
        return false;
    }

    wx_cache_t parsed = {0};
    if (!parse_json(s_http_buf, &parsed)) {
        ESP_LOGW(TAG, "risposta meteo non interpretabile (%d byte)", s_http_len);
        return false;
    }
    s_wx.valid = true;
    s_wx.temp_c = parsed.temp_c;
    s_wx.code = parsed.code;
    s_wx.tmin_c = parsed.tmin_c;
    s_wx.tmax_c = parsed.tmax_c;
    for (int i = 0; i < RV_WEATHER_DAYS; i++) s_wx.day[i] = parsed.day[i];
    s_wx.updated = (uint32_t)time(NULL);
    s_wx.city = (uint8_t)idx;
    cache_save();
    ESP_LOGI(TAG, "aggiornato: %.1f°C \"%s\" min %.1f max %.1f (%s)", (double)s_wx.temp_c,
             rv_weather_code_text(s_wx.code), (double)s_wx.tmin_c, (double)s_wx.tmax_c,
             rv_weather_city_name(s_wx.city));
    return true;
}

static void weather_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(8000)); /* lascia assestare Wi-Fi e NTP */

    for (;;) {
        const rv_settings_t *st = rv_settings_ptr();
        if (!st->weather_enabled) {
            vTaskDelay(pdMS_TO_TICKS(30000));
            continue;
        }
        /* senza rete si riprova spesso, con la rete si rispetta l'intervallo */
        if (!rv_net_connected()) {
            vTaskDelay(pdMS_TO_TICKS(60000));
            continue;
        }
        /* TLS verifica i certificati rispetto all'orologio: se l'ora non è
         * attendibile (RTC 2000, NTP non ancora sincronizzato) la richiesta
         * fallisce con ESP_ERR_HTTP_FETCH_HEADER. Si aspetta. */
        if (!rv_clock_time_valid() || !rv_clock_ntp_synced()) {
            vTaskDelay(pdMS_TO_TICKS(15000));
            continue;
        }
        (void)fetch();
        const uint16_t minutes = st->weather_refresh_min ? st->weather_refresh_min : 30;
        /* attende l'intervallo, ma si risveglia prima se qualcuno lo chiede */
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS((uint32_t)minutes * 60000U));
    }
}

esp_err_t rv_weather_init(void)
{
    if (!s_http_buf) {
        s_http_buf = heap_caps_malloc(BUF_SIZE, MALLOC_CAP_SPIRAM);
        if (!s_http_buf) return ESP_ERR_NO_MEM;
    }
    cache_load();
    /* Stack in RAM INTERNA: il task fa TLS, e con la cache disabilitata
     * (operazioni su flash) uno stack in PSRAM non sarebbe accessibile. */
    if (xTaskCreate(weather_task, "rv_weather", 5120, NULL, 3, &s_task) != pdPASS) return ESP_ERR_NO_MEM;
    ESP_LOGI(TAG, "%d città disponibili, refresh ogni %u min", CITY_COUNT,
             (unsigned)rv_settings_ptr()->weather_refresh_min);
    return ESP_OK;
}

bool rv_weather_get(rv_weather_t *out)
{
    if (!out) return false;
    *out = s_wx;
    /* -0.4 °C con "%.0f" diventa "-0": azzero ciò che arrotonda a zero */
    if (fabsf(out->temp_c) < 0.5f) out->temp_c = 0.0f;
    if (fabsf(out->tmin_c) < 0.5f) out->tmin_c = 0.0f;
    if (fabsf(out->tmax_c) < 0.5f) out->tmax_c = 0.0f;
    for (int i = 0; i < RV_WEATHER_DAYS; i++) {
        if (fabsf(out->day[i].tmin_c) < 0.5f) out->day[i].tmin_c = 0.0f;
        if (fabsf(out->day[i].tmax_c) < 0.5f) out->day[i].tmax_c = 0.0f;
    }
    return s_wx.valid;
}

void rv_weather_refresh_now(void)
{
    if (s_task) xTaskNotifyGive(s_task);
}
