#pragma once
/*
 * Board: unico punto di inizializzazione hardware, controllo della
 * retroilluminazione e stato di accensione dello schermo.
 */
#include <stdbool.h>
#include <stdint.h>

#include "bsp/board.h"
#include "esp_err.h"

/** Stato di accensione dello schermo (retroilluminazione). */
typedef enum {
    RV_DISPLAY_OFF = 0,   /* retroilluminazione spenta, pannello e touch attivi */
    RV_DISPLAY_TIMED = 1, /* accesa per un timeout, poi torna OFF */
    RV_DISPLAY_ALWAYS = 2 /* sempre accesa */
} rv_display_mode_t;

#define RV_DISPLAY_TAP_SECONDS 10
#define RV_DISPLAY_ALARM_SECONDS 120

/** Inizializza bus, expander, display+touch (LVGL), audio, RTC, sensori, Wi-Fi driver. */
esp_err_t rv_board_init(void);

/** Esito dei singoli inizializzatori del BSP (diagnostica/post-mortem). */
const bsp_init_status_t *rv_board_status(void);

/** Impulso di reset sul controller touch (EXIO0). */
esp_err_t rv_board_touch_reset(void);

/** Applica la rotazione di 180 gradi (pannello + touch) secondo le impostazioni. */
esp_err_t rv_board_apply_screen_flip(void);

/** Applica al touch la mappatura fissa definita nel build (Kconfig) + eventuale flip. */
esp_err_t rv_board_apply_touch_flags(void);

/** Pre-imposta la luminosità prima di `bsp_display_show()` (evita il lampo a 100%). */
esp_err_t rv_board_brightness_prepare(void);

/** Avvia il task che applica la luminosità e gestisce lo stato dello schermo. */
esp_err_t rv_board_brightness_start(void);

/** Applica subito una luminosità 1..100 % (override manuale, usato dalla UI). */
esp_err_t rv_board_brightness_set(int percent);

/** Luminosità attualmente applicata, 0 se schermo spento. */
int rv_board_brightness_get(void);

/** True se la fascia notturna configurata è attiva in questo momento. */
bool rv_board_night_mode_active(void);

/* ---------------------------------------------------------------- schermo */

/** Tocco singolo: OFF -> acceso 10 s; TIMED -> rinnova; ALWAYS -> nessun effetto. */
void rv_display_tap(void);

/** Doppio tocco: OFF/TIMED -> sempre acceso; ALWAYS -> spento. */
void rv_display_double_tap(void);

/** Accende per `seconds` secondi (usato dalla sveglia attiva). */
void rv_display_wake(uint32_t seconds);

/** True se la retroilluminazione è accesa. */
bool rv_display_is_on(void);

rv_display_mode_t rv_display_mode(void);

/** Tensione batteria in volt (0 se non disponibile). */
float rv_board_battery_voltage(void);

bool rv_board_button_pressed(void);

/** Contatore di pressioni del tasto BOOT (debounce nel BSP). */
uint32_t rv_board_button_press_count(void);
