// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdio.h>

#define GFX_LOGE(tag, format, ...) fprintf(stderr, "%s: " format "\n", tag, ##__VA_ARGS__)
#define GFX_LOGW GFX_LOGE
#define GFX_LOGD(tag, ...) ((void)(tag))
