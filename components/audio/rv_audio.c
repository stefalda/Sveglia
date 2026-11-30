#include "rv_audio.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

#include "bsp/esp-bsp.h"
#include "esp_codec_dev.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "rv_sounds.h"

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

/* self-test: tono 1 kHz, ~340 ms di fondo poi ~1 s di tono */
#define ST_FREQ 1000.0f
#define ST_FLOOR_CHUNKS 8
#define ST_TONE_CHUNKS 26
#define ST_SKIP_FLOOR 4 /* ignora il primo tratto (assestamento) */
#define ST_SKIP_TONE 3
#define ST_PASS_MIN_DELTA_DB 10.0f
#define ST_PASS_MIN_SIGNAL_DBFS (-45.0f)
#define RV_AUDIO_IN_GAIN_DB 40.0f

/* Rilevamento colpi sul piano d'appoggio: il colpo arriva al microfono come
 * impulso a bassa frequenza, quindi si filtra passa-basso e si confronta il
 * livello con il fondo adattivo. */
#define KNOCK_LP_HZ 250.0f
/* Misure sul campo (guadagno 24 dB): fondo -77 dBFS, rumore di stanza fino a
 * -66 dBFS, colpi sul comodino -38..-52 dBFS. La soglia sta 20 dB sopra il fondo
 * con un minimo assoluto prudente. */
#define KNOCK_ABS_DBFS (-62.0f) /* soglia assoluta sul segnale filtrato */
#define KNOCK_ONSET_DB 9.0f    /* salto richiesto in 11 ms: distingue un urto da un rumore stazionario */
#define KNOCK_HP_HZ 1500.0f     /* banda alta di confronto */
#define KNOCK_LF_DOMINANCE_DB 6.5f /* un urto sul tavolo è quasi tutto in bassa frequenza */
/* Un gesto deve iniziare dopo un silenzio: la digitazione su una tastiera sullo
 * stesso piano produce eventi isolati identici a un colpo (stesso livello, stesso
 * spettro), ma in sequenza ravvicinata. */
#define KNOCK_ISOLATION_MS 2500
#define KNOCK_SUB 4             /* sotto-finestre per chunk (~11 ms ciascuna) */
#define KNOCK_MON_GAIN_DB 24.0f /* guadagno d'ingresso in ascolto (meno rumore) */
#define KNOCK_ST_G_DB 40.0f     /* guadagno d'ingresso per il self-test */
#define KNOCK_MARGIN_DB 14.0f   /* sopra il fondo di rumore */
#define KNOCK_REFRACTORY_MS 120 /* isola l'urto, ma lascia passare un secondo colpo */
#define KNOCK_DOUBLE_MS 650     /* finestra per il colpo doppio (sul tavolo è più lenta) */
#define KNOCK_OPEN_GRACE_MS 450 /* assestamento dopo l'apertura del codec */
#define KNOCK_TAIL_GRACE_MS 300 /* coda della riproduzione (beep, sveglia) */

#define FREQ_A 880.0f
#define FREQ_B 660.0f
/* Fondo scala del tono: 0.85 lascia margine per non clippare prima dell'amplificatore. */
#define AMPLITUDE 0.85f

typedef enum { MODE_IDLE = 0, MODE_ALARM, MODE_BEEP, MODE_SELFTEST, MODE_FILE } audio_mode_t;

/* WAV in riproduzione (incorporato nel firmware) */
typedef struct {
    const uint8_t *pcm;
    size_t len;      /* byte di PCM */
    size_t pos;
    uint32_t rate;
    uint16_t channels;
} wav_stream_t;

static wav_stream_t s_wav;
static bool s_wav_loop;   /* la sveglia loopa, l'anteprima no */
static bool s_wav_done;   /* fine del file (in modalità non-loop) */
static uint32_t s_wav_max_frames; /* limite per l'anteprima (0 = nessuno) */

static TaskHandle_t s_task;
static esp_codec_dev_handle_t s_codec;
static bool s_output_open;
static bool s_pa_on;
static int s_in_gain_set = -1000;

