// SPDX-License-Identifier: Apache-2.0
#include "explorer_store.h"

#include <stdlib.h>
#include <string.h>

#include "catalog_default.h"

enum { HEADER_BYTES = 8, APP_BYTES = 149, PAGE_BYTES = 171 };
_Static_assert(HEADER_BYTES + EXPLORER_STORE_MAX_APPS *
               (APP_BYTES + EXPLORER_STORE_MAX_PAGES * PAGE_BYTES) == EXPLORER_CATALOG_MAX_BYTES,
               "Catalog capacity must match the LXPK v1 format");

typedef struct {
    explorer_app_t app;
    uint64_t version[3];
    const uint8_t *wire;
    size_t length;
} record_t;

typedef struct {
    size_t count;
    record_t entries[]; /* Original wire bytes follow the decoded entries. */
} snapshot_t;

struct explorer_store {
    explorer_store_backend_t backend;
    snapshot_t *catalog;
    snapshot_t *installed;
    bool installed_readable;
    explorer_store_item_t items[2 * EXPLORER_STORE_MAX_APPS];
    size_t count;
    uint8_t scratch[EXPLORER_CATALOG_MAX_BYTES];
};

static const uint8_t empty_snapshot[HEADER_BYTES] = {'L','X','P','K',1,0,0,0};

static bool lower_letter(uint8_t c)
{
    return c >= 'a' && c <= 'z';
}

static bool digit(uint8_t c)
{
    return c >= '0' && c <= '9';
}

/* Each field is ASCII, terminated and padded with zeros through its fixed width. */
static const char *text_field(const uint8_t *p, size_t width, bool optional)
{
    const uint8_t *end = memchr(p, 0, width);
    if (!end || (end == p && !optional) || (end > p && (p[0] == ' ' || end[-1] == ' '))) return NULL;
    for (const uint8_t *c = p; c < end; ++c) {
        if (!lower_letter(*c) && !(*c >= 'A' && *c <= 'Z') && !digit(*c) &&
            !strchr(" .,!?'()/-:", *c)) return NULL;
    }
    for (const uint8_t *c = end + 1; c < p + width; ++c) {
        if (*c != 0) return NULL;
    }
    return (const char *)p;
}

static bool valid_id(const char *s)
{
    if (!s || !lower_letter((uint8_t)*s)) return false;
    for (++s; *s; ++s) {
        if (*s == '-') {
            if (!lower_letter((uint8_t)s[1]) && !digit((uint8_t)s[1])) return false;
        } else if (!lower_letter((uint8_t)*s) && !digit((uint8_t)*s)) return false;
    }
    return true;
}

/* The wire limits the entire version to 15 characters, so each part fits uint64_t. */
static bool parse_version(const char *s, uint64_t parts[3])
{
    if (!s) return false;
    for (unsigned i = 0; i < 3; ++i) {
        if (!digit((uint8_t)*s) || (*s == '0' && digit((uint8_t)s[1]))) return false;
        uint64_t value = 0;
        while (digit((uint8_t)*s)) value = 10 * value + (unsigned)(*s++ - '0');
        parts[i] = value;
        if (i != 2 && *s++ != '.') return false;
    }
    return *s == 0;
}

static bool decode_page(explorer_page_t *page, const uint8_t *p, unsigned num_pages)
{
    page->title = text_field(p, 25, false);
    if (!page->title) return false;
    p += 25;
    for (unsigned i = 0; i < 3; ++i, p += 35) {
        page->lines[i] = text_field(p, 35, i == 2);
        if (!page->lines[i]) return false;
    }
    page->action_count = *p++;
    if (page->action_count > 2) return false;
    for (unsigned i = 0; i < 2; ++i, p += 20) {
        bool unused = i >= page->action_count;
        const char *label = text_field(p, 19, unused);
        uint8_t target = p[19];
        if (!label || (unused && (*label || target)) ||
            (target >= num_pages && target != EXPLORER_STORE_EXIT)) return false;
        page->actions[i] = (explorer_action_t){.label = label, .target = target};
    }
    return true;
}

static bool decode_record(record_t *entry, const uint8_t *p, size_t remaining)
{
    if (remaining < APP_BYTES) return false;
    explorer_app_t *app = &entry->app;
    app->id = text_field(p, 25, false);
    app->version = text_field(p + 25, 16, false);
    app->title = text_field(p + 41, 25, false);
    app->author = text_field(p + 66, 25, false);
    app->description = text_field(p + 91, 57, false);
    app->page_count = p[148];
    if (!valid_id(app->id) || !parse_version(app->version, entry->version) ||
        !app->title || !app->author || !app->description ||
        app->page_count == 0 || app->page_count > EXPLORER_STORE_MAX_PAGES) return false;
    entry->wire = p;
    entry->length = APP_BYTES + app->page_count * PAGE_BYTES;
    if (remaining < entry->length) return false;
    p += APP_BYTES;
    for (unsigned i = 0; i < app->page_count; ++i, p += PAGE_BYTES) {
        if (!decode_page(&app->pages[i], p, app->page_count)) return false;
    }
    return true;
}

