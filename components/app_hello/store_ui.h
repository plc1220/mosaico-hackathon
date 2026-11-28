// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "windowsill.h"

typedef enum { STORE_LIST, STORE_DETAIL, STORE_APP, STORE_EMOTE_DETAIL, STORE_EMOTE_PLAYER } store_screen_t;

/* Owned by the launcher, accessed only by its GSP event loop. */
typedef struct {
    esp_gsp_handle_t ui;
    explorer_store_backend_t backend;
    explorer_store_t *catalog;
    store_screen_t screen;
    size_t first;
    size_t selected;
    size_t list_index;
    unsigned card;
    size_t emote_index;
    size_t emote_count;
    void *voice_timer;
    const char *voice_status;
    bool confirm_remove;
    unsigned choices[5]; /* Two listings, Previous, Next and Home on a full page. */
    unsigned choice_count;
    unsigned focused;
} store_ui_t;

esp_gsp_err_t store_ui_open(store_ui_t *store);
esp_gsp_err_t store_ui_event(store_ui_t *store, const esp_gsp_event_t *event);
esp_gsp_err_t store_ui_key(store_ui_t *store, windowsill_key_t key, bool *home);
esp_gsp_err_t store_ui_close_player(store_ui_t *store);
