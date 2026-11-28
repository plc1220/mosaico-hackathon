// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "windowsill.h"

/** Attach after creating the launcher. The physical speaker opens on the first Play. */
extern const windowsill_music_backend_t device_music_backend;

/** Read the private volume key after NVS startup, before attaching the launcher. */
void device_music_load_volume(void);
