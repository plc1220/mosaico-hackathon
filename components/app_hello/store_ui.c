// SPDX-License-Identifier: Apache-2.0
#include "store_ui.h"

#include <stdio.h>
#include <string.h>

/* The canvas API takes the compiled image bind. */
#define GSP_BUNDLE_ENABLE_RAW_IDS
#include "bundle_gsp.h"
#include "emote_view.h"
#include "pip_voice.h"

#define CHECK(call) do { esp_gsp_err_t err_ = (call); if (err_ != ESP_GSP_OK) return err_; } while (0)
enum { ROWS = 2 };

enum {
    NO_FOCUS, ROW_FIRST, ROW_SECOND, PREVIOUS, NEXT, LIST_HOME,
    DETAIL_MAIN, DETAIL_UPDATE, DETAIL_REMOVE, DETAIL_BACK,
    CARD_FIRST, CARD_SECOND, CARD_CLOSE
};

static const struct {
    gsp_desk_action_t action;
    esp_gsp_err_t (*highlight)(esp_gsp_handle_t, bool);
} controls[] = {
    [ROW_FIRST] = {GSP_DESK_ACTION_STORE_ROW_0, gsp_desk_focus_store_row_0_set_visible},
    [ROW_SECOND] = {GSP_DESK_ACTION_STORE_ROW_1, gsp_desk_focus_store_row_1_set_visible},
    [PREVIOUS] = {GSP_DESK_ACTION_STORE_PREV, gsp_desk_focus_store_prev_set_visible},
    [NEXT] = {GSP_DESK_ACTION_STORE_NEXT, gsp_desk_focus_store_next_set_visible},
    [LIST_HOME] = {GSP_DESK_ACTION_STORE_BACK, gsp_desk_focus_store_back_set_visible},
    [DETAIL_MAIN] = {GSP_DESK_ACTION_PKG_MAIN, gsp_desk_focus_pkg_main_set_visible},
    [DETAIL_UPDATE] = {GSP_DESK_ACTION_PKG_UPDATE, gsp_desk_focus_pkg_update_set_visible},
    [DETAIL_REMOVE] = {GSP_DESK_ACTION_PKG_REMOVE, gsp_desk_focus_pkg_remove_set_visible},
    [DETAIL_BACK] = {GSP_DESK_ACTION_DETAIL_BACK, gsp_desk_focus_detail_back_set_visible},
    [CARD_FIRST] = {GSP_DESK_ACTION_CARD_FIRST, gsp_desk_focus_card_first_set_visible},
    [CARD_SECOND] = {GSP_DESK_ACTION_CARD_SECOND, gsp_desk_focus_card_second_set_visible},
    [CARD_CLOSE] = {GSP_DESK_ACTION_APP_CLOSE, gsp_desk_focus_app_close_set_visible},
};

static esp_gsp_err_t focus(store_ui_t *s, unsigned control)
{
    if (s->focused == control) return ESP_GSP_OK;
    if (s->focused != NO_FOCUS) CHECK(controls[s->focused].highlight(s->ui, false));
    CHECK(controls[control].highlight(s->ui, true));
    s->focused = control;
    return ESP_GSP_OK;
}

static const struct {
    esp_gsp_err_t (*visible)(esp_gsp_handle_t, bool);
    esp_gsp_err_t (*title)(esp_gsp_handle_t, const char *);
    esp_gsp_err_t (*meta)(esp_gsp_handle_t, const char *);
} row_bindings[ROWS] = {
    {gsp_desk_store_slot_0_set_visible, gsp_desk_store_row_0_title_set_text, gsp_desk_store_row_0_meta_set_text},
    {gsp_desk_store_slot_1_set_visible, gsp_desk_store_row_1_title_set_text, gsp_desk_store_row_1_meta_set_text},
};

static esp_gsp_err_t screen(store_ui_t *s, store_screen_t next)
{
    CHECK(gsp_desk_store_list_set_visible(s->ui, next == STORE_LIST));
    CHECK(gsp_desk_store_detail_set_visible(s->ui, next == STORE_DETAIL || next == STORE_EMOTE_DETAIL));
    CHECK(gsp_desk_store_app_set_visible(s->ui, next == STORE_APP));
    CHECK(gsp_desk_emote_player_set_visible(s->ui, next == STORE_EMOTE_PLAYER));
    s->screen = next;
    return ESP_GSP_OK;
}

