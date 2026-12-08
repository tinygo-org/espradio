//go:build esp32c5

#include <stdint.h>
#include "espradio.h"
#include "soc/interrupts.h"

/* CLIC per line registers, ip ie attr ctl, for external line n at source n+16.
 * Same layout as TinyGo runtime/interrupt/interrupt_esp_clic.go and ESP-IDF
 * soc/esp32c5/include/soc/clic_reg.h. */
#define ESPRADIO_CLIC_INT_BASE        0x20801000u
#define ESPRADIO_CLIC_EXT_OFFSET      16u
#define ESPRADIO_CLIC_REG(n, b)       (*(volatile uint8_t *)(ESPRADIO_CLIC_INT_BASE + ((uint32_t)(n) + ESPRADIO_CLIC_EXT_OFFSET) * 4u + (b)))
#define ESPRADIO_CLIC_IP(n)           ESPRADIO_CLIC_REG(n, 0)
#define ESPRADIO_CLIC_IE(n)           ESPRADIO_CLIC_REG(n, 1)
#define ESPRADIO_CLIC_ATTR(n)         ESPRADIO_CLIC_REG(n, 2)
#define ESPRADIO_CLIC_CTL(n)          ESPRADIO_CLIC_REG(n, 3)

/* Line 1 is reserved for WiFi in ESP-IDF esp_hw_support/port/esp32c5/esp_cpu_intr.c. */
#define ESPRADIO_WIFI_CPU_INT  1u

/* Matches cpuInterruptFromPin in TinyGo machine_esp32c5.go. */
#define ESPRADIO_GPIO_CPU_INT  11u

/* The ROM intr_matrix_set adds the CLIC offset itself, see
 * esp_rom_route_intr_matrix in ESP-IDF esp_rom/include/esp_rom_sys.h. */
void espradio_prewire_wifi_interrupts(void) {
    intr_matrix_set(0, ETS_WIFI_MAC_INTR_SOURCE, ESPRADIO_WIFI_CPU_INT);
    intr_matrix_set(0, ETS_WIFI_PWR_INTR_SOURCE, ESPRADIO_WIFI_CPU_INT);
}

extern void espradio_mark_wifi_isr_slot(int32_t n);

/* Routing is done once in espradio_prewire_wifi_interrupts, as in esp-hal
 * esp-radio/src/wifi/os_adapter/esp32c5.rs. */
void espradio_set_intr(int32_t cpu_no, uint32_t intr_source, uint32_t intr_num, int32_t intr_prio) {
    (void)cpu_no;
    (void)intr_source;
    (void)intr_prio;
    espradio_mark_wifi_isr_slot((int32_t)intr_num);
}

void espradio_clear_intr(uint32_t intr_source, uint32_t intr_num) {
    (void)intr_source;
    (void)intr_num;
}

void espradio_ints_on(uint32_t mask) {
    for (uint32_t n = 1; n < 32; n++) {
        if (mask & (1u << n)) {
            ESPRADIO_CLIC_IE(n) = 1;
        }
    }
}

void espradio_ints_off(uint32_t mask) {
    for (uint32_t n = 1; n < 32; n++) {
        if (mask & (1u << n)) {
            ESPRADIO_CLIC_IE(n) = 0;
        }
    }
}

/* MODE bits 7:6 read as 0b11, and TRIG bits 2:1 at 0 select level, as in
 * ESP-IDF components/esp_wifi/esp32c5/esp_adapter.c set_intr_wrapper. */
void espradio_wifi_int_to_level(void) {
    ESPRADIO_CLIC_IE(ESPRADIO_WIFI_CPU_INT) = 0;
    ESPRADIO_CLIC_ATTR(ESPRADIO_WIFI_CPU_INT) = 0xc0;
    ESPRADIO_CLIC_IP(ESPRADIO_WIFI_CPU_INT) = 0;
    __asm__ volatile ("fence" ::: "memory");
    ESPRADIO_CLIC_IE(ESPRADIO_WIFI_CPU_INT) = 1;
}

/* Level 6 in bits 7:5 with the low bits set, as NLBITS_TO_BYTE in ESP-IDF.
 * TinyGo enables lines at 5 and the timer at 7. */
void espradio_wifi_int_raise_priority(void) {
    ESPRADIO_CLIC_CTL(ESPRADIO_WIFI_CPU_INT) = (6u << 5) | 0x1fu;
    __asm__ volatile ("fence" ::: "memory");
}

static volatile uint32_t s_intenable_snapshot;

void espradio_snapshot_intenable(void) {
    uint32_t mask = 0;
    for (uint32_t n = 1; n < 32; n++) {
        if (ESPRADIO_CLIC_IE(n) & 1u) {
            mask |= 1u << n;
        }
    }
    s_intenable_snapshot = mask;
}

void espradio_set_unmask_interval_us(uint32_t us) { (void)us; }
uint32_t espradio_unmask_interval_us(void)        { return 0; }
uint32_t espradio_unmask_suppressed(void)         { return 0; }

void espradio_lower_intlevel(void) {
}

void espradio_wifi_isr_post_mask(void) {
    if ((ESPRADIO_CLIC_ATTR(ESPRADIO_WIFI_CPU_INT) & 0x06u) == 0) {
        ESPRADIO_CLIC_IE(ESPRADIO_WIFI_CPU_INT) = 0;
    }
}

void espradio_wifi_unmask(void) {
    espradio_ints_on(s_intenable_snapshot | (1u << ESPRADIO_WIFI_CPU_INT));

    intr_matrix_set(0, ETS_GPIO_INTR_SOURCE, ESPRADIO_GPIO_CPU_INT);
}

/* Must match btCPUIntMAC and btCPUIntTimer in radio_esp32c5.go. */
#define ESPRADIO_BT_CPU_INT_MAC        28u
#define ESPRADIO_BT_CPU_INT_TIMER      30u

static void espradio_bt_line_enable(uint32_t n) {
    ESPRADIO_CLIC_ATTR(n) = 0xc0;
    ESPRADIO_CLIC_CTL(n) = (6u << 5) | 0x1fu;
    ESPRADIO_CLIC_IP(n) = 0;
    ESPRADIO_CLIC_IE(n) = 1;
}

/* Route the BT sources to their CPU lines with level type and priority 6, as
 * for the WiFi line above. */
void espradio_bt_enable_hw_interrupts(void) {
    intr_matrix_set(0, ETS_BT_MAC_INTR_SOURCE, ESPRADIO_BT_CPU_INT_MAC);
    intr_matrix_set(0, ETS_LP_TIMER_INTR_SOURCE, ESPRADIO_BT_CPU_INT_TIMER);
    espradio_bt_line_enable(ESPRADIO_BT_CPU_INT_MAC);
    espradio_bt_line_enable(ESPRADIO_BT_CPU_INT_TIMER);
    __asm__ volatile ("fence" ::: "memory");
}
