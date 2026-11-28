// SPDX-License-Identifier: Apache-2.0
#include "little_explorer.h"
#include "explorer_device.h"
#include "little_explorer/lumo_frames.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define GSP_BUNDLE_ENABLE_RAW_IDS
#include "bundle_gsp.h"
#include "explorer_companion.h"
#include "little_explorer/plates.h"
#include "windowsill_game.h"

enum {
    WORLD, LEARN, FIRST_QUESTION, LAST_QUESTION = 10, RETRY, CORRECT,
    EXPLORE, ALBUM, PASSPORT, TALK,
    PLATE_WIDTH = 240, PLATE_HEIGHT = 240, QUESTIONS_PER_SUBJECT = 3
};

typedef struct {
    const uint8_t *run;  /* count, palette index */
    unsigned used;
} run_cursor_t;

/* One foreground game belongs to the shared GSP render loop, including its draw callback. */
static struct {
    esp_gsp_handle_t ui;
    unsigned page;
    unsigned question;
    unsigned focused, tick;
    void *timer;
    const uint16_t *photo;
    unsigned revision;
    char status[64];
    bool show_focus;
    run_cursor_t row[PLATE_HEIGHT];
} game;

#define CHECK(call) do { esp_gsp_err_t err_ = (call); if (err_ != ESP_GSP_OK) return err_; } while (0)

static bool native_page(unsigned p){return p==EXPLORE || p==ALBUM || p==TALK;}
static uint16_t native_pixel(int x,int y){
    if(game.page!=TALK && game.photo && x>=144 && x<336 && y>=71 && y<263)
        return game.photo[((y-71)*160/192)*160+(x-144)*160/192];
    if(x>=152 && x<328 && y>=77 && y<253){
        unsigned frame=(game.tick%42<35)?game.tick%7:7+game.tick%7;
        if(game.page==TALK && strstr(game.status,"speaking"))frame=22+game.tick%8;
        else if(game.page==TALK && strstr(game.status,"Connecting"))frame=14+game.tick%8;
        return lumo_colors[lumo_pixels[frame*88*88+((y-77)/2)*88+(x-152)/2]];
    }
    return 0xf77b;
}
static void refresh_native(esp_gsp_handle_t ui,void *unused){
    (void)unused;if(!native_page(game.page))return;
    const char *status; unsigned rev=0;
    if(game.page==TALK){status=explorer_voice_status();game.photo=NULL;}
    else game.photo=explorer_photo_result(&status,&rev);
    if(strcmp(game.status,status)){snprintf(game.status,sizeof(game.status),"%s",status);gsp_desk_native_status_set_text(ui,game.status);}
    if(!game.photo || game.revision!=rev){game.tick++;esp_gsp_canvas_invalidate(ui,GSP_DESK_BIND_EXPLORER_CANVAS);}
    game.revision=rev;
}
static esp_gsp_err_t native_action(unsigned i){
    if(i==2)return ESP_GSP_OK;
    if(game.page==TALK){if(i==0)explorer_voice_toggle();else explorer_voice_stop();}
    else if(game.page==EXPLORE)explorer_photo_action(i==0?EX_CAPTURE:EX_SAVE);
    else explorer_photo_action(i==0?EX_PREVIOUS:EX_NEXT);
    refresh_native(game.ui,NULL);
    return ESP_GSP_OK;
}
static void advance(run_cursor_t *cursor, unsigned pixels)
{
    while (pixels > 0) {
        unsigned left = cursor->run[0] - cursor->used;
        if (pixels < left) {
            cursor->used += pixels;
            return;
        }
        pixels -= left;
        cursor->run += 2;
        cursor->used = 0;
    }
}

static void prepare_plate(unsigned page)
{
    game.page = page;
    game.focused = 0;
    run_cursor_t cursor = { .run = plates[page].pixels };
    for (unsigned row = 0; row < PLATE_HEIGHT; ++row) {
        game.row[row] = cursor;
        advance(&cursor, PLATE_WIDTH);
    }
}

