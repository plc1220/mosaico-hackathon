// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "esp_gsp.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Start the built-in game on the UI loop. ESP_GSP_OK accepts the handoff. */
esp_gsp_err_t windowsill_launch_wonderland(void);

/** Borrow the live shared GSP renderer for the game, or NULL before UI startup.
 * Caller runs on the UI owner loop and must leave ownership of the runtime with the OS. */
esp_gsp_handle_t windowsill_game_ui(void);

/** On the UI owner loop, after the game releases its inputs and UI resources,
 * return control to the OS. Invoke after the launch callback has unwound. */
esp_gsp_err_t windowsill_return_from_wonderland(void);

#ifdef __cplusplus
}
#endif
