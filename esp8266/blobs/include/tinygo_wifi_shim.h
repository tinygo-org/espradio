#ifndef TINYGO_WIFI_SHIM_H
#define TINYGO_WIFI_SHIM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef int32_t esp_err_t;

#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_INVALID_SIZE 0x104
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_NOT_SUPPORTED 0x106
#define ESP_ERR_INVALID_MAC 0x307

#define ESP_ERR_WIFI_BASE 0x3000
#define ESP_ERR_WIFI_NOT_INIT (ESP_ERR_WIFI_BASE + 1)
#define ESP_ERR_WIFI_NOT_STARTED (ESP_ERR_WIFI_BASE + 2)
#define ESP_ERR_WIFI_NOT_STOPPED (ESP_ERR_WIFI_BASE + 3)
#define ESP_ERR_WIFI_IF (ESP_ERR_WIFI_BASE + 4)
#define ESP_ERR_WIFI_MODE (ESP_ERR_WIFI_BASE + 5)
#define ESP_ERR_WIFI_STATE (ESP_ERR_WIFI_BASE + 6)
#define ESP_ERR_WIFI_CONN (ESP_ERR_WIFI_BASE + 7)
#define ESP_ERR_WIFI_NVS (ESP_ERR_WIFI_BASE + 8)
#define ESP_ERR_WIFI_MAC (ESP_ERR_WIFI_BASE + 9)
#define ESP_ERR_WIFI_SSID (ESP_ERR_WIFI_BASE + 10)
#define ESP_ERR_WIFI_PASSWORD (ESP_ERR_WIFI_BASE + 11)
#define ESP_ERR_WIFI_TIMEOUT (ESP_ERR_WIFI_BASE + 12)
#define ESP_ERR_WIFI_WAKE_FAIL (ESP_ERR_WIFI_BASE + 13)
#define ESP_ERR_WIFI_WOULD_BLOCK (ESP_ERR_WIFI_BASE + 14)
#define ESP_ERR_WIFI_NOT_CONNECT (ESP_ERR_WIFI_BASE + 15)
#define ESP_ERR_WIFI_POST (ESP_ERR_WIFI_BASE + 16)
#define ESP_ERR_WIFI_INIT_STATE (ESP_ERR_WIFI_BASE + 17)
#define ESP_ERR_WIFI_PM_MODE_OPEN (ESP_ERR_WIFI_BASE + 18)
#define ESP_ERR_WIFI_FPM_MODE (ESP_ERR_WIFI_BASE + 19)

#define ESP_ERR_NVS_BASE 0x1100
#define ESP_ERR_NVS_NOT_INITIALIZED (ESP_ERR_NVS_BASE + 0x01)
#define ESP_ERR_NVS_NOT_FOUND (ESP_ERR_NVS_BASE + 0x02)
#define ESP_ERR_NVS_TYPE_MISMATCH (ESP_ERR_NVS_BASE + 0x03)
#define ESP_ERR_NVS_READ_ONLY (ESP_ERR_NVS_BASE + 0x04)
#define ESP_ERR_NVS_NOT_ENOUGH_SPACE (ESP_ERR_NVS_BASE + 0x05)
#define ESP_ERR_NVS_INVALID_NAME (ESP_ERR_NVS_BASE + 0x06)
#define ESP_ERR_NVS_INVALID_HANDLE (ESP_ERR_NVS_BASE + 0x07)
#define ESP_ERR_NVS_REMOVE_FAILED (ESP_ERR_NVS_BASE + 0x08)
#define ESP_ERR_NVS_KEY_TOO_LONG (ESP_ERR_NVS_BASE + 0x09)
#define ESP_ERR_NVS_INVALID_STATE (ESP_ERR_NVS_BASE + 0x0b)
#define ESP_ERR_NVS_INVALID_LENGTH (ESP_ERR_NVS_BASE + 0x0c)
#define ESP_ERR_NVS_VALUE_TOO_LONG (ESP_ERR_NVS_BASE + 0x0e)

