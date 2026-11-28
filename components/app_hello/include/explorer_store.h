// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_gsp.h"

#define EXPLORER_CATALOG_MAX_BYTES 12144U
#define EXPLORER_STORE_MAX_APPS 8U
#define EXPLORER_STORE_MAX_PAGES 8U
#define EXPLORER_STORE_EXIT 255U

typedef struct {
    const char *label;
    uint8_t target; /* Page index or EXPLORER_STORE_EXIT. */
} explorer_action_t;

typedef struct {
    const char *title;
    const char *lines[3];
    uint8_t action_count;
    explorer_action_t actions[2];
} explorer_page_t;

typedef struct {
    const char *id, *version, *title, *author, *description;
    uint8_t page_count;
    explorer_page_t pages[EXPLORER_STORE_MAX_PAGES];
} explorer_app_t;

typedef struct {
    const explorer_app_t *available;
    const explorer_app_t *installed;
    bool update_available;
} explorer_store_item_t;

typedef esp_gsp_err_t (*explorer_load_fn)(void *context, uint8_t *data, size_t capacity, size_t *length);

typedef struct {
    explorer_load_fn load_catalog;
    explorer_load_fn load_installed;
    esp_gsp_err_t (*save_installed)(void *context, const uint8_t *data, size_t length);
    void *context;
} explorer_store_backend_t;

typedef struct explorer_store explorer_store_t;

/* Synchronous, single UI-loop ownership. All callbacks must preserve previous data on failure. */
esp_gsp_err_t explorer_store_create(const explorer_store_backend_t *backend, explorer_store_t **out);
void explorer_store_destroy(explorer_store_t *store);
esp_gsp_err_t explorer_store_refresh(explorer_store_t *store);
size_t explorer_store_count(const explorer_store_t *store);
/* Pointers are borrowed until the next refresh, successful install/remove, or destroy. */
const explorer_store_item_t *explorer_store_item(const explorer_store_t *store, size_t index);
esp_gsp_err_t explorer_store_install(explorer_store_t *store, size_t index);
esp_gsp_err_t explorer_store_remove(explorer_store_t *store, size_t index);
/* Validate an entire LXPK v1 catalog, including lengths, IDs, versions and action targets. */
esp_gsp_err_t explorer_catalog_validate(const uint8_t *data, size_t length);
