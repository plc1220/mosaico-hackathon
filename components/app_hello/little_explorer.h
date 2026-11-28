// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "windowsill.h"

/* Forward one Interaction module or simulator key while the game is in front. */
esp_gsp_err_t little_explorer_key(windowsill_key_t key);

/* Stop an active canvas before the shell restores or destroys its event handler. */
esp_gsp_err_t little_explorer_close(void);