static const explorer_app_t *listing(const explorer_store_item_t *item)
{
    return item->installed && !item->update_available ? item->installed : item->available;
}

static esp_gsp_err_t show_list(store_ui_t *s, const char *notice)
{
    const size_t count = 1 + explorer_store_count(s->catalog);
    if (s->first >= count) s->first = count ? (count - 1) / ROWS * ROWS : 0;
    s->choice_count = 0;
    for (size_t row = 0; row < ROWS; ++row) {
        size_t index = s->first + row;
        const explorer_store_item_t *item = index ? explorer_store_item(s->catalog, index - 1) : NULL;
        if (index < count) s->choices[s->choice_count++] = row == 0 ? ROW_FIRST : ROW_SECOND;
        if (index == 0) {
            CHECK(row_bindings[row].title(s->ui, "Pip"));
            CHECK(row_bindings[row].meta(s->ui, "Built in"));
        } else if (item) {
            CHECK(row_bindings[row].title(s->ui, listing(item)->title));
            const char *state = item->update_available ? "Update available" :
                (item->installed ? "Installed" : "Ready to install");
            CHECK(row_bindings[row].meta(s->ui, state));
        } else {
            CHECK(row_bindings[row].title(s->ui, ""));
            CHECK(row_bindings[row].meta(s->ui, ""));
        }
        CHECK(row_bindings[row].visible(s->ui, index < count));
    }
    char counter[24] = "";
    if (count > ROWS) {
        snprintf(counter, sizeof(counter), "%u / %u", (unsigned)(s->first / ROWS + 1),
                 (unsigned)((count + ROWS - 1) / ROWS));
    }
    CHECK(gsp_desk_store_counter_set_text(s->ui, counter));
    CHECK(gsp_desk_store_prev_set_visible(s->ui, s->first > 0));
    CHECK(gsp_desk_store_next_set_visible(s->ui, s->first + ROWS < count));
    CHECK(gsp_desk_store_info_set_text(s->ui, notice ? notice : (count ? "" : "No apps here yet.")));
    if (s->first > 0) s->choices[s->choice_count++] = PREVIOUS;
    if (s->first + ROWS < count) s->choices[s->choice_count++] = NEXT;
    s->choices[s->choice_count++] = LIST_HOME;
    CHECK(screen(s, STORE_LIST));
    return focus(s, s->list_index == s->first + 1 && s->list_index < count ? ROW_SECOND : s->choices[0]);
}

esp_gsp_err_t store_ui_open(store_ui_t *s)
{
    s->first = 0;
    s->list_index = 0;
    s->selected = 0;
    s->confirm_remove = false;
    if (!s->catalog && explorer_store_create(&s->backend, &s->catalog) != ESP_GSP_OK) {
        return show_list(s, "The store couldn't open. Try again later.");
    }
    esp_gsp_err_t err = explorer_store_refresh(s->catalog);
    return show_list(s, err == ESP_GSP_OK ? NULL : "Couldn't refresh. Showing saved apps.");
}

static esp_gsp_err_t emote_detail(store_ui_t *s, const char *notice)
{
    CHECK(gsp_desk_pkg_title_set_text(s->ui, "Pip"));
    CHECK(gsp_desk_pkg_author_set_text(s->ui, "Your windowsill sparrow"));
    CHECK(gsp_desk_pkg_summary_set_text(s->ui, "Chirp! What shall we explore today?"));
    CHECK(gsp_desk_pkg_note_set_text(s->ui, notice ? notice : "Included on this device"));
    CHECK(gsp_desk_pkg_main_set_text(s->ui, "Open"));
    CHECK(gsp_desk_pkg_update_set_visible(s->ui, false));
    CHECK(gsp_desk_pkg_remove_set_visible(s->ui, false));
    s->choices[0] = DETAIL_MAIN;
    s->choices[1] = DETAIL_BACK;
    s->choice_count = 2;
    CHECK(screen(s, STORE_EMOTE_DETAIL));
    return focus(s, DETAIL_MAIN);
}

__attribute__((weak)) const char *pip_voice_status(void) { return "Voice uses the Mosaico microphone"; }
__attribute__((weak)) bool pip_voice_active(void) { return false; }
__attribute__((weak)) void pip_voice_toggle(void) {}
__attribute__((weak)) void pip_voice_stop(void) {}

