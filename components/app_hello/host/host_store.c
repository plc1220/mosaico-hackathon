// SPDX-License-Identifier: Apache-2.0
#include "host_store.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>

static const char *installed_path(void)
{
    const char *override = getenv("EXPLORER_INSTALLED_PATH");
    return override && *override ? override : WINDOWSILL_HOST_STORE_DIR "/installed.lxpk";
}

static esp_gsp_err_t read_path(const char *path, uint8_t *data, size_t capacity, size_t *length)
{
    *length = 0;
    FILE *file = fopen(path, "rb");
    if (!file) return errno == ENOENT ? ESP_GSP_ERR_NOT_FOUND : ESP_GSP_FAIL;
    size_t n = fread(data, 1, capacity, file);
    int extra = fgetc(file);
    esp_gsp_err_t err = ferror(file) ? ESP_GSP_FAIL : ESP_GSP_OK;
    if (extra != EOF) err = ESP_GSP_ERR_INVALID_SIZE;
    if (fclose(file) != 0) err = ESP_GSP_FAIL;
    if (err == ESP_GSP_OK) *length = n;
    return err;
}

static esp_gsp_err_t load_catalog(void *unused, uint8_t *data, size_t capacity, size_t *length)
{
    (void)unused;
    const char *path = getenv("EXPLORER_CATALOG_PATH");
    if (!path || !*path) path = WINDOWSILL_HOST_STORE_DIR "/catalog.lxpk";
    return read_path(path, data, capacity, length);
}

/* One UI thread per simulator. Compare the full previous snapshot under the
 * writer lock so two running previews cannot silently overwrite each other's installs. */
static struct {
    uint8_t previous[EXPLORER_CATALOG_MAX_BYTES];
    size_t length;
    bool exists;
    bool loaded;
} installed;

static esp_gsp_err_t load_installed(void *unused, uint8_t *data, size_t capacity, size_t *length)
{
    (void)unused;
    esp_gsp_err_t err = read_path(installed_path(), data, capacity, length);
    if (err == ESP_GSP_OK && *length > sizeof(installed.previous)) return ESP_GSP_ERR_INVALID_SIZE;
    if (err == ESP_GSP_OK || err == ESP_GSP_ERR_NOT_FOUND) {
        installed.exists = (err == ESP_GSP_OK);
        installed.length = *length;
        memcpy(installed.previous, data, *length);
        installed.loaded = true;
    }
    return err;
}

static esp_gsp_err_t replace_file(const char *path, const uint8_t *data, size_t length)
{
    size_t name_size = strlen(path) + sizeof(".XXXXXX");
    char *temporary = malloc(name_size);
    if (!temporary) return ESP_GSP_ERR_NO_MEM;
    snprintf(temporary, name_size, "%s.XXXXXX", path);
    int fd = mkstemp(temporary);
    if (fd < 0) { free(temporary); return ESP_GSP_FAIL; }
    esp_gsp_err_t err = ESP_GSP_OK;
    size_t offset = 0;
    while (offset < length) {
        ssize_t count = write(fd, data + offset, length - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { err = ESP_GSP_FAIL; break; }
        offset += (size_t)count;
    }
    if (err == ESP_GSP_OK && fsync(fd) != 0) err = ESP_GSP_FAIL;
    if (close(fd) != 0) err = ESP_GSP_FAIL;
    if (err == ESP_GSP_OK && rename(temporary, path) != 0) err = ESP_GSP_FAIL;
    if (err != ESP_GSP_OK) unlink(temporary);
    free(temporary);
    return err;
}

static esp_gsp_err_t save_installed(void *unused, const uint8_t *data, size_t length)
{
    (void)unused;
    if (!installed.loaded) return ESP_GSP_ERR_INVALID_STATE;
    if (length > sizeof(installed.previous)) return ESP_GSP_ERR_INVALID_SIZE;
    const char *path = installed_path();
    size_t name_size = strlen(path) + sizeof(".lock");
    char *lock_path = malloc(name_size);
    if (!lock_path) return ESP_GSP_ERR_NO_MEM;
    snprintf(lock_path, name_size, "%s.lock", path);
    int lock = open(lock_path, O_RDWR | O_CREAT, 0600);
    free(lock_path);
    if (lock < 0) return ESP_GSP_FAIL;
    esp_gsp_err_t err = ESP_GSP_ERR_INVALID_STATE;
    if (flock(lock, LOCK_EX | LOCK_NB) == 0) {
        uint8_t *current = malloc(sizeof(installed.previous));
        if (!current) {
            err = ESP_GSP_ERR_NO_MEM;
        } else {
            size_t n = 0;
            esp_gsp_err_t read_err = read_path(path, current, sizeof(installed.previous), &n);
            if ((read_err == ESP_GSP_ERR_NOT_FOUND && !installed.exists) ||
                (read_err == ESP_GSP_OK && installed.exists && n == installed.length &&
                 memcmp(current, installed.previous, n) == 0)) {
                err = replace_file(path, data, length);
            }
            free(current);
        }
    }
    close(lock);
    if (err == ESP_GSP_OK) {
        memcpy(installed.previous, data, length);
        installed.length = length;
        installed.exists = true;
    }
    return err;
}

const explorer_store_backend_t host_store_backend = {
    .load_catalog = load_catalog,
    .load_installed = load_installed,
    .save_installed = save_installed,
};
