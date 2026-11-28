// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "windowsill.h"

/* The simulator's UI thread owns the terminal reader and its timer. */
void host_keys_start(esp_gsp_handle_t ui, windowsill_handle_t shell);
void host_keys_stop(esp_gsp_handle_t ui);
