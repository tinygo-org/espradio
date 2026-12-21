//go:build esp8266

// Parsing of WPA and RSN information elements and the WPA2-PSK supplicant.
// Ported from src/common/wpa_common.c, src/rsn_supp/wpa.c, wpa_ie.c and
// esp_wpa_main.c of ESP8266_RTOS_SDK (BSD and Apache-2.0), commit 858c7c2e.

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

// The station side of WPA and WPA2 with a preshared key, following
// src/rsn_supp/wpa.c and esp_wpa_main.c of the SDK. PMKSA caching, PTK
// rekeying, SAE and 802.1X are left out.

// src/common/defs.h, wpa_common.h, eapol_common.h and ieee802_11_defs.h.
#define WPA_ALG_WEP40  1
#define WPA_ALG_TKIP   2
#define WPA_ALG_CCMP   3
#define WPA_ALG_WEP104 5

#define WPA_KEY_INFO_TYPE_MASK         0x0007
#define WPA_KEY_INFO_TYPE_HMAC_MD5_RC4 1
#define WPA_KEY_INFO_TYPE_HMAC_SHA1_AES 2
#define WPA_KEY_INFO_KEY_TYPE          (1 << 3)
#define WPA_KEY_INFO_KEY_INDEX_MASK    (3 << 4)
#define WPA_KEY_INFO_KEY_INDEX_SHIFT   4
#define WPA_KEY_INFO_INSTALL           (1 << 6)
#define WPA_KEY_INFO_TXRX              (1 << 6)
#define WPA_KEY_INFO_ACK               (1 << 7)
#define WPA_KEY_INFO_MIC               (1 << 8)
#define WPA_KEY_INFO_SECURE            (1 << 9)
#define WPA_KEY_INFO_ERROR             (1 << 10)
#define WPA_KEY_INFO_REQUEST           (1 << 11)
#define WPA_KEY_INFO_ENCR_KEY_DATA     (1 << 12)
#define WPA_KEY_INFO_SMK_MESSAGE       (1 << 13)

#define EAPOL_KEY_TYPE_RSN 2
#define EAPOL_KEY_TYPE_WPA 254
#define IEEE802_1X_TYPE_EAPOL_KEY 3
#define ETH_P_EAPOL 0x888e
#define ETH_HDR_LEN 14

#define WPA_NONCE_LEN 32
#define WPA_REPLAY_COUNTER_LEN 8
#define WPA_KEY_RSC_LEN 8
#define PMK_LEN 32

#define RSN_KEY_DATA_GROUPKEY SELECTOR(0x00, 0x0f, 0xac, 1)
#define WPA_CAPABILITY_SPP_CAPABLE (1 << 10)

#define WLAN_REASON_UNSPECIFIED 1
#define WLAN_REASON_MICHAEL_MIC_FAILURE 14
#define WLAN_REASON_4WAY_HANDSHAKE_TIMEOUT 15

// esp_wifi_driver.h.
#define WIFI_APPIE_WPA 3
#define WIFI_APPIE_RSN 4
#define WIFI_TXCB_EAPOL_ID 3
#define WPA_AUTH_PSK  3
#define WPA2_AUTH_PSK 5

struct wifi_ssid {
    int len;
    uint8_t ssid[32];
};

struct ieee802_1x_hdr {
    uint8_t version;
    uint8_t type;
    uint8_t length[2];
} __attribute__((packed));

struct wpa_eapol_key {
    uint8_t type;
    uint8_t key_info[2];
    uint8_t key_length[2];
    uint8_t replay_counter[WPA_REPLAY_COUNTER_LEN];
    uint8_t key_nonce[WPA_NONCE_LEN];
    uint8_t key_iv[16];
    uint8_t key_rsc[WPA_KEY_RSC_LEN];
    uint8_t key_id[8];
    uint8_t key_mic[16];
    uint8_t key_data_length[2];
} __attribute__((packed));

_Static_assert(sizeof(struct wpa_eapol_key) == 95, "wpa_eapol_key layout");

uint8_t esp_wifi_sta_get_prof_authmode_internal(void);
bool esp_wifi_sta_prof_is_wpa_internal(void);
bool esp_wifi_sta_prof_is_wpa2_internal(void);
struct wifi_ssid *esp_wifi_sta_get_prof_ssid_internal(void);
uint8_t *esp_wifi_sta_get_prof_password_internal(void);
uint8_t *esp_wifi_sta_get_ap_info_prof_pmk_internal(void);
uint8_t esp_wifi_sta_get_reset_param_internal(void);
uint8_t esp_wifi_sta_set_reset_param_internal(uint8_t reset_flag);
int esp_wifi_sta_update_ap_info_internal(void);
bool esp_wifi_sta_is_running_internal(void);
bool esp_wifi_sta_is_ap_notify_completed_rsne_internal(void);
int esp_wifi_get_macaddr_internal(uint8_t if_index, uint8_t *macaddr);
uint8_t esp_wifi_sta_get_pairwise_cipher_internal(void);
uint8_t esp_wifi_sta_get_group_cipher_internal(void);
int esp_wifi_set_appie_internal(uint8_t type, uint8_t *ie, uint16_t len, uint8_t flag);
int esp_wifi_set_sta_key_internal(int alg, uint8_t *addr, int key_idx, int set_tx,
                                  uint8_t *seq, size_t seq_len, uint8_t *key, size_t key_len, int key_entry_valid);
