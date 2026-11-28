#include "rv_presence.h"

#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "rv_presence";

esp_err_t rv_presence_init(void)
{
#if CONFIG_RV_ENABLE_LD2410
    /* TODO(Fase 4): UART dedicata (header J6), parser frame 0xAA..0x55,
     * soglie di distanza e timeout di assenza configurabili. */
    ESP_LOGW(TAG, "CONFIG_RV_ENABLE_LD2410 attivo ma driver non ancora implementato");
    return ESP_ERR_NOT_SUPPORTED;
#else
    ESP_LOGI(TAG, "radar non abilitato (build senza LD2410C)");
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

bool rv_presence_detected(void)
{
    return false;
}

uint32_t rv_presence_last_seen_s(void)
{
    return UINT32_MAX;
}

bool rv_presence_available(void)
{
    return false;
}