/* The source artwork has one palette index per 2x2 pixels on the native display. */
static void draw_plate(const esp_gsp_canvas_surface_t *surface, void *context)
{
    (void)context;
    const struct plate *plate = &plates[game.page];
    static const uint8_t home_box[] = {81, 211, 158, 232};
    const uint8_t *box = game.focused < plate->count ? plate->box[game.focused] : home_box;
    const int left = 2 * box[0] - 4, top = 2 * box[1] - 4;
    const int right = 2 * box[2] + 5, bottom = 2 * box[3] + 5;
    for (unsigned row = 0; row < surface->height; ++row) {
        int y = surface->y + row;
        run_cursor_t cursor = game.row[y / 2];
        advance(&cursor, surface->x / 2);
        uint8_t *dest = (uint8_t *)surface->pixels + row * surface->stride_bytes;
        bool focus_row = game.show_focus && y >= top && y <= bottom;
        for (int x = surface->x; x < surface->x + surface->width; ++x) {
            uint16_t color = native_page(game.page)?native_pixel(x,y):plate->palette[cursor.run[1]];
            if (focus_row && x >= left && x <= right &&
                (y < top + 3 || y > bottom - 3 || x < left + 3 || x > right - 3)) {
                color = 0x4265;
            }
            if (surface->pixel_format == ESP_GSP_CANVAS_PIXEL_RGB565) {
                memcpy(dest, &color, sizeof(color));
                dest += sizeof(color);
            } else {
                *dest++ = ((color >> 11) * 255) / 31;
                *dest++ = (((color >> 5) & 63) * 255) / 63;
                *dest++ = ((color & 31) * 255) / 31;
            }
            if (x & 1) advance(&cursor, 1);
        }
    }
}

static esp_gsp_err_t show_controls(unsigned page)
{
    CHECK(gsp_desk_explorer_world_set_visible(game.ui, page == WORLD));
    CHECK(gsp_desk_explorer_learn_set_visible(game.ui, page == LEARN));
    CHECK(gsp_desk_explorer_question_set_visible(game.ui, page >= FIRST_QUESTION && page <= LAST_QUESTION));
    CHECK(gsp_desk_explorer_message_set_visible(game.ui, page >= RETRY && !native_page(page)));
    CHECK(gsp_desk_native_controls_set_visible(game.ui,native_page(page)));
    if(!native_page(page))return ESP_GSP_OK;
    CHECK(gsp_desk_native_title_set_text(game.ui,page==TALK?"Talk to Lumo":page==EXPLORE?"Explore":"Album"));
    CHECK(gsp_desk_native_left_set_text(game.ui,page==TALK?"Talk":page==EXPLORE?"Take picture":"Previous"));
    return gsp_desk_native_right_set_text(game.ui,page==TALK?"End":page==EXPLORE?"Save to album":"Next");
}

static void emit_screen(unsigned page)
{
    char message[] = "LE:screen:A";
    message[sizeof(message) - 2] += page;
    explorer_companion_emit(message);
}

static esp_gsp_err_t show(unsigned page)
{
    CHECK(show_controls(page));
    if(game.page==TALK && page!=TALK)explorer_voice_stop();
    prepare_plate(page);
    if(page==ALBUM)explorer_photo_action(EX_LATEST);
    if(native_page(page)){game.status[0]=0;refresh_native(game.ui,NULL);}
    CHECK(esp_gsp_canvas_invalidate(game.ui, GSP_DESK_BIND_EXPLORER_CANVAS));
    emit_screen(page);
    return ESP_GSP_OK;
}

esp_gsp_err_t little_explorer_close(void)
{
    if (!game.ui) return ESP_GSP_OK;
    if(game.page==TALK)explorer_voice_stop();
    if(game.timer){CHECK(esp_gsp_timer_delete(game.ui,game.timer));game.timer=NULL;}
    CHECK(gsp_desk_explorer_set_visible(game.ui, false));
    CHECK(esp_gsp_canvas_stop(game.ui, GSP_DESK_BIND_EXPLORER_CANVAS));
    game.ui = NULL;
    return ESP_GSP_OK;
}

static esp_gsp_err_t exit_to_os(void)
{
    CHECK(little_explorer_close());
    return windowsill_return_from_wonderland();
}

