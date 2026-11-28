// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "esp_gsp.h"

typedef struct host_music host_music_t;

/* The simulator UI thread owns this lazy player and all control calls. */
esp_gsp_err_t host_music_set(host_music_t **player, unsigned track, bool playing, unsigned volume);
esp_gsp_err_t host_music_set_volume(host_music_t *player, unsigned percent);
bool host_music_playing(const host_music_t *player);
void host_music_destroy(host_music_t **player);