static void refresh_pip(esp_gsp_handle_t ui, void *context)
{
    store_ui_t *s = context;
    if (s->screen != STORE_EMOTE_PLAYER) return;
    const char *status = pip_voice_status();
    if (s->voice_status == status) return;
    s->voice_status = status;
    gsp_desk_emote_position_set_text(ui, status);
    gsp_desk_pip_talk_set_text(ui, pip_voice_active() ? "End" : "Talk");
}

esp_gsp_err_t store_ui_close_player(store_ui_t *s)
{
    pip_voice_stop();
    if (s->voice_timer) {
        CHECK(esp_gsp_timer_delete(s->ui, s->voice_timer));
        s->voice_timer = NULL;
    }
    if (!s->emote_count) return ESP_GSP_OK;
    CHECK(emote_view_close());
    s->emote_count = 0;
    return ESP_GSP_OK;
}

static esp_gsp_err_t play_emote(store_ui_t *s, size_t index)
{
    char name[96], title[104];
    if (emote_view_play(index, name, sizeof(name)) != ESP_GSP_OK) {
        CHECK(store_ui_close_player(s));
        return emote_detail(s, "Couldn't play this clip. Tap Open to retry.");
    }
    /* The sample pack names append timing metadata after the first underscore. */
    char *suffix = strchr(name, '_');
    if (suffix && strcmp(suffix, "_static") == 0) strcpy(suffix, " still");
    else if (suffix) *suffix = '\0';
    if (name[0] >= 'a' && name[0] <= 'z') name[0] -= 'a' - 'A';
    s->emote_index = index;
    snprintf(title, sizeof(title), "Pip / %s", name);
    return gsp_desk_emote_title_set_text(s->ui, title);
}

static esp_gsp_err_t emote_event(store_ui_t *s, const esp_gsp_event_t *event)
{
    if (s->screen == STORE_EMOTE_DETAIL) {
        if (gsp_desk_event_is_detail_back(event)) return show_list(s, NULL);
        if (!gsp_desk_event_is_pkg_main(event)) return ESP_GSP_OK;
        CHECK(screen(s, STORE_EMOTE_PLAYER));
        size_t count = 0;
        if (emote_view_open(s->ui, GSP_DESK_BIND_EMOTE_CANVAS, &count) != ESP_GSP_OK || !count) {
            CHECK(emote_view_close());
            return emote_detail(s, "Emotes unavailable. Tap Open to retry.");
        }
        s->emote_count = count;
        s->voice_status = NULL;
        s->voice_timer = esp_gsp_timer_create(s->ui, 250, refresh_pip, s);
        refresh_pip(s->ui, s);
        /* The pinned Espressif pack lists smile_05s at index 17. */
        return play_emote(s, count > 17 ? 17 : 0);
    }
    if (gsp_desk_event_is_pip_talk(event)) {
        pip_voice_toggle();
        if (pip_voice_active() && s->emote_count > 5) CHECK(play_emote(s, 5));
        refresh_pip(s->ui, s);
        return ESP_GSP_OK;
    }
    if (gsp_desk_event_is_emote_close(event)) {
        CHECK(store_ui_close_player(s));
        return emote_detail(s, NULL);
    }
    if (s->emote_count && gsp_desk_event_is_emote_next(event))
        return play_emote(s, (s->emote_index + 1) % s->emote_count);
    if (s->emote_count && gsp_desk_event_is_emote_prev(event))
        return play_emote(s, s->emote_index ? s->emote_index - 1 : s->emote_count - 1);
    return ESP_GSP_OK;
}

static esp_gsp_err_t show_detail(store_ui_t *s, const char *notice)
{
    const explorer_store_item_t *item = explorer_store_item(s->catalog, s->selected);
    if (!item) return show_list(s, NULL);
    const explorer_app_t *app = listing(item);
    char byline[80];
    snprintf(byline, sizeof(byline), "By %s / v%s", app->author, app->version);
    CHECK(gsp_desk_pkg_title_set_text(s->ui, app->title));
    CHECK(gsp_desk_pkg_author_set_text(s->ui, byline));
    CHECK(gsp_desk_pkg_summary_set_text(s->ui, app->description));
    char note[80] = "";
    if (s->confirm_remove) {
        snprintf(note, sizeof(note), "Remove this app from your device?");
    } else if (notice) {
        snprintf(note, sizeof(note), "%s", notice);
    } else if (item->update_available) {
        snprintf(note, sizeof(note), "Installed v%s. Update available.", item->installed->version);
    } else if (item->installed) {
        snprintf(note, sizeof(note), "Installed on this device");
    }
    CHECK(gsp_desk_pkg_note_set_text(s->ui, note));
    CHECK(gsp_desk_pkg_main_set_text(s->ui, s->confirm_remove ? "Keep" : (item->installed ? "Open" : "Install")));
    CHECK(gsp_desk_pkg_update_set_visible(s->ui, item->update_available && !s->confirm_remove));
    CHECK(gsp_desk_pkg_remove_set_visible(s->ui, item->installed != NULL));
    s->choice_count = 0;
    s->choices[s->choice_count++] = DETAIL_MAIN;
    if (item->update_available && !s->confirm_remove) s->choices[s->choice_count++] = DETAIL_UPDATE;
    if (item->installed) s->choices[s->choice_count++] = DETAIL_REMOVE;
    s->choices[s->choice_count++] = DETAIL_BACK;
    CHECK(screen(s, STORE_DETAIL));
    return focus(s, DETAIL_MAIN);
}