typedef enum {
    ESP_IF_WIFI_STA = 0,
    ESP_IF_WIFI_AP,
    ESP_IF_MAX
} esp_interface_t;

typedef esp_interface_t wifi_interface_t;
#define WIFI_IF_STA ESP_IF_WIFI_STA
#define WIFI_IF_AP ESP_IF_WIFI_AP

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
    wifi_country_policy_t policy;
} wifi_country_t;

typedef enum {
    WIFI_AUTH_OPEN = 0,
    WIFI_AUTH_WEP,
    WIFI_AUTH_WPA_PSK,
    WIFI_AUTH_WPA2_PSK,
    WIFI_AUTH_WPA_WPA2_PSK,
    WIFI_AUTH_WPA2_ENTERPRISE,
    WIFI_AUTH_WPA3_PSK,
    WIFI_AUTH_WPA2_WPA3_PSK,
    WIFI_AUTH_MAX
} wifi_auth_mode_t;

typedef enum {
    WIFI_SECOND_CHAN_NONE = 0,
    WIFI_SECOND_CHAN_ABOVE,
    WIFI_SECOND_CHAN_BELOW,
} wifi_second_chan_t;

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
    wifi_scan_type_t scan_type;
    wifi_scan_time_t scan_time;
} wifi_scan_config_t;

typedef enum {
    WIFI_CIPHER_TYPE_NONE = 0,
    WIFI_CIPHER_TYPE_WEP40,
    WIFI_CIPHER_TYPE_WEP104,
    WIFI_CIPHER_TYPE_TKIP,
    WIFI_CIPHER_TYPE_CCMP,
    WIFI_CIPHER_TYPE_TKIP_CCMP,
    WIFI_CIPHER_TYPE_AES_CMAC128,
    WIFI_CIPHER_TYPE_UNKNOWN,
} wifi_cipher_type_t;

typedef enum {
    WIFI_ANT_ANT0,
    WIFI_ANT_ANT1,
    WIFI_ANT_MAX,
} wifi_ant_t;

typedef struct {
    uint8_t bssid[6];
    uint8_t ssid[33];
    uint8_t primary;
    wifi_second_chan_t second;
    int8_t rssi;
    int16_t freq_offset;
    wifi_auth_mode_t authmode;
    wifi_cipher_type_t pairwise_cipher;
    wifi_cipher_type_t group_cipher;
    wifi_ant_t ant;
    uint32_t phy_11b : 1;
    uint32_t phy_11g : 1;
    uint32_t phy_11n : 1;
    uint32_t phy_lr : 1;
    uint32_t wps : 1;
    uint32_t reserved : 27;
    wifi_country_t country;
} wifi_ap_record_t;

typedef enum {
    WIFI_FAST_SCAN = 0,
    WIFI_ALL_CHANNEL_SCAN,
} wifi_scan_method_t;

typedef enum {
    WIFI_CONNECT_AP_BY_SIGNAL = 0,
    WIFI_CONNECT_AP_BY_SECURITY,
} wifi_sort_method_t;

typedef struct {
    int8_t rssi;
    wifi_auth_mode_t authmode;
} wifi_fast_scan_threshold_t;

typedef enum {
    WIFI_STATE_DEINIT = 0,
    WIFI_STATE_INIT,
    WIFI_STATE_START
} wifi_state_t;

typedef enum {
    WIFI_PS_NONE,
    WIFI_PS_MIN_MODEM,
    WIFI_PS_MAX_MODEM,
} wifi_ps_type_t;

typedef struct {
    uint8_t max_bcn_early_ms;
    uint8_t max_bcn_timeout_ms;
    uint8_t wait_time;
    uint8_t wait_tx_cnt;
    uint8_t wait_rx_bdata_cnt;
    uint8_t wait_rx_udata_cnt;
    bool recv_bdata;
} esp_pm_config_t;

typedef enum {
    WIFI_BW_HT20 = 1,
    WIFI_BW_HT40,
} wifi_bandwidth_t;

typedef struct {
    bool capable;
    bool required;
} wifi_pmf_config_t;

