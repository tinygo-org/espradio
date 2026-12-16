//go:build esp8266

// PHY and clock setup, ported from phy_init.c and system_api.c of
// ESP8266_RTOS_SDK (Apache-2.0), commit 858c7c2e.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp8266_wifi.h"

// Functions of libphy, librtc and libclk, see source/phy.h of the SDK.
uint8_t phy_check_data_table(uint32_t *table, uint8_t, uint8_t);
void phy_afterwake_set_rfoption(uint8_t);
void phy_set_powerup_option(uint8_t);
void write_data_to_rtc(uint8_t *);
void get_data_from_rtc(uint8_t *);
int register_chipv6_phy(uint8_t *);
void phy_disable_agc(void);
int rtc_init(void);
void rtc_init_clk(uint8_t *init_param);
void uart_tx_flush(uint8_t uart);

#define LIMIT(val, low, high) ((val < low) ? low : (val > high) ? high : val)
#define CONFIG_ESP8266_PHY_MAX_WIFI_TX_POWER 20

// 26MHz crystal, the SDK default, see esp_phy_init.h.
#define ESP8266_XTAL_FLAG 1

// Default PHY parameters from include/esp_private/phy_init_data.h of the SDK.
static const uint8_t phy_init_data[128] = {
        0x05,
        0x00,
        0x04,
        0x02,
        0x05,
        0x05,
        0x05,
        0x02,
        0x05,
        0x00,
        0x04,
        0x05,
        0x05,
        0x04,
        0x05,
        0x05,
        0x04,
        0xfe,
        0xfd,
        0xff,
        0xf0,
        0xf0,
        0xf0,
        0xe0,
        0xe0,
        0xe0,
        0xe1,
        0x0a,
        0xff,
        0xff,
        0xf8,
        0x00,
        0xf8,
        0xf8,
        LIMIT(CONFIG_ESP8266_PHY_MAX_WIFI_TX_POWER * 4, 0, 0x52),
        LIMIT(CONFIG_ESP8266_PHY_MAX_WIFI_TX_POWER * 4, 0, 0x4e),
        LIMIT(CONFIG_ESP8266_PHY_MAX_WIFI_TX_POWER * 4, 0, 0x4a),
        LIMIT(CONFIG_ESP8266_PHY_MAX_WIFI_TX_POWER * 4, 0, 0x44),
        LIMIT(CONFIG_ESP8266_PHY_MAX_WIFI_TX_POWER * 4, 0, 0x40),
        LIMIT(CONFIG_ESP8266_PHY_MAX_WIFI_TX_POWER * 4, 0, 0x38),
        0x00,
        0x00,
        0x01,
        0x01,
        0x02,
        0x03,
        0x04,
        0x05,
        ESP8266_XTAL_FLAG,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x02,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0xe1,
        0x0a,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x01,
        0x93,
        0x43,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
#ifdef CONFIG_ESP_PHY_INIT_DATA_VDD33_CONST
        CONFIG_ESP_PHY_INIT_DATA_VDD33_CONST,
#else   
        0x00,
#endif
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x01,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
        0x00,
};

typedef struct {
    uint8_t rf_cal_data[128];
    uint32_t rx_gain_dc_table[125];
} phy_cal_data_t;

uint32_t rx_gain_dc_table[125];
extern uint32_t *phy_rx_gain_dc_table;

// esp_phy_init_clk sets the CPU and APB clocks from the PHY parameters.
void esp8266_phy_init_clk(void) {
    uint8_t buf[128];
    memcpy(buf, phy_init_data, sizeof(buf));
    uart_tx_flush(0);
    uart_tx_flush(1);
    rtc_init();
    rtc_init_clk(buf);
}

// The PHY keeps a pointer to its parameters after register_chipv6_phy, so
// they live in a static buffer, not on the heap.
static uint8_t phy_init_buf[256];

// esp_wifi_init_internal calls this. There is no stored calibration, so the
// PHY runs a full calibration, as esp_phy_rf_init does for a bad checksum.
void esp_phy_load_cal_and_init(int module) {
    phy_cal_data_t *cal = calloc(1, sizeof(phy_cal_data_t));
    uint8_t *init = phy_init_buf;
    memcpy(init, phy_init_data, 128);
    memcpy(init + 128, cal->rf_cal_data, 128);

    phy_rx_gain_dc_table = cal->rx_gain_dc_table;
    phy_afterwake_set_rfoption(1);
    phy_set_powerup_option(3);

    // register_chipv6_phy changes the APB clock, so the UARTs must be idle.
    uart_tx_flush(0);
    uart_tx_flush(1);
    int ret = register_chipv6_phy(init);
    if (ret) {
        printf("espradio: register_chipv6_phy: %d\r\n", ret);
    }
    phy_disable_agc();

    get_data_from_rtc((uint8_t *)cal);
    memcpy(rx_gain_dc_table, cal->rx_gain_dc_table, sizeof(rx_gain_dc_table));
    phy_rx_gain_dc_table = rx_gain_dc_table;
    free(cal);
}

// esp_efuse_mac_get_default without the CRC check, which only picks the
// default prefix 18:fe:34.
#define EFUSE_DATA(i)       (*(volatile uint32_t *)(0x3ff00050 + 4 * (i)))
#define EFUSE_IS_48BITS_MAC (1 << 12)

static void efuse_mac(uint8_t *mac) {
    uint32_t e0 = EFUSE_DATA(0), e1 = EFUSE_DATA(1), e2 = EFUSE_DATA(2), e3 = EFUSE_DATA(3);
    mac[3] = e1 >> 8;
    mac[4] = e1;
    mac[5] = e0 >> 24;
    if (e2 & EFUSE_IS_48BITS_MAC) {
        mac[0] = e3 >> 16;
        mac[1] = e3 >> 8;
        mac[2] = e3;
    } else {
        mac[0] = 0x18;
        mac[1] = 0xfe;
        mac[2] = 0x34;
    }
}

#define ESP_MAC_WIFI_STA    0
#define ESP_MAC_WIFI_SOFTAP 1

esp_err_t esp_read_mac(uint8_t *mac, int type) {
    uint8_t sta[6];
    efuse_mac(sta);
    memcpy(mac, sta, 6);
    if (type == ESP_MAC_WIFI_SOFTAP) {
        // esp_derive_mac.
        for (uint8_t idx = 0; idx < 64; idx++) {
            mac[0] = (sta[0] | 0x02) ^ (idx << 2);
            if (memcmp(mac, sta, 6)) {
                break;
            }
        }
    }
    return ESP_OK;
}
