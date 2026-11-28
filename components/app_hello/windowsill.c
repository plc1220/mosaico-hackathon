// SPDX-License-Identifier: Apache-2.0
#include "windowsill.h"

#include <stdio.h>
#include <stdlib.h>

#include "bundle_gsp.h"
#include "cozy_music.h"
#include "little_explorer.h"
#include "store_ui.h"

typedef enum { HOME, DISPLAY, QUIET, GATE, GAME, STORE, MUSIC } page_t;

struct windowsill {
    esp_gsp_handle_t ui;
    page_t page;
    unsigned home_row;
    unsigned row;
    bool using_keys;
    unsigned brightness;
    unsigned wallpaper;
    windowsill_set_brightness_fn set_brightness;
    windowsill_set_wallpaper_fn set_wallpaper;
    windowsill_launch_fn launch_game;
    void *platform;
    store_ui_t store;
    windowsill_music_backend_t music;
    cozy_music_mode_t track;
    bool resume_music;
};

typedef enum { DAYBREAK, DUSK, MY_PICTURE } wallpaper_t;
static const char *const wallpaper_names[] = {"Daybreak", "Dusk", "My picture"};
static const unsigned wallpaper_choices = WINDOWSILL_HAS_CUSTOM_PICTURE ? 3 : 2;
#define COUNT(items) (sizeof(items) / sizeof((items)[0]))
#define CHECK_GSP(call) do { esp_gsp_err_t result = (call); if (result != ESP_GSP_OK) return result; } while (0)

static esp_gsp_err_t show_wallpaper(struct windowsill *s)
{
    CHECK_GSP(gsp_desk_daybreak_set_visible(s->ui, s->wallpaper == DAYBREAK));
    CHECK_GSP(gsp_desk_dusk_set_visible(s->ui, s->wallpaper == DUSK));
    CHECK_GSP(gsp_desk_custom_set_visible(s->ui, s->wallpaper == MY_PICTURE));
    CHECK_GSP(gsp_desk_home_paper_set_visible(s->ui, s->wallpaper == MY_PICTURE));
    return gsp_desk_wallpaper_label_set_text(s->ui, wallpaper_names[s->wallpaper]);
}

static esp_gsp_err_t show_brightness(struct windowsill *s)
{
    char percent[6];
    snprintf(percent, sizeof(percent), "%u%%", s->brightness);
    return gsp_desk_brightness_label_set_text(s->ui, percent);
}

static const char *settings_hint(const struct windowsill *s)
{
    return s->using_keys ? "Hold a pad to adjust" : "Tap a value to change it";
}

static esp_gsp_err_t show_volume(struct windowsill *s)
{
    if (!s->music.get_volume) return gsp_desk_volume_label_set_text(s->ui, "N/A");
    char level[6];
    unsigned percent = s->music.get_volume(s->platform);
    if (percent > 100) return gsp_desk_volume_label_set_text(s->ui, "N/A");
    snprintf(level, sizeof(level), "%u%%", percent);
    return gsp_desk_volume_label_set_text(s->ui, level);
}

enum { LEVEL_STEP = 5 };

static unsigned step_level(unsigned current, int step, unsigned minimum)
{
    int next = (int)current + step;
    if (next < (int)minimum) return minimum;
    return next > 100 ? 100u : (unsigned)next;
}

static esp_gsp_err_t adjust_volume(struct windowsill *s, int step)
{
    const char *notice = "Could not change the volume";
    if (s->music.get_volume && s->music.set_volume) {
        unsigned current = s->music.get_volume(s->platform);
        if (current <= 100) {
            unsigned next = step_level(current, step, 0);
            if (next == current || s->music.set_volume(s->platform, next) == ESP_GSP_OK) {
                notice = next == 0 ? "Speaker muted" : settings_hint(s);
            }
        }
    }
    CHECK_GSP(show_volume(s));
    return gsp_desk_status_set_text(s->ui, notice);
}

static bool music_playing(const struct windowsill *s)
{
    return s->music.is_playing && s->music.is_playing(s->platform);
}

static esp_gsp_err_t show_music(struct windowsill *s, const char *message)
{
    bool quiet = s->track == COZY_MUSIC_QUIET_VIEW;
    CHECK_GSP(gsp_desk_pick_wonder_set_visible(s->ui, !quiet));
    CHECK_GSP(gsp_desk_pick_quiet_set_visible(s->ui, quiet));
    CHECK_GSP(gsp_desk_music_transport_set_text(s->ui, music_playing(s) ? "Pause music" : "Play music"));
    if (!message) message = quiet ? "Soft piano and a window breeze" : "Music box, piano and birds";
    return gsp_desk_music_detail_set_text(s->ui, message);
}