static esp_gsp_err_t decode_snapshot(const uint8_t *data, size_t length, snapshot_t **out)
{
    if (!data || !out) return ESP_GSP_ERR_INVALID_ARG;
    if (length < HEADER_BYTES || length > EXPLORER_CATALOG_MAX_BYTES) return ESP_GSP_ERR_INVALID_SIZE;
    if (memcmp(data, "LXPK", 4) || data[6] || data[7]) return ESP_GSP_ERR_INVALID_ARG;
    if (data[4] != 1) return ESP_GSP_ERR_NOT_SUPPORTED;
    size_t count = data[5];
    if (count > EXPLORER_STORE_MAX_APPS) return ESP_GSP_ERR_INVALID_SIZE;
    snapshot_t *s = calloc(1, sizeof(*s) + count * sizeof(record_t) + length);
    if (!s) return ESP_GSP_ERR_NO_MEM;
    s->count = count;
    uint8_t *wire = (uint8_t *)(s->entries + count);
    memcpy(wire, data, length);
    size_t offset = HEADER_BYTES;
    for (size_t i = 0; i < count; ++i) {
        record_t *entry = &s->entries[i];
        if (!decode_record(entry, wire + offset, length - offset)) goto invalid;
        for (size_t j = 0; j < i; ++j) {
            if (!strcmp(entry->app.id, s->entries[j].app.id)) goto invalid;
        }
        offset += entry->length;
    }
    if (offset != length) goto invalid;
    *out = s;
    return ESP_GSP_OK;
invalid:
    free(s);
    return ESP_GSP_ERR_INVALID_ARG;
}

esp_gsp_err_t explorer_catalog_validate(const uint8_t *data, size_t length)
{
    snapshot_t *s = NULL;
    esp_gsp_err_t err = decode_snapshot(data, length, &s);
    free(s);
    return err;
}

static const record_t *find(const snapshot_t *snapshot, const char *id)
{
    for (size_t i = 0; i < snapshot->count; ++i) {
        if (!strcmp(snapshot->entries[i].app.id, id)) return &snapshot->entries[i];
    }
    return NULL;
}

static int compare_version(const record_t *a, const record_t *b)
{
    for (unsigned i = 0; i < 3; ++i) {
        if (a->version[i] != b->version[i]) return a->version[i] > b->version[i] ? 1 : -1;
    }
    return 0;
}

static void index_items(explorer_store_t *s)
{
    s->count = 0;
    for (size_t i = 0; i < s->catalog->count; ++i) {
        const record_t *available = &s->catalog->entries[i];
        const record_t *installed = find(s->installed, available->app.id);
        s->items[s->count++] = (explorer_store_item_t){
            .available = &available->app, .installed = installed ? &installed->app : NULL,
            .update_available = installed && compare_version(available, installed) > 0
        };
    }
    for (size_t i = 0; i < s->installed->count; ++i) {
        const explorer_app_t *app = &s->installed->entries[i].app;
        if (!find(s->catalog, app->id)) s->items[s->count++] = (explorer_store_item_t){.installed = app};
    }
}

static esp_gsp_err_t load(explorer_store_t *s, explorer_load_fn read, const uint8_t *fallback,
                          size_t fallback_length, snapshot_t **out)
{
    size_t length = 0;
    esp_gsp_err_t err = read(s->backend.context, s->scratch, sizeof(s->scratch), &length);
    if (err == ESP_GSP_ERR_NOT_FOUND) return decode_snapshot(fallback, fallback_length, out);
    if (err != ESP_GSP_OK) return err;
    return decode_snapshot(s->scratch, length, out);
}

void explorer_store_destroy(explorer_store_t *s)
{
    if (s) {
        free(s->installed);
        free(s->catalog);
        free(s);
    }
}

