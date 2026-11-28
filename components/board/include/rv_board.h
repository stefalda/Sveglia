#pragma once
/*
 * Board: unico punto di inizializzazione hardware e di controllo della
 * retroilluminazione. Il resto del firmware non parla mai direttamente con
 * il CH32V003 o con il BSP per la luminosità.
 */
#include <stdbool.h>
#include <stdint.h>

#include "bsp/board.h"
#include "esp_err.h"

/** Inizializza bus, expander, display+touch (LVGL), audio, RTC, sensori, Wi-Fi driver. */
esp_err_t rv_board_init(void);

/** Esito dei singoli inizializzatori del BSP (diagnostica/post-mortem). */
const bsp_init_status_t *rv_board_status(void);

/** Avvia il task che applica la luminosità (fascia notte, presenza, lux) con rampa. */
esp_err_t rv_board_brightness_start(void);

/** Applica subito una luminosità 1..100 % (override manuale, usato dalla UI). */
esp_err_t rv_board_brightness_set(int percent);

/** Luminosità attualmente applicata, 0 se non ancora applicata. */
int rv_board_brightness_get(void);

/** True se la fascia notturna configurata è attiva in questo momento. */
bool rv_board_night_mode_active(void);

/** Tensione batteria in volt (0 se non disponibile). */
float rv_board_battery_voltage(void);

bool rv_board_button_pressed(void);

/** Contatore di pressioni del tasto BOOT (debounce nel BSP). */
uint32_t rv_board_button_press_count(void);
