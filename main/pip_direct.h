// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stddef.h>
#include "esp_err.h"
#include "psa/crypto.h"
esp_err_t pip_direct_init(psa_key_id_t pairing_key);
const char *pip_direct_ticket(char *app, size_t a, char *channel, size_t c, char *token, size_t t);
const char *pip_direct_start(void);
void pip_direct_end(void);
esp_err_t pip_direct_provision(const uint8_t *blob, size_t size);
