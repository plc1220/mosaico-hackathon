// SPDX-License-Identifier: Apache-2.0
#include "app_config.h"

#include <stdbool.h>
#include <stdint.h>

#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "windowsill_config";
static const char *NAMESPACE = "windowsill";
static const char *BRIGHTNESS_KEY = "brightness";
static const char *WALLPAPER_KEY = "wallpaper";
static const char *VOLUME_KEY = "volume";

static bool valid_brightness(unsigned percent)
{
    return percent >= 5 && percent <= 100 && percent % 5 == 0;
}

static bool valid_wallpaper(unsigned wallpaper)
{
    return wallpaper <= 2;
}

static bool valid_volume(unsigned percent)
{
    return percent <= 100 && percent % 5 == 0;
}

static unsigned read_setting(const char *key, unsigned fallback, bool (*valid)(unsigned))
{
    nvs_handle_t nvs;
    uint8_t value = 0;
    esp_err_t err = nvs_open(NAMESPACE, NVS_READONLY, &nvs);
    if (err == ESP_OK) {
        err = nvs_get_u8(nvs, key, &value);
        nvs_close(nvs);
    }
    if (err == ESP_OK && valid(value)) {
        return value;
    }
    if (err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "Using default %s (%s)", key,
                 err == ESP_OK ? "invalid value" : esp_err_to_name(err));
    }
    return fallback;
}

static esp_err_t write_setting(const char *key, uint8_t value)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NAMESPACE, NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(nvs, key, value);
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    return err;
}

unsigned app_config_load_brightness(void)
{
    return read_setting(BRIGHTNESS_KEY, APP_CONFIG_DEFAULT_BRIGHTNESS, valid_brightness);
}

esp_err_t app_config_save_brightness(unsigned percent)
{
    if (!valid_brightness(percent)) {
        return ESP_ERR_INVALID_ARG;
    }
    return write_setting(BRIGHTNESS_KEY, (uint8_t)percent);
}

unsigned app_config_load_wallpaper(void)
{
    return read_setting(WALLPAPER_KEY, APP_CONFIG_DEFAULT_WALLPAPER, valid_wallpaper);
}

esp_err_t app_config_save_wallpaper(unsigned wallpaper)
{
    if (!valid_wallpaper(wallpaper)) {
        return ESP_ERR_INVALID_ARG;
    }
    return write_setting(WALLPAPER_KEY, (uint8_t)wallpaper);
}

unsigned app_config_load_volume(void)
{
    return read_setting(VOLUME_KEY, APP_CONFIG_DEFAULT_VOLUME, valid_volume);
}

esp_err_t app_config_save_volume(unsigned percent)
{
    if (!valid_volume(percent)) return ESP_ERR_INVALID_ARG;
    return write_setting(VOLUME_KEY, (uint8_t)percent);
}
