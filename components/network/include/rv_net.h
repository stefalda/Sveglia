#pragma once
/*
 * Rete: Wi-Fi STA con riconnessione a backoff e sincronizzazione SNTP.
 * Il dispositivo resta pienamente utilizzabile senza rete: qui non si blocca
 * mai il chiamante e l'assenza di IP è uno stato normale, non un errore.
 */
#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

esp_err_t rv_net_init(void);

/** True se c'è un IP valido. */
bool rv_net_connected(void);

/** RSSI in dBm, 0 se disconnesso. */
int8_t rv_net_rssi(void);

/** Aggiorna le credenziali e forza la riconnessione (persistite a cura del chiamante). */
esp_err_t rv_net_set_credentials(const char *ssid, const char *pass);
