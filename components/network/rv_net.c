#include "rv_net.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bsp/esp-bsp.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "rv_clock.h"
#include "rv_settings.h"

static const char *TAG = "rv_net";

#define RETRY_MIN_MS 5000
#define RETRY_MAX_MS 300000
#define SNTP_SERVERS 2

static volatile bool s_connected;
static char s_ip_str[16];
static volatile bool s_started;
static volatile bool s_sntp_inited;
static volatile bool s_sntp_task_running;
static TaskHandle_t s_retry_task;
static uint32_t s_backoff_ms = RETRY_MIN_MS;

static void sntp_sync_task(void *arg)
{
    (void)arg;
    if (!s_sntp_inited) {
        esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(
            SNTP_SERVERS, ESP_SNTP_SERVER_LIST("pool.ntp.org", "it.pool.ntp.org"));
        cfg.start = true;
        cfg.smooth_sync = false;
        if (esp_netif_sntp_init(&cfg) == ESP_OK) {
            s_sntp_inited = true;
        } else {
            ESP_LOGW(TAG, "init SNTP fallita");
            vTaskDelete(NULL);
            return;
        }
    } else {
        (void)esp_netif_sntp_start();
    }

    esp_err_t err = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(30000));
    if (err == ESP_OK) {
        rv_clock_mark_ntp_synced();
    } else {
        ESP_LOGW(TAG, "sync NTP non riuscita (%s)", esp_err_to_name(err));
    }
    s_sntp_task_running = false;
    vTaskDelete(NULL);
}

/** Diagnostica: elenca gli AP visibili (solo dopo fallimenti ripetuti). */
static void log_visible_aps(void)
{
    wifi_scan_config_t scan = {.show_hidden = true};
    if (esp_wifi_scan_start(&scan, true) != ESP_OK) {
        ESP_LOGW(TAG, "scan Wi-Fi non riuscita");
        return;
    }
    uint16_t num = 0;
    esp_wifi_scan_get_ap_num(&num);
    if (num == 0) {
        ESP_LOGW(TAG, "scan: nessun AP visibile");
        return;
    }
    if (num > 16) num = 16;
    wifi_ap_record_t *aps = calloc(num, sizeof(wifi_ap_record_t));
    if (!aps) return;
    if (esp_wifi_scan_get_ap_records(&num, aps) == ESP_OK) {
        ESP_LOGW(TAG, "scan: %u AP visibili", num);
        for (int i = 0; i < num; i++) {
            ESP_LOGW(TAG, "  \"%s\" ch=%d rssi=%d auth=%d", aps[i].ssid, aps[i].primary, aps[i].rssi, aps[i].authmode);
        }
    }
    free(aps);
}

static void retry_task(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (s_connected) continue;
        vTaskDelay(pdMS_TO_TICKS(s_backoff_ms));
        if (!s_connected) {
            static int failures;
            ESP_LOGI(TAG, "riconnessione Wi-Fi (backoff %" PRIu32 " ms)", s_backoff_ms);
            if (++failures == 3) log_visible_aps();
            esp_err_t err = esp_wifi_connect();
            if (err != ESP_OK && err != ESP_ERR_WIFI_CONN) {
                ESP_LOGW(TAG, "esp_wifi_connect: %s", esp_err_to_name(err));
            }
            s_backoff_ms = s_backoff_ms * 2 > RETRY_MAX_MS ? RETRY_MAX_MS : s_backoff_ms * 2;
        }
    }
}

static void on_wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;

    switch (id) {
    case WIFI_EVENT_STA_START:
        esp_wifi_connect();
        break;
    case WIFI_EVENT_STA_CONNECTED:
        ESP_LOGI(TAG, "associato all'AP");
        break;
    case WIFI_EVENT_STA_DISCONNECTED: {
        const wifi_event_sta_disconnected_t *ev = (const wifi_event_sta_disconnected_t *)data;
        s_connected = false;
        s_ip_str[0] = '\0';
        ESP_LOGW(TAG, "disconnesso (reason %d)", ev ? ev->reason : -1);
        if (s_retry_task) xTaskNotifyGive(s_retry_task);
        break;
    }
    default:
        break;
    }
}

static void on_ip_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    (void)id;

    const ip_event_got_ip_t *ev = (const ip_event_got_ip_t *)data;
    if (ev) {
        ESP_LOGI(TAG, "IP ottenuto: " IPSTR, IP2STR(&ev->ip_info.ip));
        snprintf(s_ip_str, sizeof(s_ip_str), IPSTR, IP2STR(&ev->ip_info.ip));
    }
    s_connected = true;
    s_backoff_ms = RETRY_MIN_MS;

    /* diagnosi: verifica che la scansione funzioni anche da connesso */
    static bool scan_checked;
    if (!scan_checked) {
        scan_checked = true;
        rv_net_ap_t aps[8];
        const int n = rv_net_scan(aps, 8);
        ESP_LOGW(TAG, "scan diagnostica (da connesso): %d reti", n);
        for (int i = 0; i < n && i < 5; i++) {
            ESP_LOGW(TAG, "  \"%s\" ch=%u rssi=%d", aps[i].ssid, aps[i].channel, aps[i].rssi);
        }
    }
    if (s_sntp_task_running) return;
    s_sntp_task_running = true;
    if (xTaskCreate(sntp_sync_task, "rv_sntp", 4096, NULL, 3, NULL) != pdPASS) {
        s_sntp_task_running = false;
        ESP_LOGW(TAG, "task SNTP non creato");
    }
}

