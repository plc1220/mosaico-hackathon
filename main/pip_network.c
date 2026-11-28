// SPDX-License-Identifier: Apache-2.0
#include <stdatomic.h>
#include <string.h>
#include "device_pip.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "mosaico_shared.h"
#include "nvs.h"

static atomic_bool online;
static esp_netif_t *station;
static bool driver_ready, wifi_events, ip_events, started;

static void changed(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) atomic_store(&online, true);
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) atomic_store(&online, false);
}

bool pip_wifi_online(void) { return atomic_load(&online); }

esp_err_t pip_wifi_start(void)
{
    if (pip_wifi_online()) return ESP_OK;
    char ssid[33] = {0}, password[65] = {0};
    esp_err_t err = mosaico_shared_get("wifi_ssid", ssid, sizeof(ssid));
    if (err != ESP_OK || !ssid[0]) return ESP_ERR_NOT_FOUND;
    err = mosaico_shared_get("wifi_password", password, sizeof(password));
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) return err;
    wifi_config_t cfg = {0};
    memcpy(cfg.sta.ssid, ssid, strlen(ssid));
    memcpy(cfg.sta.password, password, strlen(password));
    explicit_bzero(password, sizeof(password));
    if (!station) {
        err = esp_netif_init();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) goto done;
        err = esp_event_loop_create_default();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) goto done;
        station = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        if (!station) station = esp_netif_create_default_wifi_sta();
        if (!station) { err = ESP_ERR_NO_MEM; goto done; }
    }
    if (!driver_ready) {
        wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
        err = esp_wifi_init(&config);
        if (err != ESP_OK) goto done;
        driver_ready = true;
    }
    if (!wifi_events) {
        err = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, changed, NULL);
        if (err != ESP_OK) goto done;
        wifi_events = true;
    }
    if (!ip_events) {
        err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, changed, NULL);
        if (err != ESP_OK) goto done;
        ip_events = true;
    }
    if ((err = esp_wifi_set_storage(WIFI_STORAGE_RAM)) != ESP_OK ||
        (err = esp_wifi_set_mode(WIFI_MODE_STA)) != ESP_OK ||
        (err = esp_wifi_set_config(WIFI_IF_STA, &cfg)) != ESP_OK) goto done;
    if (!started) {
        if ((err = esp_wifi_start()) != ESP_OK) goto done;
        started = true;
    }
    err = esp_wifi_connect();
done:
    explicit_bzero(&cfg, sizeof(cfg));
    return err;
}
