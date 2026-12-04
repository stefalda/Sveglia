#include "rv_alarm.h"

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "nvs.h"
#include "rv_audio.h"
#include "rv_clock.h"
#include "rv_settings.h"

static const char *TAG = "rv_alarm";

#define NVS_NS "rvalarm"
#define NVS_KEY_COUNT "n"
#define NVS_KEY_ITEM "a"
#define NVS_KEY_SCHEMA "ver"
/* Cambiare questo valore quando il layout di rv_alarm_cfg_t cambia:
 * i record di una versione precedente vengono scartati. */
#define RV_ALARM_SCHEMA 2

/* Un'occorrenza si suona solo se siamo vicini all'orario previsto. Se l'ora ha
 * fatto un salto (NTP che corregge, abilitazione con ora gia' passata, ora legale)
 * l'occorrenza risulterebbe "scaduta": si rischedula invece di suonare in ritardo. */
#define STALE_OCCURRENCE_S RV_ALARM_STALE_S

/* Tempi di "nessuno interagisce" dalle impostazioni (default 60 s / 300 s):
 * suona, poi riprova UNA volta e infine si ferma. */

typedef struct {
    rv_alarm_cfg_t cfg;
    time_t next;
} alarm_slot_t;

static alarm_slot_t s_slots[RV_ALARM_MAX];
static int s_count;
static SemaphoreHandle_t s_lock;

/** Lock creato on-demand: le API pubbliche sono usabili anche prima di rv_alarm_init(). */
static SemaphoreHandle_t alarm_lock(void)
{
    if (!s_lock) s_lock = xSemaphoreCreateMutex();
    return s_lock;
}

static bool s_ringing;
static time_t s_ring_start;
static bool s_auto_retried; /* il tentativo automatico è già stato usato */
static uint32_t s_ring_id;
static bool s_snoozed;
static time_t s_snooze_until;
/** Una tantum consumata in RAM: la scrittura in NVS aspetta che l'audio sia fermo.
 * Scrivere in flash disabilita la cache: i task con stack in PSRAM (audio) muoiono. */
static bool s_persist_pending;

/* ---------------------------------------------------------------- persistenza */

static esp_err_t persist_all(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    uint8_t n = (uint8_t)s_count;
    err = nvs_set_u8(h, NVS_KEY_SCHEMA, RV_ALARM_SCHEMA);
    if (err == ESP_OK) err = nvs_set_u8(h, NVS_KEY_COUNT, n);
    for (int i = 0; err == ESP_OK && i < s_count; i++) {
        char key[16];
        snprintf(key, sizeof(key), "%s%u", NVS_KEY_ITEM, (unsigned)i);
        err = nvs_set_blob(h, key, &s_slots[i].cfg, sizeof(rv_alarm_cfg_t));
    }
    /* pulizia delle chiavi residue */
    for (int i = s_count; err == ESP_OK && i < RV_ALARM_MAX; i++) {
        char key[16];
        snprintf(key, sizeof(key), "%s%u", NVS_KEY_ITEM, (unsigned)i);
        (void)nvs_erase_key(h, key);
    }
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static void load_all(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        s_count = 0;
        return;
    }

    uint8_t schema = 0;
    esp_err_t schema_err = nvs_get_u8(h, NVS_KEY_SCHEMA, &schema);
    if (schema_err == ESP_ERR_NVS_NOT_FOUND) {
        /* primo avvio: nessun archivio sveglie */
        nvs_close(h);
        s_count = 0;
        return;
    }
    if (schema_err != ESP_OK || schema != RV_ALARM_SCHEMA) {
        ESP_LOGW(TAG, "schema sveglie %u != %d: archivio azzerato", (unsigned)schema, RV_ALARM_SCHEMA);
        (void)nvs_erase_all(h);
        (void)nvs_commit(h);
        nvs_close(h);
        s_count = 0;
        return;
    }

    uint8_t n = 0;
    if (nvs_get_u8(h, NVS_KEY_COUNT, &n) != ESP_OK || n > RV_ALARM_MAX) n = 0;

    int loaded = 0;
    for (int i = 0; i < n; i++) {
        char key[16];
        snprintf(key, sizeof(key), "%s%u", NVS_KEY_ITEM, (unsigned)i);
        rv_alarm_cfg_t cfg;
        size_t len = sizeof(cfg);
        if (nvs_get_blob(h, key, &cfg, &len) != ESP_OK || len != sizeof(cfg)) continue;
        if (!rv_alarm_cfg_valid(&cfg)) {
            ESP_LOGW(TAG, "sveglia %d in NVS invalida: scartata", i);
            continue;
        }
        s_slots[loaded].cfg = cfg;
        s_slots[loaded].next = 0;
        loaded++;
    }
    nvs_close(h);
    s_count = loaded;
    ESP_LOGI(TAG, "%d sveglie caricate", s_count);
    for (int i = 0; i < s_count; i++) {
        const rv_alarm_cfg_t *c = &s_slots[i].cfg;
        ESP_LOGI(TAG, "  #%u %02u:%02u mask=0x%02x %s tone=%u vol=%u snooze=%u", (unsigned)c->id, c->hour,
                 c->minute, c->weekday_mask, c->enabled ? "on" : "off", c->tone_id, c->volume,
                 c->snooze_minutes);
    }
}

