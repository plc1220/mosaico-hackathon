#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"

bool lumo_playback_prepare(void);
void lumo_playback_packet(const void *data, size_t length);
void lumo_playback_decode(StreamBufferHandle_t pcm);