typedef struct {
    uint8_t ssid[32];
    uint8_t password[64];
    uint8_t ssid_len;
    uint8_t channel;
    wifi_auth_mode_t authmode;
    uint8_t ssid_hidden;
    uint8_t max_connection;
    uint16_t beacon_interval;
} wifi_ap_config_t;

typedef struct {
    uint8_t ssid[32];
    uint8_t password[64];
    wifi_scan_method_t scan_method;
    bool bssid_set;
    uint8_t bssid[6];
    uint8_t channel;
    uint16_t listen_interval;
    wifi_sort_method_t sort_method;
    wifi_fast_scan_threshold_t threshold;
    wifi_pmf_config_t pmf_cfg;
    uint32_t rm_enabled : 1;
    uint32_t btm_enabled : 1;
    uint32_t reserved : 30;
} wifi_sta_config_t;

typedef union {
    wifi_ap_config_t ap;
    wifi_sta_config_t sta;
} wifi_config_t;

typedef struct {
    uint8_t mac[6];
    uint32_t phy_11b : 1;
    uint32_t phy_11g : 1;
    uint32_t phy_11n : 1;
    uint32_t phy_lr : 1;
    uint32_t reserved : 28;
} wifi_sta_info_t;

#define ESP_WIFI_MAX_CONN_NUM 10
typedef struct {
    wifi_sta_info_t sta[ESP_WIFI_MAX_CONN_NUM];
    int num;
} wifi_sta_list_t;

typedef enum {
    WIFI_STORAGE_FLASH,
    WIFI_STORAGE_RAM,
} wifi_storage_t;

typedef enum {
    WIFI_VND_IE_TYPE_BEACON,
    WIFI_VND_IE_TYPE_PROBE_REQ,
    WIFI_VND_IE_TYPE_PROBE_RESP,
    WIFI_VND_IE_TYPE_ASSOC_REQ,
    WIFI_VND_IE_TYPE_ASSOC_RESP,
} wifi_vendor_ie_type_t;

typedef enum {
    WIFI_VND_IE_ID_0,
    WIFI_VND_IE_ID_1,
} wifi_vendor_ie_id_t;

typedef struct {
    signed rssi : 8;
    unsigned rate : 4;
    unsigned is_group : 1;
    unsigned : 1;
    unsigned sig_mode : 2;
    unsigned legacy_length : 12;
    unsigned damatch0 : 1;
    unsigned damatch1 : 1;
    unsigned bssidmatch0 : 1;
    unsigned bssidmatch1 : 1;
    unsigned mcs : 7;
    unsigned cwb : 1;
    unsigned HT_length : 16;
    unsigned smoothing : 1;
    unsigned not_sounding : 1;
    unsigned : 1;
    unsigned aggregation : 1;
    unsigned stbc : 2;
    unsigned fec_coding : 1;
    unsigned sgi : 1;
    unsigned rxend_state : 8;
    unsigned ampdu_cnt : 8;
    unsigned channel : 4;
    unsigned : 4;
    signed noise_floor : 8;
} wifi_pkt_rx_ctrl_t;

typedef struct {
    wifi_pkt_rx_ctrl_t rx_ctrl;
    uint8_t payload[0];
} wifi_promiscuous_pkt_t;

typedef enum {
    WIFI_PKT_MGMT,
    WIFI_PKT_CTRL,
    WIFI_PKT_DATA,
    WIFI_PKT_MISC,
} wifi_promiscuous_pkt_type_t;

typedef struct {
    uint32_t filter_mask;
} wifi_promiscuous_filter_t;

typedef void (*wifi_promiscuous_cb_t)(void *buf, wifi_promiscuous_pkt_type_t type);

