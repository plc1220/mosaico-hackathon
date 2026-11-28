// SPDX-License-Identifier: Apache-2.0
#include "app_config.h"
#include "app_display.h"
#include "device_interaction.h"
#include "device_music.h"
#include "device_pip.h"
#include "device_store.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "iris_ota_support.h"
#include "iris_screen_mirror.h"
#include "nvs_flash.h"
#include "ui_bundle.h"
#include "windowsill.h"
#include "wonderland_bridge.h"

static const char *TAG = "lumo-os";

static struct {
    esp_gsp_handle_t ui;
    windowsill_handle_t controller;
    unsigned brightness;
} application;

static esp_gsp_err_t change_brightness(void *context, unsigned percent)
{
    unsigned *applied = context;
    esp_err_t err = app_display_set_brightness(percent);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Panel brightness change failed (%s)", esp_err_to_name(err));
        return ESP_GSP_ERR_INVALID_STATE;
    }
    err = app_config_save_brightness(percent);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Could not save brightness (%s)", esp_err_to_name(err));
        if (app_display_set_brightness(*applied) == ESP_OK) {
            return ESP_GSP_ERR_INVALID_STATE;
        }
        /* Rollback failed; keep the UI on the last confirmed panel level. */
        ESP_LOGW(TAG, "Brightness changed for this session only");
    }
    *applied = percent;
    return ESP_GSP_OK;
}

static esp_gsp_err_t change_wallpaper(void *context, unsigned wallpaper)
{
    (void)context;
    const esp_err_t err = app_config_save_wallpaper(wallpaper);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Could not save wallpaper (%s)", esp_err_to_name(err));
        return ESP_GSP_ERR_INVALID_STATE;
    }
    return ESP_GSP_OK;
}

void app_main(void)
{
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_boot_probe());
    ESP_ERROR_CHECK_WITHOUT_ABORT(nvs_flash_init());
    device_music_load_volume();
    ESP_ERROR_CHECK_WITHOUT_ABORT(device_pip_init());
    ESP_ERROR_CHECK_WITHOUT_ABORT(device_store_register_sync());
    iris_ota_support_start();

    esp_gsp_config_t config;
    const esp_err_t err = ui_bundle_open(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GSP UI unavailable (0x%x); Recovery RPC remains active", err);
        return;
    }
    esp_gsp_esp_lcd_config_t display;
    const esp_err_t display_err = app_display_init(&display);
    if (display_err != ESP_OK) {
        ESP_LOGE(TAG, "Display unavailable (0x%x); Recovery RPC remains active", display_err);
        return;
    }
    application.brightness = app_config_load_brightness();
    ESP_ERROR_CHECK_WITHOUT_ABORT(app_display_set_brightness(application.brightness));
    ESP_ERROR_CHECK(iris_screen_mirror_init());
    ESP_ERROR_CHECK(esp_gsp_esp_lcd_start(&config, &display, &application.ui));
    ESP_ERROR_CHECK(iris_screen_mirror_attach(application.ui));
    wonderland_attach(application.ui, &application.controller);
    ESP_ERROR_CHECK(windowsill_create(application.ui, application.brightness,
                                      app_config_load_wallpaper(), change_brightness,
                                      change_wallpaper, wonderland_request_launch, &device_store_backend,
                                      &application.brightness, &application.controller));
    windowsill_attach_music(application.controller, &device_music_backend);
    ESP_ERROR_CHECK_WITHOUT_ABORT(device_interaction_start(application.ui, application.controller));
    ESP_LOGI(TAG, "Lumo OS ready");
}
