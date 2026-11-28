#pragma once
#include <stddef.h>
const char *lumo_demo_ticket(char *app, size_t app_size, char *channel, size_t channel_size, char *token, size_t token_size);
const char *lumo_agent_start(void);
void lumo_agent_end(void);
