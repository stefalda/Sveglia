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

/* 100 Hz: la coda di risonanza di un colpo sul mobile dura 100-190 ms, quindi
 * 10-19 campioni. A 250 Hz il polling I2C disturbava le sequenze di init del
 * touch (errori "bus is still busy" all'avvio). */
#define POLL_MS 10
/* Traccia diagnostica: picco per secondo e singole deviazioni sopra TRACE_TRH.
 * Da mettere a 0 quando la soglia è tarata. */
#define KNOCK_TRACE 0
#if KNOCK_TRACE
#define TRACE_TRH 0.006f
#define TRACE_PERIOD_MS 1000
static float s_trace_peak;
static uint32_t s_trace_n;
#endif
#define REFRACTORY_MS 200 /* un colpo dura ~150 ms di coda: sotto si contava due volte */
#define DOUBLE_MS 650
#define KNOCK_SEQ_MS 700 /* un colpo nuovo (non doppio) se passa questo tempo dal PRIMO */
/* Il driver restituisce g (|a| a riposo = 1.00, verificato sul campo).
 * Un colpo sul comodino dà frazioni di g; tastiera e musica molto meno. */
/* Soglia in centesimi di g, dalle impostazioni (0 = gesti disattivati).
 * La taratura dipende dall'accoppiamento meccanico: con l'enclosure montata
 * basta battere sul piano e leggere i picchi nel log per sceglierla. */
#define BASE_TAU 200   /* campioni per la baseline (~2 s) */

/* Forzatura della soglia in MILLI-g (0 = usa le impostazioni). */
#define KNOCK_THR_FORCE_MG 0

static volatile rv_knock_cb_t s_cb;
static volatile bool s_running;
static float s_base;
static float s_peak_dev; /* per la traccia diagnostica */
static volatile float s_ui_peak; /* picco recente, letto dalla UI (auto-azzerante) */
static uint32_t s_peak_count;
static float s_last_dev;
static uint32_t s_event_ms; /* ultimo campione sopra soglia (refrattario) */
static uint32_t s_first_ms; /* primo colpo della sequenza corrente */
static bool s_double_sent;
static bool s_seq_open;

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
#if KNOCK_THR_FORCE_MG
        const uint16_t thr_mg = KNOCK_THR_FORCE_MG;
#else
        const uint16_t thr_mg = rv_settings_ptr()->knock_thr_mg;
#endif
        const float thr = (float)thr_mg / 1000.0f; /* milli-g -> g */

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

        if (thr_mg == 0) { /* gesti spenti: solo sorveglianza, niente eventi */
            /* il fondo deve continuare a seguire anche a gesti spenti: fermato
             * qui, al primo riarmo la soglia veniva confrontata con un valore
             * vecchio (sveglia spostata nel frattempo) e i colpi non arrivavano
             * piu' o arrivavano tutti insieme. */
            s_base += (mag - s_base) / (float)BASE_TAU;
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (dev > thr && (now - s_event_ms) >= REFRACTORY_MS) {
            s_event_ms = now;
            s_last_dev = dev;

            /* La finestra si misura dal PRIMO colpo, non dall'ultimo: con
             * l'intervallo misurato sull'ultimo, battendo di seguito (< 700 ms
             * fra un colpo e l'altro) la sequenza non si chiudeva mai e dal
             * terzo colpo in poi gli eventi venivano scartati in silenzio.
             * Sintomo sul campo: "batto e non succede nulla". */
            if (!s_seq_open || (now - s_first_ms) > KNOCK_SEQ_MS) {
                /* primo colpo della sequenza: si accende SUBITO (niente attesa) */
                s_seq_open = true;
                s_first_ms = now;
                s_double_sent = false;
                ESP_LOGI(TAG, "colpo: deviazione %.3f g (fondo %.3f g, soglia %.3f g)", (double)dev,
                         (double)s_base, (double)thr);
                if (s_cb) s_cb(1);
            } else if (!s_double_sent && (now - s_first_ms) <= DOUBLE_MS) {
                s_double_sent = true;
                ESP_LOGI(TAG, "colpo: deviazione %.3f g -> doppio (%u ms)", (double)dev,
                         (unsigned)(now - s_first_ms));
                if (s_cb) s_cb(2);
            }
        } else if ((now - s_event_ms) >= REFRACTORY_MS) {
            /* baseline lenta: non viene trascinata dalla coda di un colpo, ma
             * segue un cambio statico (sveglia inclinata o spostata). Prima si
             * fermava quando la deviazione restava sopra soglia: il fondo
             * restava congelato sul valore sbagliato e ogni campione contava
             * come colpo. */
            s_base += (mag - s_base) / (float)BASE_TAU;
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
    ESP_LOGI(TAG, "colpi: sorveglianza attiva a 100 Hz (gesti %s)", rv_settings_ptr()->knock_thr_mg ? "attivi" : "spenti");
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