static volatile bool s_playing;
static volatile bool s_stop_req;
static volatile audio_mode_t s_mode;
static volatile uint8_t s_target_vol;
static volatile uint32_t s_ramp_ms;
static volatile uint32_t s_start_vol;
static volatile uint8_t s_cur_vol;

/* I buffer di lavoro stanno in PSRAM: la RAM interna serve ai task e al Wi-Fi.
 * (esp_codec_dev copia i dati nel proprio buffer DMA, quindi va bene.) */
static int16_t *s_pcm;
static int16_t *s_mic;

/* stato monitoraggio colpi */
static volatile bool s_monitor;
static rv_audio_knock_cb_t s_knock_cb;
static float s_lp;         /* stato del filtro passa-basso */
static float s_sub_prev = -120.0f; /* ultimo livello di sotto-finestra */
static float s_hp_y, s_hp_x_prev;  /* stato del passa-alto (banda alta) */
static uint32_t s_reject_log_ms;
static uint32_t s_last_event_ms; /* ultimo evento rilevato (accettato o no) */
static float s_floor_db = -60.0f;
static uint32_t s_knock_last_ms;
static uint32_t s_knock_first_ms;
static int s_knock_count;
static bool s_mon_ready;           /* codec già assestato per l'ascolto */
static float s_peak_db = -120.0f;
static uint32_t s_peak_chunks;
static uint32_t s_mon_grace_until; /* fino a questo istante si ignora tutto */

/* stato self-test */
static rv_audio_selftest_report_t s_st;
static int s_st_chunk;
static float s_st_phase;
static double s_st_sum_floor, s_st_sum_tone;
static uint32_t s_st_n_floor, s_st_n_tone;
static float s_phase;
static uint32_t s_frames;

/** Estrae il chunk "data" e il formato da un WAV PCM. */
static bool wav_parse(const uint8_t *d, size_t n, wav_stream_t *out)
{
    if (!d || n < 44 || memcmp(d, "RIFF", 4) != 0 || memcmp(d + 8, "WAVE", 4) != 0) return false;
    size_t off = 12;
    uint16_t bits = 0, ch = 0;
    uint32_t rate = 0;
    const uint8_t *pcm = NULL;
    size_t pcm_len = 0;
    while (off + 8 <= n) {
        const char *id = (const char *)(d + off);
        uint32_t sz = (uint32_t)d[off + 4] | ((uint32_t)d[off + 5] << 8) | ((uint32_t)d[off + 6] << 16) |
                      ((uint32_t)d[off + 7] << 24);
        const uint8_t *body = d + off + 8;
        if (memcmp(id, "fmt ", 4) == 0 && sz >= 16) {
            ch = (uint16_t)(body[2] | (body[3] << 8));
            rate = (uint32_t)body[4] | ((uint32_t)body[5] << 8) | ((uint32_t)body[6] << 16) |
                   ((uint32_t)body[7] << 24);
            bits = (uint16_t)(body[14] | (body[15] << 8));
        } else if (memcmp(id, "data", 4) == 0) {
            pcm = body;
            pcm_len = sz;
        }
        off += 8 + sz + (sz & 1);
    }
    if (!pcm || bits != 16 || ch == 0 || rate == 0) return false;
    if (pcm_len > n - (size_t)(pcm - d)) pcm_len = n - (size_t)(pcm - d);
    out->pcm = pcm;
    out->len = pcm_len;
    out->pos = 0;
    out->rate = rate;
    out->channels = ch;
    return true;
}

static const rv_sound_t *sound_for_id(uint8_t tone_id)
{
    for (int i = 0; i < rv_sounds_count; i++) {
        if (rv_sounds[i].id == tone_id) return &rv_sounds[i];
    }
    return NULL;
}

static void output_close(void)
{
    if (!s_output_open) return;
    ESP_LOGI(TAG, "uscita chiusa (PA off)");
    (void)bsp_board_pa_set(false);
    s_pa_on = false;
    (void)esp_codec_dev_close(s_codec);
    s_output_open = false;
    s_mon_ready = false;
}

static void set_in_gain(float db)
{
    if ((int)db == s_in_gain_set) return;
    if (esp_codec_dev_set_in_gain(s_codec, db) == ESP_CODEC_DEV_OK) s_in_gain_set = (int)db;
}

