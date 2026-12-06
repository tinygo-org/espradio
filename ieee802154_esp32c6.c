//go:build esp32c6

/* IEEE 802.15.4 radio setup that needs the C blobs.
 * Follows esp-hal esp-radio/src/ieee802154/raw.rs ieee802154_mac_init. */

#include <stdint.h>
#include "espradio.h"
#include "esp_coex_i154.h"
#include "soc/interrupts.h"

#define PLIC_BASE        0x20001000u
#define PLIC_ENABLE_REG  (*(volatile uint32_t *)(PLIC_BASE + 0x00u))
#define PLIC_TYPE_REG    (*(volatile uint32_t *)(PLIC_BASE + 0x04u))
#define PLIC_PRI_REG(n)  (*(volatile uint32_t *)(PLIC_BASE + 0x10u + (uint32_t)(n) * 4u))

/* Must match ieee802154CPUInterrupt in ieee802154_esp32c6.go. */
#define ZB_CPU_INT 29u

extern void bt_bb_set_zb_tx_on_delay(uint16_t time);
extern void espradio_btbb_init_once(void);

/* ROM data, see coex_pti_tab_ptr in the TinyGo esp32c6.ld. */
extern uint32_t coex_pti_tab_ptr;
extern uint8_t coex_pti_tab;

void espradio_ieee802154_phy_init(void) {
    esp_phy_enable(PHY_MODEM_IEEE802154);
    espradio_btbb_init_once();
    coex_pti_tab_ptr = (uint32_t)(uintptr_t)&coex_pti_tab;
    esp_coex_ieee802154_ack_pti_set(IEEE802154_MIDDLE);
    esp_coex_ieee802154_txrx_pti_set(IEEE802154_IDLE);
    bt_bb_set_zb_tx_on_delay(50);
}

/* The MAC holds its line until the events are cleared, so use level type. */
void espradio_ieee802154_route_interrupt(void) {
    intr_matrix_set(0, ETS_ZB_MAC_SOURCE, ZB_CPU_INT);
    PLIC_TYPE_REG &= ~(1u << ZB_CPU_INT);
    PLIC_PRI_REG(ZB_CPU_INT) = 6u;
    __asm__ volatile ("fence" ::: "memory");
    PLIC_ENABLE_REG |= (1u << ZB_CPU_INT);
}

void espradio_ieee802154_txrx_pti(int active) {
    esp_coex_ieee802154_txrx_pti_set(active ? IEEE802154_LOW : IEEE802154_IDLE);
}

void espradio_ieee802154_coex_break_notify(void) {
    esp_coex_ieee802154_coex_break_notify();
}
