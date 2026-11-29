#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t id;
    const char *name;
    const uint8_t *data;
    size_t len;
} rv_sound_t;

/* Suonerie incorporate: l'id 0 e' riservato al bip sintetico. */
extern const rv_sound_t rv_sounds[];
extern const int rv_sounds_count;