typedef enum {
    WIFI_EVENT_WIFI_READY = 0,
    WIFI_EVENT_SCAN_DONE,
    WIFI_EVENT_STA_START,
    WIFI_EVENT_STA_STOP,
    WIFI_EVENT_STA_CONNECTED,
    WIFI_EVENT_STA_DISCONNECTED,
    WIFI_EVENT_STA_AUTHMODE_CHANGE,
    WIFI_EVENT_STA_BSS_RSSI_LOW,
    WIFI_EVENT_STA_WPS_ER_SUCCESS,
    WIFI_EVENT_STA_WPS_ER_FAILED,
    WIFI_EVENT_STA_WPS_ER_TIMEOUT,
    WIFI_EVENT_STA_WPS_ER_PIN,
    WIFI_EVENT_AP_START,
    WIFI_EVENT_AP_STOP,
    WIFI_EVENT_AP_STACONNECTED,
    WIFI_EVENT_AP_STADISCONNECTED,
    WIFI_EVENT_AP_PROBEREQRECVED,
} wifi_event_t;

typedef enum {
    WPS_FAIL_REASON_NORMAL = 0,
    WPS_FAIL_REASON_RECV_M2D,
    WPS_FAIL_REASON_MAX
} wifi_event_sta_wps_fail_reason_t;

typedef struct {
    uint32_t status;
    uint8_t number;
    uint8_t scan_id;
} wifi_event_sta_scan_done_t;

typedef struct {
    uint8_t ssid[32];
    uint8_t ssid_len;
    uint8_t bssid[6];
    uint8_t channel;
    wifi_auth_mode_t authmode;
} wifi_event_sta_connected_t;

typedef struct {
    wifi_auth_mode_t old_mode;
    wifi_auth_mode_t new_mode;
} wifi_event_sta_authmode_change_t;

typedef struct {
    uint8_t pin_code[8];
} wifi_event_sta_wps_er_pin_t;

typedef struct {
    uint8_t mac[6];
    uint8_t aid;
} wifi_event_ap_staconnected_t;

typedef struct {
    uint8_t mac[6];
    uint8_t aid;
} wifi_event_ap_stadisconnected_t;

typedef struct {
    int rssi;
    uint8_t mac[6];
} wifi_event_ap_probe_req_rx_t;

typedef struct {
    uint8_t ssid[32];
    uint8_t ssid_len;
    uint8_t bssid[6];
    uint8_t reason;
} wifi_event_sta_disconnected_t;

typedef struct {
    int32_t rssi;
} wifi_event_bss_rssi_low_t;

typedef enum {
    SYSTEM_EVENT_WIFI_READY = 0,
    SYSTEM_EVENT_SCAN_DONE,
    SYSTEM_EVENT_STA_START,
    SYSTEM_EVENT_STA_STOP,
    SYSTEM_EVENT_STA_CONNECTED,
    SYSTEM_EVENT_STA_DISCONNECTED,
    SYSTEM_EVENT_STA_AUTHMODE_CHANGE,
    SYSTEM_EVENT_STA_BSS_RSSI_LOW,
    SYSTEM_EVENT_STA_GOT_IP,
    SYSTEM_EVENT_STA_LOST_IP,
    SYSTEM_EVENT_STA_WPS_ER_SUCCESS,
    SYSTEM_EVENT_STA_WPS_ER_FAILED,
    SYSTEM_EVENT_STA_WPS_ER_TIMEOUT,
    SYSTEM_EVENT_STA_WPS_ER_PIN,
    SYSTEM_EVENT_AP_START,
    SYSTEM_EVENT_AP_STOP,
    SYSTEM_EVENT_AP_STACONNECTED,
    SYSTEM_EVENT_AP_STADISCONNECTED,
    SYSTEM_EVENT_AP_STAIPASSIGNED,
    SYSTEM_EVENT_AP_PROBEREQRECVED,
    SYSTEM_EVENT_ETH_START,
    SYSTEM_EVENT_ETH_STOP,
    SYSTEM_EVENT_ETH_CONNECTED,
    SYSTEM_EVENT_ETH_DISCONNECTED,
    SYSTEM_EVENT_ETH_GOT_IP,
    SYSTEM_EVENT_GOT_IP6,
    SYSTEM_EVENT_MAX
} system_event_id_t;

