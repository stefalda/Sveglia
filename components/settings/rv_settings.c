#include "rv_settings.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "rv_settings";

#define NVS_NS "rvcfg"
#define NVS_KEY "cfg"

/* Layout v1 (pre-feature fascia notte per giorno). Solo per migrazione. */
typedef struct {
    uint32_t schema_version;
    char tz[RV_TZ_LEN];
    char wifi_ssid[RV_SSID_LEN + 1];
    char wifi_pass[RV_PASS_LEN + 1];
    uint8_t bright_day;
    uint8_t bright_night;
    uint16_t night_start_min;
    uint16_t night_end_min;
    bool auto_brightness;
    uint8_t volume;
    uint8_t snooze_minutes;
    bool presence_enabled;
    uint16_t presence_timeout_s;
} rv_settings_v1_t;

/* Layout v2 (fascia notte per giorno, senza offset temperatura). */
typedef struct {
    uint32_t schema_version;
    char tz[RV_TZ_LEN];
    char wifi_ssid[RV_SSID_LEN + 1];
    char wifi_pass[RV_PASS_LEN + 1];
    uint8_t bright_day;
    uint8_t bright_night;
    uint16_t night_start_min[RV_NIGHT_DAYS];
    uint16_t night_end_min[RV_NIGHT_DAYS];
    bool auto_brightness;
    uint8_t volume;
    uint8_t snooze_minutes;
    bool presence_enabled;
    uint16_t presence_timeout_s;
} rv_settings_v2_t;

/* Layout v3 (offset temperatura, senza flag touch). */
typedef struct {
    uint32_t schema_version;
    char tz[RV_TZ_LEN];
    char wifi_ssid[RV_SSID_LEN + 1];
    char wifi_pass[RV_PASS_LEN + 1];
    uint8_t bright_day;
    uint8_t bright_night;
    uint16_t night_start_min[RV_NIGHT_DAYS];
    uint16_t night_end_min[RV_NIGHT_DAYS];
    bool auto_brightness;
    uint8_t volume;
    uint8_t snooze_minutes;
    bool presence_enabled;
    uint16_t presence_timeout_s;
    int8_t temp_offset_dc;
} rv_settings_v3_t;

/* Layout v4: identico a v5 ma senza temp_heat_dc. */
typedef struct {
    uint32_t schema_version;
    char tz[RV_TZ_LEN];
    char wifi_ssid[RV_SSID_LEN + 1];
    char wifi_pass[RV_PASS_LEN + 1];
    uint8_t bright_day;
    uint8_t bright_night;
    uint16_t night_start_min[RV_NIGHT_DAYS];
    uint16_t night_end_min[RV_NIGHT_DAYS];
    bool auto_brightness;
    uint8_t volume;
    uint8_t snooze_minutes;
    bool presence_enabled;
    uint16_t presence_timeout_s;
    int8_t temp_offset_dc;
    uint8_t touch_flags;
} rv_settings_v4_t;

/* Layout v5: offset + coefficiente di riscaldamento. */
typedef struct {
    uint32_t schema_version;
    char tz[RV_TZ_LEN];
    char wifi_ssid[RV_SSID_LEN + 1];
    char wifi_pass[RV_PASS_LEN + 1];
    uint8_t bright_day;
    uint8_t bright_night;
    uint16_t night_start_min[RV_NIGHT_DAYS];
    uint16_t night_end_min[RV_NIGHT_DAYS];
    bool auto_brightness;
    uint8_t volume;
    uint8_t snooze_minutes;
    bool presence_enabled;
    uint16_t presence_timeout_s;
    int8_t temp_offset_dc;
    uint8_t touch_flags;
    int8_t temp_heat_dc;
} rv_settings_v5_t;

/* Layout v6: identico a v7 ma senza knock_thr_cg. */
typedef struct {
    uint32_t schema_version;
    char tz[RV_TZ_LEN];
    char wifi_ssid[RV_SSID_LEN + 1];
    char wifi_pass[RV_PASS_LEN + 1];
    uint8_t bright_day;
    uint8_t bright_night;
    uint16_t night_start_min[RV_NIGHT_DAYS];
    uint16_t night_end_min[RV_NIGHT_DAYS];
    bool auto_brightness;
    uint8_t volume;
    uint8_t snooze_minutes;
    bool presence_enabled;
    uint16_t presence_timeout_s;
    int8_t temp_corr_min_dc;
    int8_t temp_corr_max_dc;
    uint8_t touch_flags;
} rv_settings_v6_t;

