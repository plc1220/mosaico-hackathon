// SPDX-License-Identifier: Apache-2.0
#include <stdatomic.h>
#include <string.h>
#include "agora_rtc_api.h"
#include "bsp/audio.h"
#include "device_music.h"
#include "device_pip.h"
#include "lumo_session.h"
#include "lumo_playback.h"
#include "explorer_device.h"
#include "esp_iris.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "esp_log.h"
#include "freertos/task.h"
#include "pip_pair.h"
#include "pip_direct.h"
#include "pip_voice.h"
#include "psa/crypto.h"

enum { IDLE, WIFI, JOINING=3, LIVE, ENDING };
enum { SERVICE = 0x5049, FRAME = 320, CHILD_UID = 1001, PIP_UID = 123456 };
typedef struct { char app[33], channel[64], token[600]; } ticket_t;
static ticket_t ticket;

static atomic_int phase, connection, last_error;
static atomic_bool cancelled, joined;
static _Atomic(const char *) notice = "Tap Talk to meet Pip";
static TaskHandle_t worker;
static StreamBufferHandle_t frames;
static SemaphoreHandle_t pairing;
static psa_key_id_t encryption;
static char sdk_app[33];
static bool sdk_ready;

bool pip_voice_active(void) { return atomic_load(&phase) != IDLE; }
const char *pip_voice_status(void) { return atomic_load(&notice); }
void pip_voice_stop(void) { if (pip_voice_active()) atomic_store(&cancelled, true); }
static atomic_bool native;
static _Atomic(const char *) lumo_notice="Tap Talk to meet Lumo";
const char *explorer_voice_status(void){return atomic_load(&native) && pip_voice_active()?atomic_load(&notice):atomic_load(&lumo_notice);}
void explorer_voice_stop(void){if(atomic_load(&native))pip_voice_stop();}
static void toggle(bool lumo)
{
    int idle = IDLE;
    if (!worker) { atomic_store(lumo?&lumo_notice:&notice, "Voice unavailable"); return; }
    if (!atomic_compare_exchange_strong(&phase, &idle, WIFI)) { if(atomic_load(&native)==lumo)pip_voice_stop(); return; }
    atomic_store(&native,lumo);
    atomic_store(&cancelled, false);
    atomic_store(&notice, "Connecting to Wi-Fi...");
    xTaskNotifyGive(worker);
}

void pip_voice_toggle(void){toggle(false);}
void explorer_voice_toggle(void){toggle(true);}

static esp_err_t bridge(const esp_iris_rpc_request_t *req, uint8_t *out, size_t capacity,
                        size_t *written, void *unused)
{
    if (!capacity || !req->payload_size) return ESP_ERR_INVALID_SIZE;
    if (xSemaphoreTake(pairing, pdMS_TO_TICKS(40)) != pdTRUE) return ESP_ERR_TIMEOUT;
    esp_err_t err = ESP_OK;
    int state = atomic_load(&phase);
    if (req->payload[0] == 0 && req->payload_size == 1 && capacity >= 13) {
        out[0] = state;
        memset(out+1, 0, 12);
        *written = 13;
    } else if (req->payload[0] == 2 && state == IDLE) {
        err = pip_direct_provision(req->payload+1, req->payload_size-1);
        if (err == ESP_OK) { out[0]=2; *written=1; }
    } else err = ESP_ERR_INVALID_STATE;
    xSemaphoreGive(pairing);
    return err;
}

static void on_join(connection_id_t id, uint32_t uid, int elapsed)
{
    if ((int)id == atomic_load(&connection)) atomic_store(&joined, true);
}
static void on_error(connection_id_t id, int code, const char *msg)
{
    if ((int)id == atomic_load(&connection)) atomic_store(&last_error, code);
}
static void on_audio(connection_id_t id, uint32_t uid, uint16_t ts, const void *data,
                     size_t bytes, const audio_frame_info_t *info)
{
    if ((int)id != atomic_load(&connection) || uid != PIP_UID || !data || !info)return;
    if(atomic_load(&native) && (info->data_type==AUDIO_DATA_TYPE_OPUS || info->data_type==AUDIO_DATA_TYPE_OPUSFB)){
        lumo_playback_packet(data,bytes);
        return;
    }
    if (
        info->data_type == AUDIO_DATA_TYPE_PCM && bytes && bytes % 2 == 0 &&
        xStreamBufferSpacesAvailable(frames) >= bytes)
        xStreamBufferSend(frames, data, bytes, 0);
}
static bool wait_for(bool (*ready)(void), int seconds)
{
    int64_t end = esp_timer_get_time() + seconds * 1000000LL;
    while (!atomic_load(&cancelled) && !atomic_load(&last_error) && esp_timer_get_time() < end) {
        if (ready()) return true;
        vTaskDelay(pdMS_TO_TICKS(40));
    }
    return false;
}