typedef union {
    wifi_event_sta_connected_t connected;
    wifi_event_sta_disconnected_t disconnected;
    wifi_event_sta_scan_done_t scan_done;
    wifi_event_sta_authmode_change_t auth_change;
    uint8_t got_ip[24];
    wifi_event_sta_wps_er_pin_t sta_er_pin;
    wifi_event_sta_wps_fail_reason_t sta_er_fail_reason;
    wifi_event_ap_staconnected_t sta_connected;
    wifi_event_ap_stadisconnected_t sta_disconnected;
    wifi_event_ap_probe_req_rx_t ap_probereqrecved;
    wifi_event_bss_rssi_low_t bss_rssi_low;
    uint8_t got_ip6[24];
} system_event_info_t;

typedef struct {
    system_event_id_t event_id;
    system_event_info_t event_info;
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

#define WIFI_INIT_CONFIG_MAGIC 0x1F2F3F4F
#define WIFI_INIT_CONFIG_DEFAULT() { \
    .event_handler = &esp_event_send, \
    .osi_funcs = NULL, \
    .qos_enable = 0, \
    .ampdu_rx_enable = 0, \
    .rx_ba_win = 0, \
    .rx_ampdu_buf_num = 5, \
    .rx_ampdu_buf_len = 256, \
    .rx_max_single_pkt_len = 1600 - 524, \
    .rx_buf_len = 524, \
    .amsdu_rx_enable = 0, \
    .rx_buf_num = 16, \
    .rx_pkt_num = 7, \
    .left_continuous_rx_buf_num = 16, \
    .tx_buf_num = 6, \
    .nvs_enable = 1, \
    .nano_enable = 0, \
    .wpa3_sae_enable = 0, \
    .magic = WIFI_INIT_CONFIG_MAGIC \
}

typedef enum {
    WIFI_RX_PBUF_IRAM,
    WIFI_RX_PBUF_DRAM,
} wifi_rx_pbuf_mem_type_t;

typedef enum {
    WIFI_LOG_ERROR = 0,
    WIFI_LOG_WARNING,
    WIFI_LOG_INFO,
    WIFI_LOG_DEBUG,
    WIFI_LOG_VERBOSE,
} wifi_log_level_t;

#define WIFI_LOG_SUBMODULE_NULL 0

typedef esp_err_t (*wifi_rxcb_t)(void *buffer, uint16_t len, void *eb);

struct esp_aio;
typedef int (*esp_aio_cb_t)(struct esp_aio *aio);
typedef struct esp_aio {
    int fd;
    const char *pbuf;
    size_t len;
    esp_aio_cb_t cb;
    void *arg;
    int ret;
} esp_aio_t;

typedef enum {
    WIFI_REASON_UNSPECIFIED = 1,
    WIFI_REASON_AUTH_EXPIRE = 2,
    WIFI_REASON_NOT_AUTHED = 6,
    WIFI_REASON_NOT_ASSOCED = 7,
    WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT = 15,
    WIFI_REASON_INVALID_PMKID = 53,
    WIFI_REASON_AUTH_FAIL = 202,
    WIFI_REASON_ASSOC_FAIL = 203,
    WIFI_REASON_HANDSHAKE_TIMEOUT = 204,
    WIFI_REASON_CONNECTION_FAIL = 205,
} wifi_reason_t;

typedef enum {
    ESP_MAC_WIFI_STA,
    ESP_MAC_WIFI_SOFTAP,
} esp_mac_type_t;

typedef uint32_t nvs_handle_t;
typedef enum {
    NVS_READONLY,
    NVS_READWRITE
} nvs_open_mode_t;

typedef enum {
    ESP_RST_UNKNOWN = 0,
    ESP_RST_POWERON,
    ESP_RST_EXT,
    ESP_RST_SW,
    ESP_RST_PANIC,
    ESP_RST_INT_WDT,
    ESP_RST_TASK_WDT,
    ESP_RST_WDT,
    ESP_RST_DEEPSLEEP,
    ESP_RST_BROWNOUT,
    ESP_RST_SDIO,
    ESP_RST_FAST_SW,
} esp_reset_reason_t;