/* ---------------------------------------------------------------- scheduler */

static void recalc_locked(time_t now)
{
    for (int i = 0; i < s_count; i++) {
        s_slots[i].next = s_slots[i].cfg.enabled ? rv_alarm_next_occurrence(&s_slots[i].cfg, now) : 0;
    }
}

static void start_ring_locked(const rv_alarm_cfg_t *cfg, bool from_snooze)
{
    if (!from_snooze) s_auto_retried = false;
    s_ring_start = rv_clock_now();
    s_ringing = true;
    s_ring_id = cfg->id;
    s_snoozed = false;
    s_snooze_until = 0;

    /* Il volume effettivo è quello globale delle impostazioni: il campo per-sveglia
     * non è ancora esposto nella UI e resterebbe uno snapshot vecchio. */
    rv_settings_t st;
    rv_settings_get(&st);
    (void)cfg;
    uint8_t vol = st.volume;
    if (vol > st.vol_max) vol = st.vol_max; /* limite di sicurezza */

    ESP_LOGI(TAG, "sveglia %u ATTIVA (%02u:%02u, volume %u)", (unsigned)cfg->id, cfg->hour, cfg->minute, vol);
    rv_audio_play_alarm_tone(cfg->tone_id, vol, (uint32_t)st.ramp_s * 1000U);
}

static void stop_ring_locked(void)
{
    if (s_ringing) rv_audio_stop();
    s_ringing = false;
    s_ring_start = 0;
    s_ring_id = 0;
    s_snoozed = false;
    s_snooze_until = 0;
}

static void alarm_task(void *arg)
{
    (void)arg;
    TickType_t last = xTaskGetTickCount();
    time_t prev_now = 0;

    for (;;) {
        vTaskDelayUntil(&last, pdMS_TO_TICKS(1000));

        time_t now = rv_clock_now();
        if (!rv_clock_time_valid()) continue;

        xSemaphoreTake(alarm_lock(), portMAX_DELAY);

        if (s_persist_pending && !s_ringing && !s_snoozed) {
            s_persist_pending = false;
            (void)persist_all();
            ESP_LOGI(TAG, "consumo sveglie una tantum salvato in NVS");
        }

        if (s_snoozed && s_snooze_until > 0 && now >= s_snooze_until) {
            /* riattiva la sveglia che era in snooze */
            uint32_t id = s_ring_id;
            s_snoozed = false;
            s_snooze_until = 0;
            for (int i = 0; i < s_count; i++) {
                if (s_slots[i].cfg.id != id) continue;
                start_ring_locked(&s_slots[i].cfg, true);
                break;
            }
        }

        /* nessuno ha interagito: un solo tentativo automatico, poi si ferma */
        const uint16_t ring_to = rv_settings_ptr()->ring_timeout_s;
        const uint16_t retry_delay = rv_settings_ptr()->retry_delay_s;
        if (s_ringing && s_ring_start > 0 && (now - s_ring_start) >= (time_t)ring_to) {
            if (!s_auto_retried) {
                s_auto_retried = true;
                rv_audio_stop();
                s_ringing = false;
                s_snoozed = true;
                s_snooze_until = now + retry_delay;
                ESP_LOGW(TAG, "nessuna interazione da %u s: riprovo tra %u s", ring_to, retry_delay);
            } else {
                ESP_LOGW(TAG, "nessuna interazione dopo il secondo tentativo: sveglia fermata");
                uint32_t id = s_ring_id;
                stop_ring_locked();
                for (int i = 0; i < s_count; i++) {
                    if (s_slots[i].cfg.id == id) {
                        s_slots[i].next = rv_alarm_next_occurrence(&s_slots[i].cfg, now);
                        break;
                    }
                }
            }
        }

        for (int i = 0; i < s_count; i++) {
            alarm_slot_t *slot = &s_slots[i];
            if (!slot->cfg.enabled) {
                slot->next = 0;
                continue;
            }
            if (slot->next == 0) {
                slot->next = rv_alarm_next_occurrence(&slot->cfg, now);
                if (slot->next == 0) continue;
            }
            if (now < slot->next) continue;

            if (!rv_alarm_occurrence_fresh(slot->next, now, STALE_OCCURRENCE_S)) {
                /* occorrenza scaduta: si rischedula senza suonare */
                ESP_LOGW(TAG, "sveglia %u: occorrenza scaduta di %ld s, rischedulata (non suona)",
                         (unsigned)slot->cfg.id, (long)(now - slot->next));
                slot->next = rv_alarm_next_occurrence(&slot->cfg, now);
                continue;
            }

            bool is_current = s_ringing && s_ring_id == slot->cfg.id;
            if (!s_ringing && !s_snoozed) {
                start_ring_locked(&slot->cfg, false);
            } else if (!is_current) {
                /* Politica MVP: nessuna sovrapposizione audio. La sveglia in corso
                 * resta; la seconda occorrenza viene consumata e registrata. */
                ESP_LOGW(TAG, "sveglia %u scattata mentre %u è attiva: la seconda non suona",
                         (unsigned)slot->cfg.id, (unsigned)s_ring_id);
            }

            if (slot->cfg.repeat_mode == RV_ALARM_REPEAT_ONCE) {
                /* una tantum: consumata subito in RAM; la NVS si scrive quando
                 * l'audio è fermo (vedi s_persist_pending) */
                slot->cfg.enabled = false;
                slot->next = 0;
                s_persist_pending = true;
                ESP_LOGI(TAG, "sveglia una tantum %u consumata", (unsigned)slot->cfg.id);
            } else {
                slot->next = rv_alarm_next_occurrence(&slot->cfg, now);
            }
        }

        xSemaphoreGive(s_lock);
    }
}