/* Layout v7: identico a v8 ma senza auto_off_night. */
typedef struct {
    uint32_t schema_version;
    char tz[RV_TZ_LEN];
    char wifi_ssid[RV_SSID_LEN + 1];
    char wifi_pass[RV_PASS_LEN + 1];
    uint8_t bright_day;
    uint8_t bright_night;
    uint16_t night_start_min[RV_NIGHT_DAYS];
    uint16_t night_end_min[RV_NIGHT_DAYS];
    bool auto_brightness;
    uint8_t volume;
    uint8_t snooze_minutes;
    bool presence_enabled;
    uint16_t presence_timeout_s;
    int8_t temp_corr_min_dc;
    int8_t temp_corr_max_dc;
    uint8_t touch_flags;
    uint16_t knock_thr_cg;
} rv_settings_v7_t;

/* Layout v8: identico a v9 (la v9 corregge solo i flag touch salvati). */
typedef struct {
    uint32_t schema_version;
    char tz[RV_TZ_LEN];
    char wifi_ssid[RV_SSID_LEN + 1];
    char wifi_pass[RV_PASS_LEN + 1];
    uint8_t bright_day;
    uint8_t bright_night;
    uint16_t night_start_min[RV_NIGHT_DAYS];
    uint16_t night_end_min[RV_NIGHT_DAYS];
    bool auto_brightness;
    uint8_t volume;
    uint8_t snooze_minutes;
    bool presence_enabled;
    uint16_t presence_timeout_s;
    int8_t temp_corr_min_dc;
    int8_t temp_corr_max_dc;
    uint8_t touch_flags;
    uint16_t knock_thr_cg;
    bool auto_off_night;
} rv_settings_v8_t;

/* Layout v13 (senza i tempi della sveglia). */
typedef struct {
    uint32_t schema_version;
    char tz[RV_TZ_LEN];
    char wifi_ssid[RV_SSID_LEN + 1];
    char wifi_pass[RV_PASS_LEN + 1];
    uint8_t bright_day;
    uint8_t bright_night;
    uint16_t night_start_min[RV_NIGHT_DAYS];
    uint16_t night_end_min[RV_NIGHT_DAYS];
    bool auto_brightness;
    uint8_t volume;
    uint8_t snooze_minutes;
    bool presence_enabled;
    uint16_t presence_timeout_s;
    int8_t temp_corr_min_dc;
    int8_t temp_corr_max_dc;
    uint8_t touch_flags;
    uint16_t knock_thr_cg;
    bool auto_off_night;
} rv_settings_v13_t;

static rv_settings_t s_cfg;
static SemaphoreHandle_t s_lock;
static rv_settings_listener_t s_listener;

#if defined(CONFIG_RV_TOUCH_SWAP_XY)
#define RV_DEF_SWAP 1
#else
#define RV_DEF_SWAP 0
#endif
#if defined(CONFIG_RV_TOUCH_MIRROR_X)
#define RV_DEF_MX 2
#else
#define RV_DEF_MX 0
#endif
#if defined(CONFIG_RV_TOUCH_MIRROR_Y)
#define RV_DEF_MY 4
#else
#define RV_DEF_MY 0
#endif

