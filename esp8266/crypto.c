//go:build esp8266

// Crypto for the WPA supplicant, using the routines of the ESP8266 ROM.
// Addresses from eagle.rom.addr.v6.ld of ESP8266_NONOS_SDK. The ROM code is
// hostapd, so the arguments follow src/crypto of ESP8266_RTOS_SDK.

#include <stddef.h>
#include <stdint.h>

#define ROM_FN(addr, ret, ...) ((ret(*)(__VA_ARGS__))(addr))

// The WiFi libraries call this from esp_wifi_set_config. The ROM version
// returns nothing.
int pbkdf2_sha1(const char *passphrase, const char *ssid, size_t ssid_len, int iterations, uint8_t *buf, size_t buflen) {
    ROM_FN(0x4000b840, void, const char *, const char *, size_t, int, uint8_t *, size_t)(passphrase, ssid, ssid_len, iterations, buf, buflen);
    return 0;
}

void esp8266_hmac_sha1(const uint8_t *key, size_t key_len, const uint8_t *data, size_t len, uint8_t mac[20]) {
    ROM_FN(0x4000ba28, int, const uint8_t *, size_t, const uint8_t *, size_t, uint8_t *)(key, key_len, data, len, mac);
}

void esp8266_hmac_md5(const uint8_t *key, size_t key_len, const uint8_t *data, size_t len, uint8_t mac[16]) {
    ROM_FN(0x4000a2cc, int, const uint8_t *, size_t, const uint8_t *, size_t, uint8_t *)(key, key_len, data, len, mac);
}

void esp8266_sha1_prf(const uint8_t *key, size_t key_len, const char *label, const uint8_t *data, size_t len, uint8_t *out, size_t out_len) {
    ROM_FN(0x4000ba48, void, const uint8_t *, size_t, const char *, const uint8_t *, size_t, uint8_t *, size_t)(key, key_len, label, data, len, out, out_len);
}

// n is the number of 64 bit blocks of plain. Returns -1 when the integrity
// check of RFC 3394 fails.
int esp8266_aes_unwrap(const uint8_t kek[16], int n, const uint8_t *cipher, uint8_t *plain) {
    return ROM_FN(0x40009410, int, const uint8_t *, int, const uint8_t *, uint8_t *)(kek, n, cipher, plain);
}

void esp8266_rc4_skip(const uint8_t *key, size_t key_len, size_t skip, uint8_t *data, size_t len) {
    ROM_FN(0x4000dd68, void, const uint8_t *, size_t, size_t, uint8_t *, size_t)(key, key_len, skip, data, len);
}

// The libraries use these only for protected management frames and ESP-NOW,
// which the driver does not enable. The ROM has no AES encryption.
int ccmp_decrypt(void) { return -1; }
int ccmp_encrypt(void) { return -1; }
int omac1_aes_128(void) { return -1; }