/* ---------------------------------------------------------------- API */

esp_err_t rv_alarm_init(void)
{
    if (!alarm_lock()) return ESP_ERR_NO_MEM;

    load_all();
    xSemaphoreTake(alarm_lock(), portMAX_DELAY);
    recalc_locked(rv_clock_now());
    xSemaphoreGive(s_lock);

    /* Stack in RAM interna: questo task scrive in NVS (consumo delle una tantum)
     * e la scrittura in flash disabilita la cache. Con lo stack in PSRAM il task
     * moriva in `rst:0x1a (CPU_LOCKUP)` esattamente mentre la sveglia suonava. */
    if (xTaskCreate(alarm_task, "rv_alarm", 3072, NULL, 5, NULL) != pdPASS) return ESP_ERR_NO_MEM;
    return ESP_OK;
}

int rv_alarm_count(void)
{
    xSemaphoreTake(alarm_lock(), portMAX_DELAY);
    int n = s_count;
    xSemaphoreGive(s_lock);
    return n;
}

int rv_alarm_list(rv_alarm_cfg_t *out, int max)
{
    if (!out || max <= 0) return 0;
    xSemaphoreTake(alarm_lock(), portMAX_DELAY);
    int n = s_count < max ? s_count : max;
    for (int i = 0; i < n; i++) out[i] = s_slots[i].cfg;
    xSemaphoreGive(s_lock);
    return n;
}

bool rv_alarm_get(uint32_t id, rv_alarm_cfg_t *out)
{
    bool found = false;
    xSemaphoreTake(alarm_lock(), portMAX_DELAY);
    for (int i = 0; i < s_count; i++) {
        if (s_slots[i].cfg.id != id) continue;
        if (out) *out = s_slots[i].cfg;
        found = true;
        break;
    }
    xSemaphoreGive(s_lock);
    return found;
}

esp_err_t rv_alarm_upsert(const rv_alarm_cfg_t *cfg, uint32_t *assigned_id)
{
    if (!cfg) return ESP_ERR_INVALID_ARG;
    rv_alarm_cfg_t in = *cfg;
    if (in.snooze_minutes < 1) in.snooze_minutes = 1;
    if (in.volume > 100) in.volume = 100;
    /* per una tantum la maschera non ha significato */
    if (in.repeat_mode == RV_ALARM_REPEAT_ONCE) in.weekday_mask = 0;
    if (!rv_alarm_cfg_valid(&in)) return ESP_ERR_INVALID_ARG;

    xSemaphoreTake(alarm_lock(), portMAX_DELAY);
    int idx = -1;
    for (int i = 0; i < s_count; i++) {
        if (in.id != 0 && s_slots[i].cfg.id == in.id) {
            idx = i;
            break;
        }
    }

    if (idx < 0) {
        if (s_count >= RV_ALARM_MAX) {
            xSemaphoreGive(s_lock);
            return ESP_ERR_NO_MEM;
        }
        uint32_t max_id = 0;
        for (int i = 0; i < s_count; i++) {
            if (s_slots[i].cfg.id > max_id) max_id = s_slots[i].cfg.id;
        }
        in.id = max_id + 1;
        idx = s_count++;
    }

    s_slots[idx].cfg = in;
    s_slots[idx].next = in.enabled ? rv_alarm_next_occurrence(&in, rv_clock_now()) : 0;
    esp_err_t err = persist_all();
    xSemaphoreGive(s_lock);

    if (assigned_id) *assigned_id = in.id;
    ESP_LOGI(TAG, "sveglia %u salvata (%02u:%02u mask 0x%02x)", (unsigned)in.id, in.hour, in.minute, in.weekday_mask);
    return err;
}

