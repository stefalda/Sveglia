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

/** Beep singolo di test (diagnostica percorso audio). */
esp_err_t rv_audio_test_beep(uint8_t volume);

/** Interrompe la riproduzione e spegne l'amplificatore. */
void rv_audio_stop(void);

bool rv_audio_is_playing(void);

/** Volume corrente applicato (per diagnostica/UI). */
uint8_t rv_audio_current_volume(void);
