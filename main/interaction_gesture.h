// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdint.h>

#include "windowsill.h"

/* Start with a zeroed instance for each attachment. Report at most one gesture
 * per press; both pads must be released before a held gesture can fire again. */
typedef struct {
    uint32_t candidate_since;
    uint32_t pressed_since;
    uint8_t candidate;
    uint8_t stable;
    bool armed;
    bool wait_release;
} interaction_gesture_t;

bool interaction_gesture_sample(interaction_gesture_t *state, bool left, bool right,
                                uint32_t now_ms, windowsill_key_t *key);
