#include "explorer_device.h"
#include "mosaico_module_camera.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <stdatomic.h>
#include <stdio.h>

#define PIXELS (EX_PHOTO_SIZE * EX_PHOTO_SIZE)
static uint16_t *frame;
static atomic_bool busy;
static atomic_uint revision;
static bool visible, pending;
static unsigned index_now, count;
static const char *message = "Take a picture to start";
static char position[56];
static nvs_handle_t album;

static uint8_t clip(int n){return n<0?0:n>255?255:n;}
static esp_err_t first_frame(mosaico_camera_handle_t camera, mosaico_camera_frame_t *frame_out)
{
    esp_err_t err=ESP_ERR_TIMEOUT;
    for(unsigned attempt=0;attempt<6;attempt++){
        if(attempt==3){
            err=mosaico_camera_restart(camera);
            if(err!=ESP_OK)return err;
        }
        err=mosaico_camera_get_frame(camera,frame_out);
        if(err!=ESP_ERR_TIMEOUT && err!=ESP_ERR_INVALID_SIZE)return err;
    }
    return err;
}
static esp_err_t capture(void)
{
    mosaico_camera_handle_t cam=NULL;
    mosaico_camera_config_t config=MOSAICO_CAMERA_DEFAULT_CONFIG();
    config.width=1280;
    config.height=720;
    esp_err_t err=mosaico_camera_new(&config,&cam);
    if(err!=ESP_OK)return err;
    if((err=mosaico_camera_open(cam))==ESP_OK){
        if((err=mosaico_camera_start_stream(cam))==ESP_OK){
            mosaico_camera_frame_t f;
            if((err=first_frame(cam,&f))==ESP_OK){
                unsigned stride=f.bytes_per_line?f.bytes_per_line:f.width*2;
                if(f.pixel_format!=V4L2_PIX_FMT_UYVY || f.size<(size_t)stride*f.height || stride<f.width*2 || !f.width || !f.height)err=ESP_ERR_INVALID_SIZE;
                else{
                    unsigned side=f.width<f.height?f.width:f.height;
                    for(unsigned y=0;y<EX_PHOTO_SIZE;y++)for(unsigned x=0;x<EX_PHOTO_SIZE;x++){
                        unsigned sx=(f.width-side)/2+x*side/EX_PHOTO_SIZE,sy=(f.height-side)/2+y*side/EX_PHOTO_SIZE;
                        const uint8_t *p=(const uint8_t*)f.data+sy*stride+(sx&~1u)*2;
                        int u=p[0]-128,v=p[2]-128,l=298*(p[(sx&1)?3:1]-16);
                        frame[y*EX_PHOTO_SIZE+x]=((clip((l+409*v+128)>>8)>>3)<<11)|((clip((l-100*u-208*v+128)>>8)>>2)<<5)|(clip((l+516*u+128)>>8)>>3);
                    }
                }
                mosaico_camera_return_frame(cam,&f);
            }
            mosaico_camera_stop_stream(cam);
        }
        mosaico_camera_close(cam);
    }
    mosaico_camera_del(cam);
    return err;
}
static void photo_worker(void *arg)
{
    explorer_photo_action_t action=(uintptr_t)arg;
    if(!frame)frame=heap_caps_malloc(PIXELS*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!frame){message="Photo memory unavailable";goto done;}
    if(action==EX_CAPTURE){
        esp_err_t err=capture();
        pending=visible=err==ESP_OK;
        if(pending)message="Picture ready to save";
        else if(err==ESP_ERR_NOT_FOUND)message="No camera detected in the left slot";
        else if(err==ESP_ERR_TIMEOUT)message="Camera timed out. Try again";
        else message="Could not capture a picture";
        if(err!=ESP_OK)ESP_LOGW("explorer_photo","Capture failed: %s",esp_err_to_name(err));
        goto done;
    }
    if(!album){
        if(nvs_flash_init_partition("photos")!=ESP_OK || nvs_open_from_partition("photos","album",NVS_READWRITE,&album)!=ESP_OK){
            message="Album storage unavailable";goto done;
        }
        uint32_t n=0;
        esp_err_t err=nvs_get_u32(album,"count",&n);
        if(err!=ESP_OK && err!=ESP_ERR_NVS_NOT_FOUND){nvs_close(album);album=0;message="Could not read album";goto done;}
        count=n;
    }
    char key[16];
    if(action==EX_SAVE){
        if(!pending){message="Take a picture first";goto done;}
        snprintf(key,sizeof(key),"p%u",count);
        if(nvs_set_blob(album,key,frame,PIXELS*2)!=ESP_OK || nvs_set_u32(album,"count",count+1)!=ESP_OK || nvs_commit(album)!=ESP_OK){
            message="Album full or save failed";goto done;
        }
        index_now=count++;pending=false;message="Saved to Album";goto done;
    }
    pending=visible=false;
    if(!count){message="Your album is empty";goto done;}
    index_now=action==EX_LATEST?count-1:(index_now+(action==EX_PREVIOUS?count-1:1))%count;
    snprintf(key,sizeof(key),"p%u",index_now);
    size_t size=PIXELS*2;
    visible=nvs_get_blob(album,key,frame,&size)==ESP_OK && size==PIXELS*2;
    snprintf(position,sizeof(position),"Photo %u of %u",index_now+1,count);
    message=visible?position:"Could not read picture";
done:
    ESP_LOGI("explorer_photo","%s", message);
    atomic_fetch_add(&revision,1);atomic_store(&busy,false);vTaskDelete(NULL);
}
void explorer_photo_action(explorer_photo_action_t action)
{
    if(atomic_exchange(&busy,true))return;
    atomic_fetch_add(&revision,1);
    if(xTaskCreate(photo_worker,"explorer_photo",8192,(void*)(uintptr_t)action,4,NULL)!=pdPASS){
        message="Camera worker unavailable";atomic_store(&busy,false);
    }
}
const uint16_t *explorer_photo_result(const char **status,unsigned *rev)
{
    *rev=atomic_load(&revision);
    if(atomic_load(&busy)){*status="Working...";return NULL;}
    *status=message;return visible?frame:NULL;
}
