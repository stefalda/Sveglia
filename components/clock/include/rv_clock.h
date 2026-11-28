#pragma once
/*
 * Servizio orologio.
 *
 * Responsabilità: fuso orario, ora locale, bootstrap dell'ora dall'RTC
 * (PCF85063A), riallineamento dell'RTC dopo la sincronizzazione NTP.
 * Non gestisce né Wi-Fi né UI: la rete chiama `rv_clock_mark_ntp_synced()`.
 */
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "esp_err.h"

/** Applica il fuso dalle impostazioni, legge l'RTC e avvia il task di riallineamento. */
esp_err_t rv_clock_init(void);

/** Applica una regola POSIX TZ (es. "CET-1CEST,M3.5.0,M10.5.0/3"). */
void rv_clock_apply_timezone(const char *tz);

/** Ora corrente (epoch). */
time_t rv_clock_now(void);

/** Ora locale thread-safe; false se l'ora non è ancora attendibile. */
bool rv_clock_get_tm(struct tm *out);

/** L'ora di sistema è plausibile (>= 2024-01-01)? */
bool rv_clock_time_valid(void);

/** L'ora è stata sincronizzata via NTP in questa sessione? */
bool rv_clock_ntp_synced(void);

/** Da chiamare quando SNTP ha aggiornato l'ora: marca synced e scrive l'RTC. */
void rv_clock_mark_ntp_synced(void);

/** Imposta l'ora di sistema; con write_rtc=true la persiste sul PCF85063A. */
esp_err_t rv_clock_set_epoch(time_t epoch, bool write_rtc);

/** Copia sistema -> RTC se l'ora è valida. */
esp_err_t rv_clock_sync_rtc(void);

/** True se l'RTC onboard ha risposto con una data plausibile. */
bool rv_clock_rtc_valid(void);
