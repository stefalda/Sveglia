#include "rv_knock.h"

#include <math.h>
#include <string.h>

#include "bsp/esp-bsp.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "rv_settings.h"

static const char *TAG = "rv_knock";

/* 250 Hz: il QMI8658 gira a 500 Hz e un colpo dura 10-15 ms; a 100 Hz si
 * rischiava di campionarne solo i bordi (era la ragione dei picchi "assenti"). */
#define POLL_MS 4
/* Traccia diagnostica: picco per secondo e singole deviazioni sopra TRACE_TRH.
 * Da mettere a 0 quando la soglia è tarata. */
#define KNOCK_TRACE 0
#if KNOCK_TRACE
#define TRACE_TRH 0.006f
#define TRACE_PERIOD_MS 1000
static float s_trace_peak;
static uint32_t s_trace_n;
#endif
#define REFRACTORY_MS 120
#define DOUBLE_MS 650
#define ISOLATION_MS 2500
#define SINGLE_DELAY_MS DOUBLE_MS
/* Il driver restituisce g (|a| a riposo = 1.00, verificato sul campo).
 * Un colpo sul comodino dà frazioni di g; tastiera e musica molto meno. */
/* Soglia in centesimi di g, dalle impostazioni (0 = gesti disattivati).
 * La taratura dipende dall'accoppiamento meccanico: con l'enclosure montata
 * basta battere sul piano e leggere i picchi nel log per sceglierla. */
#define BASE_TAU 200   /* campioni per la baseline (~2 s) */

static volatile rv_knock_cb_t s_cb;
static volatile bool s_running;
static float s_base;
static float s_peak_dev; /* per la traccia diagnostica */
static volatile float s_ui_peak; /* picco recente, letto dalla UI (auto-azzerante) */
static uint32_t s_peak_count;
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
        const uint16_t thr_cg = rv_settings_ptr()->knock_thr_cg;
        const float thr = (float)thr_cg / 100.0f;

        if (dev > s_peak_dev) s_peak_dev = dev;
        if (dev > s_ui_peak) s_ui_peak = dev;
        if (++s_peak_count >= (5000 / POLL_MS)) {
            ESP_LOGI(TAG, "livello: picco %.3f g, fondo %.3f g, soglia %.3f g", (double)s_peak_dev, (double)s_base,
                     (double)thr);
            s_peak_dev = 0.0f;
            s_peak_count = 0;
        }

#if KNOCK_TRACE
        if (dev > s_trace_peak) s_trace_peak = dev;
        if (dev > TRACE_TRH) {
            ESP_LOGI(TAG, "trace: dev %.3f g (x %.2f y %.2f z %.2f, fondo %.3f)", (double)dev,
                     (double)imu.accel_x, (double)imu.accel_y, (double)imu.accel_z, (double)s_base);
        }
        if (++s_trace_n >= (TRACE_PERIOD_MS / POLL_MS)) {
            ESP_LOGI(TAG, "trace: picco 1s %.3f g", (double)s_trace_peak);
            s_trace_peak = 0.0f;
            s_trace_n = 0;
        }
#endif

        if (thr_cg == 0) { /* gesti spenti: solo sorveglianza, niente eventi */
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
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
                ESP_LOGI(TAG, "colpo: deviazione %.3f g (fondo %.3f g, soglia %.3f g)%s", (double)dev,
                         (double)s_base, (double)thr,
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

    /* Non usiamo bsp_get_init_status(): quel campo è riempito solo da bsp_init(),
     * che non chiamiamo (inizializzazione modulare). Si sonda l'IMU davvero. */
    bsp_imu_data_t probe;
    esp_err_t err = bsp_imu_get_data(&probe);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "IMU non leggibile: %s", esp_err_to_name(err));
        return err;
    }
    const float mag = sqrtf(probe.accel_x * probe.accel_x + probe.accel_y * probe.accel_y +
                            probe.accel_z * probe.accel_z);
    ESP_LOGI(TAG, "IMU: |a| a riposo %.2f (unità del driver), accel %.2f/%.2f/%.2f", (double)mag,
             (double)probe.accel_x, (double)probe.accel_y, (double)probe.accel_z);

    if (xTaskCreateWithCaps(knock_task, "rv_knock", 3072, NULL, 3, NULL, MALLOC_CAP_SPIRAM) != pdPASS) return ESP_ERR_NO_MEM;
    s_running = true;
    ESP_LOGI(TAG, "colpi: sorveglianza attiva a 250 Hz (gesti %s)", rv_settings_ptr()->knock_thr_cg ? "attivi" : "spenti");
    return ESP_OK;
}

void rv_knock_set_cb(rv_knock_cb_t cb)
{
    s_cb = cb;
}

float rv_knock_peak_take(void)
{
    const float v = s_ui_peak;
    s_ui_peak = 0.0f;
    return v;
}

void rv_knock_last_event(float *deviation, float *baseline)
{
    if (deviation) *deviation = s_last_dev;
    if (baseline) *baseline = s_base;
}
