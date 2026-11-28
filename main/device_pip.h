// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "esp_err.h"
#include <stdbool.h>
esp_err_t device_pip_init(void);
esp_err_t pip_wifi_start(void);
bool pip_wifi_online(void);