static esp_gsp_err_t choose(unsigned index)
{
    static const unsigned destinations[] = { EXPLORE, LEARN, ALBUM, PASSPORT, TALK };
    static const char *const events[] = {
        "LE:open:explore", NULL, "LE:open:album", "LE:open:passport", "LE:open:voice"
    };
    static const unsigned answers[] = {1, 0, 1, 1, 0, 1, 0, 1, 0};
    if (game.page == WORLD && index == plates[WORLD].count) return exit_to_os();
    if (index >= plates[game.page].count) return ESP_GSP_ERR_INVALID_ARG;
    if (game.page == WORLD) {
        CHECK(show(destinations[index]));
        if (events[index] && !native_page(destinations[index])) explorer_companion_emit(events[index]);
        return ESP_GSP_OK;
    }
    if (game.page == LEARN) {
        if (index == 3) return show(WORLD);
        game.question = index * QUESTIONS_PER_SUBJECT;
        return show(FIRST_QUESTION + game.question);
    }
    if (game.page >= FIRST_QUESTION && game.page <= LAST_QUESTION) {
        if (index == 3) return show(WORLD);
        if (index != answers[game.question]) return show(RETRY);
        char message[24];
        snprintf(message, sizeof(message), "LE:solved:%u", game.question);
        explorer_companion_emit(message);
        return show(CORRECT);
    }
    if (game.page == RETRY) return show(FIRST_QUESTION + game.question);
    if (game.page == CORRECT) {
        if ((game.question + 1) % QUESTIONS_PER_SUBJECT == 0) return show(LEARN);
        return show(FIRST_QUESTION + ++game.question);
    }
    return show(WORLD);
}

static void on_touch(esp_gsp_handle_t ui, const esp_gsp_event_t *event, void *context)
{
    (void)ui;
    (void)context;
    gsp_desk_call_event_t call;
    if(!gsp_desk_event_decode_call(event,&call))return;
    if(native_page(game.page)){
        if(call.action==GSP_DESK_ACTION_NATIVE_BACK)show(WORLD);
        if(call.action==GSP_DESK_ACTION_NATIVE_LEFT)native_action(0);
        if(call.action==GSP_DESK_ACTION_NATIVE_RIGHT)native_action(1);
        return;
    }
    if(call.action!=GSP_DESK_ACTION_EXPLORER_CHOOSE)return;
    game.show_focus = false;
    esp_gsp_err_t err = choose(call.arg);
    if (err != ESP_GSP_OK) fprintf(stderr, "Little Explorer interaction failed (%d)\n", (int)err);
}

esp_gsp_err_t windowsill_launch_wonderland(void)
{
    esp_gsp_handle_t ui = windowsill_game_ui();
    if (!ui || game.ui) return ESP_GSP_ERR_INVALID_STATE;
    game.ui = ui;
    game.question = 0;
    game.show_focus = false;
    prepare_plate(WORLD);
    esp_gsp_err_t err = show_controls(WORLD);
    if (err == ESP_GSP_OK) err = gsp_desk_explorer_set_visible(ui, true);
    if (err == ESP_GSP_OK) err = esp_gsp_canvas_set_draw_cb(ui, GSP_DESK_BIND_EXPLORER_CANVAS, draw_plate, NULL);
    if (err == ESP_GSP_OK) err = esp_gsp_on_event(ui, on_touch, NULL);
    if (err != ESP_GSP_OK) {
        (void)esp_gsp_canvas_stop(ui, GSP_DESK_BIND_EXPLORER_CANVAS);
        (void)gsp_desk_explorer_set_visible(ui, false);
        game.ui = NULL;
        return err;
    }
    game.timer=esp_gsp_timer_create(ui,170,refresh_native,NULL);
    emit_screen(WORLD);
    return ESP_GSP_OK;
}

esp_gsp_err_t little_explorer_key(windowsill_key_t key)
{
    if (!game.ui) return ESP_GSP_ERR_INVALID_STATE;
    game.show_focus = true;
    if (key == WINDOWSILL_BACK) return game.page == WORLD ? exit_to_os() : show(WORLD);
    if(native_page(game.page)){
        if(key==WINDOWSILL_OK)return game.focused==2?show(WORLD):native_action(game.focused);
        game.focused=(game.focused+(key==WINDOWSILL_UP||key==WINDOWSILL_LEFT?2:1))%3;
        const char *hint=game.focused==2?"Wonderland":game.page==TALK?(game.focused?"End":"Talk"):game.page==EXPLORE?(game.focused?"Save to album":"Take picture"):(game.focused?"Next":"Previous");
        return gsp_desk_native_status_set_text(game.ui,hint);
    }
    if (key == WINDOWSILL_OK) return choose(game.focused);
    unsigned count = plates[game.page].count + (game.page == WORLD);
    bool previous = key == WINDOWSILL_UP || key == WINDOWSILL_LEFT;
    game.focused = (game.focused + (previous ? count - 1 : 1)) % count;
    return esp_gsp_canvas_invalidate(game.ui, GSP_DESK_BIND_EXPLORER_CANVAS);
}
