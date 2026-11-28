// SPDX-License-Identifier: Apache-2.0
#include "device_music.h"
#include "pip_voice.h"

#include <stdatomic.h>
#include <string.h>

#include "app_config.h"
#include "bsp/audio.h"
#include "cozy_music.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

enum {
    CHUNK_FRAMES = 256,
    CONTROL_TIMEOUT_MS = 1500,
};
_Static_assert(WINDOWSILL_DEFAULT_VOLUME == APP_CONFIG_DEFAULT_VOLUME, "Launcher and stored volume defaults must agree");

typedef enum { MUSIC_STOP, MUSIC_PLAY, MUSIC_VOLUME } music_command_t;

typedef struct {
    unsigned sequence;
    music_command_t command;
    cozy_music_mode_t track;
    unsigned percent;
} music_request_t;

typedef struct {
    unsigned sequence;
    esp_gsp_err_t result;
} music_reply_t;

/* After lazy startup, only the audio task touches the borrowed BSP speaker,
 * composition cursor and PCM buffer. GSP serializes set_playing calls. */
static struct {
    QueueHandle_t requests;
    QueueHandle_t replies;
    atomic_uint sequence;
    atomic_bool playing;
    atomic_uint saved_volume;
    unsigned stream_volume;
    esp_codec_dev_handle_t speaker;
    bool opened;
    cozy_music_t *composition;
    int16_t samples[CHUNK_FRAMES];
} audio = {.saved_volume = WINDOWSILL_DEFAULT_VOLUME};

void device_music_load_volume(void)
{
    atomic_store(&audio.saved_volume, app_config_load_volume());
}

static esp_gsp_err_t close_speaker(void)
{
    atomic_store(&audio.playing, false);
    if (!audio.opened) return ESP_GSP_OK;
    if (esp_codec_dev_close(audio.speaker) != ESP_CODEC_DEV_OK) {
        ESP_LOGW("device_music", "Could not release ES8311 speaker");
        return ESP_GSP_FAIL;
    }
    audio.opened = false;
    return ESP_GSP_OK;
}

static esp_gsp_err_t write_chunk(void)
{
    cozy_music_render(audio.composition, audio.samples, CHUNK_FRAMES);
    if (audio.stream_volume == 0) memset(audio.samples, 0, sizeof(audio.samples));
    if (esp_codec_dev_write(audio.speaker, audio.samples, sizeof(audio.samples)) == ESP_CODEC_DEV_OK) {
        return ESP_GSP_OK;
    }
    ESP_LOGW("device_music", "ES8311 playback failed");
    (void)close_speaker();
    return ESP_GSP_FAIL;
}

/* Only the stream task touches the codec. Set the target gain before unmuting. */
static esp_gsp_err_t apply_volume(unsigned percent)
{
    if (esp_codec_dev_set_out_vol(audio.speaker, percent) != ESP_CODEC_DEV_OK ||
        esp_codec_dev_set_out_mute(audio.speaker, percent == 0) != ESP_CODEC_DEV_OK) {
        ESP_LOGW("device_music", "Could not change ES8311 volume");
        (void)close_speaker();
        return ESP_GSP_FAIL;
    }
    audio.stream_volume = percent;
    return ESP_GSP_OK;
}

static esp_gsp_err_t apply(const music_request_t *request)
{
    if (request->command == MUSIC_STOP) return close_speaker();
    if (request->command == MUSIC_VOLUME) {
        return audio.opened ? apply_volume(request->percent) : ESP_GSP_OK;
    }
    /* A previous close may have failed after a partial open or write error. */
    if (audio.opened && !atomic_load(&audio.playing) && close_speaker() != ESP_GSP_OK) {
        return ESP_GSP_FAIL;
    }
    if (!audio.composition) {
        audio.composition = cozy_music_create(request->track);
        if (!audio.composition) return ESP_GSP_ERR_NO_MEM;
    } else {
        cozy_music_set_mode(audio.composition, request->track);
    }
    if (!audio.opened) {
        if (!audio.speaker) audio.speaker = bsp_audio_codec_speaker_init();
        if (!audio.speaker) return ESP_GSP_ERR_NOT_FOUND;
        esp_codec_dev_sample_info_t format = {
            .sample_rate = COZY_MUSIC_SAMPLE_RATE, .bits_per_sample = 16, .channel = 1
        };
        /* The codec driver can partially open before a format/enable error. */
        audio.opened = true;
        if (esp_codec_dev_open(audio.speaker, &format) != ESP_CODEC_DEV_OK) {
            (void)close_speaker();
            return ESP_GSP_FAIL;
        }
        if (apply_volume(atomic_load(&audio.saved_volume)) != ESP_GSP_OK) return ESP_GSP_FAIL;
    }
    esp_gsp_err_t err = write_chunk();
    if (err != ESP_GSP_OK) return err;
    atomic_store(&audio.playing, true);
    return ESP_GSP_OK;
}