static bool connected(void) { return atomic_load(&joined); }

static const char *conversation(void)
{
    /* Reserve I2S DMA while internal memory is still contiguous. */
    if (!bsp_audio_codec_microphone_init() || !bsp_audio_codec_speaker_init())
        return "Audio needs more memory";
    esp_err_t wifi = pip_wifi_start();
    if (wifi == ESP_ERR_NOT_FOUND) return "Set Wi-Fi in Vibe Mode";
    if (wifi != ESP_OK || !wait_for(pip_wifi_online, 20)) return "Check Wi-Fi and try again";
    if(atomic_load(&native)){
        if(!lumo_playback_prepare())return "Voice playback memory unavailable";
        const char *error=lumo_demo_ticket(ticket.app,sizeof(ticket.app),ticket.channel,sizeof(ticket.channel),ticket.token,sizeof(ticket.token));
        if(error)return error;
        if(atomic_load(&cancelled))return "Tap Talk to meet Lumo";
        atomic_store(&phase,JOINING);
    }else{
        atomic_store(&notice, "Preparing voice pass...");
        const char *error=pip_direct_ticket(ticket.app,sizeof(ticket.app),ticket.channel,sizeof(ticket.channel),ticket.token,sizeof(ticket.token));
        if (error) return error;
        if (atomic_load(&cancelled)) return "Tap Talk to meet Pip";
        atomic_store(&phase, JOINING);
    }
    atomic_store(&notice, "Joining Agora...");
    if (sdk_ready && strcmp(sdk_app,ticket.app)) {
        if (agora_rtc_fini()<0) return "Could not switch voice project";
        sdk_ready=false;
    }
    if (!sdk_ready) {
        static agora_rtc_event_handler_t events = {.on_join_channel_success=on_join,
            .on_error=on_error, .on_audio_data=on_audio};
        rtc_service_option_t opts = {.area_code=AREA_CODE_GLOB};
        opts.log_cfg.log_level = RTC_LOG_ERROR;
        memcpy(sdk_app, ticket.app, sizeof(sdk_app));
        if (agora_rtc_init(sdk_app, &events, &opts) < 0) return "Voice service unavailable";
        sdk_ready = true;
    }
    connection_id_t id;
    if (agora_rtc_create_connection(&id) < 0) return "Could not open voice";
    atomic_store(&connection, (int)id);
    rtc_channel_options_t opts = {.auto_subscribe_audio=true, .enable_audio_decode=!atomic_load(&native),
        .enable_audio_jitter_buffer=!atomic_load(&native), .audio_codec_opt={.audio_codec_type=AUDIO_CODEC_TYPE_G722,
        .pcm_sample_rate=16000, .pcm_channel_num=1, .pcm_duration=20}};
    bool entered = agora_rtc_join_channel(id, ticket.channel, CHILD_UID, ticket.token, &opts) == 0;
    const char *result = "Could not join Agora";
    esp_codec_dev_handle_t mic = NULL, spk = NULL;
    if (!entered || !wait_for(connected, 12)) goto done;
    if (device_music_backend.set_playing(NULL, 0, false) != ESP_GSP_OK) goto done;
    mic = bsp_audio_codec_microphone_init();
    spk = bsp_audio_codec_speaker_init();
    esp_codec_dev_sample_info_t fmt = {.sample_rate=16000,.bits_per_sample=16,.channel=1};
    result = "Check the microphone and speaker";
    if (!mic || !spk || esp_codec_dev_open(mic,&fmt) || esp_codec_dev_open(spk,&fmt)) goto done;
    unsigned volume = device_music_backend.get_volume(NULL);
    if (esp_codec_dev_set_in_gain(mic,30) || esp_codec_dev_set_out_vol(spk,volume) ||
        esp_codec_dev_set_out_mute(spk, volume == 0)) goto done;
    if(atomic_load(&native)){
        if(atomic_load(&cancelled))goto done;
        atomic_store(&notice,"Connecting to Lumo...");
        result=lumo_agent_start();
        if(result)goto done;
    } else {
        if (atomic_load(&cancelled)) goto done;
        atomic_store(&notice,"Calling Pip...");
        result=pip_direct_start();
        if (result) goto done;
    }
    atomic_store(&notice, "Listening - tap End to finish");
    atomic_store(&phase, LIVE);
    int16_t capture[FRAME], playback[FRAME];
    int64_t end = esp_timer_get_time() + 55000000, gate_until = 0;
    audio_frame_info_t info = {.data_type=AUDIO_DATA_TYPE_PCM};
    result = "Talk again when you like";
    unsigned played = 0;
    while (!atomic_load(&cancelled) && !atomic_load(&last_error) && pip_wifi_online() && esp_timer_get_time()<end) {
        if (esp_codec_dev_read(mic,capture,sizeof(capture))) break;
        if(atomic_load(&native))lumo_playback_decode(frames);
        bool speaking = xStreamBufferBytesAvailable(frames) >= sizeof(playback) &&
            xStreamBufferReceive(frames,playback,sizeof(playback),0) == sizeof(playback);
        if (speaking) {
            if (esp_codec_dev_write(spk,playback,sizeof(playback))) break;
            if (++played == 1) ESP_LOGI("pip_audio", "First decoded frame reached speaker, volume %u", volume);
            for (int i=0; i<FRAME; i+=4) {
                if (playback[i]>256 || playback[i]<-256) { gate_until=esp_timer_get_time()+140000; break; }
            }
        }
        if (esp_timer_get_time()<gate_until) {
            memset(capture,0,sizeof(capture));
            atomic_store(&notice, atomic_load(&native) ? "Lumo is speaking" : "Pip is speaking");
        } else atomic_store(&notice,"Listening - tap End to finish");
        if (agora_rtc_send_audio_data(id,capture,sizeof(capture),&info)<0) break;
    }
done:
    atomic_store(&connection,-1);
    if (mic) esp_codec_dev_close(mic);
    if (spk) esp_codec_dev_close(spk);
    if (entered) agora_rtc_leave_channel(id);
    agora_rtc_destroy_connection(id);
    if(atomic_load(&native))lumo_agent_end();
    return result;
}

