#include "rv_audio.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

#include "bsp/esp-bsp.h"
#include "esp_codec_dev.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "rv_audio";

#define RV_AUDIO_RATE 24000
#define RV_AUDIO_CHANNELS 2
/* Il volume dell'ES8311 è logaritmico: 75 non è "75 %" ma circa -13 dB.
 * Teniamo il codec a 0 dB e controlliamo tutto in ampiezza nel PCM: un solo
 * punto di regolazione, nessuna doppia attenuazione. */
#define RV_AUDIO_CODEC_VOLUME 100

#define CHUNK_FRAMES 1024
#define BEEP_PERIOD_FRAMES (RV_AUDIO_RATE * 3 / 2) /* 1,5 s */
#define BEEP_ON_FRAMES (RV_AUDIO_RATE / 2)         /* 500 ms */
#define BEEP_HALF_FRAMES (BEEP_ON_FRAMES / 2)
#define TEST_BEEP_FRAMES (RV_AUDIO_RATE / 2)

#define FREQ_A 880.0f
#define FREQ_B 660.0f
/* Fondo scala del tono: 0.85 lascia margine per non clippare prima dell'amplificatore. */
#define AMPLITUDE 0.85f

typedef enum { MODE_IDLE = 0, MODE_ALARM, MODE_BEEP } audio_mode_t;

static TaskHandle_t s_task;
static esp_codec_dev_handle_t s_codec;
static bool s_output_open;

static volatile bool s_playing;
static volatile bool s_stop_req;
static volatile audio_mode_t s_mode;
static volatile uint8_t s_target_vol;
static volatile uint32_t s_ramp_ms;
static volatile uint32_t s_start_vol;
static volatile uint8_t s_cur_vol;

static int16_t s_pcm[CHUNK_FRAMES * RV_AUDIO_CHANNELS];
static float s_phase;
static uint32_t s_frames;

static void output_close(void)
{
    if (!s_output_open) return;
    ESP_LOGI(TAG, "uscita chiusa (PA off)");
    (void)bsp_board_pa_set(false);
    (void)esp_codec_dev_close(s_codec);
    s_output_open = false;
}

static esp_err_t output_open(void)
{
    if (s_output_open) return ESP_OK;
    if (!s_codec) return ESP_ERR_INVALID_STATE;

    esp_codec_dev_sample_info_t fs = {
        .sample_rate = RV_AUDIO_RATE,
        .channel = RV_AUDIO_CHANNELS,
        .bits_per_sample = 16,
    };
    int ret = esp_codec_dev_open(s_codec, &fs);
    if (ret != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "apertura codec fallita (%d)", ret);
        return ESP_FAIL;
    }
    (void)esp_codec_dev_set_out_vol(s_codec, RV_AUDIO_CODEC_VOLUME);
    (void)esp_codec_dev_set_out_mute(s_codec, false);
    esp_err_t err = bsp_board_pa_set(true);
    ESP_LOGI(TAG, "uscita aperta: %d Hz, %d ch, vol codec %d, PA %s", RV_AUDIO_RATE, RV_AUDIO_CHANNELS,
             RV_AUDIO_CODEC_VOLUME, err == ESP_OK ? "ON (EXIO3)" : "OFF");
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "PA enable fallito: %s", esp_err_to_name(err));
        (void)esp_codec_dev_close(s_codec);
        return err;
    }
    s_output_open = true;
    return ESP_OK;
}

/** Ampiezza 0..1 con fade in/out di 5 ms per evitare click. */
static float envelope(uint32_t frame_in_beep)
{
    const uint32_t fade = RV_AUDIO_RATE / 200; /* 5 ms */
    if (frame_in_beep < fade) return (float)frame_in_beep / (float)fade;
    if (frame_in_beep + fade >= BEEP_ON_FRAMES) {
        uint32_t remain = BEEP_ON_FRAMES - frame_in_beep;
        return remain ? (float)remain / (float)fade : 0.0f;
    }
    return 1.0f;
}