static esp_err_t codec_open(bool with_pa)
{
    if (!s_codec) return ESP_ERR_INVALID_STATE;
    if (!s_output_open) {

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
    s_in_gain_set = -1000; /* da riapplicare */
        (void)esp_codec_dev_set_out_mute(s_codec, false);
        s_output_open = true;
        s_in_gain_set = -1000;
        ESP_LOGI(TAG, "codec aperto (%d Hz, %d ch, vol %d)", RV_AUDIO_RATE, RV_AUDIO_CHANNELS, RV_AUDIO_CODEC_VOLUME);
    }

    set_in_gain(with_pa ? KNOCK_ST_G_DB : KNOCK_MON_GAIN_DB);

    if (with_pa && !s_pa_on) {
        esp_err_t err = bsp_board_pa_set(true);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "PA enable fallito: %s", esp_err_to_name(err));
            output_close();
            return err;
        }
        s_pa_on = true;
        ESP_LOGI(TAG, "PA ON (EXIO3)");
    } else if (!with_pa && s_pa_on) {
        (void)bsp_board_pa_set(false);
        s_pa_on = false;
        ESP_LOGI(TAG, "PA off");
    }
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

static float dbfs_from_sum(double sum, uint32_t n)
{
    if (n == 0 || sum <= 0.0) return -120.0f;
    double rms = sqrt(sum / (double)n);
    return (float)(20.0 * log10(rms / 32768.0));
}

/** Un passo del self-test: scrive un chunk (silenzio o tono) e ne legge uno. */
static void selftest_step(void)
{
    const bool tone = s_st_chunk >= ST_FLOOR_CHUNKS;
    const int frames = CHUNK_FRAMES;

    for (int i = 0; i < frames; i++) {
        float v = 0.0f;
        if (tone) {
            s_st_phase += 2.0f * (float)M_PI * ST_FREQ / (float)RV_AUDIO_RATE;
            if (s_st_phase > 2.0f * (float)M_PI) s_st_phase -= 2.0f * (float)M_PI;
            v = 0.6f * sinf(s_st_phase);
        }
        const int16_t s16 = (int16_t)(v * 32767.0f);
        s_pcm[i * RV_AUDIO_CHANNELS] = s16;
        s_pcm[i * RV_AUDIO_CHANNELS + 1] = s16;
    }

    (void)esp_codec_dev_write(s_codec, s_pcm, frames * RV_AUDIO_CHANNELS * (int)sizeof(int16_t));

    const int idx = s_st_chunk;
    s_st_chunk++;

    /* il microfono sente il chunk precedente: l'offset di latenza è assorbito
     * dai chunk iniziali scartati in ciascuna fase */
    if (esp_codec_dev_read(s_codec, s_mic, frames * RV_AUDIO_CHANNELS * (int)sizeof(int16_t)) == ESP_CODEC_DEV_OK) {
        for (int i = 0; i < frames; i++) {
            const double v = s_mic[i * RV_AUDIO_CHANNELS];
            if (idx >= ST_SKIP_FLOOR && idx < ST_FLOOR_CHUNKS) {
                s_st_sum_floor += v * v;
                s_st_n_floor++;
            } else if (idx >= ST_FLOOR_CHUNKS + ST_SKIP_TONE) {
                s_st_sum_tone += v * v;
                s_st_n_tone++;
            }
        }
    }

    if ((idx + 1) >= (ST_FLOOR_CHUNKS + ST_TONE_CHUNKS)) {
        s_st.floor_dbfs = dbfs_from_sum(s_st_sum_floor, s_st_n_floor);
        s_st.signal_dbfs = dbfs_from_sum(s_st_sum_tone, s_st_n_tone);
        s_st.delta_db = s_st.signal_dbfs - s_st.floor_dbfs;
        const bool pass = (s_st.delta_db >= ST_PASS_MIN_DELTA_DB) && (s_st.signal_dbfs >= ST_PASS_MIN_SIGNAL_DBFS);
        s_st.state = pass ? RV_AUDIO_ST_PASS : RV_AUDIO_ST_FAIL;
        ESP_LOGI(TAG, "self-test: %s (segnale %.1f dBFS, fondo %.1f dBFS, delta %.1f dB)",
                 pass ? "SUPERATO" : "FALLITO", (double)s_st.signal_dbfs, (double)s_st.floor_dbfs,
                 (double)s_st.delta_db);
        s_playing = false;
        s_mode = MODE_IDLE;
    }
}

