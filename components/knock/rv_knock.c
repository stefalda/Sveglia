#include "rv_knock.h"

#include <math.h>
#include <string.h>

#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "rv_knock";

#define POLL_MS 10 /* 100 Hz: un colpo dura 10-50 ms */
#define REFRACTORY_MS 120
#define DOUBLE_MS 650
#define ISOLATION_MS 2500
#define SINGLE_DELAY_MS DOUBLE_MS
#define THR_REL 0.10f /* deviazione minima, frazione di |g| (≈0.1 g) */
#define THR_MIN 0.6f  /* minimo assoluto in unità del driver (m/s²) */
#define BASE_TAU 200   /* campioni per la baseline (~2 s) */

static volatile rv_knock_cb_t s_cb;
static volatile bool s_running;
static float s_base;
static float s_last_dev;
static uint32_t s_event_ms;
static uint32_t s_first_ms;
static uint32_t s_last_any_ms;
static int s_count;

static uint32_t now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static void knock_task(void *arg)
{
    (void)arg;
    bool have_base = false;

    for (;;) {
        bsp_imu_data_t imu;
        if (bsp_imu_get_data(&imu) != ESP_OK) {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }
        const float mag = sqrtf(imu.accel_x * imu.accel_x + imu.accel_y * imu.accel_y + imu.accel_z * imu.accel_z);
        const uint32_t now = now_ms();

        if (!have_base) {
            s_base = mag;
            have_base = true;
            vTaskDelay(pdMS_TO_TICKS(POLL_MS));
            continue;
        }

        const float dev = fabsf(mag - s_base);
        float thr = THR_REL * s_base;
        if (thr < THR_MIN) thr = THR_MIN;

        if (dev > thr && (now - s_event_ms) >= REFRACTORY_MS) {
            s_event_ms = now;
            s_last_dev = dev;

            const bool starting = (s_count == 0);
            const uint32_t since_last = (s_last_any_ms == 0) ? UINT32_MAX : (now - s_last_any_ms);
            const bool isolated = since_last >= ISOLATION_MS;
            s_last_any_ms = now;

            if (starting && !isolated) {
                ESP_LOGI(TAG, "colpo ignorato: sequenza ravvicinata (%u ms)", (unsigned)since_last);
            } else {
                const bool is_second = (s_count > 0) && ((now - s_first_ms) <= DOUBLE_MS);
                ESP_LOGI(TAG, "colpo: deviazione %.2f (fondo %.2f)%s", (double)dev, (double)s_base,
                         is_second ? " -> doppio" : "");
                if (is_second) {
                    s_count = 0;
                    if (s_cb) s_cb(2);
                } else {
                    s_count = 1;
                    s_first_ms = now;
                }
            }
        } else if (dev < thr) {
            /* baseline lenta: non viene trascinata da un colpo */
            s_base += (mag - s_base) / (float)BASE_TAU;
        }

        /* colpo singolo emesso solo a finestra doppio scaduta */
        if (s_count == 1 && (now - s_first_ms) > SINGLE_DELAY_MS) {
            s_count = 0;
            if (s_cb) s_cb(1);
        }

        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

esp_err_t rv_knock_init(void)
{
    if (s_running) return ESP_OK;
    const bsp_init_status_t *st = bsp_get_init_status();
    if (st && st->imu != ESP_OK) return ESP_ERR_NOT_SUPPORTED;
    if (xTaskCreate(knock_task, "rv_knock", 4096, NULL, 3, NULL) != pdPASS) return ESP_ERR_NO_MEM;
    s_running = true;
    ESP_LOGI(TAG, "rilevamento colpi da accelerometro attivo (100 Hz)");
    return ESP_OK;
}

void rv_knock_set_cb(rv_knock_cb_t cb)
{
    s_cb = cb;
}

void rv_knock_last_event(float *deviation, float *baseline)
{
    if (deviation) *deviation = s_last_dev;
    if (baseline) *baseline = s_base;
}
