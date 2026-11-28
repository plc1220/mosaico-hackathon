// SPDX-License-Identifier: Apache-2.0
#include "device_store.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "esp_iris.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

#define STORE_NAMESPACE "explorer_store"
#define CATALOG_SERVICE 0x4c58
#define SYNC_METHOD 1
#define FRAME_HEADER_BYTES 12

static esp_gsp_err_t read_blob(const char *key, uint8_t *data, size_t capacity, size_t *length)
{
    *length = 0;
    nvs_handle_t h;
    esp_err_t err = nvs_open(STORE_NAMESPACE, NVS_READONLY, &h);
    if (err == ESP_OK) {
        size_t size = capacity;
        err = nvs_get_blob(h, key, data, &size);
        nvs_close(h);
        if (err == ESP_OK) *length = size;
    }
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_GSP_ERR_NOT_FOUND;
    if (err == ESP_ERR_NVS_INVALID_LENGTH) return ESP_GSP_ERR_INVALID_SIZE;
    return err;
}

static esp_gsp_err_t write_blob(const char *key, const uint8_t *data, size_t length)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(STORE_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, key, data, length);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static esp_gsp_err_t load_catalog(void *unused, uint8_t *data, size_t capacity, size_t *length)
{
    (void)unused;
    return read_blob("catalog", data, capacity, length);
}

static esp_gsp_err_t load_installed(void *unused, uint8_t *data, size_t capacity, size_t *length)
{
    (void)unused;
    return read_blob("installed", data, capacity, length);
}

static esp_gsp_err_t save_installed(void *unused, const uint8_t *data, size_t length)
{
    (void)unused;
    return write_blob("installed", data, length);
}

const explorer_store_backend_t device_store_backend = {
    .load_catalog = load_catalog,
    .load_installed = load_installed,
    .save_installed = save_installed,
};

enum transfer_state { RECEIVING = 0, COMMITTING = 1, SAVED = 2, FAILED = 3 };

/* Iris serializes requests on its control executor. Only the commit task accesses
 * the buffer while COMMITTING. Its release store publishes the durable result. */
static struct {
    uint8_t *bytes;
    uint32_t checksum;
    uint16_t total;
    uint16_t received;
    atomic_int state;
} transfer;

static uint16_t read16(const uint8_t *p)
{
    return (uint16_t)p[0] | (uint16_t)p[1] << 8;
}

static uint32_t read32(const uint8_t *p)
{
    return (uint32_t)read16(p) | (uint32_t)read16(p + 2) << 16;
}

static void commit_catalog(void *unused)
{
    (void)unused;
    esp_err_t err = ESP_ERR_INVALID_CRC;
    if (esp_rom_crc32_le(0, transfer.bytes, transfer.total) == transfer.checksum) {
        err = explorer_catalog_validate(transfer.bytes, transfer.total);
        if (err == ESP_OK) err = write_blob("catalog", transfer.bytes, transfer.total);
    }
    atomic_store(&transfer.state, err == ESP_OK ? SAVED : FAILED);
    vTaskDelete(NULL);
}

static esp_err_t receive_chunk(uint32_t checksum, uint16_t total, uint16_t offset,
                               const uint8_t *chunk, size_t size)
{
    if (size == 0 || (size_t)offset + size > total) return ESP_ERR_INVALID_SIZE;
    int state = atomic_load(&transfer.state);
    bool matches = transfer.total == total && transfer.checksum == checksum;
    if (state == COMMITTING) {
        /* A repeated last request can see its pending receipt. The worker has the data. */
        return matches ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    if (!matches || state == FAILED) {
        if (offset != 0) return ESP_ERR_INVALID_STATE;
        if (!transfer.bytes) transfer.bytes = malloc(EXPLORER_CATALOG_MAX_BYTES);
        if (!transfer.bytes) return ESP_ERR_NO_MEM;
        transfer.checksum = checksum;
        transfer.total = total;
        transfer.received = 0;
        atomic_store(&transfer.state, RECEIVING);
    }
    if (offset < transfer.received) {
        if (offset + size > transfer.received || memcmp(transfer.bytes + offset, chunk, size)) {
            return ESP_ERR_INVALID_ARG;
        }
        return ESP_OK;
    }
    if (offset != transfer.received) return ESP_ERR_INVALID_STATE;
    memcpy(transfer.bytes + offset, chunk, size);
    transfer.received += (uint16_t)size;
    if (transfer.received == total) {
        atomic_store(&transfer.state, COMMITTING);
        if (xTaskCreate(commit_catalog, "catalog_commit", 4096, NULL, 4, NULL) != pdPASS) {
            atomic_store(&transfer.state, FAILED);
            return ESP_ERR_NO_MEM;
        }
    }
    return ESP_OK;
}

static esp_err_t catalog_rpc(const esp_iris_rpc_request_t *request, uint8_t *response,
                             size_t capacity, size_t *response_size, void *unused)
{
    (void)unused;
    const uint8_t *frame = request->payload;
    if (request->payload_size < FRAME_HEADER_BYTES || capacity < 3) return ESP_ERR_INVALID_SIZE;
    const uint32_t checksum = read32(frame + 4);
    const uint16_t total = read16(frame + 8);
    const uint16_t offset = read16(frame + 10);
    if (total < 8 || total > EXPLORER_CATALOG_MAX_BYTES) return ESP_ERR_INVALID_SIZE;
    if (memcmp(frame, "LXW1", 4) == 0) {
        esp_err_t err = receive_chunk(checksum, total, offset, frame + FRAME_HEADER_BYTES,
                                      request->payload_size - FRAME_HEADER_BYTES);
        if (err != ESP_OK) return err;
    } else if (memcmp(frame, "LXS1", 4) || request->payload_size != FRAME_HEADER_BYTES ||
               offset != 0 || transfer.total != total || transfer.checksum != checksum) {
        return ESP_ERR_INVALID_ARG;
    }
    response[0] = (uint8_t)atomic_load(&transfer.state);
    response[1] = (uint8_t)transfer.received;
    response[2] = (uint8_t)(transfer.received >> 8);
    *response_size = 3;
    return ESP_OK;
}

esp_err_t device_store_register_sync(void)
{
    return esp_iris_rpc_register(CATALOG_SERVICE, SYNC_METHOD, catalog_rpc, NULL);
}