/**
 * Analizza il chunk in KNOCK_SUB sotto-finestre (~11 ms):
 *  - chunk_db: livello RMS dell'intero chunk, usato per inseguire il fondo;
 *  - sub_db / onset_db: livello e salto della sotto-finestra con l'attacco più
 *    netto. Un urto sul tavolo è un transiente con attacco rapidissimo, mentre
 *    la sua coda (o un rumore stazionario) non ha salti: così un colpo viene
 *    contato una volta sola e i rumori continui non passano.
 */
static void knock_analyze(int frames, float *chunk_db, float *sub_db, float *onset_db, float *hf_db)
{
    const float w = 2.0f * (float)M_PI * KNOCK_LP_HZ / (float)RV_AUDIO_RATE;
    const float a = w / (1.0f + w);
    const float wh = 2.0f * (float)M_PI * KNOCK_HP_HZ / (float)RV_AUDIO_RATE;
    const float ah = 1.0f / (1.0f + wh);
    const int sub = frames / KNOCK_SUB;

    double total = 0.0;
    float prev = s_sub_prev;
    float best_onset = -120.0f;
    float best_db = -120.0f;
    float best_hf = -120.0f;

    for (int k = 0; k < KNOCK_SUB; k++) {
        double acc = 0.0;
        double acc_hf = 0.0;
        for (int i = 0; i < sub; i++) {
            const float x = (float)s_mic[(k * sub + i) * RV_AUDIO_CHANNELS];
            s_lp += a * (x - s_lp);
            /* passa-alto del primo ordine: energia sopra ~800 Hz */
            s_hp_y = ah * (s_hp_y + x - s_hp_x_prev);
            s_hp_x_prev = x;
            acc += (double)s_lp * s_lp;
            acc_hf += (double)s_hp_y * s_hp_y;
            total += (double)s_lp * s_lp;
        }
        const float db = dbfs_from_sum(acc, (uint32_t)sub);
        const float onset = db - prev;
        if (onset > best_onset) {
            best_onset = onset;
            best_db = db;
            best_hf = dbfs_from_sum(acc_hf, (uint32_t)sub);
        }
        prev = db;
    }

    s_sub_prev = prev;
    *chunk_db = dbfs_from_sum(total, (uint32_t)frames);
    *sub_db = best_db;
    *onset_db = best_onset;
    *hf_db = best_hf;
}

