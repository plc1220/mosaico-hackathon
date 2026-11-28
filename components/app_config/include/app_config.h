// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_CONFIG_DEFAULT_BRIGHTNESS 50U
#define APP_CONFIG_DEFAULT_WALLPAPER 0U
#define APP_CONFIG_DEFAULT_VOLUME 45U

/** Read the saved panel level. A missing or invalid value uses the 50% default. */
unsigned app_config_load_brightness(void);

/** Commit a panel level from 5 to 100 percent in steps of 5. */
esp_err_t app_config_save_brightness(unsigned percent);

/** Read the selected wallpaper. A missing or invalid value selects Day (0). */
unsigned app_config_load_wallpaper(void);

/** Commit Day (0), Dusk (1) or Custom (2) without changing the brightness setting. */
esp_err_t app_config_save_wallpaper(unsigned wallpaper);

/** Read the saved speaker level. Missing or invalid values select 45%. */
unsigned app_config_load_volume(void);

/** Store a speaker level from 0 (mute) to 100 in steps of 5. */
esp_err_t app_config_save_volume(unsigned percent);

#ifdef __cplusplus
}
#endif
