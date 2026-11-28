// SPDX-License-Identifier: Apache-2.0
#include "device_interaction.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "interaction_gesture.h"
#include "mosaico_module_interact.h"

enum { SAMPLE_MS = 20, DISCOVERY_MS = 500, QUEUE_DEPTH = 8 };
static const char *TAG = "interaction_keys";

static struct {
    esp_gsp_handle_t ui;
    windowsill_handle_t controller;
    QueueHandle_t keys;
    void *timer;
} input;

/* GSP calls this on the same render task that dispatches touchscreen events. */
static void dispatch_key(esp_gsp_handle_t ui, void *unused)
{
    static const char *const names[] = {
        [WINDOWSILL_UP] = "up", [WINDOWSILL_DOWN] = "down",
        [WINDOWSILL_LEFT] = "left", [WINDOWSILL_RIGHT] = "right",
        [WINDOWSILL_OK] = "select", [WINDOWSILL_BACK] = "back",
    };
    (void)ui;
    (void)unused;
    windowsill_key_t key;
    if (xQueueReceive(input.keys, &key, 0) == pdTRUE) {
        esp_gsp_err_t result = windowsill_key(input.controller, key);
        ESP_LOGI(TAG, "Gesture %s (result %d)", names[key], (int)result);
    }
}

static bool interaction_present(mosaico_module_mgr_slot_t slot, mosaico_module_owner_state_t owner)
{
    mosaico_module_mgr_info_t status;
    return mosaico_module_mgr_get_info(slot, &status) == ESP_OK &&
           status.owner_state == owner && status.presence == MOSAICO_MODULE_PRESENCE_PRESENT &&
           status.descriptor_state == MOSAICO_MODULE_DESCRIPTOR_VALID &&
           status.eeprom.board_type == MOSAICO_BOARD_TYPE_INTERACT;
}

static void read_keys(mosaico_interact_handle_t module, mosaico_module_mgr_slot_t slot)
{
    interaction_gesture_t gesture = {0};
    if (!input.timer) input.timer = esp_gsp_timer_create(input.ui, SAMPLE_MS, dispatch_key, NULL);
    if (!input.timer) {
        ESP_LOGW(TAG, "Could not allocate the module input timer");
        return;
    }
    while (interaction_present(slot, MOSAICO_MODULE_OWNER_CLAIMED)) {
        mosaico_interact_inputs_t sample;
        if (mosaico_interact_read_inputs(module, &sample) != ESP_OK) break;
        uint32_t now_ms = (uint32_t)xTaskGetTickCount() * portTICK_PERIOD_MS;
        windowsill_key_t key;
        if (interaction_gesture_sample(&gesture, sample.left_pressed, sample.right_pressed, now_ms, &key)) {
            if (xQueueSend(input.keys, &key, 0) != pdTRUE) ESP_LOGW(TAG, "Module input queue full");
        }
        vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
    }
    xQueueReset(input.keys);
    if (esp_gsp_timer_delete(input.ui, input.timer) == ESP_GSP_OK) input.timer = NULL;
}

static void discover(void *unused)
{
    (void)unused;
    while (mosaico_module_mgr_init(NULL) != ESP_OK) vTaskDelay(pdMS_TO_TICKS(DISCOVERY_MS));
    for (;;) {
        for (int slot = 0; slot < MOSAICO_MODULE_MGR_SLOT_COUNT; ++slot) {
            if (!interaction_present(slot, MOSAICO_MODULE_OWNER_FREE)) continue;
            mosaico_interact_config_t config = MOSAICO_INTERACT_DEFAULT_CONFIG();
            config.slot = slot;
            config.led_brightness = 0;
            mosaico_interact_handle_t module = NULL;
            if (mosaico_interact_open(&config, &module) == ESP_OK) {
                ESP_LOGI(TAG, "Navigation enabled on %s slot", mosaico_module_mgr_slot_to_name(slot));
                read_keys(module, slot);
            }
            /* The BSP can return a partially acquired handle on open failure.
             * Retain it until the slot's GPIOs and lease are released. */
            while (module && mosaico_interact_close(module) != ESP_OK) vTaskDelay(pdMS_TO_TICKS(DISCOVERY_MS));
        }
        vTaskDelay(pdMS_TO_TICKS(DISCOVERY_MS));
    }
}

esp_err_t device_interaction_start(esp_gsp_handle_t ui, windowsill_handle_t controller)
{
    input.ui = ui;
    input.controller = controller;
    input.keys = xQueueCreate(QUEUE_DEPTH, sizeof(windowsill_key_t));
    if (!input.keys) return ESP_ERR_NO_MEM;
    if (xTaskCreate(discover, "interaction_nav", 4096, NULL, 3, NULL) != pdPASS) {
        vQueueDelete(input.keys);
        input.keys = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
