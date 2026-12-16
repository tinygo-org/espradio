//go:build esp8266

// Parsing of WPA and RSN information elements for scan results. Ported from
// src/common/wpa_common.c, src/rsn_supp/wpa.c and esp_wpa_main.c of
// ESP8266_RTOS_SDK (BSD and Apache-2.0), commit 858c7c2e.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp8266_wifi.h"

// src/common/defs.h.
#define WPA_CIPHER_NONE         (1 << 0)
#define WPA_CIPHER_TKIP         (1 << 1)
#define WPA_CIPHER_CCMP         (1 << 3)
#define WPA_CIPHER_AES_128_CMAC (1 << 5)
#define WPA_CIPHER_WEP40        (1 << 7)
#define WPA_CIPHER_WEP104       (1 << 8)

#define WPA_KEY_MGMT_IEEE8021X        (1 << 0)
#define WPA_KEY_MGMT_PSK              (1 << 1)
#define WPA_KEY_MGMT_WPA_NONE         (1 << 4)
#define WPA_KEY_MGMT_IEEE8021X_SHA256 (1 << 7)
#define WPA_KEY_MGMT_PSK_SHA256       (1 << 8)
#define WPA_KEY_MGMT_SAE              (1 << 10)

#define WPA_PROTO_WPA (1 << 0)
#define WPA_PROTO_RSN (1 << 1)

// src/common/wpa_common.h and ieee802_11_defs.h.
#define SELECTOR(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define WPA_OUI_TYPE              SELECTOR(0x00, 0x50, 0xf2, 1)
#define WLAN_EID_RSN              48
#define WLAN_EID_VENDOR_SPECIFIC  221
#define PMKID_LEN                 16

// The public cipher types of esp_wifi_types.h.
enum {
    WIFI_CIPHER_TYPE_NONE,
    WIFI_CIPHER_TYPE_WEP40,
    WIFI_CIPHER_TYPE_WEP104,
    WIFI_CIPHER_TYPE_TKIP,
    WIFI_CIPHER_TYPE_CCMP,
    WIFI_CIPHER_TYPE_TKIP_CCMP,
    WIFI_CIPHER_TYPE_AES_CMAC128,
    WIFI_CIPHER_TYPE_UNKNOWN,
};

// wifi_wpa_ie_t and struct wpa_funcs of src/esp_supplicant/esp_wifi_driver.h.
typedef struct {
    int proto;
    int pairwise_cipher;
    int group_cipher;
    int key_mgmt;
    int capabilities;
    size_t num_pmkid;
    const uint8_t *pmkid;
    int mgmt_group_cipher;
} wifi_wpa_ie_t;

struct wpa_funcs {
    void *wpa_sta_init;
    void *wpa_sta_deinit;
    void *wpa_sta_connect;
    void *wpa_sta_disconnected_cb;
    void *wpa_sta_rx_eapol;
    void *wpa_sta_in_4way_handshake;
    void *wpa_ap_init;
    void *wpa_ap_deinit;
    void *wpa_ap_join;
    void *wpa_ap_remove;
    void *wpa_ap_get_wpa_ie;
    void *wpa_ap_rx_eapol;
    void *wpa_config_parse_string;
    int (*wpa_parse_wpa_ie)(const uint8_t *wpa_ie, size_t wpa_ie_len, wifi_wpa_ie_t *data);
    void *wpa_config_bss;
    void *wpa_michael_mic_failure;
    void *wpa3_build_sae_msg;
    void *wpa3_parse_sae_msg;
    void *esp_sta_rx_mgmt;
};

int esp_wifi_register_wpa_cb_internal(struct wpa_funcs *cb);

static uint32_t get_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static uint16_t get_le16(const uint8_t *p) {
    return p[0] | (p[1] << 8);
}

static int cipher_bit(uint32_t s, uint32_t oui) {
    if (s >> 8 != oui) {
        return 0;
    }
    switch (s & 0xff) {
    case 0:
        return WPA_CIPHER_NONE;
    case 1:
        return WPA_CIPHER_WEP40;
    case 2:
        return WPA_CIPHER_TKIP;
    case 4:
        return WPA_CIPHER_CCMP;
    case 5:
        return WPA_CIPHER_WEP104;
    case 6:
        // AES-128-CMAC only exists in RSN.
        return oui == 0x000fac ? WPA_CIPHER_AES_128_CMAC : 0;
    }
    return 0;
}

static int key_mgmt_bit(uint32_t s, uint32_t oui) {
    if (s >> 8 != oui) {
        return 0;
    }
    if (oui == 0x0050f2) {
        switch (s & 0xff) {
        case 0:
            return WPA_KEY_MGMT_WPA_NONE;
        case 1:
            return WPA_KEY_MGMT_IEEE8021X;
        case 2:
            return WPA_KEY_MGMT_PSK;
        }
        return 0;
    }
    switch (s & 0xff) {
    case 1:
        return WPA_KEY_MGMT_IEEE8021X;
    case 2:
        return WPA_KEY_MGMT_PSK;
    case 5:
        return WPA_KEY_MGMT_IEEE8021X_SHA256;
    case 6:
        return WPA_KEY_MGMT_PSK_SHA256;
    case 8:
        return WPA_KEY_MGMT_SAE;
    }
    return 0;
}

