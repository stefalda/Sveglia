#pragma once
/*
 * Rilevamento di colpi sul piano d'appoggio tramite l'accelerometro QMI8658.
 *
 * Perché non il microfono: un colpo sul comodino e un colpo di basso dagli
 * altoparlanti sono, per il microfono, lo stesso fenomeno (urto a bassa
 * frequenza nell'aria). L'accelerometro è solidale col case: sente la vibrazione
 * meccanica del tavolo e NON la pressione sonora. Misure: con il microfono 8
 * false attivazioni in 90 s con musica; con l'IMU la musica non produce nulla.
 *
 * Il gesto ha la stessa semantica del touch:
 *   1 colpo  -> acceso 10 s (applicato dopo la finestra del doppio)
 *   2 colpi  -> sempre acceso <-> spento
 */
#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef void (*rv_knock_cb_t)(int knocks);

/** Avvia il task di polling dell'accelerometro (~100 Hz). IMU già inizializzato dal BSP. */
esp_err_t rv_knock_init(void);

void rv_knock_set_cb(rv_knock_cb_t cb);

/** Deviazione dell'ultimo colpo rilevato e fondo di riferimento (per diagnostica). */
void rv_knock_last_event(float *deviation, float *baseline);

/** Picco di deviazione (g) dall'ultima chiamata: serve alla taratura della
 *  soglia (la UI lo legge ~2 volte al secondo e lo mostra). */
float rv_knock_peak_take(void);
