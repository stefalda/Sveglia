#pragma once
/*
 * Sensori ambientali: SHTC3 onboard (obbligatorio) e BH1750 esterno (opzionale).
 * Le letture avvengono in un task dedicato: gli errori non bloccano la UI,
 * l'ultimo valore valido resta esposto con un flag di validità.
 */
#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef struct {
    bool env_valid;
    float temperature_c;
    float humidity_pct;
    bool lux_valid;
    float lux;
    /* Temperatura della die dell'IMU: serve a stimare l'autoriscaldamento
     * della scheda e quindi a calibrare l'offset del SHTC3. */
    bool imu_temp_valid;
    float imu_temp_c;
} rv_sensors_t;

esp_err_t rv_sensors_init(void);

/** Snapshot thread-safe dell'ultimo valore valido. */
void rv_sensors_get(rv_sensors_t *out);

/** True se il BH1750 ha risposto almeno una volta. */
bool rv_sensors_has_lux(void);
