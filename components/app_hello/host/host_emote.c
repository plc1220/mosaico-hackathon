// SPDX-License-Identifier: Apache-2.0
#include "emote_view.h"
#include "gfx_eaf_dec.h"
#include "host_emote_index.h"

#include <stdlib.h>
#include <string.h>

/* The sim bridge dispatches the UI, timer and canvas callbacks on one thread. */
static struct {
    esp_gsp_handle_t ui;
    uint16_t bind;
    void *timer;
    uint16_t *pixels;
    eaf_dec_handle_t decoder;
    const host_clip_t *clip;
    int frame, last_frame;
    bool crossed_stop;
} player;

static void draw(const esp_gsp_canvas_surface_t *surface, void *context)
{
    (void)context;
    for (size_t y = 0; y < surface->height; ++y) {
        const uint16_t *src = player.pixels + (surface->y + y) * EMOTE_VIEW_SIZE + surface->x;
        uint8_t *dst = (uint8_t *)surface->pixels + y * surface->stride_bytes;
        memcpy(dst, src, surface->width * sizeof(*src));
    }
}

static esp_gsp_err_t show_frame(int frame)
{
    size_t size = EMOTE_VIEW_SIZE * EMOTE_VIEW_SIZE * sizeof(*player.pixels);
    if (eaf_dec_decode_frame(player.decoder, frame, (uint8_t *)player.pixels, size, false) != ESP_OK) {
        return ESP_GSP_FAIL;
    }
    player.frame = frame;
    return esp_gsp_canvas_invalidate(player.ui, player.bind);
}

static void advance(esp_gsp_handle_t ui, void *context)
{
    (void)ui;
    (void)context;
    if (!player.clip) return;

    int next = player.frame + 1;
    if (player.clip->second_mark >= 0 && next == player.clip->second_mark) {
        next = player.clip->first_mark;
    } else if (player.clip->second_mark < 0 && player.frame == player.clip->first_mark && !player.crossed_stop) {
        /* The upstream one-mark plan shares its boundary frame between its two segments. */
        player.crossed_stop = true;
        return;
    }
    if (next <= player.last_frame && show_frame(next) != ESP_GSP_OK) {
        fprintf(stderr, "Emote Player could not render frame %d\n", next);
        player.clip = NULL;
    }
}

esp_gsp_err_t emote_view_open(esp_gsp_handle_t ui, uint16_t bind, size_t *count)
{
    if (!ui || !count) return ESP_GSP_ERR_INVALID_ARG;
    if (player.ui) return ESP_GSP_ERR_INVALID_STATE;
    *count = 0;
    player.pixels = calloc(EMOTE_VIEW_SIZE * EMOTE_VIEW_SIZE, sizeof(*player.pixels));
    if (!player.pixels) return ESP_GSP_ERR_NO_MEM;

    esp_gsp_err_t err = esp_gsp_canvas_set_draw_cb(ui, bind, draw, NULL);
    if (err != ESP_GSP_OK) {
        free(player.pixels);
        player.pixels = NULL;
        return err;
    }
    player.ui = ui;
    player.bind = bind;
    player.timer = esp_gsp_timer_create(ui, 40, advance, NULL); /* Upstream plays at 25 fps. */
    if (!player.timer) {
        emote_view_close();
        return ESP_GSP_ERR_NO_MEM;
    }
    *count = host_clip_count;
    return ESP_GSP_OK;
}

esp_gsp_err_t emote_view_play(size_t index, char *name, size_t size)
{
    if (!player.ui) return ESP_GSP_ERR_INVALID_STATE;
    if (index >= host_clip_count || !name || !size) return ESP_GSP_ERR_INVALID_ARG;
    const host_clip_t *clip = &host_clips[index];
    if (strlen(clip->name) >= size) return ESP_GSP_ERR_INVALID_SIZE;
    eaf_dec_handle_t decoder = NULL;
    if (eaf_dec_init(clip->eaf, clip->size, &decoder) != ESP_OK) return ESP_GSP_FAIL;
    if (player.decoder) eaf_dec_deinit(player.decoder);
    player.decoder = decoder;
    player.clip = NULL;
    /* gfx_anim_decoder_eaf excludes the packer's terminal frame. */
    player.last_frame = eaf_dec_get_total_frames(decoder) - 2;
    player.crossed_stop = false;
    esp_gsp_err_t err = show_frame(0);
    if (err == ESP_GSP_OK) {
        player.clip = clip;
        memcpy(name, clip->name, strlen(clip->name) + 1);
    }
    return err;
}

esp_gsp_err_t emote_view_close(void)
{
    if (!player.ui) return ESP_GSP_OK;
    if (player.timer) {
        esp_gsp_err_t err = esp_gsp_timer_delete(player.ui, player.timer);
        if (err != ESP_GSP_OK) return err;
        player.timer = NULL;
    }
    esp_gsp_err_t err = esp_gsp_canvas_stop(player.ui, player.bind);
    if (err != ESP_GSP_OK) return err;
    if (player.decoder) eaf_dec_deinit(player.decoder);
    free(player.pixels);
    memset(&player, 0, sizeof(player));
    return ESP_GSP_OK;
}