esp_gsp_err_t explorer_store_create(const explorer_store_backend_t *backend, explorer_store_t **out)
{
    if (!out) return ESP_GSP_ERR_INVALID_ARG;
    *out = NULL;
    if (!backend || !backend->load_catalog || !backend->load_installed || !backend->save_installed) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    explorer_store_t *s = calloc(1, sizeof(*s));
    if (!s) return ESP_GSP_ERR_NO_MEM;
    s->backend = *backend;
    esp_gsp_err_t err = decode_snapshot(windowsill_default_catalog, sizeof(windowsill_default_catalog), &s->catalog);
    if (err == ESP_GSP_OK) err = decode_snapshot(empty_snapshot, sizeof(empty_snapshot), &s->installed);
    if (err != ESP_GSP_OK) {
        explorer_store_destroy(s);
        return err;
    }
    index_items(s);
    /* Keep the shell usable with the bundled catalog if storage needs attention.
       The Store's explicit refresh returns the fault to the UI. */
    (void)explorer_store_refresh(s);
    *out = s;
    return ESP_GSP_OK;
}

esp_gsp_err_t explorer_store_refresh(explorer_store_t *s)
{
    if (!s) return ESP_GSP_ERR_INVALID_ARG;
    /* Re-read the saved snapshot on explicit refresh. Other host instances may
       have committed new packages. An invalid read must never authorize a write. */
    snapshot_t *installed = NULL;
    esp_gsp_err_t installed_err = load(s, s->backend.load_installed, empty_snapshot, sizeof(empty_snapshot), &installed);
    s->installed_readable = installed_err == ESP_GSP_OK;
    if (!s->installed_readable) return installed_err;
    free(s->installed);
    s->installed = installed;
    index_items(s);
    snapshot_t *next = NULL;
    esp_gsp_err_t err = load(s, s->backend.load_catalog, windowsill_default_catalog,
                             sizeof(windowsill_default_catalog), &next);
    if (err != ESP_GSP_OK) return err;
    free(s->catalog);
    s->catalog = next;
    index_items(s);
    return ESP_GSP_OK;
}

size_t explorer_store_count(const explorer_store_t *s) { return s ? s->count : 0; }

const explorer_store_item_t *explorer_store_item(const explorer_store_t *s, size_t index)
{
    return s && index < s->count ? &s->items[index] : NULL;
}

static esp_gsp_err_t commit_installation(explorer_store_t *s, const record_t *previous, const record_t *replacement)
{
    size_t count = s->installed->count + (replacement != NULL) - (previous != NULL);
    if (count > EXPLORER_STORE_MAX_APPS) return ESP_GSP_ERR_INVALID_SIZE;
    memcpy(s->scratch, empty_snapshot, HEADER_BYTES);
    s->scratch[5] = (uint8_t)count;
    size_t length = HEADER_BYTES;
    /* Every validated record fits the byte capacity whenever the count fits. */
    for (size_t i = 0; i < s->installed->count; ++i) {
        const record_t *entry = &s->installed->entries[i];
        if (entry == previous) continue;
        memcpy(s->scratch + length, entry->wire, entry->length);
        length += entry->length;
    }
    if (replacement) {
        memcpy(s->scratch + length, replacement->wire, replacement->length);
        length += replacement->length;
    }
    snapshot_t *next = NULL;
    esp_gsp_err_t err = decode_snapshot(s->scratch, length, &next);
    if (err != ESP_GSP_OK) return err;
    err = s->backend.save_installed(s->backend.context, s->scratch, length);
    if (err != ESP_GSP_OK) {
        if (err == ESP_GSP_ERR_INVALID_STATE) s->installed_readable = false;
        free(next);
        return err;
    }
    free(s->installed);
    s->installed = next;
    index_items(s);
    return ESP_GSP_OK;
}

esp_gsp_err_t explorer_store_install(explorer_store_t *s, size_t index)
{
    const explorer_store_item_t *item = explorer_store_item(s, index);
    if (!item) return ESP_GSP_ERR_INVALID_ARG;
    if (!s->installed_readable) return ESP_GSP_ERR_INVALID_STATE;
    if (!item->available) return ESP_GSP_ERR_NOT_FOUND;
    const record_t *next = find(s->catalog, item->available->id);
    const record_t *previous = find(s->installed, item->available->id);
    if (previous) {
        int comparison = compare_version(next, previous);
        if (comparison <= 0) return comparison == 0 ? ESP_GSP_OK : ESP_GSP_ERR_INVALID_STATE;
    }
    return commit_installation(s, previous, next);
}

esp_gsp_err_t explorer_store_remove(explorer_store_t *s, size_t index)
{
    const explorer_store_item_t *item = explorer_store_item(s, index);
    if (!item) return ESP_GSP_ERR_INVALID_ARG;
    if (!s->installed_readable) return ESP_GSP_ERR_INVALID_STATE;
    if (!item->installed) return ESP_GSP_ERR_NOT_FOUND;
    return commit_installation(s, find(s->installed, item->installed->id), NULL);
}
