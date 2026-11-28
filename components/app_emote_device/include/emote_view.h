// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_gsp.h"

enum { EMOTE_VIEW_SIZE = 360 };

/* One player per launcher. The UI loop owns open, play and close. The adapter
 * borrows the RGB565 canvas until close and rolls back a failed open. */
esp_gsp_err_t emote_view_open(esp_gsp_handle_t ui, uint16_t bind, size_t *count);
/* Returns the selected pack entry's name after playback starts. */
esp_gsp_err_t emote_view_play(size_t index, char *name, size_t size);
/* Safe to repeat, including after a failed open. */
esp_gsp_err_t emote_view_close(void);
