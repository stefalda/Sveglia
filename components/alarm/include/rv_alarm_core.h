#pragma once
/*
 * Logica pura dello scheduler sveglie: nessuna dipendenza da ESP-IDF,
 * testabile su host (vedi test_host/).
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#define RV_ALARM_MAX 8
#define RV_ALARM_DAYS 7
#define RV_ALARM_STALE_S 120 /* tolleranza: oltre, l'occorrenza è scaduta */

/** Modalità di ripetizione. */
typedef enum {
    RV_ALARM_REPEAT_WEEKLY = 0, /* giorni selezionati, ripete ogni settimana */
    RV_ALARM_REPEAT_ONCE = 1,   /* una sola volta, alla prossima occorrenza di hh:mm */
} rv_alarm_repeat_t;

typedef struct {
    uint32_t id;
    uint8_t hour;          /* 0..23 */
    uint8_t minute;        /* 0..59 */
    uint8_t weekday_mask;  /* bit0 = lunedì ... bit6 = domenica (ignorato se ONCE) */
    uint8_t repeat_mode;   /* rv_alarm_repeat_t */
    bool enabled;
    uint8_t volume;        /* 0..100 */
    uint8_t tone_id;       /* 0..3 */
    uint8_t snooze_minutes;/* 1..30 */
} rv_alarm_cfg_t;

/** True se i campi sono nei range ammessi (mask obbligatoria solo se WEEKLY). */
bool rv_alarm_cfg_valid(const rv_alarm_cfg_t *a);

/** Indice giorno 0 = lunedì ... 6 = domenica a partire da un tm locale. */
int rv_alarm_weekday_index(const struct tm *local);

/** True se il giorno `idx` (0 = lunedì) è selezionato. */
bool rv_alarm_weekday_selected(const rv_alarm_cfg_t *a, int idx);

/**
 * Prima occorrenza strettamente successiva a `now` (epoch), o 0 se nessuna.
 * Usa il calendario locale (mktime), quindi gestisce mezzanotte e ora legale.
 * Per RV_ALARM_REPEAT_ONCE restituisce la prossima volta che sono hh:mm,
 * oggi o domani, indipendentemente dalla maschera dei giorni.
 */
time_t rv_alarm_next_occurrence(const rv_alarm_cfg_t *a, time_t now);

/**
 * Un'occorrenza è "buona" solo se siamo vicini all'orario previsto: oltre
 * `tolerance_s` di ritardo si considera scaduta (salto d'ora, NTP, abilitazione
 * con ora già passata) e non va suonata.
 */
bool rv_alarm_occurrence_fresh(time_t next, time_t now, uint32_t tolerance_s);

/** Testo breve dei giorni selezionati ("Lun-Ven", "Una tantum", ...). */
void rv_alarm_days_label(const rv_alarm_cfg_t *a, char *buf, size_t len);
