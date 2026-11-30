#include "rv_sensors.h"

#include <string.h>

#include "bsp/esp-bsp.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "rv_sensors";

#define ENV_PERIOD_MS 30000
#define LUX_PERIOD_MS 5000

#if CONFIG_RV_ENABLE_BH1750
#define BH1750_ADDR 0x23
#define BH1750_CMD_CONT_H_RES 0x10
#endif

static rv_sensors_t s_data;
static SemaphoreHandle_t s_lock;

#if CONFIG_RV_ENABLE_BH1750
static i2c_master_dev_handle_t s_bh1750;

static esp_err_t bh1750_start(void)
{
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (!bus) return ESP_ERR_INVALID_STATE;
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = BH1750_ADDR,
        .scl_speed_hz = 100000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &dev_cfg, &s_bh1750);
    if (err != ESP_OK) return err;
    uint8_t cmd = BH1750_CMD_CONT_H_RES;
    return i2c_master_transmit(s_bh1750, &cmd, 1, 100);
}

static esp_err_t bh1750_read(float *lux)
{
    if (!s_bh1750 || !lux) return ESP_ERR_INVALID_STATE;
    uint8_t raw[2] = {0};
    esp_err_t err = i2c_master_receive(s_bh1750, raw, sizeof(raw), 100);
    if (err != ESP_OK) return err;
    uint16_t v = (uint16_t)((raw[0] << 8) | raw[1]);
    *lux = (float)v / 1.2f;
    return ESP_OK;
}
#endif

static void sensors_task(void *arg)
{
    (void)arg;
    uint32_t tick = 0;
    /* il bus I2C è molto trafficato subito dopo il boot (touch/LVGL): parte un attimo dopo */
    vTaskDelay(pdMS_TO_TICKS(1000));

    for (;;) {
        static bool env_failed_once;
        if (tick % (ENV_PERIOD_MS / 1000) == 0 || (env_failed_once && tick % 2 == 0)) {
            float t = 0.0f, h = 0.0f;
            esp_err_t err = bsp_environment_get_data(&t, &h);
            xSemaphoreTake(s_lock, portMAX_DELAY);
            if (err == ESP_OK && t > -40.0f && t < 85.0f && h >= 0.0f && h <= 100.0f) {
                s_data.temperature_c = t;
                s_data.humidity_pct = h;
                s_data.env_valid = true;
            }
            xSemaphoreGive(s_lock);
            /* un primo campione può fallire subito dopo il boot: riprova senza aspettare 30 s */
            if (err == ESP_OK) {
                /* confronto con la die dell'IMU (stessa scheda, altro punto) */
                bsp_imu_data_t imu;
                if (bsp_imu_get_data(&imu) == ESP_OK) {
                    xSemaphoreTake(s_lock, portMAX_DELAY);
                    s_data.imu_temp_c = imu.temperature_c;
                    s_data.imu_temp_valid = true;
                    xSemaphoreGive(s_lock);
                }
            }
            if (err != ESP_OK && !env_failed_once) {
                /* il primo campione dopo il boot può fallire: riprova entro 2 s, senza allarme */
                ESP_LOGI(TAG, "primo campione SHTC3 non riuscito (%s): riprovo", esp_err_to_name(err));
            } else if (err != ESP_OK) {
                ESP_LOGW(TAG, "SHTC3 non disponibile: %s", esp_err_to_name(err));
            }
            env_failed_once = err != ESP_OK;
        }

#if CONFIG_RV_ENABLE_BH1750
        if (tick % (LUX_PERIOD_MS / 1000) == 0) {
            float lux = 0.0f;
            if (bh1750_read(&lux) == ESP_OK) {
                xSemaphoreTake(s_lock, portMAX_DELAY);
                /* filtro esponenziale leggero per evitare sfarfallio */
                s_data.lux = s_data.lux_valid ? (s_data.lux * 0.7f + lux * 0.3f) : lux;
                s_data.lux_valid = true;
                xSemaphoreGive(s_lock);
            }
        }
#endif

        tick++;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

esp_err_t rv_sensors_init(void)
{
    if (!s_lock) s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return ESP_ERR_NO_MEM;

#if CONFIG_RV_ENABLE_BH1750
    esp_err_t err = bh1750_start();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "BH1750 non rilevato (%s): luminosità automatica disattivata", esp_err_to_name(err));
        s_bh1750 = NULL;
    } else {
        ESP_LOGI(TAG, "BH1750 pronto su I2C 0x%02x", BH1750_ADDR);
    }
#endif

    if (xTaskCreate(sensors_task, "rv_sensors", 3072, NULL, 3, NULL) != pdPASS) return ESP_ERR_NO_MEM;
    return ESP_OK;
}

void rv_sensors_get(rv_sensors_t *out)
{
    if (!out) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_data;
    xSemaphoreGive(s_lock);
}

bool rv_sensors_has_lux(void)
{
    bool v;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    v = s_data.lux_valid;
    xSemaphoreGive(s_lock);
    return v;
}
