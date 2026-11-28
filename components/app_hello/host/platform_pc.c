// SPDX-License-Identifier: Apache-2.0
#include <stdio.h>

#include "gsp_sim_bridge.h"
#include "host_keys.h"
#include "host_store.h"
#include "host_music.h"
#include "windowsill.h"
#include "wonderland_bridge.h"

static struct host_backend {
    windowsill_handle_t controller;
    unsigned brightness;
    unsigned wallpaper;
    unsigned volume;
    host_music_t *music;
} backend = { .volume = WINDOWSILL_DEFAULT_VOLUME };

static esp_gsp_err_t change_brightness(void *context, unsigned percent)
{
    struct host_backend *host = context;
    host->brightness = percent;
    fprintf(stderr, "windowsill: brightness=%u%%\n", percent);
    return ESP_GSP_OK;
}

static esp_gsp_err_t change_wallpaper(void *context, unsigned wallpaper)
{
    struct host_backend *host = context;
    host->wallpaper = wallpaper;
    fprintf(stderr, "windowsill: wallpaper=%u\n", wallpaper);
    return ESP_GSP_OK;
}

static esp_gsp_err_t change_playback(void *context, unsigned track, bool playing)
{
    struct host_backend *host = context;
    return host_music_set(&host->music, track, playing, host->volume);
}

static unsigned get_volume(void *context)
{
    struct host_backend *host = context;
    return host->volume;
}

static esp_gsp_err_t set_volume(void *context, unsigned percent)
{
    struct host_backend *host = context;
    esp_gsp_err_t err = host_music_set_volume(host->music, percent);
    if (err == ESP_GSP_OK) host->volume = percent;
    return err;
}

static bool is_playing(void *context)
{
    struct host_backend *host = context;
    return host_music_playing(host->music);
}

static const windowsill_music_backend_t music_backend = {
    .set_playing = change_playback,
    .is_playing = is_playing,
    .get_volume = get_volume,
    .set_volume = set_volume,
};

esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    backend.brightness = 50;
    backend.wallpaper = 0;
    wonderland_attach(ui, &backend.controller);
    esp_gsp_err_t err = windowsill_create(ui, backend.brightness, backend.wallpaper,
                             change_brightness, change_wallpaper, wonderland_request_launch, &host_store_backend,
                             &backend, &backend.controller);
    if (err == ESP_GSP_OK) {
        windowsill_attach_music(backend.controller, &music_backend);
        host_keys_start(ui, backend.controller);
    }
    return err;
}

void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    host_keys_stop(ui);
    wonderland_attach(NULL, NULL);
    const esp_gsp_err_t err = windowsill_destroy(&backend.controller);
    host_music_destroy(&backend.music);
    if (err != ESP_GSP_OK) {
        fprintf(stderr, "windowsill: cleanup failed (%d)\n", (int)err);
    }
}