static void run(void *unused)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        atomic_store(&last_error, 0);
        atomic_store(&joined, false);
        xStreamBufferReset(frames);
        const char *result = conversation();
        if (!atomic_load(&native)) pip_direct_end();
        xSemaphoreTake(pairing,portMAX_DELAY);
        atomic_store(&phase,ENDING);
        explicit_bzero(&ticket,sizeof(ticket));

        if(atomic_load(&native))atomic_store(&lumo_notice,atomic_load(&cancelled)?"Tap Talk to meet Lumo":result);
        atomic_store(&notice,atomic_load(&cancelled) ? "Tap Talk to meet Pip" : result);
        atomic_store(&phase,IDLE);
        xSemaphoreGive(pairing);
    }
}

esp_err_t device_pip_init(void)
{
    atomic_store(&connection,-1);
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&attr, PSA_ALG_GCM);
    psa_set_key_type(&attr, PSA_KEY_TYPE_AES);
    if (psa_crypto_init()!=PSA_SUCCESS ||
        psa_import_key(&attr,pair_key,sizeof(pair_key),&encryption)!=PSA_SUCCESS) return ESP_FAIL;
    pip_direct_init(encryption);
    frames=xStreamBufferCreate(16*FRAME*2,1);
    pairing=xSemaphoreCreateMutex();
    if (!frames || !pairing) return ESP_ERR_NO_MEM;
    esp_err_t err=esp_iris_rpc_register(SERVICE,1,bridge,NULL);
    if (err!=ESP_OK) return err;
    return xTaskCreate(run,"pip_voice",20480,NULL,4,&worker)==pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