static esp_gsp_err_t control_music(struct windowsill *s, cozy_music_mode_t track, bool playing)
{
    bool active = music_playing(s);
    if (playing != active || (playing && track != s->track)) {
        if (!s->music.set_playing || s->music.set_playing(s->platform, track, playing) != ESP_GSP_OK) {
            return show_music(s, playing ? "Sound unavailable. Tap to retry." : "Could not pause. Tap to retry.");
        }
    }
    s->track = track;
    return show_music(s, NULL);
}

static void restore_game_music(struct windowsill *s)
{
    if (s->resume_music) {
        s->resume_music = false;
        if (s->music.set_playing(s->platform, s->track, true) != ESP_GSP_OK) {
            fprintf(stderr, "Windowsill music could not resume after the game\n");
        }
    }
}

static const page_t home_pages[] = { GAME, QUIET, STORE, DISPLAY };

static esp_gsp_err_t show_home_focus(struct windowsill *s)
{
    page_t target = home_pages[s->home_row];
    CHECK_GSP(gsp_desk_focus_enter_set_visible(s->ui, target == GAME));
    CHECK_GSP(gsp_desk_focus_open_window_set_visible(s->ui, target == QUIET));
    CHECK_GSP(gsp_desk_focus_store_set_visible(s->ui, target == STORE));
    return gsp_desk_focus_settings_set_visible(s->ui, target == DISPLAY);
}

/* The underline follows the focused control, separate from its selected value. */
typedef struct {
    gsp_desk_action_t action;
    int16_t x, y;
} focus_item_t;

static const focus_item_t settings_rows[] = {
    {GSP_DESK_ACTION_CYCLE_WALLPAPER, 104, 187},
    {GSP_DESK_ACTION_BRIGHTNESS_UP, 107, 239},
    {GSP_DESK_ACTION_VOLUME_UP, 87, 291},
    {GSP_DESK_ACTION_OPEN_MUSIC, 82, 343},
    {GSP_DESK_ACTION_BACK_DISPLAY, 291, 133}
};
static const focus_item_t music_rows[] = {
    {GSP_DESK_ACTION_MUSIC_WONDER, 129, 268},
    {GSP_DESK_ACTION_TOGGLE_MUSIC, 204, 319},
    {GSP_DESK_ACTION_MUSIC_BACK, 317, 124}
};
static const focus_item_t gate_rows[] = {
    {GSP_DESK_ACTION_RETRY_GAME, 112, 283},
    {GSP_DESK_ACTION_GATE_OPEN_QUIET, 253, 283},
    {GSP_DESK_ACTION_BACK_GATE, 292, 148}
};

static const focus_item_t *page_rows(page_t page, unsigned *count)
{
    switch (page) {
    case DISPLAY: *count = COUNT(settings_rows); return settings_rows;
    case MUSIC:   *count = COUNT(music_rows); return music_rows;
    case GATE:    *count = COUNT(gate_rows); return gate_rows;
    default:      *count = 0; return NULL;
    }
}

static esp_gsp_err_t show_control_focus(struct windowsill *s)
{
    unsigned count;
    const focus_item_t *rows = page_rows(s->page, &count);
    bool visible = s->using_keys && s->row < count;
    if (visible) {
        int x = rows[s->row].x;
        if (s->page == MUSIC && s->row == 0 && s->track == COZY_MUSIC_QUIET_VIEW) x = 286;
        CHECK_GSP(esp_gsp_component_set_position(s->ui, GSP_DESK_OBJ_KEY_CONTROL_FOCUS,
                                                 x, rows[s->row].y));
    }
    return gsp_desk_control_focus_set_visible(s->ui, visible);
}

static esp_gsp_err_t navigate(struct windowsill *s, page_t page)
{
    for (unsigned i = 0; i < COUNT(home_pages); ++i) {
        if (page == home_pages[i]) s->home_row = i;
    }
    if (page == HOME) CHECK_GSP(show_home_focus(s));
    /* Returning from Music keeps the Settings focus on the row that opened it. */
    s->row = s->page == MUSIC && page == DISPLAY ? 3 : 0;
    if (page == DISPLAY) {
        CHECK_GSP(show_volume(s));
        CHECK_GSP(gsp_desk_status_set_text(s->ui, settings_hint(s)));
        CHECK_GSP(gsp_desk_music_row_state_set_text(s->ui, music_playing(s) ? "Playing" : "Open"));
    }
    if (page == STORE) CHECK_GSP(store_ui_open(&s->store));
    if (page == MUSIC) CHECK_GSP(show_music(s, NULL));
    CHECK_GSP(gsp_desk_music_set_visible(s->ui, page == MUSIC));
    CHECK_GSP(gsp_desk_store_set_visible(s->ui, page == STORE));
    CHECK_GSP(gsp_desk_home_set_visible(s->ui, page == HOME));
    CHECK_GSP(gsp_desk_display_set_visible(s->ui, page == DISPLAY));
    CHECK_GSP(gsp_desk_quiet_view_set_visible(s->ui, page == QUIET));
    CHECK_GSP(gsp_desk_gate_set_visible(s->ui, page == GATE));
    CHECK_GSP(gsp_desk_opening_set_visible(s->ui, page == GAME));
    s->page = page;
    return show_control_focus(s);
}