static void fill_chunk(int16_t *dst, int frames)
{
    const float dphi_a = 2.0f * (float)M_PI * FREQ_A / (float)RV_AUDIO_RATE;
    const float dphi_b = 2.0f * (float)M_PI * FREQ_B / (float)RV_AUDIO_RATE;

    for (int i = 0; i < frames; i++) {
        uint32_t f = s_frames;
        s_frames++;

        bool on;
        float dphi;
        uint32_t in_beep;

        if (s_mode == MODE_BEEP) {
            on = f < TEST_BEEP_FRAMES;
            in_beep = f;
            dphi = dphi_a;
        } else {
            uint32_t seg = f % BEEP_PERIOD_FRAMES;
            on = seg < BEEP_ON_FRAMES;
            in_beep = seg;
            dphi = (seg < BEEP_HALF_FRAMES) ? dphi_a : dphi_b;
        }

        /* rampa di volume */
        uint32_t ms = (uint32_t)((uint64_t)f * 1000u / RV_AUDIO_RATE);
        uint32_t target = s_target_vol;
        uint8_t vol;
        if (s_ramp_ms == 0 || ms >= s_ramp_ms) {
            vol = (uint8_t)target;
        } else {
            uint32_t span = target > s_start_vol ? target - s_start_vol : 0;
            vol = (uint8_t)(s_start_vol + (span * ms) / s_ramp_ms);
        }
        s_cur_vol = vol;

        float sample = 0.0f;
        if (on) {
            s_phase += dphi;
            if (s_phase > 2.0f * (float)M_PI) s_phase -= 2.0f * (float)M_PI;
            float amp = AMPLITUDE * ((float)vol / 100.0f) * envelope(in_beep);
            sample = sinf(s_phase) * amp;
        }

        int16_t v = (int16_t)(sample * 32767.0f);
        for (int c = 0; c < RV_AUDIO_CHANNELS; c++) dst[i * RV_AUDIO_CHANNELS + c] = v;
    }
}

static bool pattern_finished(void)
{
    if (s_mode == MODE_BEEP) return s_frames >= TEST_BEEP_FRAMES;
    return false;
}

static void audio_task(void *arg)
{
    (void)arg;
    for (;;) {
        if (!s_playing) {
            output_close();
            s_cur_vol = 0;
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            continue;
        }
        if (output_open() != ESP_OK) {
            s_playing = false;
            continue;
        }

        int frames = CHUNK_FRAMES;
        if (s_mode == MODE_BEEP && s_frames + (uint32_t)frames > TEST_BEEP_FRAMES) {
            frames = (int)(TEST_BEEP_FRAMES - s_frames);
        }
        if (frames <= 0) frames = 1;

        fill_chunk(s_pcm, frames);
        int ret = esp_codec_dev_write(s_codec, s_pcm, frames * RV_AUDIO_CHANNELS * (int)sizeof(int16_t));
        if (ret != ESP_CODEC_DEV_OK) {
            ESP_LOGW(TAG, "write codec fallita (%d): stop", ret);
            s_playing = false;
            continue;
        }

        if (s_stop_req || pattern_finished()) s_playing = false;
    }
}

esp_err_t rv_audio_init(void)
{
    s_codec = bsp_audio_codec_speaker_init();
    if (!s_codec) {
        ESP_LOGW(TAG, "codec ES8311 non disponibile: audio disabilitato");
        return ESP_ERR_NOT_FOUND;
    }
    if (xTaskCreate(audio_task, "rv_audio", 4096, NULL, 6, &s_task) != pdPASS) return ESP_ERR_NO_MEM;
    ESP_LOGI(TAG, "audio pronto (%d Hz, %d ch)", RV_AUDIO_RATE, RV_AUDIO_CHANNELS);
    return ESP_OK;
}

static esp_err_t start(audio_mode_t mode, uint8_t volume, uint32_t ramp_ms)
{
    if (!s_task) return ESP_ERR_INVALID_STATE;
    if (volume > 100) volume = 100;
    if (volume == 0) volume = 1;

    s_stop_req = true;
    s_playing = false;
    /* attende che il task abbia chiuso l'output precedente */
    vTaskDelay(pdMS_TO_TICKS(60));

    s_mode = mode;
    s_target_vol = volume;
    s_ramp_ms = ramp_ms;
    s_start_vol = volume > 3 ? (uint8_t)(volume / 3) : 1;
    s_frames = 0;
    s_phase = 0.0f;
    s_cur_vol = s_start_vol;
    s_stop_req = false;
    s_playing = true;
    xTaskNotifyGive(s_task);
    return ESP_OK;
}

esp_err_t rv_audio_play_alarm(uint8_t volume, uint32_t ramp_ms)
{
    esp_err_t err = start(MODE_ALARM, volume, ramp_ms);
    if (err == ESP_OK) ESP_LOGI(TAG, "sveglia audio: volume %u, rampa %" PRIu32 " ms", volume, ramp_ms);
    return err;
}

esp_err_t rv_audio_test_beep(uint8_t volume)
{
    return start(MODE_BEEP, volume, 0);
}

void rv_audio_stop(void)
{
    s_stop_req = true;
    s_playing = false;
    s_mode = MODE_IDLE;
    s_cur_vol = 0;
}

bool rv_audio_is_playing(void)
{
    return s_playing;
}

uint8_t rv_audio_current_volume(void)
{
    return s_cur_vol;
}
