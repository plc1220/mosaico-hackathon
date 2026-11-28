// SPDX-License-Identifier: Apache-2.0
#include "interaction_gesture.h"

#include <assert.h>
#include <stdio.h>

static interaction_gesture_t gesture;
static uint32_t now;
static windowsill_key_t emitted;
static unsigned count;

static void sample(unsigned pads, unsigned duration_ms)
{
    for (unsigned t = 0; t < duration_ms; t += 10, now += 10) {
        windowsill_key_t key;
        if (interaction_gesture_sample(&gesture, pads & 1, pads & 2, now, &key)) {
            emitted = key;
            ++count;
        }
    }
}

static void expect(windowsill_key_t key)
{
    assert(count == 1 && emitted == key);
    count = 0;
}

int main(void)
{
    now = UINT32_MAX - 130;
    sample(3, 800); /* Attached with both held, including a clock wrap. */
    sample(0, 80);
    sample(1, 20); sample(0, 80); /* Contact bounce. */
    assert(count == 0);

    sample(1, 100); sample(0, 90); expect(WINDOWSILL_UP);
    sample(2, 100); sample(0, 90); expect(WINDOWSILL_DOWN);
    sample(1, 1100); sample(0, 90); expect(WINDOWSILL_LEFT);
    sample(2, 1100); sample(0, 90); expect(WINDOWSILL_RIGHT);

    sample(2, 90); sample(3, 120); sample(1, 800); sample(0, 90);
    expect(WINDOWSILL_OK);
    sample(1, 120); sample(3, 900); sample(2, 800); sample(0, 90);
    expect(WINDOWSILL_BACK);
    sample(1, 750); sample(3, 800); sample(0, 90); /* Second key after the hold fires. */
    expect(WINDOWSILL_LEFT);
    sample(1, 100); sample(2, 100); expect(WINDOWSILL_UP); /* Rollover without a chord sample. */
    sample(0, 90); expect(WINDOWSILL_DOWN);
    sample(3, 80); sample(0, 80); expect(WINDOWSILL_OK);
    puts("Interaction gestures passed");
}