static esp_gsp_err_t enter_wonderland(struct windowsill *s)
{
    CHECK_GSP(navigate(s, GAME));
    bool was_playing = music_playing(s);
    /* Also release after a driver failure that may have silenced an open stream. */
    if (s->music.set_playing && s->music.set_playing(s->platform, s->track, false) != ESP_GSP_OK) {
        CHECK_GSP(gsp_desk_game_status_set_text(s->ui, "Music is busy. Try again."));
        return navigate(s, GATE);
    }
    s->resume_music = was_playing;
    esp_gsp_err_t result = s->launch_game(s->platform);
    if (result == ESP_GSP_OK) {
        return ESP_GSP_OK;
    }
    restore_game_music(s);
    bool missing = result == ESP_GSP_ERR_NOT_FOUND || result == ESP_GSP_ERR_NOT_SUPPORTED;
    CHECK_GSP(gsp_desk_game_status_set_text(s->ui, missing ?
              "The game isn't installed yet." : "The game couldn't open."));
    return navigate(s, GATE);
}

static esp_gsp_err_t change_wallpaper(struct windowsill *s, int direction)
{
    unsigned next = ((int)s->wallpaper + (int)wallpaper_choices + direction) % (int)wallpaper_choices;
    if (s->set_wallpaper(s->platform, next) != ESP_GSP_OK) {
        return gsp_desk_status_set_text(s->ui, "Could not save this background");
    }
    s->wallpaper = next;
    CHECK_GSP(show_wallpaper(s));
    return gsp_desk_status_set_text(s->ui, settings_hint(s));
}

static esp_gsp_err_t adjust_brightness(struct windowsill *s, int step)
{
    unsigned next = step_level(s->brightness, step, LEVEL_STEP);
    if (next != s->brightness) {
        if (s->set_brightness(s->platform, next) != ESP_GSP_OK) {
            return gsp_desk_status_set_text(s->ui, "Could not change the brightness");
        }
        s->brightness = next;
        CHECK_GSP(show_brightness(s));
    }
    return gsp_desk_status_set_text(s->ui, settings_hint(s));
}

static esp_gsp_err_t activate(struct windowsill *s, gsp_desk_action_t action)
{
    switch (action) {
    case GSP_DESK_ACTION_OPEN_GAME:
    case GSP_DESK_ACTION_RETRY_GAME:      return enter_wonderland(s);
    case GSP_DESK_ACTION_OPEN_DISPLAY:
    case GSP_DESK_ACTION_MUSIC_BACK:      return navigate(s, DISPLAY);
    case GSP_DESK_ACTION_OPEN_QUIET:
    case GSP_DESK_ACTION_GATE_OPEN_QUIET: return navigate(s, QUIET);
    case GSP_DESK_ACTION_OPEN_STORE:      return navigate(s, STORE);
    case GSP_DESK_ACTION_BACK_DISPLAY:
    case GSP_DESK_ACTION_BACK_GATE:
    case GSP_DESK_ACTION_BACK_QUIET:
    case GSP_DESK_ACTION_STORE_BACK:      return navigate(s, HOME);
    case GSP_DESK_ACTION_OPEN_MUSIC:      return navigate(s, MUSIC);
    case GSP_DESK_ACTION_CYCLE_WALLPAPER: return change_wallpaper(s, 1);
    case GSP_DESK_ACTION_BRIGHTNESS_DOWN: return adjust_brightness(s, -LEVEL_STEP);
    case GSP_DESK_ACTION_BRIGHTNESS_UP:   return adjust_brightness(s, LEVEL_STEP);
    case GSP_DESK_ACTION_VOLUME_DOWN:     return adjust_volume(s, -LEVEL_STEP);
    case GSP_DESK_ACTION_VOLUME_UP:       return adjust_volume(s, LEVEL_STEP);
    case GSP_DESK_ACTION_TOGGLE_MUSIC:    return control_music(s, s->track, !music_playing(s));
    case GSP_DESK_ACTION_MUSIC_WONDER:    return control_music(s, COZY_MUSIC_WONDERLAND, music_playing(s));
    case GSP_DESK_ACTION_MUSIC_QUIET:     return control_music(s, COZY_MUSIC_QUIET_VIEW, music_playing(s));
    default: return ESP_GSP_OK;
    }
}