static esp_gsp_err_t show_card(store_ui_t *s)
{
    const explorer_store_item_t *item = explorer_store_item(s->catalog, s->selected);
    if (!item || !item->installed || s->card >= item->installed->page_count) {
        return show_list(s, "This app is unavailable.");
    }
    const explorer_app_t *app = item->installed;
    const explorer_page_t *page = &app->pages[s->card];
    char body[112];
    snprintf(body, sizeof(body), "%s\n%s%s%s", page->lines[0], page->lines[1],
             page->lines[2][0] ? "\n" : "", page->lines[2]);
    CHECK(gsp_desk_running_title_set_text(s->ui, app->title));
    CHECK(gsp_desk_card_title_set_text(s->ui, page->title));
    CHECK(gsp_desk_card_body_set_text(s->ui, body));
    CHECK(gsp_desk_card_first_set_text(s->ui, page->action_count ? page->actions[0].label : "Done"));
    if (page->action_count == 2) CHECK(gsp_desk_card_second_set_text(s->ui, page->actions[1].label));
    CHECK(gsp_desk_second_group_set_visible(s->ui, page->action_count == 2));
    s->choice_count = 0;
    s->choices[s->choice_count++] = CARD_FIRST;
    if (page->action_count == 2) s->choices[s->choice_count++] = CARD_SECOND;
    s->choices[s->choice_count++] = CARD_CLOSE;
    CHECK(screen(s, STORE_APP));
    return focus(s, CARD_FIRST);
}

static esp_gsp_err_t install(store_ui_t *s)
{
    const explorer_store_item_t *item = explorer_store_item(s->catalog, s->selected);
    if (!item || !item->available) return show_list(s, NULL);
    char id[25];
    snprintf(id, sizeof(id), "%s", item->available->id);
    esp_gsp_err_t result = explorer_store_install(s->catalog, s->selected);
    if (result != ESP_GSP_OK) {
        return show_detail(s, result == ESP_GSP_ERR_INVALID_SIZE ?
                           "No room. Remove an app and try again." : "Couldn't save this app. Try again.");
    }
    for (size_t i = 0; i < explorer_store_count(s->catalog); ++i) {
        item = explorer_store_item(s->catalog, i);
        if (item && item->installed && strcmp(item->installed->id, id) == 0) {
            s->selected = i;
            return show_detail(s, "Ready to open");
        }
    }
    return show_list(s, NULL);
}

static esp_gsp_err_t detail_event(store_ui_t *s, const esp_gsp_event_t *event)
{
    const explorer_store_item_t *item = explorer_store_item(s->catalog, s->selected);
    if (!item || gsp_desk_event_is_detail_back(event)) return show_list(s, NULL);
    if (gsp_desk_event_is_pkg_main(event)) {
        if (s->confirm_remove) {
            s->confirm_remove = false;
            return show_detail(s, NULL);
        }
        if (!item->installed) return install(s);
        s->card = 0;
        return show_card(s);
    }
    if (gsp_desk_event_is_pkg_update(event) && !s->confirm_remove && item->update_available) {
        return install(s);
    }
    if (gsp_desk_event_is_pkg_remove(event) && item->installed) {
        if (!s->confirm_remove) {
            s->confirm_remove = true;
            return show_detail(s, NULL);
        }
        s->confirm_remove = false;
        if (explorer_store_remove(s->catalog, s->selected) != ESP_GSP_OK) {
            return show_detail(s, "Couldn't remove this app.");
        }
        return show_list(s, "App removed");
    }
    return ESP_GSP_OK;
}

