// SPDX-License-Identifier: Apache-2.0
#include "host_music.h"

#ifdef __APPLE__
#include <AudioToolbox/AudioToolbox.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include "cozy_music.h"

/* Three 32 ms buffers give the Mac audio thread time to refill during UI redraw. */
enum { BUFFER_FRAMES = 512, BUFFER_COUNT = 3 };

struct host_music {
    AudioQueueRef output;
    cozy_music_t *renderer;
    atomic_uint requested_track;
    atomic_bool closing;
    atomic_int callback_error;
    unsigned rendered_track;
};

static OSStatus fill(host_music_t *player, AudioQueueRef queue, AudioQueueBufferRef buffer)
{
    unsigned track = atomic_load(&player->requested_track);
    if (track != player->rendered_track) {
        cozy_music_set_mode(player->renderer, (cozy_music_mode_t)track);
        player->rendered_track = track;
    }
    cozy_music_render(player->renderer, buffer->mAudioData, BUFFER_FRAMES);
    buffer->mAudioDataByteSize = BUFFER_FRAMES * sizeof(int16_t);
    return AudioQueueEnqueueBuffer(queue, buffer, 0, NULL);
}

static void refill(void *context, AudioQueueRef queue, AudioQueueBufferRef buffer)
{
    host_music_t *player = context;
    if (atomic_load(&player->closing)) return;
    OSStatus result = fill(player, queue, buffer);
    if (result != noErr && !atomic_load(&player->closing)) {
        atomic_store(&player->callback_error, result);
    }
}

static esp_gsp_err_t close_output(host_music_t *player)
{
    if (!player || !player->output) return ESP_GSP_OK;
    atomic_store(&player->closing, true);
    OSStatus result = AudioQueueDispose(player->output, true);
    if (result != noErr) {
        fprintf(stderr, "music: Mac audio queue disposal failed (%d)\n", (int)result);
        return ESP_GSP_ERR_INVALID_STATE;
    }
    player->output = NULL;
    return ESP_GSP_OK;
}

esp_gsp_err_t host_music_set_volume(host_music_t *player, unsigned percent)
{
    if (percent > 100) return ESP_GSP_ERR_INVALID_ARG;
    if (!player || !player->output) return ESP_GSP_OK;
    OSStatus err = AudioQueueSetParameter(player->output, kAudioQueueParam_Volume, percent / 100.0f);
    if (err == noErr) return ESP_GSP_OK;
    fprintf(stderr, "music: Mac audio volume failed (%d)\n", (int)err);
    return ESP_GSP_ERR_INVALID_STATE;
}

static esp_gsp_err_t open_output(host_music_t *player, unsigned volume)
{
    const AudioStreamBasicDescription format = {
        .mSampleRate = COZY_MUSIC_SAMPLE_RATE, .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked,
        .mBytesPerPacket = sizeof(int16_t), .mFramesPerPacket = 1,
        .mBytesPerFrame = sizeof(int16_t), .mChannelsPerFrame = 1, .mBitsPerChannel = 16,
    };
    atomic_store(&player->closing, false);
    atomic_store(&player->callback_error, noErr);
    OSStatus result = AudioQueueNewOutput(&format, refill, player, NULL, NULL, 0, &player->output);
    if (result == noErr && host_music_set_volume(player, volume) != ESP_GSP_OK) {
        close_output(player);
        return ESP_GSP_ERR_INVALID_STATE;
    }
    for (unsigned i = 0; result == noErr && i < BUFFER_COUNT; ++i) {
        AudioQueueBufferRef buffer = NULL;
        result = AudioQueueAllocateBuffer(player->output, BUFFER_FRAMES * sizeof(int16_t), &buffer);
        if (result == noErr) result = fill(player, player->output, buffer);
    }
    if (result == noErr) result = AudioQueueStart(player->output, NULL);
    if (result == noErr) return ESP_GSP_OK;
    fprintf(stderr, "music: Mac audio output failed (%d)\n", (int)result);
    close_output(player);
    return ESP_GSP_ERR_INVALID_STATE;
}

bool host_music_playing(const host_music_t *player)
{
    return player && player->output && !atomic_load(&player->closing) && atomic_load(&player->callback_error) == noErr;
}

esp_gsp_err_t host_music_set(host_music_t **owned, unsigned track, bool playing, unsigned volume)
{
    if (!owned || track > COZY_MUSIC_QUIET_VIEW || volume > 100) return ESP_GSP_ERR_INVALID_ARG;
    if (!playing) return close_output(*owned);
    if (!*owned) {
        host_music_t *player = calloc(1, sizeof(*player));
        if (!player) return ESP_GSP_ERR_NO_MEM;
        player->renderer = cozy_music_create((cozy_music_mode_t)track);
        if (!player->renderer) {
            free(player);
            return ESP_GSP_ERR_NO_MEM;
        }
        player->rendered_track = track;
        atomic_init(&player->requested_track, track);
        atomic_init(&player->closing, false);
        atomic_init(&player->callback_error, noErr);
        *owned = player;
    }
    host_music_t *player = *owned;
    atomic_store(&player->requested_track, track);
    if (host_music_playing(player)) return ESP_GSP_OK;
    esp_gsp_err_t err = close_output(player);
    return err == ESP_GSP_OK ? open_output(player, volume) : err;
}

void host_music_destroy(host_music_t **owned)
{
    if (!owned || !*owned || close_output(*owned) != ESP_GSP_OK) return;
    cozy_music_destroy((*owned)->renderer);
    free(*owned);
    *owned = NULL;
}
#else
/* The portable UI and other simulator features can run without Core Audio. */
esp_gsp_err_t host_music_set(host_music_t **owned, unsigned track, bool playing, unsigned volume)
{
    (void)owned;
    (void)track;
    (void)volume;
    return playing ? ESP_GSP_ERR_NOT_SUPPORTED : ESP_GSP_OK;
}
esp_gsp_err_t host_music_set_volume(host_music_t *player, unsigned percent)
{
    (void)player;
    return percent <= 100 ? ESP_GSP_OK : ESP_GSP_ERR_INVALID_ARG;
}
bool host_music_playing(const host_music_t *player) { (void)player; return false; }
void host_music_destroy(host_music_t **owned) { (void)owned; }
#endif
