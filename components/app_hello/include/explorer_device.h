#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { EX_PHOTO_SIZE = 160 };
typedef enum { EX_CAPTURE, EX_SAVE, EX_LATEST, EX_PREVIOUS, EX_NEXT } explorer_photo_action_t;
/* Commands and snapshots belong to the UI loop. A busy device ignores repeated taps. */
void explorer_photo_action(explorer_photo_action_t action);
const uint16_t *explorer_photo_result(const char **status, unsigned *revision);
void explorer_voice_toggle(void);
void explorer_voice_stop(void);
const char *explorer_voice_status(void);
