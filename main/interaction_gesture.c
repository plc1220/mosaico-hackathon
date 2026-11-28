// SPDX-License-Identifier: Apache-2.0
#include "interaction_gesture.h"

enum { PAD_LEFT = 1, PAD_RIGHT = 2, BOTH = 3, DEBOUNCE_MS = 35, HOLD_MS = 600 };

bool interaction_gesture_sample(interaction_gesture_t *s, bool left, bool right,
                                uint32_t now_ms, windowsill_key_t *key)
{
    const uint8_t pads = (left ? PAD_LEFT : 0) | (right ? PAD_RIGHT : 0);
    if (pads != s->candidate) {
        s->candidate = pads;
        s->candidate_since = now_ms;
    }
    if (now_ms - s->candidate_since < DEBOUNCE_MS) return false;

    const uint8_t previous = s->stable;
    s->stable = pads;
    if (!s->armed || s->wait_release) {
        if (pads == 0) {
            s->armed = true;
            s->wait_release = false;
        }
        return false;
    }
    if (pads != previous) {
        s->pressed_since = now_ms;
        if (previous == BOTH) {
            s->wait_release = pads != 0;
            *key = WINDOWSILL_OK;
            return true;
        }
        if (pads == BOTH || previous == 0) return false;
        *key = previous == PAD_LEFT ? WINDOWSILL_UP : WINDOWSILL_DOWN;
        return true;
    }
    if (pads == 0 || now_ms - s->pressed_since < HOLD_MS) return false;
    s->wait_release = true;
    *key = pads == BOTH ? WINDOWSILL_BACK : pads == PAD_LEFT ? WINDOWSILL_LEFT : WINDOWSILL_RIGHT;
    return true;
}