static void settings_defaults(rv_settings_t *s)
{
    memset(s, 0, sizeof(*s));
    s->schema_version = RV_SCHEMA_VERSION;
    strlcpy(s->tz, RV_DEFAULT_TZ, sizeof(s->tz));
    s->bright_day = RV_DEFAULT_BRIGHT_DAY;
    s->bright_night = RV_DEFAULT_BRIGHT_NIGHT;
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        s->night_start_min[i] = RV_DEFAULT_NIGHT_START_MIN;
        s->night_end_min[i] = RV_DEFAULT_NIGHT_END_MIN;
    }
    s->volume = RV_DEFAULT_VOLUME;
    s->snooze_minutes = RV_DEFAULT_SNOOZE_MIN;
    s->auto_brightness = false;
    s->presence_enabled = false;
    s->presence_timeout_s = RV_DEFAULT_PRESENCE_TIMEOUT_S;
    s->temp_corr_min_dc = 0;
    s->temp_corr_max_dc = -15; /* default: il display scalda ~1.5 °C al 100 % */
    /* soglia prudente: con la board appesa al cavo non c'è accoppiamento
     * meccanico e i colpi non arrivano; si abbassa quando c'è l'enclosure */
    s->knock_thr_cg = 12;
    s->auto_off_night = true;
    s->ring_timeout_s = RV_DEFAULT_RING_TIMEOUT_S;
    s->retry_delay_s = RV_DEFAULT_RETRY_DELAY_S;
    s->touch_flags = (uint8_t)(RV_DEF_SWAP | RV_DEF_MX | RV_DEF_MY);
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
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        if (s->night_start_min[i] > 24 * 60 - 1) return ESP_ERR_INVALID_ARG;
        if (s->night_end_min[i] > 24 * 60) return ESP_ERR_INVALID_ARG;
    }
    if (s->volume > 100) return ESP_ERR_INVALID_ARG;
    if (s->snooze_minutes < 1 || s->snooze_minutes > 30) return ESP_ERR_INVALID_ARG;
    if (s->presence_timeout_s < 10 || s->presence_timeout_s > 3600) return ESP_ERR_INVALID_ARG;
    if (s->temp_corr_min_dc < -100 || s->temp_corr_min_dc > 100) return ESP_ERR_INVALID_ARG;
    if (s->temp_corr_max_dc < -100 || s->temp_corr_max_dc > 100) return ESP_ERR_INVALID_ARG;
    if (s->touch_flags & 0xF8) return ESP_ERR_INVALID_ARG;
    if (s->knock_thr_cg > 200) return ESP_ERR_INVALID_ARG;
    if (s->ring_timeout_s < 20 || s->ring_timeout_s > 300) return ESP_ERR_INVALID_ARG;
    if (s->retry_delay_s < 60 || s->retry_delay_s > 1800) return ESP_ERR_INVALID_ARG;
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
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        s->night_start_min[i] = clamp_u16(s->night_start_min[i], 0, 24 * 60 - 1);
        s->night_end_min[i] = clamp_u16(s->night_end_min[i], 0, 24 * 60);
    }
    s->volume = clamp_u8(s->volume, 0, 100);
    s->snooze_minutes = clamp_u8(s->snooze_minutes, 1, 30);
    s->presence_timeout_s = clamp_u16(s->presence_timeout_s, 10, 3600);
    if (s->temp_corr_min_dc < -100) s->temp_corr_min_dc = -100;
    if (s->temp_corr_min_dc > 100) s->temp_corr_min_dc = 100;
    if (s->temp_corr_max_dc < -100) s->temp_corr_max_dc = -100;
    if (s->temp_corr_max_dc > 100) s->temp_corr_max_dc = 100;
    s->touch_flags &= 0x07;
}

/* Migrazione v1 -> v2: la fascia notte scalare diventa per-giorno. */
static void migrate_from_v1(const rv_settings_v1_t *old, rv_settings_t *out)
{
    settings_defaults(out);
    strlcpy(out->tz, old->tz, sizeof(out->tz));
    out->tz[sizeof(out->tz) - 1] = '\0';
    strlcpy(out->wifi_ssid, old->wifi_ssid, sizeof(out->wifi_ssid));
    strlcpy(out->wifi_pass, old->wifi_pass, sizeof(out->wifi_pass));
    out->bright_day = old->bright_day;
    out->bright_night = old->bright_night;
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        out->night_start_min[i] = old->night_start_min;
        out->night_end_min[i] = old->night_end_min;
    }
    out->auto_brightness = old->auto_brightness;
    out->volume = old->volume;
    out->snooze_minutes = old->snooze_minutes;
    out->presence_enabled = old->presence_enabled;
    out->presence_timeout_s = old->presence_timeout_s;
    settings_sanitize(out);
}

