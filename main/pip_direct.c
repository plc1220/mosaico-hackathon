// SPDX-License-Identifier: Apache-2.0
#include "pip_direct.h"
#include "pip_token.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_log.h"
#include "nvs.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { SEALED_SIZE = 92 };
static psa_key_id_t key;
static struct {
    char app[33], channel[64], agent_token[600], auth[640], agent_id[128];
} session;

esp_err_t pip_direct_init(psa_key_id_t pairing_key)
{
    key = pairing_key;
    return ESP_OK;
}

static bool decrypt(const uint8_t *blob, uint8_t plain[64])
{
    static const uint8_t aad[] = "pip-direct-v1";
    size_t n = 0;
    if (psa_aead_decrypt(key, PSA_ALG_GCM, blob, 12, aad, sizeof(aad)-1,
            blob+12, SEALED_SIZE-12, plain, 64, &n) != PSA_SUCCESS || n != 64) return false;
    for (size_t i=0; i<n; ++i) if (!isxdigit(plain[i])) return false;
    return true;
}

esp_err_t pip_direct_provision(const uint8_t *blob, size_t size)
{
    uint8_t plain[64];
    bool valid = size == SEALED_SIZE && decrypt(blob, plain);
    explicit_bzero(plain, sizeof(plain));
    if (!valid) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h;
    esp_err_t err = nvs_open("pip_direct", NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_blob(h, "identity", blob, size);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

const char *pip_direct_ticket(char *app, size_t a, char *channel, size_t c, char *token, size_t t)
{
    if (time(NULL) < 1700000000) {
        esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        esp_netif_sntp_init(&config);
        if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(10000)) != ESP_OK && time(NULL)<1700000000)
            return "Check Wi-Fi time and try again";
    }
    uint8_t blob[SEALED_SIZE], plain[64];
    size_t n = sizeof(blob);
    nvs_handle_t h;
    if (nvs_open("pip_direct", NVS_READONLY, &h) != ESP_OK) return "Set up Pip over USB once";
    esp_err_t err = nvs_get_blob(h, "identity", blob, &n);
    nvs_close(h);
    if (err != ESP_OK || n != sizeof(blob) || !decrypt(blob, plain)) {
        explicit_bzero(plain, sizeof(plain));
        return "Set up Pip over USB once";
    }
    char cert[33]={0};
    memcpy(session.app, plain, 32);
    memcpy(cert, plain+32, 32);
    explicit_bzero(plain, sizeof(plain));
    snprintf(session.channel, sizeof(session.channel), "little-pip-%08lx%08lx",
        (unsigned long)esp_random(), (unsigned long)esp_random());
    const char prefix[] = "agora token=";
    memcpy(session.auth, prefix, sizeof(prefix));
    uint32_t now = time(NULL);
    bool ok = a>=sizeof(session.app) && c>strlen(session.channel) &&
        pip_token(session.app,cert,session.channel,"1001",false,now,esp_random(),token,t) &&
        pip_token(session.app,cert,session.channel,"123456",false,now,esp_random(),session.agent_token,sizeof(session.agent_token)) &&
        pip_token(session.app,cert,session.channel,"123456",true,now,esp_random(),session.auth+sizeof(prefix)-1,sizeof(session.auth)-sizeof(prefix)+1);
    explicit_bzero(cert, sizeof(cert));
    if (!ok) return "Could not prepare voice pass";
    strcpy(app,session.app);
    strcpy(channel,session.channel);
    return NULL;
}

typedef struct { char data[2048]; size_t used; bool overflow; } reply_t;
static esp_err_t collect(esp_http_client_event_t *event)
{
    reply_t *r = event->user_data;
    if (event->event_id == HTTP_EVENT_ON_DATA && event->data_len > 0) {
        if ((size_t)event->data_len >= sizeof(r->data)-r->used) r->overflow=true;
        else if (!r->overflow) {
            memcpy(r->data+r->used,event->data,event->data_len);
            r->used+=event->data_len;
        }
    }
    return ESP_OK;
}

static bool post(const char *path, const char *body, reply_t *reply)
{
    char url[320];
    snprintf(url,sizeof(url),"https://api-us-west-1.agora.io/api/conversational-ai-agent/v2/projects/%s/%s",session.app,path);
    esp_http_client_config_t config={.url=url,.method=HTTP_METHOD_POST,.timeout_ms=5000,
        .crt_bundle_attach=esp_crt_bundle_attach,.event_handler=collect,.user_data=reply,
        .buffer_size_tx=2048,.disable_auto_redirect=true};
    esp_http_client_handle_t client=esp_http_client_init(&config);
    if (!client) return false;
    esp_err_t err=esp_http_client_set_header(client,"Authorization",session.auth);
    if (err==ESP_OK) err=esp_http_client_set_header(client,"Content-Type","application/json");
    if (err==ESP_OK) err=esp_http_client_set_post_field(client,body,strlen(body));
    if (err==ESP_OK) err=esp_http_client_perform(client);
    int status=esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    ESP_LOGI("pip_direct","Agora HTTP %d (%s)",status,esp_err_to_name(err));
    return err==ESP_OK && status>=200 && status<300 && !reply->overflow;
}

const char *pip_direct_start(void)
{
    char body[2400];
    int n=snprintf(body,sizeof(body),
        "{\"name\":\"%s\",\"preset\":\"deepgram_nova_3,openai_gpt_4o_mini,minimax_speech_2_6_turbo\","
        "\"properties\":{\"channel\":\"%s\",\"token\":\"%s\",\"agent_rtc_uid\":\"123456\","
        "\"remote_rtc_uids\":[\"1001\"],\"idle_timeout\":20,\"parameters\":{\"output_audio_codec\":\"G722\"},"
        "\"turn_detection\":{\"language\":\"en-US\"},\"llm\":{\"style\":\"openai\",\"input_modalities\":[\"text\"],"
        "\"params\":{\"max_tokens\":120},\"system_messages\":[{\"role\":\"system\",\"content\":"
        "\"You are Pip, a curious little windowsill sparrow learning alongside a child. Speak warmly in one or two short sentences. Give one gentle hint at a time and celebrate effort.\"}],"
        "\"greeting_message\":\"Chirp! I'm Pip. What are you curious about today?\"},"
        "\"tts\":{\"vendor\":\"minimax\",\"params\":{\"voice_setting\":{\"voice_id\":\"English_captivating_female1\"}}},"
        "\"asr\":{\"vendor\":\"deepgram\",\"params\":{\"language\":\"en\"},\"language\":\"en-US\"}}}",
        session.channel,session.channel,session.agent_token);
    reply_t reply={0};
    bool ok=n>0 && (size_t)n<sizeof(body) && post("join",body,&reply);
    explicit_bzero(body,sizeof(body));
    if (!ok) return "Pip could not join. Try again";
    cJSON *root=cJSON_Parse(reply.data);
    const char *id=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root,"agent_id"));
    ok=id && *id && strlen(id)<sizeof(session.agent_id);
    if (ok) for (const char *p=id; *p; ++p)
        if (!isalnum((unsigned char)*p) && *p!='-' && *p!='_') ok=false;
    if (ok) strcpy(session.agent_id,id);
    cJSON_Delete(root);
    return ok ? NULL : "Agora returned no voice session";
}
void pip_direct_end(void)
{
    if (session.agent_id[0]) {
        char path[160];
        snprintf(path,sizeof(path),"agents/%s/leave",session.agent_id);
        reply_t reply={0};
        post(path,"{}",&reply);
    }
    explicit_bzero(&session,sizeof(session));
}
