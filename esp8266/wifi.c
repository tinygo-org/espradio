//go:build esp8266

#include <stdio.h>
#include <string.h>

#include "esp8266_wifi.h"

void esp8266_phy_init_clk(void);
void esp8266_wpa_init(void);

#define WIFI_RX_PBUF_DRAM 1

// WIFI_INIT_CONFIG_DEFAULT in esp_wifi.h of ESP8266_RTOS_SDK with the Kconfig
// defaults: QoS, AMPDU and AMSDU off, 16 RX buffers, 7 RX and 6 TX packets.
int esp8266_wifi_init(void) {
    esp8266_phy_init_clk();
    mac_init();
    esp_wifi_set_rx_pbuf_mem_type(WIFI_RX_PBUF_DRAM);

    wifi_init_config_t cfg = {
        .event_handler = esp_event_send,
        .rx_ampdu_buf_num = 5,
        .rx_ampdu_buf_len = 256,
        .rx_max_single_pkt_len = 1600 - 524,
        .rx_buf_len = 524,
        .rx_buf_num = 16,
        .rx_pkt_num = 7,
        .left_continuous_rx_buf_num = 16,
        .tx_buf_num = 6,
        .magic = WIFI_INIT_CONFIG_MAGIC,
    };
    esp_err_t err = esp_wifi_init_internal(&cfg);
    if (err != ESP_OK) {
        return err;
    }
    // esp_supplicant_init registers this right after, scans need the parser.
    esp8266_wpa_init();
    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err != ESP_OK) {
        return err;
    }
    return esp_wifi_start();
}

int esp8266_wifi_scan(void) {
    wifi_scan_config_t cfg = {
        .show_hidden = true,
        .scan_type = WIFI_SCAN_TYPE_ACTIVE,
        .scan_time = {.active = {.min = 100, .max = 300}},
    };
    return esp_wifi_scan_start(&cfg, false);
}

int esp8266_wifi_connect(const uint8_t *ssid, size_t ssid_len, const uint8_t *password, size_t password_len) {
    wifi_config_t cfg = {0};
    if (ssid_len > sizeof(cfg.sta.ssid) || password_len > sizeof(cfg.sta.password)) {
        return ESP_FAIL;
    }
    memcpy(cfg.sta.ssid, ssid, ssid_len);
    memcpy(cfg.sta.password, password, password_len);
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    if (err != ESP_OK) {
        return err;
    }
    return esp_wifi_connect();
}