/* Migrazione v2 -> v3: aggiunge l'offset temperatura (default 0). */
static void migrate_from_v2(const rv_settings_v2_t *old, rv_settings_t *out)
{
    settings_defaults(out);
    memcpy(out->tz, old->tz, sizeof(out->tz));
    memcpy(out->wifi_ssid, old->wifi_ssid, sizeof(out->wifi_ssid));
    memcpy(out->wifi_pass, old->wifi_pass, sizeof(out->wifi_pass));
    out->bright_day = old->bright_day;
    out->bright_night = old->bright_night;
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        out->night_start_min[i] = old->night_start_min[i];
        out->night_end_min[i] = old->night_end_min[i];
    }
    out->auto_brightness = old->auto_brightness;
    out->volume = old->volume;
    out->snooze_minutes = old->snooze_minutes;
    out->presence_enabled = old->presence_enabled;
    out->presence_timeout_s = old->presence_timeout_s;
    settings_sanitize(out);
}

/* Migrazione v3 -> v4: aggiunge i flag touch (default da Kconfig). */
static void migrate_from_v3(const rv_settings_v3_t *old, rv_settings_t *out)
{
    settings_defaults(out);
    memcpy(out->tz, old->tz, sizeof(out->tz));
    memcpy(out->wifi_ssid, old->wifi_ssid, sizeof(out->wifi_ssid));
    memcpy(out->wifi_pass, old->wifi_pass, sizeof(out->wifi_pass));
    out->bright_day = old->bright_day;
    out->bright_night = old->bright_night;
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        out->night_start_min[i] = old->night_start_min[i];
        out->night_end_min[i] = old->night_end_min[i];
    }
    out->auto_brightness = old->auto_brightness;
    out->volume = old->volume;
    out->snooze_minutes = old->snooze_minutes;
    out->presence_enabled = old->presence_enabled;
    out->presence_timeout_s = old->presence_timeout_s;
    /* l'offset unico del v3 equivale a una correzione costante */
    out->temp_corr_min_dc = old->temp_offset_dc;
    out->temp_corr_max_dc = old->temp_offset_dc;
    settings_sanitize(out);
}

/* Migrazione v4 -> v5: aggiunge il coefficiente di riscaldamento. */
static void migrate_from_v4(const rv_settings_v4_t *old, rv_settings_t *out)
{
    settings_defaults(out);
    memcpy(out->tz, old->tz, sizeof(out->tz));
    memcpy(out->wifi_ssid, old->wifi_ssid, sizeof(out->wifi_ssid));
    memcpy(out->wifi_pass, old->wifi_pass, sizeof(out->wifi_pass));
    out->bright_day = old->bright_day;
    out->bright_night = old->bright_night;
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        out->night_start_min[i] = old->night_start_min[i];
        out->night_end_min[i] = old->night_end_min[i];
    }
    out->auto_brightness = old->auto_brightness;
    out->volume = old->volume;
    out->snooze_minutes = old->snooze_minutes;
    out->presence_enabled = old->presence_enabled;
    out->presence_timeout_s = old->presence_timeout_s;
    out->temp_corr_min_dc = old->temp_offset_dc;
    out->temp_corr_max_dc = old->temp_offset_dc;
    out->touch_flags = old->touch_flags;
    settings_sanitize(out);
}

/* Migrazione v5 -> v6: corr(0%) = offset, corr(100%) = offset - heat. */
static void migrate_from_v5(const rv_settings_v5_t *old, rv_settings_t *out)
{
    settings_defaults(out);
    memcpy(out->tz, old->tz, sizeof(out->tz));
    memcpy(out->wifi_ssid, old->wifi_ssid, sizeof(out->wifi_ssid));
    memcpy(out->wifi_pass, old->wifi_pass, sizeof(out->wifi_pass));
    out->bright_day = old->bright_day;
    out->bright_night = old->bright_night;
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        out->night_start_min[i] = old->night_start_min[i];
        out->night_end_min[i] = old->night_end_min[i];
    }
    out->auto_brightness = old->auto_brightness;
    out->volume = old->volume;
    out->snooze_minutes = old->snooze_minutes;
    out->presence_enabled = old->presence_enabled;
    out->presence_timeout_s = old->presence_timeout_s;
    out->touch_flags = old->touch_flags;
    out->temp_corr_min_dc = old->temp_offset_dc;
    out->temp_corr_max_dc = (int8_t)(old->temp_offset_dc - old->temp_heat_dc);
    settings_sanitize(out);
}

