// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stddef.h>
#include <stdint.h>

#define COZY_MUSIC_SAMPLE_RATE 16000U

typedef enum {
    COZY_MUSIC_WONDERLAND = 0,
    COZY_MUSIC_QUIET_VIEW = 1
} cozy_music_mode_t;

typedef struct cozy_music cozy_music_t;

/* Own one renderer on a serialized audio task. Creation starts the first bar;
   NULL means an invalid mode or insufficient memory. */
cozy_music_t *cozy_music_create(cozy_music_mode_t mode);
void cozy_music_destroy(cozy_music_t *music);

/* A mode change affects subsequent notes and keeps position and reverb tails. */
void cozy_music_set_mode(cozy_music_t *music, cozy_music_mode_t mode);

/* Fill frames signed 16-bit mono samples at COZY_MUSIC_SAMPLE_RATE. No allocation
   or I/O. Pausing calls freezes musical time; resuming continues the same phrase. */
void cozy_music_render(cozy_music_t *music, int16_t *pcm, size_t frames);
