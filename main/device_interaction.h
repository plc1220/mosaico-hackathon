// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "esp_err.h"
#include "windowsill.h"

/** Start optional module discovery after the launcher is ready. Both handles
 * belong to the application and remain valid until reboot. */
esp_err_t device_interaction_start(esp_gsp_handle_t ui, windowsill_handle_t controller);