int esp_wifi_get_sta_key_internal(uint8_t *ifx, int *alg, uint8_t *addr, int *key_idx,
                                  uint8_t *key, size_t key_len, int key_entry_valid);
bool esp_wifi_auth_done_internal(void);
void esp_wifi_deauthenticate_internal(uint8_t reason_code);
esp_err_t esp_wifi_internal_issue_disconnect(uint8_t reason_code);
int esp_wifi_register_tx_cb_internal(void (*fn)(void *eb), uint8_t id);
int64_t esp_timer_get_time(void);
int os_get_random(unsigned char *buf, size_t len);

int pbkdf2_sha1(const char *passphrase, const char *ssid, size_t ssid_len, int iterations, uint8_t *buf, size_t buflen);
void esp8266_hmac_sha1(const uint8_t *key, size_t key_len, const uint8_t *data, size_t len, uint8_t mac[20]);
void esp8266_hmac_md5(const uint8_t *key, size_t key_len, const uint8_t *data, size_t len, uint8_t mac[16]);
void esp8266_sha1_prf(const uint8_t *key, size_t key_len, const char *label, const uint8_t *data, size_t len, uint8_t *out, size_t out_len);
int esp8266_aes_unwrap(const uint8_t kek[16], int n, const uint8_t *cipher, uint8_t *plain);
void esp8266_rc4_skip(const uint8_t *key, size_t key_len, size_t skip, uint8_t *data, size_t len);

enum {
    SM_IDLE,
    SM_ASSOCIATED,
    SM_FIRST_HALF_4WAY,
    SM_LAST_HALF_4WAY,
    SM_GROUP_HANDSHAKE,
    SM_COMPLETED,
};

#define TXCB_4_OF_4 1
#define TXCB_2_OF_2 2

struct ptk {
    uint8_t kck[16];
    uint8_t kek[16];
    uint8_t tk[32]; // TKIP uses all 32 bytes, CCMP the first 16
};

struct gtk {
    int alg;
    int tx;
    int rsc_len;
    int idx;
    int len;
    uint8_t key[32];
};

static struct {
    int state;
    int proto;
    int pairwise_cipher;
    int group_cipher;
    bool ap_notify_completed_rsne;
    uint8_t own_addr[6];
    uint8_t bssid[6];
    uint8_t pmk[PMK_LEN];
    uint8_t snonce[WPA_NONCE_LEN];
    uint8_t anonce[WPA_NONCE_LEN];
    bool renew_snonce;
    struct ptk ptk, tptk;
    bool ptk_set, tptk_set;
    uint8_t rx_replay_counter[WPA_REPLAY_COUNTER_LEN];
    bool rx_replay_counter_set;
    uint8_t request_counter[WPA_REPLAY_COUNTER_LEN];
    uint8_t eapol1_count;
    // State the transmit callback needs to install keys after 4/4 or 2/2.
    uint16_t key_info;
    uint8_t txcb_flags;
    bool key_install;
    uint8_t ptk_seq[WPA_KEY_RSC_LEN];
    uint8_t gtk_seq[WPA_KEY_RSC_LEN];
    struct gtk gd;
    int64_t mic_failure_us;
} sm;

// The libraries keep a pointer to this buffer as the WPA or RSN element of
// the association request, so it is static. ASSOC_IE_LEN of wpa.c plus 2.
#define ASSOC_IE_LEN (24 + 2 + 16 + 4)
static uint8_t assoc_ie_buf[ASSOC_IE_LEN + 2];
static size_t assoc_ie_len;

static uint16_t get_be16(const uint8_t *p) {
    return (p[0] << 8) | p[1];
}

static void put_be16(uint8_t *p, uint16_t v) {
    p[0] = v >> 8;
    p[1] = v;
}

static void put_be32(uint8_t *p, uint32_t v) {
    p[0] = v >> 24;
    p[1] = v >> 16;
    p[2] = v >> 8;
    p[3] = v;
}

static void inc_be(uint8_t *p, size_t len) {
    while (len-- > 0 && ++p[len] == 0) {
    }
}

