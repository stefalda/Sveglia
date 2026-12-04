#pragma once
/*
 * Audio: generazione toni di sveglia sul percorso ES8311 + NS4150B.
 *
 * Il BSP inizializza I2S in 24 kHz / 16 bit / stereo (config "voice");
 * qui generiamo PCM in software, quindi l'ampiezza (e la rampa di volume)
 * è controllata nel campione, mentre il volume del codec resta fisso.
 *
 * Nessun accesso al codec fuori dal task audio: le API sono thread-safe.
 */
#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/** Crea il task audio. Il codec è inizializzato dal BSP. */
esp_err_t rv_audio_init(void);

/**
 * Avvia il pattern di sveglia (beep alternati) con rampa di volume.
 * @param volume  volume finale 0..100
 * @param ramp_ms durata della rampa da volume iniziale (30% del target) al target
 */
esp_err_t rv_audio_play_alarm(uint8_t volume, uint32_t ramp_ms);

/**
 * Suoneria della sveglia: `tone_id` 0 = bip sintetico, >=1 = WAV incorporato
 * (vedi rv_sounds.h). Se il file non è riproducibile ricade sul bip.
 */
esp_err_t rv_audio_play_alarm_tone(uint8_t tone_id, uint8_t volume, uint32_t ramp_ms);

/**
 * Anteprima di una suoneria: una sola passata, max 3 s, poi si ferma.
 * Usata dal selettore della UI (non deve mai restare in loop).
 */
esp_err_t rv_audio_preview_tone(uint8_t tone_id, uint8_t volume);

/** Nome della suoneria per l'id (per la UI). */
const char *rv_audio_tone_name(uint8_t tone_id);

/** Numero di suonerie disponibili (incluso l'id 0 sintetico). */
int rv_audio_tone_count(void);

/** Beep singolo di test (diagnostica percorso audio). */
esp_err_t rv_audio_test_beep(uint8_t volume);

/** Interrompe la riproduzione e spegne l'amplificatore. */
void rv_audio_stop(void);

bool rv_audio_is_playing(void);

/** Volume corrente applicato (per diagnostica/UI). */
uint8_t rv_audio_current_volume(void);

/* ---------------------------------------------------------------- self-test */

typedef enum {
    RV_AUDIO_ST_IDLE = 0,
    RV_AUDIO_ST_RUNNING,
    RV_AUDIO_ST_PASS,
    RV_AUDIO_ST_FAIL,
} rv_audio_selftest_state_t;

typedef struct {
    rv_audio_selftest_state_t state;
    float signal_dbfs; /* livello del tono captato dal microfono */
    float floor_dbfs;  /* fondo (silenzio) misurato prima del tono */
    float delta_db;
} rv_audio_selftest_report_t;

/**
 * Test acustico in loopback: riproduce un tono a 1 kHz e legge il livello dal
 * microfono onboard. Verifica insieme amplificatore, speaker e microfono.
 * Dura ~1,5 s e non registra nulla. Ritorna ESP_ERR_INVALID_STATE se l'audio
 * è già occupato (sveglia in corso).
 */
esp_err_t rv_audio_selftest(uint8_t volume);

/** Esito dell'ultimo self-test (aggiornato in background). */
void rv_audio_selftest_report(rv_audio_selftest_report_t *out);

/* ---------------------------------------------------------------- colpi sul tavolo */

/**
 * Callback invocata quando viene rilevato un colpo sul piano d'appoggio:
 * `knocks` = 1 (colpo singolo) oppure 2 (secondo colpo entro la finestra).
 * Eseguita dal task audio: non chiamare LVGL da qui.
 */
typedef void (*rv_audio_knock_cb_t)(int knocks);
void rv_audio_set_knock_cb(rv_audio_knock_cb_t cb);

/**
 * Attiva/disattiva l'ascolto continuo per i colpi. Con l'ascolto attivo il
 * codec resta aperto (amplificatore spento) e vengono letti ~43 ms di audio per
 * volta: si calcola solo un livello RMS filtrato, nulla viene registrato.
 *
 * Non piu' utilizzabile: il BSP crea l'I2S in solo TX (niente microfono),
 * vedi espressif/esp-idf#19176.
 */
esp_err_t rv_audio_monitor_enable(bool enable);
