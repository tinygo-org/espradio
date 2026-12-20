#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "tinygo_wifi_shim.h"
#include "esp_timer.h"

void tinygo_wifi_default_init_config(wifi_init_config_t *config)
{
    wifi_init_config_t defaults = WIFI_INIT_CONFIG_DEFAULT();
    *config = defaults;
}

esp_err_t tinygo_wifi_set_sta_config(const char *ssid, uint32_t ssid_len,
                                     const char *password,
                                     const uint8_t *bssid, uint8_t channel)
{
    wifi_config_t config;
    memset(&config, 0, sizeof(config));
    if (ssid_len > sizeof(config.sta.ssid)) {
        return ESP_ERR_WIFI_SSID;
    }
    if (ssid_len) {
        memcpy(config.sta.ssid, ssid, ssid_len);
    }
    if (password) {
        size_t len = strlen(password);
        if (len > sizeof(config.sta.password)) {
            return ESP_ERR_WIFI_PASSWORD;
        }
        memcpy(config.sta.password, password, len);
    }
    if (bssid) {
        config.sta.bssid_set = true;
        memcpy(config.sta.bssid, bssid, 6);
    } else {
        config.sta.bssid_set = false;
    }
    config.sta.channel = channel;
    config.sta.threshold.rssi = -127;
    config.sta.threshold.authmode =
        config.sta.password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    return esp_wifi_set_config(WIFI_IF_STA, &config);
}

esp_err_t tinygo_wifi_get_sta_config(char *ssid, uint32_t *ssid_len,
                                     char *password, uint32_t *password_len,
                                     uint8_t *bssid)
{
    wifi_config_t config;
    memset(&config, 0, sizeof(config));
    esp_err_t err = esp_wifi_get_config(WIFI_IF_STA, &config);
    if (err != ESP_OK) {
        return err;
    }
    if (ssid && ssid_len) {
        uint32_t n = *ssid_len;
        uint32_t len = strnlen((const char *)config.sta.ssid, sizeof(config.sta.ssid));
        if (n > len) n = len;
        memcpy(ssid, config.sta.ssid, n);
        *ssid_len = len;
    }
    if (password && password_len) {
        uint32_t n = *password_len;
        uint32_t len = strnlen((const char *)config.sta.password, sizeof(config.sta.password));
        if (n > len) n = len;
        memcpy(password, config.sta.password, n);
        *password_len = len;
    }
    if (bssid) {
        memcpy(bssid, config.sta.bssid, 6);
    }
    return ESP_OK;
}

esp_err_t tinygo_wifi_set_ap_config(const char *ssid, uint32_t ssid_len,
                                    const char *password, uint8_t channel,
                                    uint8_t authmode, uint8_t hidden,
                                    uint8_t max_connection)
{
    wifi_config_t config;
    memset(&config, 0, sizeof(config));
    if (ssid_len > sizeof(config.ap.ssid)) {
        return ESP_ERR_WIFI_SSID;
    }
    if (ssid_len) memcpy(config.ap.ssid, ssid, ssid_len);
    if (password) {
        size_t len = strlen(password);
        if (len > sizeof(config.ap.password)) return ESP_ERR_WIFI_PASSWORD;
        memcpy(config.ap.password, password, len);
    }
    config.ap.ssid_len = ssid_len;
    config.ap.channel = channel ? channel : 1;
    config.ap.authmode = authmode;
    config.ap.ssid_hidden = hidden;
    config.ap.max_connection = max_connection ? max_connection : 4;
    config.ap.beacon_interval = 100;
    return esp_wifi_set_config(WIFI_IF_AP, &config);
}

esp_err_t tinygo_wifi_get_config_dump(wifi_config_t *config)
{
    memset(config, 0, sizeof(*config));
    return esp_wifi_get_config(WIFI_IF_STA, config);
}

int tinygo_wifi_scan_blocking(void)
{
    wifi_scan_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.show_hidden = true;
    cfg.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    cfg.scan_time.active.min = 200;
    cfg.scan_time.active.max = 500;
    esp_err_t err = esp_wifi_scan_start(&cfg, true);
    if (err != ESP_OK) {
        return -(int)err;
    }
    uint16_t number = 0;
    err = esp_wifi_scan_get_ap_num(&number);
    if (err != ESP_OK) {
        return -(int)err;
    }
    return number;
}

esp_err_t tinygo_wifi_set_promiscuous_enabled(int enable)
{
    return esp_wifi_set_promiscuous(enable != 0);
}

esp_err_t tinygo_wifi_get_promiscuous_enabled(int *enabled)
{
    bool value = false;
    esp_err_t err = esp_wifi_get_promiscuous(&value);
    if (err == ESP_OK && enabled) {
        *enabled = value ? 1 : 0;
    }
    return err;
}

int tinygo_wifi_event_pop_id(void *out, size_t cap)
{
    uint8_t buffer[48];
    int len = tinygo_wifi_event_pop(buffer, sizeof(buffer));
    if (len < 0) {
        return -1;
    }
    int32_t id;
    memcpy(&id, buffer, sizeof(id));
    if (out && cap) {
        size_t n = cap < sizeof(buffer) ? cap : sizeof(buffer);
        memcpy(out, buffer, n);
    }
    return id;
}