static int hex_digit(uint8_t c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    c |= 0x20;
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

static int hex_decode(const uint8_t *hex, uint8_t *out, size_t len) {
    for (size_t i = 0; i < len; i++) {
        int hi = hex_digit(hex[2 * i]), lo = hex_digit(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            return -1;
        }
        out[i] = hi << 4 | lo;
    }
    return 0;
}

// wpa_gen_wpa_ie_wpa and wpa_gen_wpa_ie_rsn in wpa_ie.c, for PSK only.
static uint32_t cipher_suite(int cipher, uint32_t oui) {
    switch (cipher) {
    case WPA_CIPHER_CCMP:
        return oui << 8 | 4;
    case WPA_CIPHER_TKIP:
        return oui << 8 | 2;
    case WPA_CIPHER_WEP104:
        return oui << 8 | 5;
    case WPA_CIPHER_WEP40:
        return oui << 8 | 1;
    case WPA_CIPHER_NONE:
        return oui << 8;
    }
    return 0;
}

static int gen_wpa_ie(uint8_t *ie, size_t max) {
    uint8_t *pos = ie;
    if (max < 24) {
        return -1;
    }
    if (sm.proto == WPA_PROTO_WPA) {
        uint32_t group = cipher_suite(sm.group_cipher, 0x0050f2);
        uint32_t pairwise = cipher_suite(sm.pairwise_cipher, 0x0050f2);
        if (!group || !pairwise || sm.group_cipher == WPA_CIPHER_NONE) {
            return -1;
        }
        *pos++ = WLAN_EID_VENDOR_SPECIFIC;
        pos++;
        put_be32(pos, WPA_OUI_TYPE);
        pos += 4;
        *pos++ = 1;
        *pos++ = 0;
        put_be32(pos, group);
        pos += 4;
        *pos++ = 1;
        *pos++ = 0;
        put_be32(pos, pairwise);
        pos += 4;
        *pos++ = 1;
        *pos++ = 0;
        put_be32(pos, SELECTOR(0x00, 0x50, 0xf2, 2));
        pos += 4;
    } else {
        uint32_t group = cipher_suite(sm.group_cipher, 0x000fac);
        uint32_t pairwise = cipher_suite(sm.pairwise_cipher, 0x000fac);
        if (!group || !pairwise || sm.group_cipher == WPA_CIPHER_NONE) {
            return -1;
        }
        *pos++ = WLAN_EID_RSN;
        pos++;
        *pos++ = 1;
        *pos++ = 0;
        put_be32(pos, group);
        pos += 4;
        // Only the group suite when the access point named no pairwise or AKM
        // suite, as wpa_gen_wpa_ie_rsn does for the WPA2 certification.
        if (sm.ap_notify_completed_rsne) {
            *pos++ = 1;
            *pos++ = 0;
            put_be32(pos, pairwise);
            pos += 4;
            *pos++ = 1;
            *pos++ = 0;
            put_be32(pos, SELECTOR(0x00, 0x0f, 0xac, 2));
            pos += 4;
            *pos++ = WPA_CAPABILITY_SPP_CAPABLE & 0xff;
            *pos++ = WPA_CAPABILITY_SPP_CAPABLE >> 8;
        }
    }
    ie[1] = pos - ie - 2;
    return pos - ie;
}

// The EAPOL-Key messages the station sends have at most the association
// element as key data.
#define EAPOL_FRAME_MAX (ETH_HDR_LEN + sizeof(struct ieee802_1x_hdr) + sizeof(struct wpa_eapol_key) + ASSOC_IE_LEN)

int esp8266_netif_tx(const void *frame, uint16_t len);

static int eapol_key_mic(const uint8_t *kck, int ver, const uint8_t *buf, size_t len, uint8_t *mic) {
    uint8_t hash[20];
    switch (ver) {
    case WPA_KEY_INFO_TYPE_HMAC_MD5_RC4:
        esp8266_hmac_md5(kck, 16, buf, len, mic);
        return 0;
    case WPA_KEY_INFO_TYPE_HMAC_SHA1_AES:
        esp8266_hmac_sha1(kck, 16, buf, len, hash);
        memcpy(mic, hash, 16);
        return 0;
    }
    return -1;
}

// Sends an EAPOL-Key frame to the access point. key_info carries the
// descriptor version, and the MIC is added when key_info has the MIC bit.
static int send_eapol_key(uint16_t key_info, const uint8_t *key_length, const uint8_t *replay_counter,
                          const uint8_t *nonce, const uint8_t *key_data, size_t key_data_len, const uint8_t *kck) {
    uint8_t frame[EAPOL_FRAME_MAX];
    if (key_data_len > ASSOC_IE_LEN) {
        return -1;
    }
    memset(frame, 0, sizeof(frame));
    memcpy(frame, sm.bssid, 6);
    memcpy(frame + 6, sm.own_addr, 6);
    put_be16(frame + 12, ETH_P_EAPOL);

    struct ieee802_1x_hdr *hdr = (struct ieee802_1x_hdr *)(frame + ETH_HDR_LEN);
    struct wpa_eapol_key *key = (struct wpa_eapol_key *)(hdr + 1);
    size_t body_len = sizeof(*key) + key_data_len;
    hdr->version = 1;
    hdr->type = IEEE802_1X_TYPE_EAPOL_KEY;
    put_be16(hdr->length, body_len);

    key->type = sm.proto == WPA_PROTO_RSN ? EAPOL_KEY_TYPE_RSN : EAPOL_KEY_TYPE_WPA;
    put_be16(key->key_info, key_info);
    // RSN sends a zero key length, WPA echoes the one of the request.
    if (sm.proto != WPA_PROTO_RSN && key_length) {
        memcpy(key->key_length, key_length, 2);
    }
    memcpy(key->replay_counter, replay_counter, WPA_REPLAY_COUNTER_LEN);
    if (nonce) {
        memcpy(key->key_nonce, nonce, WPA_NONCE_LEN);
    }
    put_be16(key->key_data_length, key_data_len);
    if (key_data_len) {
        memcpy(key + 1, key_data, key_data_len);
    }

    size_t eapol_len = sizeof(*hdr) + body_len;
    if ((key_info & WPA_KEY_INFO_MIC) &&
        eapol_key_mic(kck, key_info & WPA_KEY_INFO_TYPE_MASK, (uint8_t *)hdr, eapol_len, key->key_mic)) {
        return -1;
    }
    return esp8266_netif_tx(frame, ETH_HDR_LEN + eapol_len);
}

static void deauthenticate(uint8_t reason) {
    if (sm.state >= SM_ASSOCIATED) {
        esp_wifi_deauthenticate_internal(reason);
    }
}

// wpa_sm_key_request, used to report a Michael MIC failure.
static void key_request(int error, int pairwise) {
    int ver = sm.pairwise_cipher == WPA_CIPHER_CCMP ? WPA_KEY_INFO_TYPE_HMAC_SHA1_AES : WPA_KEY_INFO_TYPE_HMAC_MD5_RC4;
    uint16_t key_info = WPA_KEY_INFO_REQUEST | ver;
    if (sm.ptk_set) {
        key_info |= WPA_KEY_INFO_MIC;
    }
    if (error) {
        key_info |= WPA_KEY_INFO_ERROR | WPA_KEY_INFO_SECURE;
    }
    if (pairwise) {
        key_info |= WPA_KEY_INFO_KEY_TYPE;
    }
    uint8_t counter[WPA_REPLAY_COUNTER_LEN];
    memcpy(counter, sm.request_counter, sizeof(counter));
    inc_be(sm.request_counter, WPA_REPLAY_COUNTER_LEN);
    send_eapol_key(key_info, NULL, counter, NULL, NULL, 0, sm.ptk.kck);
}

// Key data elements, wpa_supplicant_parse_ies of wpa_ie.c for the GTK KDE.
static const uint8_t *find_gtk_kde(const uint8_t *buf, size_t len, size_t *gtk_len) {
    const uint8_t *pos = buf, *end = buf + len;
    while (pos + 1 < end) {
        if (pos[0] == WLAN_EID_VENDOR_SPECIFIC && (pos == end - 1 || pos[1] == 0)) {
            break; // padding
        }
        if (pos + 2 + pos[1] > end) {
            break;
        }
        if (pos[0] == WLAN_EID_VENDOR_SPECIFIC && pos[1] > 4 + 2 && get_be32(pos + 2) == RSN_KEY_DATA_GROUPKEY) {
            *gtk_len = pos[1] - 4;
            return pos + 2 + 4;
        }
        pos += 2 + pos[1];
    }
    return NULL;
}

static int check_group_cipher(int keylen, int maxkeylen, struct gtk *gd) {
    switch (sm.group_cipher) {
    case WPA_CIPHER_CCMP:
        gd->alg = WPA_ALG_CCMP;
        gd->rsc_len = 6;
        return keylen == 16 && maxkeylen >= 16 ? 0 : -1;
    case WPA_CIPHER_TKIP:
        gd->alg = WPA_ALG_TKIP;
        gd->rsc_len = 6;
        return keylen == 32 && maxkeylen >= 32 ? 0 : -1;
    case WPA_CIPHER_WEP104:
        gd->alg = WPA_ALG_WEP104;
        gd->rsc_len = 0;
        return keylen == 13 && maxkeylen >= 13 ? 0 : -1;
    case WPA_CIPHER_WEP40:
        gd->alg = WPA_ALG_WEP40;
        gd->rsc_len = 0;
        return keylen == 5 && maxkeylen >= 5 ? 0 : -1;
    }
    return -1;
}

// One access point set the Tx bit of the GTK while using pairwise keys, see
// wpa_supplicant_gtk_tx_bit_workaround.
static int gtk_tx_bit(int tx) {
    return tx && sm.pairwise_cipher == WPA_CIPHER_NONE;
}

// The RSN receive sequence counter starts at zero, WPA takes it from the frame.
static void set_seq(const struct wpa_eapol_key *key, uint8_t *seq) {
    if (sm.proto == WPA_PROTO_RSN) {
        memset(seq, 0, WPA_KEY_RSC_LEN);
    } else {
        memcpy(seq, key->key_rsc, WPA_KEY_RSC_LEN);
    }
}

static int install_ptk(void) {
    int alg, keylen;
    switch (sm.pairwise_cipher) {
    case WPA_CIPHER_CCMP:
        alg = WPA_ALG_CCMP;
        keylen = 16;
        break;
    case WPA_CIPHER_TKIP:
        alg = WPA_ALG_TKIP;
        keylen = 32;
        break;
    case WPA_CIPHER_NONE:
        return 0;
    default:
        return -1;
    }
    // The SDK keeps the pairwise key in key entry 5.
    esp_wifi_set_sta_key_internal(alg, sm.bssid, 0, 1, sm.ptk_seq, WPA_KEY_RSC_LEN, sm.ptk.tk, keylen, 5);
    return 0;
}

static void install_gtk(void) {
    int tx = sm.pairwise_cipher == WPA_CIPHER_NONE ? 1 : sm.gd.tx;
    esp_wifi_set_sta_key_internal(sm.gd.alg, sm.bssid, sm.gd.idx, tx, sm.gtk_seq, sm.gd.rsc_len,
                                  sm.gd.key, sm.gd.len, sm.gd.idx);
}

// Refuses to install a group key that is already installed, the key
// reinstallation attack of CVE-2017-13080. wpa_supplicant_gtk_in_use.
static bool gtk_in_use(void) {
    for (int i = 0; i < 2; i++) {
        uint8_t key[32] = {0}, bssid[6], ifx;
        int alg, idx;
        int entry = i == 0 ? sm.gd.idx : (sm.gd.idx + 1) % 2;
        if (esp_wifi_get_sta_key_internal(&ifx, &alg, bssid, &idx, key, sm.gd.len, entry) == 0 &&
            ifx == 0 && alg == sm.gd.alg && memcmp(bssid, sm.bssid, 6) == 0 &&
            memcmp(key, sm.gd.key, sm.gd.len) == 0) {
            return true;
        }
    }
    return false;
}

static void key_neg_complete(void) {
    sm.state = SM_COMPLETED;
    esp_wifi_auth_done_internal();
}

static void process_1_of_4(const struct wpa_eapol_key *key, uint16_t ver) {
    sm.state = SM_FIRST_HALF_4WAY;
    if (sm.renew_snonce) {
        if (os_get_random(sm.snonce, WPA_NONCE_LEN)) {
            goto failed;
        }
        sm.renew_snonce = false;
    }

    // wpa_pmk_to_ptk of wpa_common.c, the lower address and nonce first.
    uint8_t data[2 * 6 + 2 * WPA_NONCE_LEN];
    bool own_first = memcmp(sm.own_addr, sm.bssid, 6) < 0;
    memcpy(data, own_first ? sm.own_addr : sm.bssid, 6);
    memcpy(data + 6, own_first ? sm.bssid : sm.own_addr, 6);
    bool snonce_first = memcmp(sm.snonce, key->key_nonce, WPA_NONCE_LEN) < 0;
    memcpy(data + 12, snonce_first ? sm.snonce : key->key_nonce, WPA_NONCE_LEN);
    memcpy(data + 12 + WPA_NONCE_LEN, snonce_first ? key->key_nonce : sm.snonce, WPA_NONCE_LEN);
    size_t ptk_len = sm.pairwise_cipher == WPA_CIPHER_CCMP ? 48 : 64;
    esp8266_sha1_prf(sm.pmk, PMK_LEN, "Pairwise key expansion", data, sizeof(data), (uint8_t *)&sm.tptk, ptk_len);

    // Kept apart from the PTK until message 3 proves it.
    sm.tptk_set = true;
    sm.ptk_set = false;
    sm.key_install = true;

    if (send_eapol_key(ver | WPA_KEY_INFO_KEY_TYPE | WPA_KEY_INFO_MIC, key->key_length, key->replay_counter,
                       sm.snonce, assoc_ie_buf + 2, assoc_ie_len, sm.tptk.kck)) {
        goto failed;
    }
    memcpy(sm.anonce, key->key_nonce, WPA_NONCE_LEN);
    return;

failed:
    deauthenticate(WLAN_REASON_UNSPECIFIED);
}

static void process_3_of_4(struct wpa_eapol_key *key, uint16_t ver) {
    sm.state = SM_LAST_HALF_4WAY;
    uint16_t key_info = get_be16(key->key_info);
    size_t gtk_len = 0;
    const uint8_t *gtk = find_gtk_kde((const uint8_t *)(key + 1), get_be16(key->key_data_length), &gtk_len);
    if (gtk && !(key_info & WPA_KEY_INFO_ENCR_KEY_DATA)) {
        goto failed;
    }
    if (memcmp(sm.anonce, key->key_nonce, WPA_NONCE_LEN) != 0) {
        goto failed;
    }
    uint16_t keylen = get_be16(key->key_length);
    if ((sm.pairwise_cipher == WPA_CIPHER_CCMP && keylen != 16) ||
        (sm.pairwise_cipher == WPA_CIPHER_TKIP && keylen != 32)) {
        goto failed;
    }

    // A repeated message 3 keeps the old SNonce, so the PTK does not change.
    sm.renew_snonce = true;
    set_seq(key, sm.ptk_seq);
    sm.key_info = key_info;
    sm.gd.len = 0;
    if (gtk) {
        set_seq(key, sm.gtk_seq);
        // wpa_supplicant_pairwise_gtk. The KDE starts with the key ID and Tx bit.
        if (gtk_len < 2 || gtk_len - 2 > sizeof(sm.gd.key)) {
            goto failed;
        }
        memset(&sm.gd, 0, sizeof(sm.gd));
        sm.gd.idx = gtk[0] & 3;
        sm.gd.tx = gtk_tx_bit(gtk[0] & 4);
        sm.gd.len = gtk_len - 2;
        memcpy(sm.gd.key, gtk + 2, sm.gd.len);
        if (check_group_cipher(sm.gd.len, sm.gd.len, &sm.gd)) {
            goto failed;
        }
    }

    // The keys go in once the transmit callback reports 4/4 as sent.
    sm.txcb_flags |= TXCB_4_OF_4;
    if (send_eapol_key((key_info & WPA_KEY_INFO_SECURE) | ver | WPA_KEY_INFO_KEY_TYPE | WPA_KEY_INFO_MIC,
                       key->key_length, key->replay_counter, NULL, NULL, 0, sm.ptk.kck)) {
        goto failed;
    }
    return;

failed:
    deauthenticate(WLAN_REASON_UNSPECIFIED);
}

static void process_1_of_2(struct wpa_eapol_key *key, size_t key_data_len, uint16_t ver) {
    uint16_t key_info = get_be16(key->key_info);
    struct gtk *gd = &sm.gd;
    memset(gd, 0, sizeof(*gd));
    int ret = -1;

    if (sm.proto == WPA_PROTO_RSN) {
        size_t gtk_len = 0;
        const uint8_t *gtk = find_gtk_kde((const uint8_t *)(key + 1), key_data_len, &gtk_len);
        if (gtk && (key_info & WPA_KEY_INFO_ENCR_KEY_DATA) && gtk_len >= 2 && gtk_len - 2 <= sizeof(gd->key)) {
            gd->len = gtk_len - 2;
            gd->idx = gtk[0] & 3;
            gd->tx = gtk_tx_bit(gtk[0] & 4);
            memcpy(gd->key, gtk + 2, gd->len);
            ret = check_group_cipher(gd->len, gd->len, gd);
        }
    } else {
        // wpa_supplicant_process_1_of_2_wpa. The key data is the bare GTK.
        size_t maxkeylen = key_data_len;
        gd->len = get_be16(key->key_length);
        gd->idx = (key_info & WPA_KEY_INFO_KEY_INDEX_MASK) >> WPA_KEY_INFO_KEY_INDEX_SHIFT;
        if (ver == WPA_KEY_INFO_TYPE_HMAC_SHA1_AES) {
            maxkeylen = maxkeylen >= 8 ? maxkeylen - 8 : 0;
        }
        if (check_group_cipher(gd->len, maxkeylen, gd) == 0 && key_data_len <= sizeof(gd->key) + 8) {
            if (ver == WPA_KEY_INFO_TYPE_HMAC_MD5_RC4 && key_data_len <= sizeof(gd->key)) {
                uint8_t ek[32];
                memcpy(ek, key->key_iv, 16);
                memcpy(ek + 16, sm.ptk.kek, 16);
                memcpy(gd->key, key + 1, key_data_len);
                esp8266_rc4_skip(ek, 32, 256, gd->key, key_data_len);
                ret = 0;
            } else if (ver == WPA_KEY_INFO_TYPE_HMAC_SHA1_AES && key_data_len % 8 == 0 && maxkeylen <= sizeof(gd->key)) {
                ret = esp8266_aes_unwrap(sm.ptk.kek, maxkeylen / 8, (const uint8_t *)(key + 1), gd->key);
            }
        }
        gd->tx = gtk_tx_bit(key_info & WPA_KEY_INFO_TXRX);
    }

    sm.state = SM_GROUP_HANDSHAKE;
    if (ret) {
        goto failed;
    }
    set_seq(key, sm.gtk_seq);
    sm.key_info = key_info;
    sm.txcb_flags |= TXCB_2_OF_2;
    if (send_eapol_key((key_info & WPA_KEY_INFO_KEY_INDEX_MASK) | ver | WPA_KEY_INFO_MIC | WPA_KEY_INFO_SECURE,
                       key->key_length, key->replay_counter, NULL, NULL, 0, sm.ptk.kck)) {
        goto failed;
    }
    return;

failed:
    deauthenticate(WLAN_REASON_UNSPECIFIED);
}

// wpa_supplicant_verify_eapol_key_mic. A valid MIC with the temporary PTK of
// message 1 makes it the PTK.
static int verify_mic(struct wpa_eapol_key *key, uint16_t ver, const uint8_t *buf, size_t len) {
    uint8_t mic[16];
    bool ok = false;
    memcpy(mic, key->key_mic, 16);
    if (sm.tptk_set) {
        memset(key->key_mic, 0, 16);
        eapol_key_mic(sm.tptk.kck, ver, buf, len, key->key_mic);
        if (memcmp(mic, key->key_mic, 16) == 0) {
            ok = true;
            sm.tptk_set = false;
            sm.ptk_set = true;
            sm.ptk = sm.tptk;
        }
    }
    if (!ok && sm.ptk_set) {
        memset(key->key_mic, 0, 16);
        eapol_key_mic(sm.ptk.kck, ver, buf, len, key->key_mic);
        ok = memcmp(mic, key->key_mic, 16) == 0;
    }
    if (!ok) {
        return -1;
    }
    memcpy(sm.rx_replay_counter, key->replay_counter, WPA_REPLAY_COUNTER_LEN);
    sm.rx_replay_counter_set = true;
    memcpy(sm.request_counter, key->replay_counter, WPA_REPLAY_COUNTER_LEN);
    return 0;
}

// wpa_supplicant_decrypt_key_data, in place.
static int decrypt_key_data(struct wpa_eapol_key *key, uint16_t ver) {
    uint16_t len = get_be16(key->key_data_length);
    uint8_t *data = (uint8_t *)(key + 1);
    if (!sm.ptk_set) {
        return -1;
    }
    if (ver == WPA_KEY_INFO_TYPE_HMAC_MD5_RC4) {
        uint8_t ek[32];
        memcpy(ek, key->key_iv, 16);
        memcpy(ek + 16, sm.ptk.kek, 16);
        esp8266_rc4_skip(ek, 32, 256, data, len);
        return 0;
    }
    if (ver != WPA_KEY_INFO_TYPE_HMAC_SHA1_AES || len % 8 || len < 16) {
        return -1;
    }
    // AES key wrap adds 8 bytes. The ROM unwrap copies the cipher text into
    // plain before it works on it, so plain may sit 8 bytes into it.
    len -= 8;
    if (esp8266_aes_unwrap(sm.ptk.kek, len / 8, data, data + 8)) {
        return -1;
    }
    memmove(data, data + 8, len);
    put_be16(key->key_data_length, len);
    return 0;
}

// wpa_sm_rx_eapol. buf starts at the 802.1X header. Returns 1 for a processed
// EAPOL-Key frame, 0 for other frames and -1 for a dropped one.
static int sta_rx_eapol(uint8_t *src_addr, uint8_t *buf, uint32_t len) {
    struct ieee802_1x_hdr *hdr = (struct ieee802_1x_hdr *)buf;
    struct wpa_eapol_key *key = (struct wpa_eapol_key *)(hdr + 1);
    if (len < sizeof(*hdr) + sizeof(*key)) {
        return 0;
    }
    uint32_t plen = get_be16(hdr->length);
    uint32_t data_len = plen + sizeof(*hdr);
    if (hdr->type != IEEE802_1X_TYPE_EAPOL_KEY || plen > len - sizeof(*hdr) || plen < sizeof(*key)) {
        return 0;
    }
    if (key->type != EAPOL_KEY_TYPE_WPA && key->type != EAPOL_KEY_TYPE_RSN) {
        return 0;
    }

    uint16_t key_info = get_be16(key->key_info);
    uint16_t ver = key_info & WPA_KEY_INFO_TYPE_MASK;
    if (ver != WPA_KEY_INFO_TYPE_HMAC_MD5_RC4 && ver != WPA_KEY_INFO_TYPE_HMAC_SHA1_AES) {
        return -1;
    }
    // CCMP needs descriptor version 2, except for group keys of an older
    // TKIP group cipher.
    if (sm.pairwise_cipher == WPA_CIPHER_CCMP && ver != WPA_KEY_INFO_TYPE_HMAC_SHA1_AES &&
        (sm.group_cipher == WPA_CIPHER_CCMP || (key_info & WPA_KEY_INFO_KEY_TYPE))) {
        return -1;
    }
    if (sm.rx_replay_counter_set &&
        memcmp(key->replay_counter, sm.rx_replay_counter, WPA_REPLAY_COUNTER_LEN) <= 0) {
        return -1;
    }
    if (!(key_info & (WPA_KEY_INFO_ACK | WPA_KEY_INFO_SMK_MESSAGE)) || (key_info & WPA_KEY_INFO_REQUEST)) {
        return -1;
    }
    if ((key_info & WPA_KEY_INFO_MIC) && verify_mic(key, ver, buf, data_len)) {
        return -1;
    }

    size_t extra_len = data_len - sizeof(*hdr) - sizeof(*key);
    if (get_be16(key->key_data_length) > extra_len) {
        return -1;
    }
    if (sm.proto == WPA_PROTO_RSN && (key_info & WPA_KEY_INFO_ENCR_KEY_DATA) && decrypt_key_data(key, ver)) {
        return -1;
    }
    extra_len = get_be16(key->key_data_length);

    if (key_info & WPA_KEY_INFO_KEY_TYPE) {
        if (key_info & WPA_KEY_INFO_KEY_INDEX_MASK) {
            return -1;
        }
        if (key_info & WPA_KEY_INFO_MIC) {
            process_3_of_4(key, ver);
        } else {
            // MAX_EAPOL_RETRIES of wpa.c.
            if (++sm.eapol1_count > 3) {
                esp_wifi_internal_issue_disconnect(WLAN_REASON_4WAY_HANDSHAKE_TIMEOUT);
                return -1;
            }
            process_1_of_4(key, ver);
        }
    } else if (key_info & WPA_KEY_INFO_MIC) {
        process_1_of_2(key, extra_len, ver);
    }
    return 1;
}

// eapol_txcb. Keys are installed once 4/4 or 2/2 is sent, so those frames
// still go out with the old keys.
static void eapol_txcb(void *eb) {
    if (!esp_wifi_sta_is_running_internal()) {
        return;
    }
    int reason = 0;
    if (sm.state == SM_LAST_HALF_4WAY && (sm.txcb_flags & TXCB_4_OF_4)) {
        sm.txcb_flags &= ~TXCB_4_OF_4;
        // key_install is cleared after the first install, which ignores a
        // replayed message 3 (CVE-2017-13077).
        if (sm.key_install && (sm.key_info & WPA_KEY_INFO_INSTALL) && install_ptk()) {
            reason = WLAN_REASON_UNSPECIFIED;
        } else {
            sm.state = SM_GROUP_HANDSHAKE;
            if (sm.gd.len) {
                if (sm.key_install) {
                    install_gtk();
                }
                key_neg_complete();
            }
            sm.key_install = false;
        }
    } else if (sm.state == SM_GROUP_HANDSHAKE && (sm.txcb_flags & TXCB_2_OF_2)) {
        sm.txcb_flags &= ~TXCB_2_OF_2;
        if (!sm.gd.len) {
            reason = WLAN_REASON_UNSPECIFIED;
        } else {
            if (!gtk_in_use()) {
                install_gtk();
            }
            // Group rekeying ends here too. The SDK reports the
            // authentication as done again, as process_1_of_2 left
            // the state at the group handshake.
            key_neg_complete();
        }
    }
    if (reason) {
        deauthenticate(reason);
    }
}

static bool sta_init(void) {
    memset(&sm, 0, sizeof(sm));
    return esp_wifi_register_tx_cb_internal(eapol_txcb, WIFI_TXCB_EAPOL_ID) == ESP_OK;
}

static bool sta_deinit(void) {
    return true;
}

// wpa_sta_connect with wpa_config_profile, wpa_set_bss and wpa_set_passphrase.
static void sta_connect(uint8_t *bssid) {
    memset(&sm, 0, sizeof(sm));
    sm.state = SM_ASSOCIATED;
    sm.proto = esp_wifi_sta_prof_is_wpa_internal() ? WPA_PROTO_WPA : WPA_PROTO_RSN;
    sm.pairwise_cipher = 1 << esp_wifi_sta_get_pairwise_cipher_internal();
    sm.group_cipher = 1 << esp_wifi_sta_get_group_cipher_internal();
    sm.renew_snonce = true;
    sm.ap_notify_completed_rsne = esp_wifi_sta_is_ap_notify_completed_rsne_internal();
    esp_wifi_get_macaddr_internal(0, sm.own_addr);
    memcpy(sm.bssid, bssid, 6);

    // set_assoc_ie hands the buffer to the libraries before the element is
    // written into it, 2 bytes in.
    assoc_ie_len = sm.proto == WPA_PROTO_WPA ? ASSOC_IE_LEN : ASSOC_IE_LEN - 2;
    esp_wifi_set_appie_internal(sm.proto == WPA_PROTO_WPA ? WIFI_APPIE_WPA : WIFI_APPIE_RSN,
                                assoc_ie_buf, assoc_ie_len, 1);
    int n = gen_wpa_ie(assoc_ie_buf + 2, assoc_ie_len);
    if (n < 0) {
        return;
    }
    assoc_ie_len = n;

    // The PMK costs about 2 s, so it is only derived again after the
    // configuration changes. A 64 digit password is the PMK in hex.
    uint8_t *pmk = esp_wifi_sta_get_ap_info_prof_pmk_internal();
    if (esp_wifi_sta_get_reset_param_internal() != 0) {
        const uint8_t *password = esp_wifi_sta_get_prof_password_internal();
        struct wifi_ssid *ssid = esp_wifi_sta_get_prof_ssid_internal();
        if (strlen((const char *)password) == 2 * PMK_LEN) {
            hex_decode(password, pmk, PMK_LEN);
        } else {
            pbkdf2_sha1((const char *)password, (const char *)ssid->ssid, ssid->len, 4096, pmk, PMK_LEN);
        }
        esp_wifi_sta_update_ap_info_internal();
        esp_wifi_sta_set_reset_param_internal(0);
    }
    memcpy(sm.pmk, pmk, PMK_LEN);
}

static void sta_disconnected(uint8_t reason) {
    sm.state = SM_IDLE;
}

static bool sta_in_4way_handshake(void) {
    return sm.state == SM_FIRST_HALF_4WAY || sm.state == SM_LAST_HALF_4WAY;
}

// TKIP countermeasures, IEEE 802.11i 8.3.2.4. A second failure within 60 s
// reports it and leaves the network.
static int michael_mic_failure(uint16_t unicast) {
    int64_t now = esp_timer_get_time();
    bool second = sm.mic_failure_us && now - sm.mic_failure_us < 60 * 1000000LL;
    sm.mic_failure_us = now;
    key_request(1, 0);
    if (second) {
        deauthenticate(WLAN_REASON_MICHAEL_MIC_FAILURE);
    }
    return 0;
}

// The driver keeps the pointer, so the table is static.
static struct wpa_funcs wpa_cb = {
    .wpa_sta_init = sta_init,
    .wpa_sta_deinit = sta_deinit,
    .wpa_sta_connect = sta_connect,
    .wpa_sta_disconnected_cb = sta_disconnected,
    .wpa_sta_rx_eapol = sta_rx_eapol,
    .wpa_michael_mic_failure = michael_mic_failure,
    .wpa_sta_in_4way_handshake = sta_in_4way_handshake,
    .wpa_parse_wpa_ie = parse_wpa_ie,
};

void esp8266_wpa_init(void) {
    esp_wifi_register_wpa_cb_internal(&wpa_cb);
}