static esp_gsp_err_t card_event(store_ui_t *s, const esp_gsp_event_t *event)
{
    if (gsp_desk_event_is_app_close(event)) return show_detail(s, NULL);
    bool second = gsp_desk_event_is_card_second(event);
    if (!second && !gsp_desk_event_is_card_first(event)) return ESP_GSP_OK;
    const explorer_store_item_t *item = explorer_store_item(s->catalog, s->selected);
    if (!item || !item->installed || s->card >= item->installed->page_count) return show_list(s, NULL);
    const explorer_page_t *page = &item->installed->pages[s->card];
    unsigned action = second ? 1 : 0;
    if (!page->action_count && !second) return show_detail(s, NULL);
    if (action >= page->action_count) return ESP_GSP_OK;
    unsigned target = page->actions[action].target;
    if (target == EXPLORER_STORE_EXIT) return show_detail(s, NULL);
    s->card = target;
    return show_card(s);
}

esp_gsp_err_t store_ui_event(store_ui_t *s, const esp_gsp_event_t *event)
{
    if (s->screen == STORE_EMOTE_DETAIL || s->screen == STORE_EMOTE_PLAYER) return emote_event(s, event);
    if (s->screen == STORE_DETAIL) return detail_event(s, event);
    if (s->screen == STORE_APP) return card_event(s, event);
    size_t count = 1 + explorer_store_count(s->catalog);
    if (gsp_desk_event_is_store_next(event) && s->first + ROWS < count) {
        s->first += ROWS;
        s->selected = s->first;
        return show_list(s, NULL);
    }
    if (gsp_desk_event_is_store_prev(event) && s->first >= ROWS) {
        s->first -= ROWS;
        s->selected = s->first;
        return show_list(s, NULL);
    }
    bool second = gsp_desk_event_is_store_row_1(event);
    if (second || gsp_desk_event_is_store_row_0(event)) {
        size_t index = s->first + (second ? 1 : 0);
        s->list_index = index;
        if (index == 0) return emote_detail(s, NULL);
        if (index < count) {
            s->selected = index - 1;
            s->confirm_remove = false;
            return show_detail(s, NULL);
        }
    }
    return ESP_GSP_OK;
}

esp_gsp_err_t store_ui_key(store_ui_t *s, windowsill_key_t key, bool *home)
{
    *home = false;
    if (s->screen == STORE_EMOTE_PLAYER) {
        esp_gsp_event_t event = {.type = ESP_GSP_EVENT_CALL, .scene_id = 0,
            .action_id = key == WINDOWSILL_OK ? GSP_DESK_ACTION_PIP_TALK :
                         key == WINDOWSILL_BACK ? GSP_DESK_ACTION_EMOTE_CLOSE :
                         key == WINDOWSILL_UP || key == WINDOWSILL_LEFT ? GSP_DESK_ACTION_EMOTE_PREV :
                         GSP_DESK_ACTION_EMOTE_NEXT};
        return emote_event(s, &event);
    }
    if (!s->choice_count) return ESP_GSP_OK;
    unsigned control = s->focused;
    switch (key) {
    case WINDOWSILL_LEFT:
    case WINDOWSILL_RIGHT:
    case WINDOWSILL_UP:
    case WINDOWSILL_DOWN: {
        if (s->screen == STORE_LIST && (key == WINDOWSILL_LEFT || key == WINDOWSILL_RIGHT)) {
            control = key == WINDOWSILL_LEFT ? PREVIOUS : NEXT;
            break;
        }
        unsigned index = 0;
        while (index < s->choice_count && s->choices[index] != s->focused) ++index;
        unsigned step = key == WINDOWSILL_UP || key == WINDOWSILL_LEFT ? s->choice_count - 1 : 1;
        return focus(s, s->choices[(index + step) % s->choice_count]);
    }
    case WINDOWSILL_BACK:
        if (s->screen == STORE_LIST) control = LIST_HOME;
        else if (s->screen == STORE_APP) control = CARD_CLOSE;
        else control = s->confirm_remove ? DETAIL_MAIN : DETAIL_BACK;
        break;
    case WINDOWSILL_OK:
        break;
    default:
        return ESP_GSP_ERR_INVALID_ARG;
    }
    if (control == LIST_HOME) {
        *home = true;
        return ESP_GSP_OK;
    }
    esp_gsp_event_t event = {.type = ESP_GSP_EVENT_CALL, .scene_id = 0, .action_id = controls[control].action};
    return store_ui_event(s, &event);
}