typedef enum {
    MODEM_WIFI_STATION_MODULE,
    MODEM_WIFI_SOFTAP_MODULE,
    MODEM_WIFI_SNIFFER_MODULE,
    MODEM_USER_MODULE,
    MODEM_MODULE_COUNT
} modem_sleep_module_t;

typedef enum {
    PHY_WIFI_MODULE,
    PHY_MODEM_MODULE,
    PHY_MODULE_COUNT
} phy_rf_module_t;

typedef uint8_t (*putchar_like_t)(int ch);

// Wi-Fi driver API.
esp_err_t mac_init(void);
esp_err_t esp_wifi_init_internal(const wifi_init_config_t *config);
esp_err_t esp_wifi_deinit_internal(void);
void esp_wifi_set_rx_pbuf_mem_type(wifi_rx_pbuf_mem_type_t type);
int8_t esp_wifi_get_ap_rssi(void);
esp_err_t esp_wifi_get_mode(wifi_mode_t *mode);
esp_err_t esp_wifi_internal_set_log_level(wifi_log_level_t level);
esp_err_t esp_wifi_internal_set_log_mod(uint32_t submodule);
esp_err_t esp_wifi_init(const wifi_init_config_t *config);
esp_err_t esp_wifi_deinit(void);
esp_err_t esp_supplicant_init(void);
esp_err_t esp_supplicant_deinit(void);
esp_err_t esp_wifi_set_mode(wifi_mode_t mode);
esp_err_t esp_wifi_set_ps(wifi_ps_type_t type);
esp_err_t esp_wifi_start(void);
esp_err_t esp_wifi_stop(void);
esp_err_t esp_wifi_set_config(wifi_interface_t interface, wifi_config_t *conf);
esp_err_t esp_wifi_get_config(wifi_interface_t interface, wifi_config_t *conf);
esp_err_t esp_wifi_connect(void);
esp_err_t esp_wifi_disconnect(void);
esp_err_t esp_wifi_scan_start(const wifi_scan_config_t *config, bool block);
esp_err_t esp_wifi_scan_stop(void);
esp_err_t esp_wifi_scan_get_ap_num(uint16_t *number);
esp_err_t esp_wifi_scan_get_ap_records(uint16_t *number, wifi_ap_record_t *ap_records);
esp_err_t esp_wifi_get_mac(wifi_interface_t ifx, uint8_t mac[6]);
esp_err_t esp_wifi_set_mac(wifi_interface_t ifx, const uint8_t mac[6]);
esp_err_t esp_wifi_set_promiscuous(bool en);
esp_err_t esp_wifi_get_promiscuous(bool *en);
esp_err_t esp_wifi_set_promiscuous_rx_cb(wifi_promiscuous_cb_t cb);
esp_err_t esp_wifi_internal_reg_rxcb(wifi_interface_t ifx, wifi_rxcb_t fn);
int esp_wifi_internal_tx(wifi_interface_t wifi_if, void *buffer, uint16_t len);
void esp_wifi_internal_free_rx_buffer(void *buffer);
esp_err_t esp_wifi_set_storage(wifi_storage_t storage);
wifi_state_t esp_wifi_get_state(void);
int64_t esp_wifi_get_tsf_time(wifi_interface_t interface);
uint16_t esp_wifi_get_vdd33(void);
void esp_wifi_set_max_tx_power_via_vdd33(uint16_t vdd33);
esp_err_t esp_wifi_set_vendor_ie(bool enable, wifi_vendor_ie_type_t type, wifi_vendor_ie_id_t idx, const void *vnd_ie);

