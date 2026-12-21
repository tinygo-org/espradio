//go:build esp8266

// Ethernet frames between the WiFi libraries and the Go side. Based on
// esp_wifi_internal_tx in esp_wifi.c and tcpip_adapter_lwip.c of
// ESP8266_RTOS_SDK (Apache-2.0), commit 858c7c2e.

#include <stdlib.h>
#include <string.h>

#include "esp8266_wifi.h"

esp_err_t esp_read_mac(uint8_t *mac, int type);

// Room the libraries need in front of a frame they send, EP_OFFSET of the SDK.
#define TX_HEADROOM 36

// Received frames stay in the buffers of the library until Go copies them
// out. With the DRAM receive buffers set in wifi.c the library passes a
// copy without eb that the receiver frees, as tcpip_adapter_free_pbuf does.
#define RX_SLOTS 8

struct rx_slot {
    void *buffer;
    uint16_t len;
    void *eb;
};

static struct rx_slot rx_ring[RX_SLOTS];
static volatile uint8_t rx_head, rx_tail;
static volatile uint32_t rx_dropped;

static void rx_release(void *buffer, void *eb) {
    if (eb) {
        esp_wifi_internal_free_rx_buffer(eb);
    } else {
        free(buffer);
    }
}

static esp_err_t sta_rx(void *buffer, uint16_t len, void *eb) {
    uint8_t next = (rx_head + 1) % RX_SLOTS;
    if (next == rx_tail) {
        rx_dropped++;
        rx_release(buffer, eb);
        return ESP_OK;
    }
    rx_ring[rx_head] = (struct rx_slot){buffer, len, eb};
    rx_head = next;
    return ESP_OK;
}

int esp8266_netif_rx_pop(void *buf, uint16_t size) {
    if (rx_tail == rx_head) {
        return 0;
    }
    struct rx_slot slot = rx_ring[rx_tail];
    rx_tail = (rx_tail + 1) % RX_SLOTS;
    int n = 0;
    if (slot.len <= size) {
        memcpy(buf, slot.buffer, slot.len);
        n = slot.len;
    } else {
        rx_dropped++;
    }
    rx_release(slot.buffer, slot.eb);
    return n;
}

uint32_t esp8266_netif_rx_dropped(void) {
    return rx_dropped;
}

// The libraries report a sent frame from contexts that may not call free,
// even the NMI, and may still touch the frame header after the report, which
// the heap of the SDK allows. So the buffer is left untouched in this ring,
// written only by tx_cb and read only by the next send, and freed there.
#define TX_DONE_SLOTS 32

static void *tx_done[TX_DONE_SLOTS];
static volatile uint8_t tx_done_head, tx_done_tail;
static volatile uint32_t tx_leaked;

static int tx_cb(esp_aio_t *aio) {
    uint8_t next = (tx_done_head + 1) % TX_DONE_SLOTS;
    if (next == tx_done_tail) {
        tx_leaked++;
        return ESP_OK;
    }
    tx_done[tx_done_head] = aio->arg;
    tx_done_head = next;
    return ESP_OK;
}

static void free_tx_done(void) {
    while (tx_done_tail != tx_done_head) {
        free(tx_done[tx_done_tail]);
        tx_done_tail = (tx_done_tail + 1) % TX_DONE_SLOTS;
    }
}

int esp8266_netif_tx(const void *frame, uint16_t len) {
    free_tx_done();
    uint8_t *block = malloc(TX_HEADROOM + len);
    if (!block) {
        return -1;
    }
    memcpy(block + TX_HEADROOM, frame, len);
    esp_aio_t aio = {
        .fd = WIFI_IF_STA,
        .pbuf = (char *)block + TX_HEADROOM,
        .len = len,
        .cb = tx_cb,
        .arg = block,
    };
    int err = ieee80211_output_pbuf(&aio);
    if (err != 0) {
        free(block);
    }
    return err;
}

int esp8266_netif_start(void) {
    return esp_wifi_internal_reg_rxcb(WIFI_IF_STA, sta_rx);
}

void esp8266_read_mac(uint8_t mac[6]) {
    esp_read_mac(mac, 0);
}
