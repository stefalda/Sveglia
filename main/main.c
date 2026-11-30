/*
 * Radiosveglia DIY — ESP32-C5-Touch-LCD-2.8
 *
 * Ordine di inizializzazione (dipendenze esplicite):
 *   board (BSP: bus, display+LVGL, audio, RTC, sensori, Wi-Fi driver)
 *   -> settings (NVS) -> clock (TZ + RTC) -> audio -> sensors
 *   -> alarm (scheduler) -> ui (schermate) -> display show -> luminosità -> rete
 */
#include <stdbool.h>

#include "bsp/esp-bsp.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "rv_alarm.h"
#include "rv_audio.h"
#include "rv_board.h"
#include "rv_clock.h"
#include "rv_net.h"
#include "rv_presence.h"
#include "rv_sensors.h"
#include "rv_settings.h"
#include "rv_ui.h"
#include "rv_weather.h"
#include "sdkconfig.h"

static const char *TAG = "app";

void app_main(void)
{
    const esp_app_desc_t *desc = esp_app_get_description();
    ESP_LOGI(TAG, "Radiosveglia %s (ESP-IDF %s)", desc->version, desc->idf_ver);

    /* 1. Hardware: tutto ciò che è opzionale registra lo stato, non blocca il boot. */
    esp_err_t err = rv_board_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "inizializzazione board fallita: %s", esp_err_to_name(err));
        return;
    }

    /* 2. Configurazione persistente. */
    ESP_ERROR_CHECK(rv_settings_init());

    /* 2b. Orientamento (rotazione 180 se attiva) e mappatura touch. */
    (void)rv_board_apply_screen_flip();

    /* 3. Ora: fuso, RTC, riallineamento periodico. */
    ESP_ERROR_CHECK(rv_clock_init());

    /* 4. Audio (dipende dal BSP già inizializzato). */
    if (rv_audio_init() != ESP_OK) ESP_LOGW(TAG, "audio non disponibile: sveglie solo visive");

    /* 5. Sensori ambientali (task dedicato, errori non bloccanti). */
    ESP_ERROR_CHECK(rv_sensors_init());

    /* 6. Radar presenza: stub finché il modulo non è collegato. */
    (void)rv_presence_init();

    /* 7. Scheduler sveglie: indipendente da UI e rete, va pronto prima della UI
     *    (la schermata iniziale legge già stato ed elenco sveglie). */
    ESP_ERROR_CHECK(rv_alarm_init());

    /* 8. UI: va creata prima di accendere la retroilluminazione. */
    ESP_ERROR_CHECK(rv_board_brightness_prepare());
    ESP_ERROR_CHECK(rv_ui_init());
    ESP_ERROR_CHECK(bsp_display_show());

    /* 9. Luminosità adattiva (fascia notte, sensore luce, presenza). */
    ESP_ERROR_CHECK(rv_board_brightness_start());

#if CONFIG_RV_UI_BOOT_BEEP
    rv_audio_test_beep(rv_settings_ptr()->volume);
#endif

    /* 10. Rete e NTP: se manca, il dispositivo resta pienamente usabile. */
    if (rv_net_init() != ESP_OK) ESP_LOGW(TAG, "rete non inizializzata: modalità offline");

    /* 11. Meteo: legge la cache, poi aggiorna quando c'è rete (Open-Meteo). */
    if (rv_settings_ptr()->weather_enabled) (void)rv_weather_init();

    ESP_LOGI(TAG, "avvio completato");
}