// parse_ie follows wpa_parse_wpa_ie_rsn and wpa_parse_wpa_ie_wpa. pos points
// past the version field.
static int parse_ie(const uint8_t *pos, int left, uint32_t oui, wifi_wpa_ie_t *data) {
    if (left >= 4) {
        data->group_cipher = cipher_bit(get_be32(pos), oui);
        pos += 4;
        left -= 4;
    } else if (left > 0) {
        return -3;
    }

    if (left >= 2) {
        int count = get_le16(pos);
        pos += 2;
        left -= 2;
        if (count == 0 || left < count * 4) {
            return -4;
        }
        data->pairwise_cipher = 0;
        for (int i = 0; i < count; i++) {
            data->pairwise_cipher |= cipher_bit(get_be32(pos), oui);
            pos += 4;
            left -= 4;
        }
    } else if (left == 1) {
        return -5;
    }

    if (left >= 2) {
        int count = get_le16(pos);
        pos += 2;
        left -= 2;
        if (count == 0 || left < count * 4) {
            return -6;
        }
        data->key_mgmt = 0;
        for (int i = 0; i < count; i++) {
            data->key_mgmt |= key_mgmt_bit(get_be32(pos), oui);
            pos += 4;
            left -= 4;
        }
    } else if (left == 1) {
        return -7;
    }

    if (oui != 0x000fac) {
        return 0;
    }
    if (left >= 2) {
        data->capabilities = get_le16(pos);
        pos += 2;
        left -= 2;
    }
    if (left >= 2) {
        data->num_pmkid = get_le16(pos);
        pos += 2;
        left -= 2;
        if (left < (int)data->num_pmkid * PMKID_LEN) {
            data->num_pmkid = 0;
            return -9;
        }
        data->pmkid = pos;
    }
    return 0;
}

// cipher_type_map_supp_to_public in src/rsn_supp/wpa.c.
static int public_cipher(int cipher) {
    switch (cipher) {
    case WPA_CIPHER_NONE:
        return WIFI_CIPHER_TYPE_NONE;
    case WPA_CIPHER_WEP40:
        return WIFI_CIPHER_TYPE_WEP40;
    case WPA_CIPHER_WEP104:
        return WIFI_CIPHER_TYPE_WEP104;
    case WPA_CIPHER_TKIP:
        return WIFI_CIPHER_TYPE_TKIP;
    case WPA_CIPHER_CCMP:
        return WIFI_CIPHER_TYPE_CCMP;
    case WPA_CIPHER_CCMP | WPA_CIPHER_TKIP:
        return WIFI_CIPHER_TYPE_TKIP_CCMP;
    case WPA_CIPHER_AES_128_CMAC:
        return WIFI_CIPHER_TYPE_AES_CMAC128;
    }
    return WIFI_CIPHER_TYPE_UNKNOWN;
}

// wpa_parse_wpa_ie_wrapper in esp_wpa_main.c.
static int parse_wpa_ie(const uint8_t *ie, size_t len, wifi_wpa_ie_t *data) {
    int ret = -1;
    memset(data, 0, sizeof(*data));
    data->key_mgmt = WPA_KEY_MGMT_IEEE8021X;
    if (len >= 1 && ie[0] == WLAN_EID_RSN) {
        data->proto = WPA_PROTO_RSN;
        data->pairwise_cipher = WPA_CIPHER_CCMP;
        data->group_cipher = WPA_CIPHER_CCMP;
        // Element ID, length and version.
        if (len >= 4 && ie[1] == len - 2 && get_le16(ie + 2) == 1) {
            ret = parse_ie(ie + 4, len - 4, 0x000fac, data);
        } else if (len >= 4) {
            ret = -2;
        }
    } else {
        data->proto = WPA_PROTO_WPA;
        data->pairwise_cipher = WPA_CIPHER_TKIP;
        data->group_cipher = WPA_CIPHER_TKIP;
        // Element ID, length, OUI with type and version.
        if (len >= 8 && ie[0] == WLAN_EID_VENDOR_SPECIFIC && ie[1] == len - 2 &&
            get_be32(ie + 2) == WPA_OUI_TYPE && get_le16(ie + 6) == 1) {
            ret = parse_ie(ie + 8, len - 8, 0x0050f2, data);
        } else if (len >= 8) {
            ret = -2;
        }
    }
    data->pairwise_cipher = public_cipher(data->pairwise_cipher);
    data->group_cipher = public_cipher(data->group_cipher);
    data->mgmt_group_cipher = public_cipher(data->mgmt_group_cipher);
    return ret;
}

// The driver calls these on station start and stop without a NULL check.
// Connecting to a WPA network needs the rest of wpa_supplicant.
static bool sta_init(void) {
    return true;
}

static bool sta_deinit(void) {
    return true;
}

static void sta_disconnected(uint8_t reason) {}

static bool sta_in_4way_handshake(void) {
    return false;
}

// The driver keeps the pointer, so the table is static.
static struct wpa_funcs wpa_cb = {
    .wpa_sta_init = sta_init,
    .wpa_sta_deinit = sta_deinit,
    .wpa_sta_disconnected_cb = sta_disconnected,
    .wpa_sta_in_4way_handshake = sta_in_4way_handshake,
    .wpa_parse_wpa_ie = parse_wpa_ie,
};

void esp8266_wpa_init(void) {
    esp_wifi_register_wpa_cb_internal(&wpa_cb);
}