esp_err_t rv_alarm_delete(uint32_t id)
{
    xSemaphoreTake(alarm_lock(), portMAX_DELAY);
    int idx = -1;
    for (int i = 0; i < s_count; i++) {
        if (s_slots[i].cfg.id == id) {
            idx = i;
            break;
        }
    }
    if (idx < 0) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_NOT_FOUND;
    }
    if (s_ringing && s_ring_id == id) stop_ring_locked();
    for (int i = idx; i < s_count - 1; i++) s_slots[i] = s_slots[i + 1];
    s_count--;
    memset(&s_slots[s_count], 0, sizeof(s_slots[s_count]));
    esp_err_t err = persist_all();
    xSemaphoreGive(s_lock);
    return err;
}

esp_err_t rv_alarm_set_enabled(uint32_t id, bool enabled)
{
    xSemaphoreTake(alarm_lock(), portMAX_DELAY);
    esp_err_t err = ESP_ERR_NOT_FOUND;
    for (int i = 0; i < s_count; i++) {
        if (s_slots[i].cfg.id != id) continue;
        s_slots[i].cfg.enabled = enabled;
        s_slots[i].next = enabled ? rv_alarm_next_occurrence(&s_slots[i].cfg, rv_clock_now()) : 0;
        if (!enabled && s_ringing && s_ring_id == id) stop_ring_locked();
        err = persist_all();
        break;
    }
    xSemaphoreGive(s_lock);
    return err;
}

void rv_alarm_get_state(rv_alarm_state_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    xSemaphoreTake(alarm_lock(), portMAX_DELAY);
    out->ringing = s_ringing;
    out->ringing_id = s_ring_id;
    out->snoozed = s_snoozed;
    out->snooze_until = s_snooze_until;

    time_t best = 0;
    for (int i = 0; i < s_count; i++) {
        if (!s_slots[i].cfg.enabled || s_slots[i].next == 0) continue;
        if (best == 0 || s_slots[i].next < best) {
            best = s_slots[i].next;
            out->next_id = s_slots[i].cfg.id;
        }
    }
    out->has_next = best != 0;
    out->next_at = best;
    xSemaphoreGive(s_lock);
}

time_t rv_alarm_next_at(void)
{
    rv_alarm_state_t st;
    rv_alarm_get_state(&st);
    return st.has_next ? st.next_at : 0;
}

esp_err_t rv_alarm_snooze(void)
{
    xSemaphoreTake(alarm_lock(), portMAX_DELAY);
    if (!s_ringing) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    rv_alarm_cfg_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    for (int i = 0; i < s_count; i++) {
        if (s_slots[i].cfg.id == s_ring_id) {
            cfg = s_slots[i].cfg;
            break;
        }
    }
    uint8_t minutes = cfg.snooze_minutes ? cfg.snooze_minutes : rv_settings_ptr()->snooze_minutes;
    if (minutes < 1) minutes = 1;

    rv_audio_stop();
    s_ringing = false;
    s_snoozed = true;
    s_auto_retried = true; /* lo snooze manuale consuma il tentativo automatico */
    s_snooze_until = rv_clock_now() + (time_t)minutes * 60;
    ESP_LOGI(TAG, "snooze %u min (sveglia %u)", minutes, (unsigned)s_ring_id);
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t rv_alarm_stop(void)
{
    xSemaphoreTake(alarm_lock(), portMAX_DELAY);
    uint32_t id = s_ring_id;
    stop_ring_locked();
    for (int i = 0; i < s_count; i++) {
        if (s_slots[i].cfg.id == id) {
            s_slots[i].next = rv_alarm_next_occurrence(&s_slots[i].cfg, rv_clock_now());
            break;
        }
    }
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "sveglia fermata");
    return ESP_OK;
}