static void stream_music(void *unused)
{
    (void)unused;
    for (;;) {
        music_request_t request;
        TickType_t wait = atomic_load(&audio.playing) ? 0 : portMAX_DELAY;
        if (xQueueReceive(audio.requests, &request, wait) == pdTRUE) {
            if (request.sequence == atomic_load(&audio.sequence)) {
                music_reply_t reply = {.sequence = request.sequence, .result = apply(&request)};
                xQueueOverwrite(audio.replies, &reply);
            }
            continue;
        }
        if (atomic_load(&audio.playing)) (void)write_chunk();
    }
}

static esp_gsp_err_t start_worker(void)
{
    if (audio.requests) return ESP_GSP_OK;
    audio.requests = xQueueCreate(1, sizeof(music_request_t));
    audio.replies = xQueueCreate(1, sizeof(music_reply_t));
    if (audio.requests && audio.replies &&
        xTaskCreate(stream_music, "cozy_music", 4096, NULL, 4, NULL) == pdPASS) {
        return ESP_GSP_OK;
    }
    if (audio.requests) vQueueDelete(audio.requests);
    if (audio.replies) vQueueDelete(audio.replies);
    audio.requests = NULL;
    audio.replies = NULL;
    return ESP_GSP_ERR_NO_MEM;
}

static esp_gsp_err_t send_request(music_request_t request)
{
    request.sequence = atomic_fetch_add(&audio.sequence, 1) + 1;
    xQueueOverwrite(audio.requests, &request);
    TimeOut_t timeout;
    TickType_t remaining = pdMS_TO_TICKS(CONTROL_TIMEOUT_MS);
    vTaskSetTimeOutState(&timeout);
    do {
        music_reply_t reply;
        if (xQueueReceive(audio.replies, &reply, remaining) != pdTRUE) break;
        if (reply.sequence == request.sequence) return reply.result;
    } while (xTaskCheckForTimeOut(&timeout, &remaining) == pdFALSE);

    /* A late start must not surprise the listener after the UI reports failure.
     * The next explicit command may supersede this queued release. */
    request.sequence = atomic_fetch_add(&audio.sequence, 1) + 1;
    request.command = MUSIC_STOP;
    xQueueOverwrite(audio.requests, &request);
    return ESP_GSP_ERR_TIMEOUT;
}

static esp_gsp_err_t set_playing(void *unused, unsigned track, bool play)
{
    (void)unused;
    if (play && pip_voice_active()) return ESP_GSP_ERR_INVALID_STATE;
    if (track != COZY_MUSIC_WONDERLAND && track != COZY_MUSIC_QUIET_VIEW) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    if (!play && !audio.requests) return ESP_GSP_OK;
    esp_gsp_err_t err = start_worker();
    if (err != ESP_GSP_OK) return err;
    return send_request((music_request_t){
        .command = play ? MUSIC_PLAY : MUSIC_STOP, .track = (cozy_music_mode_t)track
    });
}

static unsigned get_volume(void *unused)
{
    (void)unused;
    return atomic_load(&audio.saved_volume);
}

static esp_gsp_err_t set_volume(void *unused, unsigned percent)
{
    (void)unused;
    if (percent > 100 || percent % 5 != 0) return ESP_GSP_ERR_INVALID_ARG;
    const unsigned previous = atomic_load(&audio.saved_volume);
    if (percent == previous) return ESP_GSP_OK;
    if (atomic_load(&audio.playing)) {
        esp_gsp_err_t err = send_request((music_request_t){.command = MUSIC_VOLUME, .percent = percent});
        if (err != ESP_GSP_OK) return err;
    }
    esp_err_t err = app_config_save_volume(percent);
    if (err != ESP_OK) {
        if (atomic_load(&audio.playing)) {
            /* apply_volume closes the output if it cannot restore the previous gain. */
            (void)send_request((music_request_t){.command = MUSIC_VOLUME, .percent = previous});
        }
        ESP_LOGW("device_music", "Could not save speaker volume (%s)", esp_err_to_name(err));
        return ESP_GSP_FAIL;
    }
    atomic_store(&audio.saved_volume, percent);
    return ESP_GSP_OK;
}

static bool is_playing(void *unused)
{
    (void)unused;
    return atomic_load(&audio.playing);
}

const windowsill_music_backend_t device_music_backend = {
    .set_playing = set_playing,
    .is_playing = is_playing,
    .get_volume = get_volume,
    .set_volume = set_volume,
};
