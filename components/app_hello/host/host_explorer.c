#include "explorer_device.h"
#include <stddef.h>
void explorer_photo_action(explorer_photo_action_t action){(void)action;}
const uint16_t *explorer_photo_result(const char **status,unsigned *rev){*status="Camera and album use the board";*rev=0;return NULL;}
void explorer_voice_toggle(void){}
void explorer_voice_stop(void){}
const char *explorer_voice_status(void){return "Voice uses the board microphone";}
