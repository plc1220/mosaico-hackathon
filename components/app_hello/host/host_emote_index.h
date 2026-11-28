// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stddef.h>

typedef struct {
    const char *name;
    const unsigned char *eaf;
    size_t size;
    int first_mark, second_mark;
} host_clip_t;

extern const host_clip_t host_clips[];
extern const size_t host_clip_count;