/* Migrazione v6 -> v7: aggiunge la soglia dei colpi. */
static void migrate_from_v6(const rv_settings_v6_t *old, rv_settings_t *out)
{
    settings_defaults(out);
    memcpy(out->tz, old->tz, sizeof(out->tz));
    memcpy(out->wifi_ssid, old->wifi_ssid, sizeof(out->wifi_ssid));
    memcpy(out->wifi_pass, old->wifi_pass, sizeof(out->wifi_pass));
    out->bright_day = old->bright_day;
    out->bright_night = old->bright_night;
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        out->night_start_min[i] = old->night_start_min[i];
        out->night_end_min[i] = old->night_end_min[i];
    }
    out->auto_brightness = old->auto_brightness;
    out->volume = old->volume;
    out->snooze_minutes = old->snooze_minutes;
    out->presence_enabled = old->presence_enabled;
    out->presence_timeout_s = old->presence_timeout_s;
    out->temp_corr_min_dc = old->temp_corr_min_dc;
    out->temp_corr_max_dc = old->temp_corr_max_dc;
    out->touch_flags = old->touch_flags;
    settings_sanitize(out);
}

/* Migrazione v7 -> v8. */
static void migrate_from_v7(const rv_settings_v7_t *old, rv_settings_t *out)
{
    settings_defaults(out);
    memcpy(out->tz, old->tz, sizeof(out->tz));
    memcpy(out->wifi_ssid, old->wifi_ssid, sizeof(out->wifi_ssid));
    memcpy(out->wifi_pass, old->wifi_pass, sizeof(out->wifi_pass));
    out->bright_day = old->bright_day;
    out->bright_night = old->bright_night;
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        out->night_start_min[i] = old->night_start_min[i];
        out->night_end_min[i] = old->night_end_min[i];
    }
    out->auto_brightness = old->auto_brightness;
    out->volume = old->volume;
    out->snooze_minutes = old->snooze_minutes;
    out->presence_enabled = old->presence_enabled;
    out->presence_timeout_s = old->presence_timeout_s;
    out->temp_corr_min_dc = old->temp_corr_min_dc;
    out->temp_corr_max_dc = old->temp_corr_max_dc;
    out->touch_flags = old->touch_flags;
    out->knock_thr_cg = old->knock_thr_cg;
    settings_sanitize(out);
}

/* Migrazione v8 -> v9: i flag touch salvati derivano da un default sbagliato
 * (swap_xy attivo) che mandava metà delle coordinate fuori schermo. Si riparte
 * dal default corretto: identità, poi l'utente calibra dalla schermata Touch. */
static void migrate_from_v8(const rv_settings_v8_t *old, rv_settings_t *out)
{
    settings_defaults(out);
    memcpy(out->tz, old->tz, sizeof(out->tz));
    memcpy(out->wifi_ssid, old->wifi_ssid, sizeof(out->wifi_ssid));
    memcpy(out->wifi_pass, old->wifi_pass, sizeof(out->wifi_pass));
    out->bright_day = old->bright_day;
    out->bright_night = old->bright_night;
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        out->night_start_min[i] = old->night_start_min[i];
        out->night_end_min[i] = old->night_end_min[i];
    }
    out->auto_brightness = old->auto_brightness;
    out->volume = old->volume;
    out->snooze_minutes = old->snooze_minutes;
    out->presence_enabled = old->presence_enabled;
    out->presence_timeout_s = old->presence_timeout_s;
    out->temp_corr_min_dc = old->temp_corr_min_dc;
    out->temp_corr_max_dc = old->temp_corr_max_dc;
    out->knock_thr_cg = old->knock_thr_cg;
    out->auto_off_night = old->auto_off_night;
    /* touch_flags resta al default di config (settings_defaults): e' li' che si
     * sceglie la mappatura corretta per questo pannello. */
    settings_sanitize(out);
}

