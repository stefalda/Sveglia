#pragma once
/*
 * UI LVGL (240x320, tema scuro).
 *
 * Regole:
 *  - tutte le chiamate LVGL avvengono nel task proprietario creato dal BSP
 *    (esp_lv_adapter) oppure sotto `bsp_display_lock()`;
 *  - le schermate leggono lo stato tramite i servizi (clock, alarm, sensors,
 *    net) dentro un lv_timer, mai da altri task;
 *  - nessuna schermata blocca lo scheduler delle sveglie.
 */
#include "esp_err.h"

/** Crea tema e schermate. Va chiamata prima di `bsp_display_show()`. */
esp_err_t rv_ui_init(void);

/** Vai alla schermata orologio (usata anche dopo Stop di una sveglia). */
void rv_ui_show_home(void);