static unsigned step_row(unsigned current, unsigned count, bool previous)
{
    return (current + (previous ? count - 1 : 1)) % count;
}

esp_gsp_err_t windowsill_key(windowsill_handle_t s, windowsill_key_t key)
{
    if (!s || (unsigned)key > WINDOWSILL_BACK) return ESP_GSP_ERR_INVALID_ARG;
    if (s->page == GAME) return little_explorer_key(key);
    if (!s->using_keys && s->page == DISPLAY) {
        CHECK_GSP(gsp_desk_status_set_text(s->ui, "Hold a pad to adjust"));
    }
    s->using_keys = true;
    if (s->page == STORE) {
        bool home = false;
        CHECK_GSP(store_ui_key(&s->store, key, &home));
        return home ? navigate(s, HOME) : ESP_GSP_OK;
    }
    if (key == WINDOWSILL_BACK) {
        if (s->page == HOME) return ESP_GSP_OK;
        return navigate(s, s->page == MUSIC ? DISPLAY : HOME);
    }
    if (s->page == QUIET) return key == WINDOWSILL_OK ? navigate(s, HOME) : ESP_GSP_OK;
    if (s->page == HOME) {
        if (key == WINDOWSILL_OK) {
            page_t target = home_pages[s->home_row];
            return target == GAME ? enter_wonderland(s) : navigate(s, target);
        }
        s->home_row = step_row(s->home_row, COUNT(home_pages), key == WINDOWSILL_UP || key == WINDOWSILL_LEFT);
        return show_home_focus(s);
    }
    unsigned count;
    const focus_item_t *rows = page_rows(s->page, &count);
    if (!count) return ESP_GSP_OK;
    if (key == WINDOWSILL_UP || key == WINDOWSILL_DOWN) {
        s->row = step_row(s->row, count, key == WINDOWSILL_UP);
        return show_control_focus(s);
    }
    gsp_desk_action_t action = rows[s->row].action;
    CHECK_GSP(show_control_focus(s));
    if (s->page == MUSIC && s->row == 0) {
        bool quiet = key == WINDOWSILL_RIGHT || (key == WINDOWSILL_OK && s->track == COZY_MUSIC_WONDERLAND);
        CHECK_GSP(activate(s, quiet ? GSP_DESK_ACTION_MUSIC_QUIET : GSP_DESK_ACTION_MUSIC_WONDER));
        return show_control_focus(s);
    }
    if (key == WINDOWSILL_OK) return activate(s, action);
    if (s->page == DISPLAY) {
        int direction = key == WINDOWSILL_LEFT ? -1 : 1;
        if (action == GSP_DESK_ACTION_CYCLE_WALLPAPER) return change_wallpaper(s, direction);
        if (action == GSP_DESK_ACTION_BRIGHTNESS_UP) return adjust_brightness(s, direction * LEVEL_STEP);
        if (action == GSP_DESK_ACTION_VOLUME_UP) return adjust_volume(s, direction * LEVEL_STEP);
    }
    if (s->page == GATE) {
        s->row = step_row(s->row, count, key == WINDOWSILL_LEFT);
        return show_control_focus(s);
    }
    return ESP_GSP_OK;
}

