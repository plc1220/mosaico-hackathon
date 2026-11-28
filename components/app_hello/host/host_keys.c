// SPDX-License-Identifier: Apache-2.0
#include "host_keys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gsp_sim_bridge.h"

#ifdef _WIN32
#include <conio.h>
#include <io.h>
#else
#include <poll.h>
#include <termios.h>
#include <unistd.h>
#endif

static void *timer;
static windowsill_handle_t controller;

static void submit(windowsill_key_t key)
{
    esp_gsp_err_t err = windowsill_key(controller, key);
    if (err != ESP_GSP_OK) fprintf(stderr, "windowsill: D-pad input failed (%d)\n", (int)err);
}

static void button(int byte)
{
    switch (byte) {
    case '\r': case '\n': case ' ': submit(WINDOWSILL_OK); break;
    case 0x1b: case 0x08: case 0x7f: submit(WINDOWSILL_BACK); break;
    }
}

#ifdef _WIN32
static void read_keys(esp_gsp_handle_t ui, void *context)
{
    (void)ui;
    (void)context;
    if (!controller || !_kbhit()) return;
    int byte = _getch();
    if (byte != 0 && byte != 0xe0) {
        button(byte);
        return;
    }
    switch (_getch()) {
    case 72: submit(WINDOWSILL_UP); break;
    case 80: submit(WINDOWSILL_DOWN); break;
    case 75: submit(WINDOWSILL_LEFT); break;
    case 77: submit(WINDOWSILL_RIGHT); break;
    }
}
#else
static struct termios saved_terminal;
static bool terminal_changed;
static enum { TEXT, ESCAPE, ARROW } state;
static uint64_t escape_at;

static void decode(int byte)
{
    if (state == ARROW) {
        state = TEXT;
        switch (byte) {
        case 'A': submit(WINDOWSILL_UP); break;
        case 'B': submit(WINDOWSILL_DOWN); break;
        case 'C': submit(WINDOWSILL_RIGHT); break;
        case 'D': submit(WINDOWSILL_LEFT); break;
        }
        return;
    }
    if (state == ESCAPE) {
        if (byte == '[' || byte == 'O') {
            state = ARROW;
            return;
        }
        submit(WINDOWSILL_BACK);
        state = TEXT;
    }
    if (byte == 0x1b) {
        state = ESCAPE;
        escape_at = gsp_sim_bridge_time_ms();
    } else {
        button(byte);
    }
}

static void read_keys(esp_gsp_handle_t ui, void *context)
{
    (void)context;
    if (!controller) return;
    struct pollfd input = { .fd = STDIN_FILENO, .events = POLLIN };
    if (poll(&input, 1, 0) > 0 && (input.revents & (POLLIN | POLLHUP))) {
        unsigned char bytes[16];
        ssize_t size = read(STDIN_FILENO, bytes, sizeof(bytes));
        if (size == 0) {
            if (state == ESCAPE) submit(WINDOWSILL_BACK);
            host_keys_stop(ui);
            return;
        }
        for (ssize_t i = 0; i < size; i++) decode(bytes[i]);
    }
    /* Escape alone means Back. Arrow bytes can arrive over successive ticks. */
    if (state != TEXT && gsp_sim_bridge_time_ms() - escape_at >= 100) {
        if (state == ESCAPE) submit(WINDOWSILL_BACK);
        state = TEXT;
    }
}
#endif

void host_keys_start(esp_gsp_handle_t ui, windowsill_handle_t shell)
{
#ifdef _WIN32
    if (!_isatty(_fileno(stdin))) return;
#else
    if (isatty(STDIN_FILENO)) {
        if (tcgetattr(STDIN_FILENO, &saved_terminal) != 0) return;
        struct termios input = saved_terminal;
        input.c_lflag &= ~(ICANON | ECHO);
        input.c_cc[VMIN] = 1;
        input.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSANOW, &input) != 0) return;
        terminal_changed = true;
    } else {
        const char *enabled = getenv("EXPLORER_DPAD_STDIN");
        if (!enabled || strcmp(enabled, "1") != 0) return;
    }
    state = TEXT;
#endif
    controller = shell;
    timer = esp_gsp_timer_create(ui, 20, read_keys, NULL);
    if (!timer) host_keys_stop(ui);
}

void host_keys_stop(esp_gsp_handle_t ui)
{
    controller = NULL;
    if (timer) esp_gsp_timer_delete(ui, timer);
    timer = NULL;
#ifndef _WIN32
    if (terminal_changed) tcsetattr(STDIN_FILENO, TCSANOW, &saved_terminal);
    terminal_changed = false;
#endif
}
