#include "lumo_session.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_netif_sntp.h"
#include "cJSON.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#if __has_include("lumo_demo.h")
#include "lumo_demo.h"
static char agent_id[128];
static bool clock_started;
const char *lumo_demo_ticket(char *app,size_t a,char *channel,size_t c,char *token,size_t t)
{
    if (!clock_started) {
        esp_sntp_config_t config=ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
        clock_started=esp_netif_sntp_init(&config)==ESP_OK;
    }
    if (time(NULL)<1700000000 && esp_netif_sntp_sync_wait(pdMS_TO_TICKS(10000))!=ESP_OK)
        return "Check Wi-Fi time and try again";
    if (time(NULL)+90>=LUMO_EXPIRES) return "Voice pass expired. Renew over USB";
    if (sizeof(lumo_app)>a || sizeof(lumo_channel)>c || sizeof(lumo_child)>t) return "Voice pass invalid";
    strcpy(app,lumo_app);strcpy(channel,lumo_channel);strcpy(token,lumo_child);
    return NULL;
}
typedef struct { char data[2048]; size_t used; } reply_t;
static esp_err_t collect(esp_http_client_event_t *event)
{
    reply_t *reply=event->user_data;
    if(event->event_id==HTTP_EVENT_ON_DATA && event->data_len>0){
        if((size_t)event->data_len>=sizeof(reply->data)-reply->used) return ESP_ERR_INVALID_SIZE;
        memcpy(reply->data+reply->used,event->data,event->data_len);
        reply->used+=event->data_len;
    }
    return ESP_OK;
}
static bool post(const char *operation,const char *body,reply_t *reply)
{
    char url[320];
    snprintf(url,sizeof(url),"https://api.agora.io/api/conversational-ai-agent/v2/projects/%s/%s",lumo_app,operation);
    esp_http_client_config_t config={.url=url,.method=HTTP_METHOD_POST,.timeout_ms=8000,.crt_bundle_attach=esp_crt_bundle_attach,.event_handler=collect,.user_data=reply,.buffer_size_tx=2048,.disable_auto_redirect=true};
    esp_http_client_handle_t client=esp_http_client_init(&config);
    if(!client)return false;
    esp_http_client_set_header(client,"Authorization",lumo_auth);
    esp_http_client_set_header(client,"Content-Type","application/json");
    esp_http_client_set_post_field(client,body,strlen(body));
    esp_err_t err=esp_http_client_perform(client);
    int status=esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    return err==ESP_OK && status>=200 && status<300;
}
const char *lumo_agent_start(void)
{
    reply_t reply={0};
    if(!post("join",lumo_body,&reply))return "Lumo could not join. Try again";
    cJSON *root=cJSON_Parse(reply.data);
    const char *id=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root,"agent_id"));
    bool ok=id && *id && strlen(id)<sizeof(agent_id);
    if(ok)for(const char *p=id;*p;p++)if(!isalnum((unsigned char)*p) && *p!='-' && *p!='_')ok=false;
    if(ok)strcpy(agent_id,id);
    cJSON_Delete(root);
    return ok?NULL:"Lumo session unavailable";
}
void lumo_agent_end(void)
{
    if(!agent_id[0])return;
    char path[160];
    snprintf(path,sizeof(path),"agents/%s/leave",agent_id);
    reply_t reply={0};
    post(path,"{}",&reply);
    agent_id[0]=0;
}
#else
const char *lumo_demo_ticket(char *app,size_t a,char *channel,size_t c,char *token,size_t t){return "Set up voice over USB";}
const char *lumo_agent_start(void){return "Set up voice over USB";}
void lumo_agent_end(void){}
#endif
