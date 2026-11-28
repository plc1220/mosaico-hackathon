// SPDX-License-Identifier: Apache-2.0
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "explorer_store.h"
#include "catalog_default.h"

static uint8_t published[EXPLORER_CATALOG_MAX_BYTES], saved[EXPLORER_CATALOG_MAX_BYTES];
static size_t published_size, saved_size;
static esp_gsp_err_t save_result;
static unsigned writes;

static esp_gsp_err_t copy_snapshot(uint8_t *dst, size_t cap, size_t *n, const uint8_t *src, size_t size)
{
    if (!size) return ESP_GSP_ERR_NOT_FOUND;
    assert(size <= cap);
    memcpy(dst, src, size);
    *n = size;
    return ESP_GSP_OK;
}

static esp_gsp_err_t catalog(void *ctx, uint8_t *p, size_t cap, size_t *n)
{
    (void)ctx;
    return copy_snapshot(p, cap, n, published, published_size);
}

static esp_gsp_err_t installed(void *ctx, uint8_t *p, size_t cap, size_t *n)
{
    (void)ctx;
    return copy_snapshot(p, cap, n, saved, saved_size);
}

static esp_gsp_err_t save(void *ctx, const uint8_t *p, size_t n)
{
    (void)ctx;
    ++writes;
    if (save_result != ESP_GSP_OK) return save_result;
    assert(n <= sizeof(saved));
    memcpy(saved, p, n);
    saved_size = n;
    return ESP_GSP_OK;
}

static explorer_store_t *open_store(void)
{
    explorer_store_backend_t io = {.load_catalog = catalog, .load_installed = installed, .save_installed = save};
    explorer_store_t *s = NULL;
    assert(explorer_store_create(&io, &s) == ESP_GSP_OK);
    return s;
}

static void publish(const char *version, const char *page_title)
{
    published_size = sizeof(windowsill_default_catalog);
    memcpy(published, windowsill_default_catalog, published_size);
    memset(published + 8 + 25, 0, 16);
    memset(published + 8 + 149, 0, 25);
    memcpy(published + 8 + 25, version, strlen(version));
    memcpy(published + 8 + 149, page_title, strlen(page_title));
}

static void check_wire(void)
{
    publish("1.9.0", "First edition");
    for (size_t n = 0; n < published_size; ++n) assert(explorer_catalog_validate(published, n) != ESP_GSP_OK);
    assert(explorer_catalog_validate(published, published_size) == ESP_GSP_OK);
    const size_t corrupt[] = {4, 5, 6, 8, 8 + 24, 8 + 25, 8 + 148, 8 + 149 + 130, 8 + 149 + 150,
                              8 + 149 + 170, 8 + 149 + 153};
    for (size_t i = 0; i < sizeof(corrupt) / sizeof(corrupt[0]); ++i) {
        size_t n = corrupt[i];
        uint8_t previous = published[n];
        published[n] = 254;
        assert(explorer_catalog_validate(published, published_size) != ESP_GSP_OK);
        published[n] = previous;
    }
    publish("1.09.0", "First edition");
    assert(explorer_catalog_validate(published, published_size) != ESP_GSP_OK);
    publish("99999999999.0.0", "First edition");
    assert(explorer_catalog_validate(published, published_size) == ESP_GSP_OK);
    size_t record_bytes = published_size - 8;
    memcpy(published + published_size, published + 8, record_bytes);
    published[5] = 2;
    assert(explorer_catalog_validate(published, published_size + record_bytes) != ESP_GSP_OK);
    published_size = 0;
}

static void check_install_update_withdraw(void)
{
    explorer_store_t *s = open_store();
    assert(explorer_store_count(s) == 1);
    assert(explorer_store_install(s, 0) == ESP_GSP_OK && writes == 1);
    assert(explorer_store_install(s, 0) == ESP_GSP_OK && writes == 1);
    publish("1.10.0", "Second edition");
    assert(explorer_store_refresh(s) == ESP_GSP_OK);
    const explorer_store_item_t *item = explorer_store_item(s, 0);
    assert(item->update_available && !strcmp(item->installed->pages[0].title, "First edition"));
    save_result = ESP_GSP_FAIL;
    assert(explorer_store_install(s, 0) == ESP_GSP_FAIL);
    assert(item->update_available && !strcmp(item->installed->version, "1.9.0"));
    save_result = ESP_GSP_OK;
    assert(explorer_store_install(s, 0) == ESP_GSP_OK);
    item = explorer_store_item(s, 0);
    assert(!item->update_available && !strcmp(item->installed->pages[0].title, "Second edition"));
    published[6] = 1;
    assert(explorer_store_refresh(s) != ESP_GSP_OK);
    assert(!strcmp(explorer_store_item(s, 0)->available->version, "1.10.0"));
    publish("1.3.0", "Old offer");
    assert(explorer_store_refresh(s) == ESP_GSP_OK);
    assert(explorer_store_install(s, 0) == ESP_GSP_ERR_INVALID_STATE);
    published_size = 8;
    published[5] = 0;
    explorer_store_destroy(s);
    s = open_store();
    item = explorer_store_item(s, 0);
    assert(!item->available && item->installed && !strcmp(item->installed->version, "1.10.0"));
    assert(item->installed->pages[0].actions[0].target == EXPLORER_STORE_EXIT);
    save_result = ESP_GSP_ERR_INVALID_STATE;
    assert(explorer_store_remove(s, 0) == ESP_GSP_ERR_INVALID_STATE);
    save_result = ESP_GSP_OK;
    assert(explorer_store_refresh(s) == ESP_GSP_OK);
    saved[0] = 0;
    assert(explorer_store_refresh(s) != ESP_GSP_OK);
    assert(explorer_store_remove(s, 0) == ESP_GSP_ERR_INVALID_STATE);
    saved[0] = 'L';
    assert(explorer_store_refresh(s) == ESP_GSP_OK);
    assert(explorer_store_remove(s, 0) == ESP_GSP_OK && explorer_store_count(s) == 0 && saved_size == 8);
    explorer_store_destroy(s);
}

static void check_capacity(const char *file)
{
    FILE *f = fopen(file, "rb");
    assert(f);
    published_size = fread(published, 1, sizeof(published), f);
    assert(published_size == EXPLORER_CATALOG_MAX_BYTES && fgetc(f) == EOF);
    fclose(f);
    explorer_store_t *s = open_store();
    for (size_t i = 0; i < EXPLORER_STORE_MAX_APPS; ++i) assert(explorer_store_install(s, i) == ESP_GSP_OK);
    assert(saved_size == EXPLORER_CATALOG_MAX_BYTES);
    published_size = 0; /* A single bundled app is available, the other eight are installed-only. */
    assert(explorer_store_refresh(s) == ESP_GSP_OK && explorer_store_count(s) == 9);
    assert(explorer_store_install(s, 0) == ESP_GSP_ERR_INVALID_SIZE);
    assert(explorer_store_remove(s, 1) == ESP_GSP_OK);
    assert(explorer_store_install(s, 0) == ESP_GSP_OK);
    explorer_store_destroy(s);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    check_wire();
    check_install_update_withdraw();
    check_capacity(argv[1]);
    puts("Wire validation, transactional persistence, explicit updates, recovery, withdrawal and capacity passed.");
    return 0;
}