static uint32_t now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static void knock_process(float db, float sub_db, float onset_db, float hf_db)
{
    const uint32_t now = now_ms();

    /* Inseguitore asimmetrico del fondo: scende in fretta verso i valori bassi e
     * sale lentamente. Così segue ronzio e rumore stazionario (che restano
     * costanti) ma non viene trascinato su da un colpo, che dura 1-2 chunk. */
    /* Scende in fretta verso il silenzio, sale lentissimo (costante ~6 min):
     * così un rumore continuo (musica, TV, ventola) NON alza la soglia, che
     * altrimenti finirebbe sopra il livello dei colpi. */
    if (db < s_floor_db) s_floor_db = 0.70f * s_floor_db + 0.30f * db;
    else s_floor_db = 0.9997f * s_floor_db + 0.0003f * db;
    if (s_floor_db < -95.0f) s_floor_db = -95.0f;
    if (s_floor_db > -20.0f) s_floor_db = -20.0f;

    const float thr = fmaxf(KNOCK_ABS_DBFS, s_floor_db + KNOCK_MARGIN_DB);
    /* un colpo è un ATTACCO netto, sopra soglia e DOMINATO DALLE BASSE FREQUENZE:
     * l'urto si trasmette meccanicamente al case, musica e voce hanno molta
     * energia sopra 800 Hz. */
    const bool strong = (onset_db >= KNOCK_ONSET_DB) && (sub_db >= thr);
    const float dominance = sub_db - hf_db;
    const bool mechanical = dominance >= KNOCK_LF_DOMINANCE_DB;
    const bool above = strong && mechanical;

    if (!above && (now - s_reject_log_ms) > 1000 && (onset_db >= KNOCK_ONSET_DB - 3.0f)) {
        s_reject_log_ms = now;
        if (!mechanical) {
            ESP_LOGI(TAG, "scartato (audio): %.1f dBFS, attacco %.1f dB, basse-alte %.1f dB", (double)sub_db,
                     (double)onset_db, (double)dominance);
        } else {
            ESP_LOGI(TAG, "scartato (debole): %.1f dBFS, attacco %.1f dB, basse-alte %.1f dB, soglia %.1f",
                     (double)sub_db, (double)onset_db, (double)dominance, (double)thr);
        }
    }

    if (above && (now - s_knock_last_ms) >= KNOCK_REFRACTORY_MS) {
        s_knock_last_ms = now;

        /* Il secondo colpo di una coppia è ravvicinato per definizione: il vincolo
         * di isolamento vale solo per INIZIARE un gesto. */
        const bool starting = (s_knock_count == 0);
        const uint32_t since_last = (s_last_event_ms == 0) ? UINT32_MAX : (now - s_last_event_ms);
        const bool isolated = since_last >= KNOCK_ISOLATION_MS;
        s_last_event_ms = now;
        if (starting && !isolated) {
            ESP_LOGI(TAG, "colpo ignorato: sequenza ravvicinata (%u ms dall'ultimo)", (unsigned)since_last);
            return;
        }

        const bool is_second = (s_knock_count > 0) && ((now - s_knock_first_ms) <= KNOCK_DOUBLE_MS);
        ESP_LOGI(TAG, "colpo: %.1f dBFS (attacco %.1f dB, basse-alte %.1f dB, fondo %.1f dBFS)%s", (double)sub_db,
                 (double)onset_db, (double)dominance, (double)s_floor_db, is_second ? " -> doppio" : "");
        if (is_second) {
            s_knock_count = 0;
            if (s_knock_cb) s_knock_cb(2);
        } else {
            /* il singolo NON viene applicato subito: si aspetta la finestra del
             * doppio, così "due colpi" è sempre il gesto fisso/spento e non
             * dipende dallo stato in cui si trovava lo schermo. */
            s_knock_count = 1;
            s_knock_first_ms = now;
        }
    }
}

/** Emette il colpo singolo quando la finestra del doppio è scaduta. */
static void knock_tick(void)
{
    if (s_knock_count == 1 && (now_ms() - s_knock_first_ms) > KNOCK_DOUBLE_MS) {
        s_knock_count = 0;
        if (s_knock_cb) s_knock_cb(1);
    }
}

/** Un passo di ascolto: codec aperto senza PA, legge un chunk e cerca colpi. */
static void monitor_step(void)
{
    if (s_playing) return; /* la sveglia/il beep sta suonando: non ascoltare */
    if (codec_open(false) != ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(500));
        return;
    }
    if (!s_mon_ready) {
        /* l'apertura del codec produce un transiente: si aspetta che si assesti */
        s_mon_ready = true;
        s_mon_grace_until = now_ms() + KNOCK_OPEN_GRACE_MS;
        s_lp = 0.0f;
        s_hp_y = 0.0f;
        s_hp_x_prev = 0.0f;
        s_sub_prev = -120.0f;
        s_floor_db = -60.0f;
        s_knock_count = 0;
    }
    const size_t want = CHUNK_FRAMES * RV_AUDIO_CHANNELS * sizeof(int16_t);
    if (esp_codec_dev_read(s_codec, s_mic, (int)want) != ESP_CODEC_DEV_OK) {
        vTaskDelay(pdMS_TO_TICKS(50));
        return;
    }
    if (s_playing) return;                    /* partita la riproduzione durante la lettura */
    if (now_ms() < s_mon_grace_until) return; /* assestamento / coda */

    float db = 0.0f, sub_db = 0.0f, onset_db = 0.0f, hf_db = -120.0f;
    knock_analyze(CHUNK_FRAMES, &db, &sub_db, &onset_db, &hf_db);
