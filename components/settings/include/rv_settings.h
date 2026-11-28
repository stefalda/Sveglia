#pragma once
/*
 * Impostazioni globali della radiosveglia, persistite in NVS.
 *
 * Regole:
 *  - `schema_version` è la prima cosa validata al load; dati corrotti o di
 *    versione sconosciuta vengono scartati e si ripristinano i default.
 *  - Ogni campo ha un range documentato e viene sanificato in `rv_settings_save`.
 *  - I valori letti con `rv_settings_ptr` sono read-only per il chiamante.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define RV_SCHEMA_VERSION 1
#define RV_TZ_LEN 48
#define RV_SSID_LEN 32
#define RV_PASS_LEN 64

/* Default utilizzati al primo boot o dopo factory reset. */
#define RV_DEFAULT_TZ "CET-1CEST,M3.5.0,M10.5.0/3" /* Europe/Rome con DST */
#define RV_DEFAULT_BRIGHT_DAY 60
#define RV_DEFAULT_BRIGHT_NIGHT 3
#define RV_DEFAULT_NIGHT_START_MIN (22 * 60 + 30)
#define RV_DEFAULT_NIGHT_END_MIN (7 * 60)
#define RV_DEFAULT_VOLUME 70
#define RV_DEFAULT_SNOOZE_MIN 5
#define RV_DEFAULT_PRESENCE_TIMEOUT_S 120

typedef struct {
    uint32_t schema_version;

    char tz[RV_TZ_LEN];              /* regola POSIX, default Europe/Rome */
    char wifi_ssid[RV_SSID_LEN + 1];
    char wifi_pass[RV_PASS_LEN + 1];

    uint8_t bright_day;              /* 1..100 % */
    uint8_t bright_night;            /* 1..100 % */
    uint16_t night_start_min;        /* minuti da mezzanotte */
    uint16_t night_end_min;          /* minuti da mezzanotte */
    bool auto_brightness;            /* usa il BH1750 se disponibile */

    uint8_t volume;                  /* 0..100 */
    uint8_t snooze_minutes;          /* 1..30 */

    bool presence_enabled;           /* radar LD2410C */
    uint16_t presence_timeout_s;     /* 10..3600 */
} rv_settings_t;

/** Carica le impostazioni da NVS (default se assenti o invalide). Da chiamare dopo l'init NVS del BSP. */
esp_err_t rv_settings_init(void);

/** Copia thread-safe dello snapshot corrente. */
void rv_settings_get(rv_settings_t *out);
/** Puntatore allo snapshot interno: sola lettura, valido fino al prossimo save. */
const rv_settings_t *rv_settings_ptr(void);

/** Valida, sanifica, persiste e notifica. */
esp_err_t rv_settings_save(const rv_settings_t *s);
/** Ripristina i default e li persiste. */
esp_err_t rv_settings_factory_reset(void);

/** True se `minutes_of_day` cade nella fascia notturna configurata. */
bool rv_settings_in_night_window(const rv_settings_t *s, uint16_t minutes_of_day);

/** Listener invocato dopo ogni save (dal task chiamante). */
typedef void (*rv_settings_listener_t)(void);
void rv_settings_set_listener(rv_settings_listener_t cb);

/** Ritorna un errore se il campo non rispetta i range documentati. */
esp_err_t rv_settings_validate(const rv_settings_t *s);