/** Provisioning da build: usato solo se in NVS non c'è ancora una rete. */
static void maybe_provision(void)
{
    const char *ssid = CONFIG_RV_PROVISION_SSID;
    if (!ssid || ssid[0] == '\0') return;
    if (rv_settings_ptr()->wifi_ssid[0] != '\0') return;

    rv_settings_t st;
    rv_settings_get(&st);
    strlcpy(st.wifi_ssid, ssid, sizeof(st.wifi_ssid));
    strlcpy(st.wifi_pass, CONFIG_RV_PROVISION_PASS, sizeof(st.wifi_pass));
    if (rv_settings_save(&st) == ESP_OK) ESP_LOGI(TAG, "credenziali Wi-Fi pre-caricate da build (SSID \"%s\")", ssid);
}

esp_err_t rv_net_init(void)
{
    if (s_started) return ESP_OK;
    maybe_provision();

    if (xTaskCreate(retry_task, "rv_net", 3072, NULL, 3, &s_retry_task) != pdPASS) {
        ESP_LOGE(TAG, "task rete non creato (heap interno libero %u KB)",
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
        return ESP_ERR_NO_MEM;
    }

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi_event, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_ip_event, NULL, NULL));

    rv_settings_t st;
    rv_settings_get(&st);
    if (st.wifi_ssid[0] == '\0') {
        ESP_LOGW(TAG, "nessuna rete configurata: modalità offline");
        return ESP_OK;
    }

    wifi_config_t cfg = {0};
    strlcpy((char *)cfg.sta.ssid, st.wifi_ssid, sizeof(cfg.sta.ssid));
    strlcpy((char *)cfg.sta.password, st.wifi_pass, sizeof(cfg.sta.password));
    cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;
    cfg.sta.pmf_cfg.capable = true;

    esp_err_t err = esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "set_storage: %s", esp_err_to_name(err));
        return err;
    }
    err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "set_config: %s (ssid\"%s\" len %u)", esp_err_to_name(err), st.wifi_ssid,
                 (unsigned)strlen(st.wifi_ssid));
        return err;
    }

    err = bsp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "wifi_start: %s", esp_err_to_name(err));
        return err;
    }

    s_started = true;
    ESP_LOGI(TAG, "Wi-Fi avviato, SSID \"%s\"", st.wifi_ssid);
    return ESP_OK;
}

esp_err_t rv_net_set_credentials(const char *ssid, const char *pass)
{
    rv_settings_t st;
    rv_settings_get(&st);
    strlcpy(st.wifi_ssid, ssid ? ssid : "", sizeof(st.wifi_ssid));
    strlcpy(st.wifi_pass, pass ? pass : "", sizeof(st.wifi_pass));
    esp_err_t err = rv_settings_save(&st);
    if (err != ESP_OK) return err;

    if (!s_started) return rv_net_init();

    wifi_config_t cfg = {0};
    strlcpy((char *)cfg.sta.ssid, st.wifi_ssid, sizeof(cfg.sta.ssid));
    strlcpy((char *)cfg.sta.password, st.wifi_pass, sizeof(cfg.sta.password));
    cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;
    (void)esp_wifi_set_config(WIFI_IF_STA, &cfg);
    (void)esp_wifi_disconnect();
    (void)esp_wifi_connect();
    return ESP_OK;
}

int rv_net_scan(rv_net_ap_t *out, int max)
{
    if (!out || max <= 0) return -1;
    wifi_scan_config_t scan = {.show_hidden = true};

    /* Il driver rifiuta la scansione se sta associando: si riprova una volta. */
    esp_err_t err = esp_wifi_scan_start(&scan, true);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "scan: primo tentativo fallito (%s), riprovo", esp_err_to_name(err));
        vTaskDelay(pdMS_TO_TICKS(400));
        err = esp_wifi_scan_start(&scan, true);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "scan fallita: %s", esp_err_to_name(err));
        return -1;
    }
    uint16_t num = 0;
    esp_wifi_scan_get_ap_num(&num);
    ESP_LOGI(TAG, "scan: %u AP grezzi", num);
    if (num == 0) return 0;
    if (num > RV_NET_SCAN_MAX) num = RV_NET_SCAN_MAX;
    wifi_ap_record_t *aps = calloc(num, sizeof(wifi_ap_record_t));
    if (!aps) return 0;
    int written = 0;
    if (esp_wifi_scan_get_ap_records(&num, aps) == ESP_OK) {
        for (int i = 0; i < num && written < max; i++) {
            if (aps[i].ssid[0] == '\0') continue; /* reti nascoste senza nome */
            strlcpy(out[written].ssid, (const char *)aps[i].ssid, sizeof(out[written].ssid));
            out[written].rssi = aps[i].rssi;
            out[written].channel = aps[i].primary;
            out[written].authmode = (uint8_t)aps[i].authmode;
            written++;
        }
    }
    free(aps);
    return written;
}

const char *rv_net_ip_str(void)
{
    return s_ip_str;
}

bool rv_net_has_credentials(void)
{
    return rv_settings_ptr()->wifi_ssid[0] != '\0';
}

esp_err_t rv_net_reconnect(void)
{
    if (!s_started) return rv_net_init();
    s_backoff_ms = RETRY_MIN_MS;
    (void)esp_wifi_disconnect();
    return esp_wifi_connect();
}

bool rv_net_connected(void)
{
    return s_connected;
}

int8_t rv_net_rssi(void)
{
    if (!s_connected) return 0;
    wifi_ap_record_t ap = {0};
    if (esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return 0;
    return ap.rssi;
}