#if CONFIG_RV_AUDIO_KNOCK_TRACE
    if (sub_db > s_peak_db) s_peak_db = sub_db;
    if (++s_peak_chunks >= (5000 / 43)) { /* ~5 s */
        ESP_LOGI(TAG, "livello: picco %.1f dBFS, fondo %.1f dBFS, soglia %.1f dBFS", (double)s_peak_db,
                 (double)s_floor_db, (double)fmaxf(KNOCK_ABS_DBFS, s_floor_db + KNOCK_MARGIN_DB));
        s_peak_db = -120.0f;
        s_peak_chunks = 0;
    }
#endif
    knock_process(db, sub_db, onset_db, hf_db);
    knock_tick();
}

/** Un chunk di un WAV incorporato (il file è a 16 bit; mono o stereo). */
static void fill_chunk_file(int frames)
{
    const int ch = s_wav.channels;
    const size_t frame_bytes = (size_t)ch * sizeof(int16_t);
    for (int i = 0; i < frames; i++) {
        int16_t v = 0;
        if (s_wav.len >= frame_bytes) {
            if (s_wav.pos + frame_bytes > s_wav.len) {
                if (s_wav_loop) {
                    s_wav.pos = 0;
                } else {
                    s_wav_done = true; /* anteprima: una sola passata */
                }
            }
            if (!s_wav_done) {
                const uint8_t *p = s_wav.pcm + s_wav.pos;
                v = (int16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
                s_wav.pos += frame_bytes;
            }
        }

        /* rampa di volume come per il bip sintetico */
        const uint32_t ms = (uint32_t)((uint64_t)s_frames * 1000u / RV_AUDIO_RATE);
        uint32_t target = s_target_vol;
        uint8_t vol;
        if (s_ramp_ms == 0 || ms >= s_ramp_ms) {
            vol = (uint8_t)target;
        } else {
            uint32_t span = target > s_start_vol ? target - s_start_vol : 0;
            vol = (uint8_t)(s_start_vol + (span * ms) / s_ramp_ms);
        }
        s_cur_vol = vol;

        const float amp = AMPLITUDE * ((float)vol / 100.0f);
        const int16_t out = (int16_t)((float)v * amp);
        s_pcm[i * RV_AUDIO_CHANNELS] = out;
        s_pcm[i * RV_AUDIO_CHANNELS + 1] = out;
        s_frames++;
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
        if (s_playing) {
            if (codec_open(true) != ESP_OK) {
                s_playing = false;
                continue;
            }
            if (s_mode == MODE_SELFTEST) {
                selftest_step();
                continue;
            }

            if (s_mode == MODE_FILE) {
                fill_chunk_file(CHUNK_FRAMES);
                if (esp_codec_dev_write(s_codec, s_pcm, CHUNK_FRAMES * RV_AUDIO_CHANNELS * (int)sizeof(int16_t)) !=
                    ESP_CODEC_DEV_OK) {
                    ESP_LOGW(TAG, "write codec fallita: stop");
                    s_playing = false;
                } else if (s_stop_req || s_wav_done ||
                           (s_wav_max_frames && s_frames >= s_wav_max_frames)) {
                    s_playing = false;
                }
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
                s_mon_grace_until = now_ms() + KNOCK_TAIL_GRACE_MS;
            } else if (s_stop_req || pattern_finished()) {
                s_playing = false;
                s_mon_grace_until = now_ms() + KNOCK_TAIL_GRACE_MS;
            }
            continue;
        }

        if (s_monitor) {
            monitor_step(); /* ascolto colpi: codec aperto, PA spento, nessuna registrazione */
            continue;
        }

        output_close();
        s_cur_vol = 0;
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
}

esp_err_t rv_audio_init(void)
{
    if (!s_pcm) {
        s_pcm = heap_caps_malloc(CHUNK_FRAMES * RV_AUDIO_CHANNELS * sizeof(int16_t), MALLOC_CAP_SPIRAM);
        s_mic = heap_caps_malloc(CHUNK_FRAMES * RV_AUDIO_CHANNELS * sizeof(int16_t), MALLOC_CAP_SPIRAM);
        if (!s_pcm || !s_mic) {
            ESP_LOGE(TAG, "buffer audio non allocati in PSRAM");
            return ESP_ERR_NO_MEM;
        }
    }
    s_codec = bsp_audio_codec_speaker_init();
    if (!s_codec) {
        ESP_LOGW(TAG, "codec ES8311 non disponibile: audio disabilitato");
        return ESP_ERR_NOT_FOUND;
    }
    if (xTaskCreateWithCaps(audio_task, "rv_audio", 3072, NULL, 6, &s_task, MALLOC_CAP_SPIRAM) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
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
    s_wav_done = false;
    s_stop_req = false;
    s_playing = true;
    xTaskNotifyGive(s_task);
    return ESP_OK;
}

void rv_audio_set_knock_cb(rv_audio_knock_cb_t cb)
{
    s_knock_cb = cb;
}

esp_err_t rv_audio_monitor_enable(bool enable)
{
    if (!s_task) return ESP_ERR_INVALID_STATE;
    s_monitor = enable;
    ESP_LOGI(TAG, "ascolto colpi %s", enable ? "attivo" : "disattivo");
    if (enable) xTaskNotifyGive(s_task);
    return ESP_OK;
}

esp_err_t rv_audio_selftest(uint8_t volume)
{
    if (!s_task) return ESP_ERR_INVALID_STATE;
    if (s_playing) return ESP_ERR_INVALID_STATE; /* audio occupato (sveglia in corso) */

    /* il test deve essere ripetibile: volume minimo garantito */
    if (volume < 60) volume = 60;
    if (volume > 100) volume = 100;

    memset(&s_st, 0, sizeof(s_st));
    s_st.state = RV_AUDIO_ST_RUNNING;
    s_st_chunk = 0;
    s_st_phase = 0.0f;
    s_st_sum_floor = s_st_sum_tone = 0.0;
    s_st_n_floor = s_st_n_tone = 0;

    ESP_LOGI(TAG, "self-test audio: tono %d Hz, volume %u", (int)ST_FREQ, volume);
    return start(MODE_SELFTEST, volume, 0);
}

void rv_audio_selftest_report(rv_audio_selftest_report_t *out)
{
    if (!out) return;
    *out = s_st;
}

esp_err_t rv_audio_preview_tone(uint8_t tone_id, uint8_t volume)
{
    const rv_sound_t *snd = (tone_id == 0) ? NULL : sound_for_id(tone_id);
    if (!snd) return rv_audio_test_beep(volume); /* bip: una passata per definizione */

    if (!wav_parse(snd->data, snd->len, &s_wav) || s_wav.rate != RV_AUDIO_RATE) {
        return rv_audio_test_beep(volume);
    }
    s_wav_loop = false;
    s_wav_max_frames = 3 * RV_AUDIO_RATE; /* max 3 s di anteprima */
    ESP_LOGI(TAG, "anteprima \"%s\" (una passata)", snd->name);
    return start(MODE_FILE, volume, 0);
}

const char *rv_audio_tone_name(uint8_t tone_id)
{
    if (tone_id == 0) return "Bip";
    const rv_sound_t *snd = sound_for_id(tone_id);
    return snd ? snd->name : "Bip";
}

int rv_audio_tone_count(void)
{
    return rv_sounds_count + 1; /* id 0 = bip sintetico */
}

esp_err_t rv_audio_play_alarm_tone(uint8_t tone_id, uint8_t volume, uint32_t ramp_ms)
{
    const rv_sound_t *snd = (tone_id == 0) ? NULL : sound_for_id(tone_id);
    if (!snd) return rv_audio_play_alarm(volume, ramp_ms); /* bip sintetico */

    if (!wav_parse(snd->data, snd->len, &s_wav) || s_wav.rate != RV_AUDIO_RATE) {
        ESP_LOGW(TAG, "suoneria %u non riproducibile (rate %u): uso il bip", tone_id, (unsigned)s_wav.rate);
        return rv_audio_play_alarm(volume, ramp_ms);
    }
    ESP_LOGI(TAG, "suoneria \"%s\": %.1f s, %u ch", snd->name,
             (double)s_wav.len / (double)(s_wav.channels * 2 * RV_AUDIO_RATE), (unsigned)s_wav.channels);
    s_wav_loop = true;
    s_wav_max_frames = 0;
    return start(MODE_FILE, volume, ramp_ms);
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
