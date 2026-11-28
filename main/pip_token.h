// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
bool pip_token(const char *app, const char *cert, const char *channel, const char *uid,
               bool with_rtm, uint32_t issued, uint32_t salt, char *out, size_t cap);
