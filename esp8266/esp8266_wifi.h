// Types and functions of the ESP8266 WiFi libraries in blobs/libs/esp8266.
// Copied from esp_wifi.h, esp_wifi_types.h and esp_event_legacy.h of
// ESP8266_RTOS_SDK (Apache-2.0), commit 858c7c2e.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// TinyGo builds C with short enums, the libraries use 4-byte enums. So no
// enum type is used in a struct or argument shared with them.

typedef int32_t esp_err_t;

#define ESP_OK   0
#define ESP_FAIL -1

typedef enum {
    WIFI_MODE_NULL = 0,
    WIFI_MODE_STA,
    WIFI_MODE_AP,
    WIFI_MODE_APSTA,
    WIFI_MODE_MAX
} wifi_mode_t;

typedef enum {
    WIFI_COUNTRY_POLICY_AUTO,
    WIFI_COUNTRY_POLICY_MANUAL,
} wifi_country_policy_t;

typedef struct {
    char cc[3];
    uint8_t schan;
    uint8_t nchan;
    int8_t max_tx_power;
    uint32_t policy; // wifi_country_policy_t
} wifi_country_t;

typedef enum {
    WIFI_SCAN_TYPE_ACTIVE = 0,
    WIFI_SCAN_TYPE_PASSIVE,
} wifi_scan_type_t;

typedef struct {
    uint32_t min;
    uint32_t max;
} wifi_active_scan_time_t;

typedef union {
    wifi_active_scan_time_t active;
    uint32_t passive;
} wifi_scan_time_t;

typedef struct {
    uint8_t *ssid;
    uint8_t *bssid;
    uint8_t channel;
    bool show_hidden;
    uint32_t scan_type; // wifi_scan_type_t
    wifi_scan_time_t scan_time;
} wifi_scan_config_t;

_Static_assert(sizeof(wifi_scan_config_t) == 24, "wifi_scan_config_t layout");

typedef struct {
    uint8_t bssid[6];
    uint8_t ssid[33];
    uint8_t primary;
    uint32_t second;
    int8_t rssi;
    int16_t freq_offset;
    uint32_t authmode;
    uint32_t pairwise_cipher;
    uint32_t group_cipher;
    uint32_t ant;
    uint32_t phy_11b : 1;
    uint32_t phy_11g : 1;
    uint32_t phy_11n : 1;
    uint32_t phy_lr : 1;
    uint32_t wps : 1;
    uint32_t reserved : 27;
    wifi_country_t country;
} wifi_ap_record_t;

// Sizes in ESP8266_RTOS_SDK, the scan writes records of this size.
_Static_assert(sizeof(wifi_country_t) == 12, "wifi_country_t layout");
_Static_assert(sizeof(wifi_ap_record_t) == 80, "wifi_ap_record_t layout");

#define SYSTEM_EVENT_WIFI_READY 0
#define SYSTEM_EVENT_SCAN_DONE  1
#define SYSTEM_EVENT_STA_START  2

typedef struct {
    uint32_t event_id;
    uint8_t event_info[64];
} system_event_t;

typedef esp_err_t (*system_event_handler_t)(system_event_t *event);

typedef struct {
    system_event_handler_t event_handler;
    void *osi_funcs;
    uint8_t qos_enable;
    uint8_t ampdu_rx_enable;
    uint8_t rx_ba_win;
    uint8_t rx_ampdu_buf_num;
    uint32_t rx_ampdu_buf_len;
    uint32_t rx_max_single_pkt_len;
    uint32_t rx_buf_len;
    uint8_t amsdu_rx_enable;
    uint8_t rx_buf_num;
    uint8_t rx_pkt_num;
    uint8_t left_continuous_rx_buf_num;
    uint8_t tx_buf_num;
    uint8_t nvs_enable;
    uint8_t nano_enable;
    uint8_t wpa3_sae_enable;
    uint32_t magic;
} wifi_init_config_t;

_Static_assert(sizeof(wifi_init_config_t) == 36, "wifi_init_config_t layout");

#define WIFI_INIT_CONFIG_MAGIC 0x1F2F3F4F

// esp_wifi_osi.h.
#define OSI_FUNCS_TIME_BLOCKING  0xffffffff
#define OSI_QUEUE_SEND_FRONT     0
#define OSI_QUEUE_SEND_BACK      1
#define OSI_QUEUE_SEND_OVERWRITE 2

// FreeRTOS ticks of the SDK, CONFIG_FREERTOS_HZ is 100.
#define ESP8266_TICK_MS 10

esp_err_t esp_wifi_init_internal(const wifi_init_config_t *config);
esp_err_t esp_wifi_set_mode(uint32_t mode); // wifi_mode_t
esp_err_t esp_wifi_start(void);
esp_err_t esp_wifi_scan_start(const wifi_scan_config_t *config, bool block);
esp_err_t esp_wifi_scan_get_ap_num(uint16_t *number);
esp_err_t esp_wifi_scan_get_ap_records(uint16_t *number, wifi_ap_record_t *ap_records);
esp_err_t esp_wifi_set_rx_pbuf_mem_type(uint32_t type);
esp_err_t mac_init(void);
esp_err_t esp_event_send(system_event_t *event);

void wDev_ProcessFiq(void);
int MacIsrSigPostDefHdl(void);

int esp8266_wifi_init(void);
int esp8266_wifi_scan(void);
