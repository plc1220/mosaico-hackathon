#include "lumo_playback.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/message_buffer.h"
#include "opus.h"

// Opus can produce up to 120 ms of mono PCM per packet.
enum { MAX_SAMPLES=1920, MAX_PACKET=4096 };
static OpusDecoder *decoder;
static MessageBufferHandle_t incoming;
static StaticMessageBuffer_t queue_state;
static uint8_t *storage, *packet;
static int16_t *decoded;
static bool received;

bool lumo_playback_prepare(void)
{
    const unsigned caps=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
    if(!decoder)decoder=heap_caps_malloc(opus_decoder_get_size(1),caps);
    if(!packet)packet=heap_caps_malloc(MAX_PACKET,caps);
    if(!decoded)decoded=heap_caps_malloc(MAX_SAMPLES*sizeof(*decoded),caps);
    if(!storage)storage=heap_caps_malloc(16384,caps);
    if(!decoder || !packet || !decoded || !storage)return false;
    if(!incoming)incoming=xMessageBufferCreateStatic(16384,storage,&queue_state);
    if(!incoming || opus_decoder_init(decoder,16000,1)!=OPUS_OK)return false;
    xMessageBufferReset(incoming);
    received=false;
    return true;
}

void lumo_playback_packet(const void *data,size_t length)
{
    if(incoming && data && length && length<=MAX_PACKET)
        xMessageBufferSend(incoming,data,length,0);
}

void lumo_playback_decode(StreamBufferHandle_t pcm)
{
    // Reserve room for the largest legal packet before taking it off the queue.
    while(xStreamBufferSpacesAvailable(pcm)>=MAX_SAMPLES*sizeof(*decoded)){
        size_t length=xMessageBufferReceive(incoming,packet,MAX_PACKET,0);
        if(!length)break;
        int samples=opus_decode(decoder,packet,(opus_int32)length,decoded,MAX_SAMPLES,0);
        if(samples>0){
            xStreamBufferSend(pcm,decoded,samples*sizeof(*decoded),0);
            if(!received)ESP_LOGI("lumo_audio","Decoded first Opus packet, %d samples",samples);
            received=true;
        }
    }
}
