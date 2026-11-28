#pragma once
/*
 * Rilevamento presenza (LD2410C su UART).
 *
 * MVP: modulo non ancora collegato -> stub che riporta sempre "assente".
 * L'interfaccia è già quella definitiva, così UI e gestione luminosità non
 * cambiano quando il radar verrà aggiunto (Fase 4).
 */
#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

esp_err_t rv_presence_init(void);

/** True se è rilevata presenza (anche da fermo). */
bool rv_presence_detected(void);

/** Secondi dall'ultima presenza rilevata, UINT32_MAX se mai. */
uint32_t rv_presence_last_seen_s(void);

/** True se il driver radar è attivo e comunica. */
bool rv_presence_available(void);
