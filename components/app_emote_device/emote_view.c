// SPDX-License-Identifier: Apache-2.0
#include "emote_view.h"

#include <stdbool.h>
#include <stdatomic.h>
#include <string.h>

#include "core/gfx_timer.h"
#include "emote_gen_player.h"
#include "esp_heap_caps.h"
#include "esp_partition.h"

enum {
    FRAME_BYTES = EMOTE_VIEW_SIZE * EMOTE_VIEW_SIZE * sizeof(uint16_t),
    DISPLAY_FPS = 25,
    FLUSH_ROWS = 16,
    GFX_STACK_BYTES = 6 * 1024,
};

/* The adapter and GSP can each own one reference. Only the gfx renderer
 * changes pixels, and only while GSP has no reference to that frame. */
typedef struct {
    atomic_uint references;
    uint16_t *pixels;
} canvas_frame_t;

static struct {
    esp_gsp_handle_t ui;
    uint16_t bind;
    emote_gen_player_handle_t player;
    uint16_t *working;
    canvas_frame_t *frames[2];
    bool pending;
} view;

static void release_frame(void *context)
{
    canvas_frame_t *frame = context;
    if (atomic_fetch_sub(&frame->references, 1) == 1) {
        heap_caps_free(frame->pixels);
        heap_caps_free(frame);
    }
}

/* Runs on the gfx task. A full GSP queue or a busy frame pool skips only
 * this submission. The timer retries even if the clip stops on this frame. */
static void publish_pending(void *unused)
{
    (void)unused;
    if (!view.pending) return;
    for (size_t i = 0; i < sizeof(view.frames) / sizeof(view.frames[0]); ++i) {
        canvas_frame_t *frame = view.frames[i];
        unsigned expected = 1;
        if (!atomic_compare_exchange_strong(&frame->references, &expected, 2)) continue;
        memcpy(frame->pixels, view.working, FRAME_BYTES);
        esp_gsp_err_t result = esp_gsp_canvas_try_push(
            view.ui, view.bind, frame->pixels, EMOTE_VIEW_SIZE * sizeof(uint16_t),
            release_frame, frame);
        if (result == ESP_GSP_OK) {
            view.pending = false;
        } else {
            release_frame(frame);
        }
        return;
    }
}

static void copy_flush(int x1, int y1, int x2, int y2, const void *data,
                       emote_gen_player_handle_t player)
{
    const uint16_t *source = data;
    size_t width = (size_t)(x2 - x1);
    for (int y = y1; y < y2; ++y) {
        memcpy(view.working + (size_t)y * EMOTE_VIEW_SIZE + x1, source,
               width * sizeof(*source));
        source += width;
    }
    if (gfx_disp_is_flushing_last(emote_gen_player_get_disp(player))) {
        view.pending = true;
    }
    emote_gen_player_notify_flush_finished(player);
}

static void release_buffers(void)
{
    for (size_t i = 0; i < sizeof(view.frames) / sizeof(view.frames[0]); ++i) {
        if (view.frames[i]) release_frame(view.frames[i]);
        view.frames[i] = NULL;
    }
    heap_caps_free(view.working);
    view.working = NULL;
}

/* During init failure the transport is still entirely private to the player.
 * After playback starts, accepted canvas references may outlive close. */
static void release_player(void)
{
    emote_gen_player_deinit(view.player);
    view.player = NULL;
    release_buffers();
    view.pending = false;
}

/* The mmap library also accepts a legacy header and trusts its payload size
 * before checksumming it. Recognize a missing or partially written v1 pack
 * before handing its length to the library. */
