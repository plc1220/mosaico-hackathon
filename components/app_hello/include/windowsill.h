// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>

#include "esp_gsp.h"
#include "explorer_store.h"

typedef struct windowsill *windowsill_handle_t;

typedef enum {
    WINDOWSILL_UP, WINDOWSILL_DOWN, WINDOWSILL_LEFT, WINDOWSILL_RIGHT,
    WINDOWSILL_OK, WINDOWSILL_BACK
} windowsill_key_t;

/* Dispatch one navigation gesture on the shared UI loop. */
esp_gsp_err_t windowsill_key(windowsill_handle_t handle, windowsill_key_t key);

#define WINDOWSILL_DEFAULT_VOLUME 45U

/* The adapter applies the requested value and returns ESP_GSP_OK on success. */
typedef esp_gsp_err_t (*windowsill_set_brightness_fn)(void *context, unsigned percent);
typedef esp_gsp_err_t (*windowsill_set_wallpaper_fn)(void *context, unsigned wallpaper);

/* Queue foreground game startup and return ESP_GSP_OK on acceptance. */
typedef esp_gsp_err_t (*windowsill_launch_fn)(void *context);

/* Track 0 selects Wonderland, track 1 Quiet view. Successful pause releases the speaker. */
typedef struct {
    esp_gsp_err_t (*set_playing)(void *context, unsigned track, bool playing);
    bool (*is_playing)(void *context);
    /* Percentage from 0 (mute) to 100. Changes also apply to an active stream. */
    unsigned (*get_volume)(void *context);
    esp_gsp_err_t (*set_volume)(void *context, unsigned percent);
} windowsill_music_backend_t;

/* On the UI loop, attach to a loaded desk scene. Brightness ranges from 5 to 100 percent in steps of 5.
 * Wallpaper indices are stable stored values: 0 Daybreak, 1 Dusk, 2 My picture. */
esp_gsp_err_t windowsill_create(esp_gsp_handle_t ui, unsigned brightness, unsigned wallpaper,
                                windowsill_set_brightness_fn set_brightness,
                                windowsill_set_wallpaper_fn set_wallpaper, windowsill_launch_fn launch_game,
                                const explorer_store_backend_t *store_backend, void *context,
                                windowsill_handle_t *out);

/* Attach the platform player on the UI loop before dispatching input. */
void windowsill_attach_music(windowsill_handle_t shell, const windowsill_music_backend_t *backend);

/* Restore the launcher from the foreground game on the shared UI loop. */
esp_gsp_err_t windowsill_resume(windowsill_handle_t handle);

/* Stop event dispatch before detaching. A failed unregister retains the handle. */
esp_gsp_err_t windowsill_destroy(windowsill_handle_t *owned);
