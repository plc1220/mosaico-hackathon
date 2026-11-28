// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdbool.h>
/* Platform voice service. Status strings have static lifetime. */
const char *pip_voice_status(void);
bool pip_voice_active(void);
void pip_voice_toggle(void);
void pip_voice_stop(void);
