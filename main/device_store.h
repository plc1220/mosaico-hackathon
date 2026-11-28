// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "esp_err.h"
#include "explorer_store.h"

extern const explorer_store_backend_t device_store_backend;

/* Register the app's catalog-sync service before the Iris control link starts. */
esp_err_t device_store_register_sync(void);