static esp_gsp_err_t dispatch(struct windowsill *s, const esp_gsp_event_t *event)
{
    gsp_desk_call_event_t call;
    if (s->page == GAME || !gsp_desk_event_decode_call(event, &call)) return ESP_GSP_OK;
    if (s->using_keys) {
        s->using_keys = false;
        CHECK_GSP(show_control_focus(s));
        if (s->page == DISPLAY) CHECK_GSP(gsp_desk_status_set_text(s->ui, settings_hint(s)));
    }
    switch (s->page) {
    case STORE:
        return call.action == GSP_DESK_ACTION_STORE_BACK ? navigate(s, HOME) : store_ui_event(&s->store, event);
    case HOME:
        if (call.action == GSP_DESK_ACTION_OPEN_GAME || call.action == GSP_DESK_ACTION_OPEN_QUIET ||
            call.action == GSP_DESK_ACTION_OPEN_STORE || call.action == GSP_DESK_ACTION_OPEN_DISPLAY) {
            return activate(s, call.action);
        }
        return ESP_GSP_OK;
    case QUIET:
        return call.action == GSP_DESK_ACTION_BACK_QUIET ? navigate(s, HOME) : ESP_GSP_OK;
    default: break;
    }

    /* Touch and hardware share the action and remember the last touched row. */
    unsigned count;
    const focus_item_t *rows = page_rows(s->page, &count);
    gsp_desk_action_t row = call.action;
    if (row == GSP_DESK_ACTION_BRIGHTNESS_DOWN) row = GSP_DESK_ACTION_BRIGHTNESS_UP;
    if (row == GSP_DESK_ACTION_VOLUME_DOWN) row = GSP_DESK_ACTION_VOLUME_UP;
    if (row == GSP_DESK_ACTION_MUSIC_QUIET) row = GSP_DESK_ACTION_MUSIC_WONDER;
    for (unsigned i = 0; i < count; ++i) {
        if (rows[i].action == row) {
            s->row = i;
            return activate(s, call.action);
        }
    }
    return ESP_GSP_OK;
}

static void on_event(esp_gsp_handle_t ui, const esp_gsp_event_t *event, void *context)
{
    (void)ui;
    struct windowsill *s = context;
    esp_gsp_err_t err = dispatch(s, event);
    if (err != ESP_GSP_OK) {
        fprintf(stderr, "Windowsill UI event failed (%d)\n", (int)err);
    }
}

esp_gsp_err_t windowsill_create(esp_gsp_handle_t ui, unsigned brightness, unsigned wallpaper,
                                windowsill_set_brightness_fn set_brightness,
                                windowsill_set_wallpaper_fn set_wallpaper, windowsill_launch_fn launch_game,
                                const explorer_store_backend_t *store_backend, void *context,
                                windowsill_handle_t *out)
{
    if (!out) return ESP_GSP_ERR_INVALID_ARG;
    *out = NULL;
    if (!ui || !set_brightness || !set_wallpaper || !launch_game || !store_backend ||
        wallpaper >= COUNT(wallpaper_names) ||
        !brightness || brightness > 100 || brightness % LEVEL_STEP != 0) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    struct windowsill *s = calloc(1, sizeof(*s));
    if (!s) return ESP_GSP_ERR_NO_MEM;
    *s = (struct windowsill){.ui = ui, .page = HOME, .brightness = brightness,
        .wallpaper = wallpaper < wallpaper_choices ? wallpaper : DAYBREAK, .set_brightness = set_brightness,
        .set_wallpaper = set_wallpaper, .launch_game = launch_game, .platform = context,
        .store = {.ui = ui, .backend = *store_backend}};
    esp_gsp_err_t err = show_wallpaper(s);
    if (err == ESP_GSP_OK) err = show_brightness(s);
    if (err == ESP_GSP_OK) err = esp_gsp_on_event(ui, on_event, s);
    if (err != ESP_GSP_OK) {
        free(s);
        return err;
    }
    *out = s;
    return ESP_GSP_OK;
}

void windowsill_attach_music(windowsill_handle_t s, const windowsill_music_backend_t *backend)
{
    if (s && backend && backend->set_playing && backend->is_playing) s->music = *backend;
}

esp_gsp_err_t windowsill_resume(windowsill_handle_t s)
{
    if (!s) return ESP_GSP_ERR_INVALID_ARG;
    if (s->page != GAME) return ESP_GSP_ERR_INVALID_STATE;
    CHECK_GSP(esp_gsp_goto_scene(s->ui, WINDOWSILL_DESK_SCENE, ESP_GSP_NO_TRANSITION));
    CHECK_GSP(show_wallpaper(s));
    CHECK_GSP(show_brightness(s));
    CHECK_GSP(esp_gsp_on_event(s->ui, on_event, s));
    restore_game_music(s);
    return navigate(s, HOME);
}

esp_gsp_err_t windowsill_destroy(windowsill_handle_t *owned)
{
    if (!owned) return ESP_GSP_ERR_INVALID_ARG;
    if (*owned) {
        CHECK_GSP(store_ui_close_player(&(*owned)->store));
        if (music_playing(*owned)) CHECK_GSP((*owned)->music.set_playing((*owned)->platform, (*owned)->track, false));
        CHECK_GSP(little_explorer_close());
        CHECK_GSP(esp_gsp_on_event((*owned)->ui, NULL, NULL));
        explorer_store_destroy((*owned)->store.catalog);
        free(*owned);
        *owned = NULL;
    }
    return ESP_GSP_OK;
}
