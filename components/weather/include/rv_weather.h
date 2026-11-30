#pragma once
/*
 * Meteo con Open-Meteo (https://open-meteo.com): gratuito, **senza API key**,
 * quindi non serve gestire credenziali. Richiede TLS → mbedTLS alloca in PSRAM
 * (CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC).
 *
 * L'ultimo dato valido è cache in RAM e in NVS: dopo un riavvio senza rete la
 * schermata mostra il dato precedente con l'orario del suo aggiornamento.
 */
#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/** Giorni di previsione scaricati (0 = oggi). */
#define RV_WEATHER_DAYS 4

typedef struct {
    int8_t code;    /* codice WMO della giornata */
    float tmin_c;   /* minima */
    float tmax_c;   /* massima */
} rv_weather_day_t;

typedef struct {
    bool valid;           /* esiste un dato (anche vecchio) */
    float temp_c;         /* temperatura esterna attuale */
    int8_t code;          /* codice WMO (0 = sereno, 3 = coperto, 61 = pioggia...) */
    float tmin_c;         /* minima di oggi */
    float tmax_c;         /* massima di oggi */
    uint32_t updated;     /* epoch dell'ultimo aggiornamento riuscito */
    uint8_t city;         /* indice della città usata */
    rv_weather_day_t day[RV_WEATHER_DAYS]; /* day[0] = oggi */
} rv_weather_t;

/** Città disponibili (tabella statica, indice = posizione). */
int rv_weather_city_count(void);
const char *rv_weather_city_name(int idx);

/** Avvia il task di aggiornamento (attende la rete, poi ogni N minuti). */
esp_err_t rv_weather_init(void);

/** Snapshot thread-safe; false se non c'è mai stato un dato valido. */
bool rv_weather_get(rv_weather_t *out);

/** Forza un aggiornamento adesso (non bloccante: sveglia il task). */
void rv_weather_refresh_now(void);

/** Testo breve della condizione per un codice WMO (per la UI). */
const char *rv_weather_code_text(int code);

/** Colore suggerito per l'icona (0xRRGGBB) in base al codice WMO: sole giallo,
 *  pioggia azzurra, neve biancastra, nuvole grigie. */
uint32_t rv_weather_code_color(int code);

/** Simbolo icona (codepoint) per un codice WMO. */
const char *rv_weather_code_symbol(int code);
