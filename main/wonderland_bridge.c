// SPDX-License-Identifier: Apache-2.0
#include "wonderland_bridge.h"
#include "windowsill_game.h"

static struct {
    esp_gsp_handle_t ui;
    windowsill_handle_t *controller;
} shell;

void wonderland_attach(esp_gsp_handle_t ui, windowsill_handle_t *controller)
{
    shell.ui = ui;
    shell.controller = controller;
}

esp_gsp_err_t wonderland_request_launch(void *context)
{
    (void)context;
    return windowsill_launch_wonderland();
}

esp_gsp_handle_t windowsill_game_ui(void)
{
    return shell.ui;
}

esp_gsp_err_t windowsill_return_from_wonderland(void)
{
    if (!shell.controller || !*shell.controller) {
        return ESP_GSP_ERR_INVALID_STATE;
    }
    return windowsill_resume(*shell.controller);
}
