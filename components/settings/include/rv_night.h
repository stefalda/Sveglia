#pragma once
/*
 * Logica pura della fascia notturna (nessuna dipendenza ESP-IDF, testabile su host).
 *
 * Modello: la fascia notte è definita **per giorno della settimana** (0 = lunedì).
 * Per ogni giorno `d` si intende la notte che inizia la sera di `d` alle `start[d]`
 * e termina la mattina seguente alle `end[d]`.
 *
 *  - se end[d] > start[d]  -> finestra nello stesso giorno: [start, end)
 *  - se end[d] < start[d]  -> finestra a cavallo della mezzanotte: sera di d + mattina di d+1
 *  - se end[d] == start[d] -> nessuna fascia notte per quel giorno
 *
 * La coda mattutina appartiene quindi al giorno precedente: è ciò che permette di
 * avere, per esempio, venerdì 23:00–09:00 e lunedì 22:00–07:00 senza ambiguità.
 */
#include <stdbool.h>
#include <stdint.h>

#define RV_NIGHT_DAYS 7

/** True se (weekday, minuto del giorno) cade nella fascia notte. */
bool rv_night_contains(const uint16_t *start, const uint16_t *end, int weekday, uint16_t minute_of_day);

/** Normalizza un minuto del giorno in [0, 1439]. */
uint16_t rv_night_clamp_minute(int minute_of_day);
