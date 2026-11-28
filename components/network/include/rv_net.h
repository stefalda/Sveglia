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

/** Aggiorna le credenziali (le persiste) e forza la riconnessione. */
esp_err_t rv_net_set_credentials(const char *ssid, const char *pass);

/** IP corrente in forma testuale ("" se assente). */
const char *rv_net_ip_str(void);

/** True se ci sono credenziali salvate. */
bool rv_net_has_credentials(void);

/** Forza un nuovo tentativo di connessione (usato dalla UI). */
esp_err_t rv_net_reconnect(void);

#define RV_NET_SCAN_MAX 16

typedef struct {
    char ssid[33];
    int8_t rssi;
    uint8_t channel;
    uint8_t authmode;
} rv_net_ap_t;

/**
 * Scansione bloccante (2-4 s): NON chiamare dal task LVGL, usare un task dedicato.
 * Ritorna il numero di reti scritte in `out`.
 */
int rv_net_scan(rv_net_ap_t *out, int max);
