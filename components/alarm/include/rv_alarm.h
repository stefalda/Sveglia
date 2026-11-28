#pragma once
/*
 * Servizio sveglie: CRUD, persistenza NVS, scheduler, snooze/stop, audio.
 * Non dipende da LVGL: la UI legge lo stato con `rv_alarm_get_state`.
 */
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "esp_err.h"
#include "rv_alarm_core.h"

typedef struct {
    bool ringing;        /* audio attivo ora */
    uint32_t ringing_id;
    bool snoozed;        /* in attesa di riattivazione */
    time_t snooze_until;
    bool has_next;       /* esiste una prossima occorrenza */
    uint32_t next_id;
    time_t next_at;
} rv_alarm_state_t;

/** Carica le sveglie da NVS e avvia il task scheduler (1 Hz). */
esp_err_t rv_alarm_init(void);

int rv_alarm_count(void);
/** Copia fino a `max` sveglie; ritorna quante ne ha scritte. */
int rv_alarm_list(rv_alarm_cfg_t *out, int max);
bool rv_alarm_get(uint32_t id, rv_alarm_cfg_t *out);

/** Inserisce o aggiorna. `id == 0` crea una nuova sveglia (id assegnato). */
esp_err_t rv_alarm_upsert(const rv_alarm_cfg_t *cfg, uint32_t *assigned_id);
esp_err_t rv_alarm_delete(uint32_t id);
esp_err_t rv_alarm_set_enabled(uint32_t id, bool enabled);

void rv_alarm_get_state(rv_alarm_state_t *out);
time_t rv_alarm_next_at(void);

/** Rimanda l'allarme in corso di `snooze_minutes`. */
esp_err_t rv_alarm_snooze(void);
/** Termina l'occorrenza corrente senza disabilitare le ripetizioni. */
esp_err_t rv_alarm_stop(void);