static esp_err_t check_pack_header(void)
{
    const esp_partition_t *partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "emote_gen");
    if (!partition) return ESP_ERR_NOT_FOUND;
    struct {
        char magic[4];
        uint32_t version, name_size, member_count, checksum, payload_size;
        uint32_t reserved[2];
    } header;
    esp_err_t result = esp_partition_read(partition, 0, &header, sizeof(header));
    if (result != ESP_OK) return result;
    uint64_t table_size = (12ULL + header.name_size) * header.member_count;
    if (memcmp(header.magic, "MMAP", 4) || header.version != 0x10000 ||
        !header.name_size || !header.member_count || table_size >= header.payload_size ||
        header.payload_size > partition->size - sizeof(header)) {
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

static esp_err_t prepare_playback(size_t *count)
{
    const emote_gen_player_data_t assets = {
        .type = EMOTE_GEN_PLAYER_SOURCE_PARTITION,
        .source.partition_label = "emote_gen",
        .flags.mmap_enable = 1,
    };
    gfx_handle_t gfx = emote_gen_player_get_gfx_handle(view.player);
    esp_err_t result = gfx_emote_lock(gfx);
    if (result != ESP_OK) return result;
    result = emote_gen_player_mount_assets(view.player, &assets);
    if (result == ESP_OK) {
        *count = emote_gen_player_get_index_count(view.player);
        result = *count ? gfx_obj_set_visible(emote_gen_player_get_tip_label(view.player), false)
                        : ESP_ERR_NOT_FOUND;
    }
    if (result == ESP_OK && !gfx_timer_create(gfx, publish_pending, 1000 / DISPLAY_FPS, NULL)) {
        result = ESP_ERR_NO_MEM;
    }
    gfx_emote_unlock(gfx);
    return result;
}

esp_gsp_err_t emote_view_open(esp_gsp_handle_t ui, uint16_t bind, size_t *count)
{
    if (!ui || !count) return ESP_GSP_ERR_INVALID_ARG;
    *count = 0;
    if (view.ui) return ESP_GSP_ERR_INVALID_STATE;
    esp_err_t result = check_pack_header();
    if (result != ESP_OK) return result;
    const unsigned caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    view.working = heap_caps_calloc(1, FRAME_BYTES, caps);
    if (!view.working) return ESP_GSP_ERR_NO_MEM;
    for (size_t i = 0; i < sizeof(view.frames) / sizeof(view.frames[0]); ++i) {
        canvas_frame_t *frame = heap_caps_malloc(sizeof(*frame), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!frame) {
            release_buffers();
            return ESP_GSP_ERR_NO_MEM;
        }
        frame->pixels = heap_caps_aligned_alloc(64, FRAME_BYTES, caps);
        atomic_init(&frame->references, 1);
        view.frames[i] = frame;
        if (!frame->pixels) {
            release_buffers();
            return ESP_GSP_ERR_NO_MEM;
        }
    }
    const emote_gen_player_config_t config = {
        .gfx_emote = { .h_res = EMOTE_VIEW_SIZE, .v_res = EMOTE_VIEW_SIZE, .fps = DISPLAY_FPS },
        .buffers = { .buf_pixels = EMOTE_VIEW_SIZE * FLUSH_ROWS },
        .task = { .task_priority = 5, .task_stack = GFX_STACK_BYTES, .task_affinity = -1 },
        .flush_cb = copy_flush,
    };
    view.ui = ui;
    view.bind = bind;
    view.player = emote_gen_player_init(&config);
    result = view.player ? prepare_playback(count) : ESP_ERR_NO_MEM;
    if (result != ESP_OK) {
        release_player();
        view.ui = NULL;
        *count = 0;
    }
    return result;
}

esp_gsp_err_t emote_view_play(size_t index, char *name, size_t size)
{
    if (!name || !size) return ESP_GSP_ERR_INVALID_ARG;
    if (!view.player) return ESP_GSP_ERR_INVALID_STATE;
    const emote_gen_player_index_entry_t *entry =
        emote_gen_player_get_index_entry(view.player, index);
    if (!entry) return ESP_GSP_ERR_NOT_FOUND;
    size_t length = strlen(entry->name);
    if (length >= size) return ESP_GSP_ERR_INVALID_SIZE;
    esp_err_t result = emote_gen_player_anim_now(view.player, index);
    if (result == ESP_OK) memcpy(name, entry->name, length + 1);
    return result;
}

esp_gsp_err_t emote_view_close(void)
{
    if (!view.ui) return ESP_GSP_OK;
    release_player();
    esp_gsp_err_t result = esp_gsp_canvas_stop(view.ui, view.bind);
    if (result == ESP_GSP_OK) view.ui = NULL;
    return result;
}
