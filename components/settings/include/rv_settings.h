#pragma once
/*
 * Impostazioni globali della radiosveglia, persistite in NVS.
 *
 * Regole:
 *  - `schema_version` è la prima cosa validata al load; i blob di versioni
 *    precedenti vengono migrati, quelli corrotti scartati con ripristino dei default.
 *  - Ogni campo ha un range documentato e viene sanificato in `rv_settings_save`.
 *  - I valori letti con `rv_settings_ptr` sono read-only per il chiamante.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "rv_night.h"

#define RV_SCHEMA_VERSION 14
#define RV_TZ_LEN 48
#define RV_SSID_LEN 32
#define RV_PASS_LEN 64

/* Default utilizzati al primo boot o dopo factory reset. */
#define RV_DEFAULT_TZ "CET-1CEST,M3.5.0,M10.5.0/3" /* Europe/Rome con DST */
#define RV_DEFAULT_BRIGHT_DAY 60
#define RV_DEFAULT_BRIGHT_NIGHT 3
#define RV_DEFAULT_NIGHT_START_MIN (22 * 60) /* 22:00 */
#define RV_DEFAULT_NIGHT_END_MIN (8 * 60)    /* 08:00 */
#define RV_DEFAULT_VOLUME 70
#define RV_DEFAULT_SNOOZE_MIN 5
#define RV_DEFAULT_PRESENCE_TIMEOUT_S 120
#define RV_DEFAULT_RING_TIMEOUT_S 60
#define RV_DEFAULT_RETRY_DELAY_S 300

typedef struct {
    uint32_t schema_version;

    char tz[RV_TZ_LEN];              /* regola POSIX, default Europe/Rome */
    char wifi_ssid[RV_SSID_LEN + 1];
    char wifi_pass[RV_PASS_LEN + 1];

    uint8_t bright_day;              /* 1..100 % */
    uint8_t bright_night;            /* 1..100 % */

    /* Fascia notte per giorno: indice 0 = lunedì ... 6 = domenica.
     * La notte di `d` va da start[d] alla mattina di `d+1` alle end[d]. */
    uint16_t night_start_min[RV_NIGHT_DAYS];
    uint16_t night_end_min[RV_NIGHT_DAYS];

    bool auto_brightness;            /* usa il BH1750 se disponibile */

    uint8_t volume;                  /* 0..100 */
    uint8_t snooze_minutes;          /* 1..30 */

    bool presence_enabled;           /* radar LD2410C */
    uint16_t presence_timeout_s;     /* 10..3600 */

    /* Correzione della temperatura SHTC3, in decimi di °C (-100..+100).
     * Si misurano due punti con un termometro e si interpolano:
     *   min = correzione a luminosità 0 %   max = correzione al 100 %
     *   corretta = grezza + min + (max - min) * luminosità/100 */
    int8_t temp_corr_min_dc;
    int8_t temp_corr_max_dc;

    /* Soglia dei gesti da colpo (accelerometro), in centesimi di g.
     * Dipende dall'accoppiamento meccanico: va tarata con l'enclosure montata.
     * 0 = gesti disattivati. */
    uint16_t knock_thr_cg; /* DEPRECATO: in centesimi di g, sostituito da knock_thr_mg */
    uint16_t knock_thr_mg; /* soglia colpi in MILLI-g (0 = gesti disattivati) */

    /* Di notte lo schermo resta spento (si accende al tocco per 10 s); di giorno
     * resta sempre acceso. È lo stato di partenza, non un vincolo: il doppio tocco
     * può sempre forzare. */
    bool auto_off_night;

    /* Comportamento se nessuno interagisce: per quanti secondi suona e dopo
     * quanto riprova (una sola volta) prima di fermarsi. */
    uint16_t ring_timeout_s; /* 20..300 */
    uint16_t retry_delay_s;  /* 60..1800 */

    /* Ruota lo schermo di 180 gradi (utile se l'enclosure va appoggiata
     * nell'altro verso). Si applica a pannello e touch a runtime. */
    bool screen_flip;

    /* Limite di sicurezza del volume e durata della rampa della sveglia. */
    uint8_t vol_max;    /* 10..100 */
    uint8_t ramp_s;     /* 0..60 secondi */

    /* Meteo (Open-Meteo, nessuna API key): città da una tabella di preset. */
    bool weather_enabled;
    uint8_t weather_city;      /* indice nella tabella delle città */
    uint16_t weather_refresh_min; /* 15..180 */

    /* Mappatura del touch (bit0 swap_xy, bit1 mirror_x, bit2 mirror_y).
     * Regolabile dalla schermata "Touch" senza riflashare. */
    uint8_t touch_flags;

} rv_settings_t;

/** Carica le impostazioni da NVS (migrando/ripristinando se necessario). */
esp_err_t rv_settings_init(void);

/** Copia thread-safe dello snapshot corrente. */
void rv_settings_get(rv_settings_t *out);
/** Puntatore allo snapshot interno: sola lettura, valido fino al prossimo save. */
const rv_settings_t *rv_settings_ptr(void);

/** Valida, sanifica, persiste e notifica. */
esp_err_t rv_settings_save(const rv_settings_t *s);
/** Ripristina i default e li persiste. */
esp_err_t rv_settings_factory_reset(void);

/**
 * True se l'ora locale (`weekday`: 0 = lunedì, `minutes_of_day`: 0..1439)
 * cade nella fascia notturna configurata per quel giorno.
 */
bool rv_settings_in_night_window(const rv_settings_t *s, int weekday, uint16_t minutes_of_day);

/** Solo se tutte le sere hanno la stessa fascia: scrive "22:00-08:00"; altrimenti "variabile". */
void rv_settings_night_summary(const rv_settings_t *s, char *buf, size_t len);

/** Listener invocato dopo ogni save (dal task chiamante). */
typedef void (*rv_settings_listener_t)(void);
void rv_settings_set_listener(rv_settings_listener_t cb);

/** Aggiorna in RAM la correzione a luminosità minima / massima (nessuna scrittura NVS).
 *  Il chiamante persiste con `rv_settings_save`. */
/** Aggiorna in RAM la luminosità giorno/notte (il chiamante persiste). */
esp_err_t rv_settings_set_brightness(bool night, uint8_t percent);
esp_err_t rv_settings_set_auto_off_night(bool enable);
esp_err_t rv_settings_set_screen_flip(bool enable);

esp_err_t rv_settings_set_temp_corr_min(int8_t dc);
esp_err_t rv_settings_set_temp_corr_max(int8_t dc);

/** Correzione applicata a una data luminosità (%), in decimi di °C. */
int8_t rv_settings_temp_corr_at(const rv_settings_t *s, int brightness);

/** Ritorna un errore se il campo non rispetta i range documentati. */
esp_err_t rv_settings_validate(const rv_settings_t *s);