// System, heap, NVS, log, and event shim hooks.
void *malloc(size_t size);
void *calloc(size_t nmemb, size_t size);
void free(void *ptr);
esp_err_t esp_event_send(system_event_t *event);
uint32_t esp_get_free_heap_size(void);
uint32_t esp_log_early_timestamp(void);
void esp_log_write(int level, const char *tag, const char *format, ...);
uint32_t esp_random(void);
esp_err_t esp_read_mac(uint8_t *mac, esp_mac_type_t type);
void esp_reset_reason_set_hint(esp_reset_reason_t hint);
int64_t esp_timer_get_time(void);
void ets_update_cpu_frequency(uint32_t ticks_per_us);
void os_update_cpu_frequency(uint32_t ticks_per_us);
void spi_flash_read(size_t src_addr, void *dest, size_t size);
uint32_t reg_read(uint32_t addr);
void uart_tx_flush(void);
void pp_soft_wdt_stop(void);
void pp_soft_wdt_restart(void);
void Cache_Read_Enable_New(void);
void *__wifi_task_create(void *task_func, const char *name, uint32_t stack_depth, void *param, uint32_t prio);
void __wifi_task_delay(uint32_t tick);
void __wifi_task_yield_from_isr(void);
uint32_t __wifi_task_get_max_priority(void);
uint32_t __wifi_task_ms_to_ticks(uint32_t ms);
void __wifi_task_suspend_all(void);
void __wifi_task_resume_all(void);
void *__wifi_queue_create(uint32_t queue_len, uint32_t item_size);
void __wifi_queue_delete(void *queue);
int __wifi_queue_send(void *queue, void *item, uint32_t block_time_tick, uint32_t pos);
int __wifi_queue_send_from_isr(void *queue, void *item, int *hptw);
int __wifi_queue_recv(void *queue, void *item, uint32_t block_time_tick);
uint32_t __wifi_queue_msg_num(void *queue);
void PendSV(int req);
void SoftIsrHdl(void *arg);
void xPortSysTickHandle(void *p);
void vPortEnterCritical(void);
void vPortExitCritical(void);
void vPortETSIntrLock(void);
void vPortETSIntrUnlock(void);
void _xt_isr_attach(uint8_t i, void (*func)(void *), void *arg);
uint32_t _xt_isr_mask(uint32_t mask);
uint32_t _xt_isr_unmask(uint32_t mask);
uint32_t xthal_get_ccount(void);
void ets_timer_proc(void);
void tinygo_wifi_poll_c(void);
void tinygo_wifi_delay_ms(uint32_t ms);
void tinygo_wifi_yield(void);
int64_t tinygo_wifi_time_us(void);
void tinygo_wifi_write(const void *p, uintptr_t n);
void tinygo_wifi_task_start(void *fn, void *arg, uintptr_t stack_size);
uintptr_t tinygo_wifi_heap_free(void);

void tinygo_wifi_default_init_config(wifi_init_config_t *config);
esp_err_t tinygo_wifi_set_sta_config(const char *ssid, uint32_t ssid_len,
                                     const char *password,
                                     const uint8_t *bssid, uint8_t channel);
esp_err_t tinygo_wifi_get_sta_config(char *ssid, uint32_t *ssid_len,
                                     char *password, uint32_t *password_len,
                                     uint8_t *bssid);
esp_err_t tinygo_wifi_set_ap_config(const char *ssid, uint32_t ssid_len,
                                    const char *password, uint8_t channel,
                                    uint8_t authmode, uint8_t hidden,
                                    uint8_t max_connection);
esp_err_t tinygo_wifi_get_config_dump(wifi_config_t *config);
int tinygo_wifi_scan_blocking(void);
int tinygo_wifi_event_pop(void *out, size_t cap);
int tinygo_wifi_wait_event(uint32_t want_id, uint32_t timeout_ms);
int tinygo_wifi_event_pop_id(void *out, size_t cap);
esp_err_t tinygo_wifi_reg_rxcb(wifi_interface_t ifx, int enable);
void tinygo_wifi_free_rx(void *buffer, void *eb);
esp_err_t tinygo_wifi_set_promiscuous_rx_enabled(int enable);
esp_err_t tinygo_wifi_set_promiscuous_enabled(int enable);
esp_err_t tinygo_wifi_get_promiscuous_enabled(int *enabled);
int tinygo_wifi_tx_raw(int32_t ifx, const void *buffer, uint16_t len);
void tinygo_wifi_tx_wait(void);
void esp_restart(void);

#endif
