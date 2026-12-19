#include <stdio.h>

/* Everything else that used to live here -- gettimeofday, sleep, usleep,
 * vTaskDelay, esp_fill_random, esp_random, strrchr, esp_wifi_connect and
 * esp_wifi_disconnect -- is now implemented in Go, in lib.go.
 *
 * esp_timer_get_time moved too, in the sense that it simply went away: the copy
 * here was a duplicate of the weak definition in esp_timer_shim.c, which is what
 * links now that nothing defines the symbol strongly.
 *
 * __assert_func stays in C because it needs printf, and C varargs have no Go
 * equivalent. */

void __assert_func(const char *file, int line, const char *func, const char *expr) {
    printf("ASSERT FAILED: %s:%d %s: %s\n", file, line, func ? func : "", expr ? expr : "");
    while (1) {}
}

#if CONFIG_IDF_TARGET_ESP32
#include <stdint.h>

/* ROM function, see ESP-IDF components/esp_rom/esp32/ld/esp32.rom.ld. */
uint32_t crc32_le(uint32_t crc, const uint8_t *buf, uint32_t len) {
    return ((uint32_t (*)(uint32_t, const uint8_t *, uint32_t))0x4005cfec)(crc, buf, len);
}
#endif

#if defined(__riscv) && !defined(__riscv_atomic)
#include <stdbool.h>
#include <stdint.h>

/* wpa_supplicant eloop.c needs this libcall and TinyGo only has the 2, 4 and 8 byte ones. */
bool __atomic_compare_exchange_1(volatile uint8_t *ptr, uint8_t *expected, uint8_t desired,
                                 int success, int failure) {
    (void)success; (void)failure;
    uint32_t mstatus;
    __asm__ volatile ("csrrci %0, mstatus, 8" : "=r"(mstatus) :: "memory");
    bool ok = *ptr == *expected;
    if (ok) {
        *ptr = desired;
    } else {
        *expected = *ptr;
    }
    if (mstatus & 8) {
        __asm__ volatile ("csrsi mstatus, 8" ::: "memory");
    }
    return ok;
}
#endif
