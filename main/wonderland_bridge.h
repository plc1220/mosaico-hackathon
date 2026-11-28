// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "windowsill.h"

/* Set once before event dispatch; clear on host shutdown after dispatch stops.
 * The caller owns ui and the controller slot for the full attached lifetime. */
void wonderland_attach(esp_gsp_handle_t ui, windowsill_handle_t *controller);

/* Adapts the portable controller's context-taking callback to the game entry point. */
esp_gsp_err_t wonderland_request_launch(void *context);
