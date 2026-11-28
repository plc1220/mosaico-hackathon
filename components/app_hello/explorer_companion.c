// SPDX-License-Identifier: Apache-2.0
#include "explorer_companion.h"

#ifdef ESP_PLATFORM
#include "esp_log.h"
#else
#include <stdio.h>
#endif

void explorer_companion_emit(const char *line)
{
#ifdef ESP_PLATFORM
    ESP_LOGI("explorer", "%s", line);
#else
    puts(line);
    fflush(stdout);
#endif
}