/* Copia tollerante: i blob delle versioni precedenti possono avere lunghezza
 * diversa (campi aggiunti, padding): si copia il minimo e si azzera il resto.
 * Un confronto rigido sulla lunghezza faceva scattare il "default" perdendo le
 * impostazioni dell'utente al primo cambio di schema. */
#define LOAD_LEGACY(type, migrate_fn)                       \
    do {                                                    \
        type old;                                           \
        memset(&old, 0, sizeof(old));                       \
        memcpy(&old, raw, (len < sizeof(old)) ? len : sizeof(old)); \
        ESP_LOGI(TAG, "migrazione impostazioni v%u -> v%d (blob %u byte, atteso %u)", \
                 (unsigned)version, RV_SCHEMA_VERSION, (unsigned)len, (unsigned)sizeof(old)); \
        migrate_fn(&old, out);                              \
        (void)rv_settings_save(out);                        \
        return ESP_OK;                                      \
    } while (0)

/* Migrazione v13 -> v14: tempi della sveglia ai default. */
static void migrate_from_v13(const rv_settings_v13_t *old, rv_settings_t *out)
{
    settings_defaults(out);
    memcpy(out->tz, old->tz, sizeof(out->tz));
    memcpy(out->wifi_ssid, old->wifi_ssid, sizeof(out->wifi_ssid));
    memcpy(out->wifi_pass, old->wifi_pass, sizeof(out->wifi_pass));
    out->bright_day = old->bright_day;
    out->bright_night = old->bright_night;
    for (int i = 0; i < RV_NIGHT_DAYS; i++) {
        out->night_start_min[i] = old->night_start_min[i];
        out->night_end_min[i] = old->night_end_min[i];
    }
    out->auto_brightness = old->auto_brightness;
    out->volume = old->volume;
    out->snooze_minutes = old->snooze_minutes;
    out->presence_enabled = old->presence_enabled;
    out->presence_timeout_s = old->presence_timeout_s;
    out->temp_corr_min_dc = old->temp_corr_min_dc;
    out->temp_corr_max_dc = old->temp_corr_max_dc;
    out->touch_flags = old->touch_flags;
    out->knock_thr_cg = old->knock_thr_cg;
    out->auto_off_night = old->auto_off_night;
    settings_sanitize(out);
}

static esp_err_t settings_load_from_nvs(rv_settings_t *out)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_ERR_NOT_FOUND;
    if (err != ESP_OK) return err;

    size_t len = 0;
    err = nvs_get_blob(h, NVS_KEY, NULL, &len);
    if (err == ESP_OK && len >= 4 && len <= sizeof(rv_settings_t) + 64) {
        uint8_t raw[sizeof(rv_settings_t) + 64];
        size_t got = len;
        err = nvs_get_blob(h, NVS_KEY, raw, &got);
        if (err == ESP_OK) {
            len = got;
            uint32_t version = 0;
            memcpy(&version, raw, sizeof(version));

            if (version == RV_SCHEMA_VERSION) {
                memset(out, 0, sizeof(*out));
                memcpy(out, raw, (len < sizeof(*out)) ? len : sizeof(*out));
                nvs_close(h);
                return ESP_OK;
            }
            if (version == 13) {
                rv_settings_v13_t old;
                memset(&old, 0, sizeof(old));
                memcpy(&old, raw, (len < sizeof(old)) ? len : sizeof(old));
                (void)migrate_from_v13(&old, out);
                (void)rv_settings_save(out);
                nvs_close(h);
                return ESP_OK;
            }
            if (version >= 8) { /* v8..v11: si riallineano i flag touch al default */
                rv_settings_v8_t old;
                memset(&old, 0, sizeof(old));
                memcpy(&old, raw, (len < sizeof(old)) ? len : sizeof(old));
                (void)migrate_from_v8(&old, out);
                (void)rv_settings_save(out);
                nvs_close(h);
                return ESP_OK;
            }
            /* versioni piu' vecchie: si tengono i campi comuni e si riparte dai
             * default per il resto (la migrazione e' gia' avvenuta nei formati
             * precedenti, qui basta non perdere la configurazione Wi-Fi/tarature) */
            if (version >= 5) {
                LOAD_LEGACY(rv_settings_v8_t, migrate_from_v8);
            }
            ESP_LOGW(TAG, "schema_version %u sconosciuta: default", (unsigned)version);
        }
    }
    nvs_close(h);
    return ESP_ERR_INVALID_VERSION;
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
            char night[32];
            rv_settings_night_summary(&s_cfg, night, sizeof(night));
            ESP_LOGI(TAG, "impostazioni da NVS: schema v%u, bright %u/%u %%, vol %u, notte %s, corrT %+.1f/%+.1f °C",
                     (unsigned)loaded.schema_version, loaded.bright_day, loaded.bright_night, loaded.volume, night,
                     (double)loaded.temp_corr_min_dc / 10.0, (double)loaded.temp_corr_max_dc / 10.0);
            return ESP_OK;
        }
        ESP_LOGW(TAG, "impostazioni invalide in NVS: ripristino default");
    } else if (err != ESP_ERR_NOT_FOUND) {
        ESP_LOGW(TAG, "load NVS fallito (%s): default in RAM", esp_err_to_name(err));
    }

    settings_defaults(&s_cfg);
    ESP_LOGI(TAG, "impostazioni di default: bright %u/%u %%, vol %u, notte 22:00-08:00", s_cfg.bright_day,
             s_cfg.bright_night, s_cfg.volume);
    rv_settings_t d = s_cfg;
    (void)rv_settings_save(&d);
    return ESP_OK;
}

int8_t rv_settings_temp_corr_at(const rv_settings_t *s, int brightness)
{
    if (!s) return 0;
    if (brightness < 0) brightness = 0;
    if (brightness > 100) brightness = 100;
    int delta = (int)s->temp_corr_max_dc - (int)s->temp_corr_min_dc;
    return (int8_t)((int)s->temp_corr_min_dc + (delta * brightness) / 100);
}

esp_err_t rv_settings_set_auto_off_night(bool enable)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_cfg.auto_off_night = enable;
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t rv_settings_set_brightness(bool night, uint8_t percent)
{
    if (percent < 1) percent = 1;
    if (percent > 100) percent = 100;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (night) s_cfg.bright_night = percent;
    else s_cfg.bright_day = percent;
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t rv_settings_set_temp_corr_min(int8_t dc)
{
    if (dc < -100) dc = -100;
    if (dc > 100) dc = 100;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_cfg.temp_corr_min_dc = dc;
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t rv_settings_set_temp_corr_max(int8_t dc)
{
    if (dc < -100) dc = -100;
    if (dc > 100) dc = 100;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_cfg.temp_corr_max_dc = dc;
    xSemaphoreGive(s_lock);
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

bool rv_settings_in_night_window(const rv_settings_t *s, int weekday, uint16_t minutes_of_day)
{
    if (!s) return false;
    return rv_night_contains(s->night_start_min, s->night_end_min, weekday, minutes_of_day);
}

void rv_settings_night_summary(const rv_settings_t *s, char *buf, size_t len)
{
    if (!buf || len == 0) return;
    buf[0] = '\0';
    if (!s) return;

    bool uniform = true;
    for (int i = 1; i < RV_NIGHT_DAYS; i++) {
        if (s->night_start_min[i] != s->night_start_min[0] || s->night_end_min[i] != s->night_end_min[0]) {
            uniform = false;
            break;
        }
    }
    if (!uniform) {
        snprintf(buf, len, "variabile");
        return;
    }
    snprintf(buf, len, "%02u:%02u-%02u:%02u", (unsigned)(s->night_start_min[0] / 60),
             (unsigned)(s->night_start_min[0] % 60), (unsigned)(s->night_end_min[0] / 60),
             (unsigned)(s->night_end_min[0] % 60));
}

void rv_settings_set_listener(rv_settings_listener_t cb)
{
    s_listener = cb;
}
