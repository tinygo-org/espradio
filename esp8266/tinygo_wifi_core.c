#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "tinygo_wifi_shim.h"
#include "esp_timer.h"
#include "os.h"
#include "rom/ets_sys.h"

#define IRAM_FUNC __attribute__((section(".iram1.tinygo_wifi"), noinline))
#define DRAM_DATA __attribute__((section(".data.tinygo_wifi")))

extern void Cache_Read_Enable(uint8_t map, uint8_t p, uint8_t v);
int ets_printf(const char *fmt, ...);
void xthal_set_intset(uint32_t mask);

extern uint8_t NMIIrqIsOn;
extern uint32_t WDEV_INTEREST_EVENT;
extern uint32_t g_esp_ticks_per_us;

extern uint16_t phy_get_vdd33(void);
extern uint8_t phy_check_data_table(uint32_t *table, uint8_t len, uint8_t flag);
extern void phy_set_powerup_option(uint8_t option);
extern void write_data_to_rtc(uint8_t *data);
extern void get_data_from_rtc(uint8_t *data);
extern int register_chipv6_phy(uint8_t *init_data);
extern void phy_afterwake_set_rfoption(int option);
extern void phy_enable_agc(void);
extern void phy_disable_agc(void);
extern uint32_t *phy_rx_gain_dc_table;
extern int rtc_init(void);
extern void rtc_init_clk(uint8_t *data);
extern int ieee80211_output_pbuf(esp_aio_t *aio);

extern void tinygo_wifi_task_start(void *fn, void *arg, uintptr_t stack_size);
extern void tinygo_wifi_delay_ms(uint32_t ms);
int tinygo_wifi_wait_event(uint32_t want_id, uint32_t timeout_ms);
extern void tinygo_wifi_yield(void);
extern int64_t tinygo_wifi_time_us(void);
extern void tinygo_wifi_write(const void *p, uintptr_t n);
extern uintptr_t tinygo_wifi_heap_free(void);
extern void ets_timer_proc(void);
extern void ets_timer_init(void);
extern void ets_intr_lock(void);
extern void ets_intr_unlock(void);

static uint32_t cpu_sr;
static uint32_t critical_nesting;
static uint8_t lv1_isr_closed;

static bool poll_enabled;
static bool wifi_inited;
uint8_t tinygo_nmi_stack_top[2048] __attribute__((aligned(16)));
volatile uint32_t tinygo_wifi_in_nmi;

IRAM_FUNC void vPortEnterCritical(void)
{
    if (NMIIrqIsOn == 0) {
        if (lv1_isr_closed != 1) {
            __asm__ volatile("rsil %0, 3" : "=a"(cpu_sr) :: "memory");
            lv1_isr_closed = 1;
        }
        critical_nesting++;
    }
}

IRAM_FUNC void vPortExitCritical(void)
{
    if (NMIIrqIsOn == 0) {
        if (critical_nesting > 0) {
            critical_nesting--;
            if (critical_nesting == 0 && lv1_isr_closed == 1) {
                lv1_isr_closed = 0;
                __asm__ volatile("wsr %0, ps" :: "a"(cpu_sr) : "memory");
            }
        }
    }
}

IRAM_FUNC void vPortETSIntrLock(void)
{
    if (NMIIrqIsOn == 0) {
        uint32_t saved_nmi = *(volatile uint32_t *)0x3ff00000;
        vPortEnterCritical();
        *(volatile uint32_t *)0x3ff00000 = 0;
        do {
            *(volatile uint32_t *)0x3ff20c18 = (1U << 27);
        } while (*(volatile uint32_t *)0x3ff20c18 != (1U << 27));
        *(volatile uint32_t *)0x3ff00000 = saved_nmi;
    }
}

IRAM_FUNC void vPortETSIntrUnlock(void)
{
    if (NMIIrqIsOn == 0) {
        uint32_t saved_nmi = *(volatile uint32_t *)0x3ff00000;
        *(volatile uint32_t *)0x3ff00000 = 0;
        *(volatile uint32_t *)0x3ff20c18 = WDEV_INTEREST_EVENT;
        *(volatile uint32_t *)0x3ff00000 = saved_nmi;
        vPortExitCritical();
    }
}

static volatile uint32_t mac_isr_pending;


IRAM_FUNC void PendSV(int req)
{
    if (req == 2) {
        mac_isr_pending = 1;
    }
}

IRAM_FUNC void SoftIsrHdl(void *arg)
{
    (void)arg;
    extern int MacIsrSigPostDefHdl(void);
    MacIsrSigPostDefHdl();
}

IRAM_FUNC void xPortSysTickHandle(void *p)
{
    (void)p;
}

IRAM_FUNC void __wifi_task_yield_from_isr(void)
{
}

IRAM_FUNC uint32_t xthal_get_ccount(void)
{
    uint32_t value;
    __asm__ volatile("rsr %0, ccount" : "=a"(value));
    return value;
}

void __wifi_task_delay(uint32_t tick)
{
    if (tick == 0) {
        tinygo_wifi_yield();
    } else {
        tinygo_wifi_delay_ms(tick * 10);
    }
}

uint32_t __wifi_task_get_max_priority(void)
{
    return 15;
}

uint32_t __wifi_task_ms_to_ticks(uint32_t ms)
{
    return ms / 10;
}

void __wifi_task_suspend_all(void)
{
}

void __wifi_task_resume_all(void)
{
}

void *__wifi_task_create(void *task_func, const char *name, uint32_t stack_depth, void *param, uint32_t prio)
{
    if (stack_depth < 2048) {
        stack_depth = 2048;
    }
    tinygo_wifi_task_start(task_func, param, stack_depth);
    return (void *)param ? param : (void *)1;
}

void vPortTaskDelete(void *task)
{
    (void)task;
}

static void (*isr_table[16])(void *);
static void *isr_args[16];

void _xt_isr_attach(uint8_t i, void (*func)(void *), void *arg)
{
    if (i < 16) {
        isr_table[i] = func;
        isr_args[i] = arg;
    }
}

void IRAM_FUNC _xt_isr_handler(void)
{
    uint32_t mask;
    __asm__ volatile("rsr %0, interrupt" : "=a"(mask));
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t bit = 1U << i;
        if ((mask & bit) && isr_table[i]) {
            isr_table[i](isr_args[i]);
        }
    }
    __asm__ volatile("wsr %0, intclear" :: "a"(mask));
}

uint32_t _xt_isr_mask(uint32_t mask)
{
    return mask;
}

uint32_t _xt_isr_unmask(uint32_t mask)
{
    return mask;
}

void xthal_set_intset(uint32_t mask)
{
    (void)mask;
}

typedef struct wifi_queue {
    uint32_t len;
    uint32_t item_size;
    volatile uint32_t head;
    volatile uint32_t tail;
    volatile uint32_t count;
    uint8_t data[];
} wifi_queue_t;

void *__wifi_queue_create(uint32_t queue_len, uint32_t item_size)
{
    wifi_queue_t *q = malloc(sizeof(wifi_queue_t) + queue_len * item_size);
    if (!q) {
        return NULL;
    }
    q->len = queue_len;
    q->item_size = item_size;
    q->head = 0;
    q->tail = 0;
    q->count = 0;
    return q;
}

void __wifi_queue_delete(void *queue)
{
    free(queue);
}

static bool queue_send_locked(wifi_queue_t *q, const void *item, uint32_t pos)
{
    if (q->len == 0 || q->item_size == 0) {
        return false;
    }
    if (q->count == q->len) {
        if (pos != 2) {
            return false;
        }
        q->tail = (q->tail + 1) % q->len;
        q->count--;
    }
    uint32_t idx;
    if (pos == 0) {
        q->head = (q->head + q->len - 1) % q->len;
        idx = q->head;
    } else {
        idx = q->tail;
        q->tail = (q->tail + 1) % q->len;
    }
    memcpy(q->data + idx * q->item_size, item, q->item_size);
    q->count++;
    return true;
}

static bool queue_recv_locked(wifi_queue_t *q, void *item)
{
    if (q->count == 0) {
        return false;
    }
    memcpy(item, q->data + q->head * q->item_size, q->item_size);
    q->head = (q->head + 1) % q->len;
    q->count--;
    return true;
}

int __wifi_queue_send(void *queue, void *item, uint32_t block_time_tick, uint32_t pos)
{
    wifi_queue_t *q = queue;
    while (true) {
        vPortETSIntrLock();
        bool sent = queue_send_locked(q, item, pos);
        vPortETSIntrUnlock();
        if (sent) {
            return true;
        }
        if (block_time_tick == 0xffffffffU) {
            tinygo_wifi_yield();
        } else if (block_time_tick != 0) {
            __wifi_task_delay(block_time_tick);
            block_time_tick = 0;
        } else {
            return false;
        }
    }
}

int __wifi_queue_send_from_isr(void *queue, void *item, int *hptw)
{
    wifi_queue_t *q = queue;
    bool sent = queue_send_locked(q, item, 1);
    if (sent && hptw) {
        *hptw = 0;
    }
    return sent ? true : false;
}

int __wifi_queue_recv(void *queue, void *item, uint32_t block_time_tick)
{
    wifi_queue_t *q = queue;
    while (true) {
        vPortETSIntrLock();
        bool got = queue_recv_locked(q, item);
        vPortETSIntrUnlock();
        if (got) {
            return true;
        }
        if (block_time_tick == 0xffffffffU) {
            tinygo_wifi_yield();
        } else if (block_time_tick != 0) {
            __wifi_task_delay(block_time_tick);
            block_time_tick = 0;
        } else {
            return false;
        }
    }
}

uint32_t __wifi_queue_msg_num(void *queue)
{
    wifi_queue_t *q = queue;
    return q ? q->count : 0;
}

// Heap wrappers.

void *_heap_caps_malloc(size_t size, uint32_t caps, const char *file, size_t line)
{
    (void)caps;
    (void)file;
    (void)line;
    return malloc(size);
}

void _heap_caps_free(void *ptr, const char *file, size_t line)
{
    (void)file;
    (void)line;
    free(ptr);
}

void *_heap_caps_zalloc(size_t size, uint32_t caps, const char *file, size_t line)
{
    void *ptr = _heap_caps_malloc(size, caps, file, line);
    if (ptr) {
        memset(ptr, 0, size);
    }
    return ptr;
}

size_t heap_caps_get_dram_free_size(void)
{
    return tinygo_wifi_heap_free();
}

uint32_t esp_get_free_heap_size(void)
{
    return heap_caps_get_dram_free_size();
}

// Logging and output.

void tinygo_wifi_poll_c(void)
{
    if (poll_enabled) {
        if (mac_isr_pending) {
            mac_isr_pending = 0;
            extern int MacIsrSigPostDefHdl(void);
            MacIsrSigPostDefHdl();
        }
        ets_timer_proc();
    }
}

// Raw packet TX/RX bridge.

static volatile int wifi_tx_inflight;

// One frame may be in flight: SendRaw waits for completion before returning.
// Reusing this static buffer avoids a heap alloc/free per transmitted frame.
#define WIFI_TX_MAX_FRAME 1518
#define WIFI_TX_HEADER_OFFSET 36
static uint8_t wifi_tx_raw_buf[sizeof(esp_aio_t) + WIFI_TX_HEADER_OFFSET + WIFI_TX_MAX_FRAME]
    __attribute__((aligned(4)));

void tinygo_wifi_tx_wait(void);

static int wifi_internal_send_cb(struct esp_aio *aio)
{
    aio->arg = NULL;
    wifi_tx_inflight--;
    return ESP_OK;
}

int esp_wifi_internal_tx(wifi_interface_t wifi_if, void *buffer, uint16_t len)
{
    if (!buffer || len == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (len > WIFI_TX_MAX_FRAME) {
        return ESP_ERR_INVALID_ARG;
    }
    tinygo_wifi_tx_wait();
    uint8_t *raw = wifi_tx_raw_buf;
    esp_aio_t *aio = (esp_aio_t *)raw;
    uint8_t *data = raw + sizeof(esp_aio_t) + WIFI_TX_HEADER_OFFSET;
    memcpy(data, buffer, len);

    memset(aio, 0, sizeof(*aio));
    aio->fd = (int)wifi_if;
    aio->pbuf = (const char *)data;
    aio->len = len;
    aio->cb = wifi_internal_send_cb;
    wifi_tx_inflight++;
    int ret = ieee80211_output_pbuf(aio);
    if (ret != 0) {
        wifi_tx_inflight--;
    }
    return ret;
}

void tinygo_wifi_tx_wait(void)
{
    while (wifi_tx_inflight > 0) {
        tinygo_wifi_poll_c();
        tinygo_wifi_yield();
    }
}

int tinygo_wifi_tx_raw(int32_t ifx, const void *buffer, uint16_t len)
{
    return esp_wifi_internal_tx((wifi_interface_t)ifx, (void *)buffer, len);
}

void tinygo_wifi_free_rx(void *buffer, void *eb)
{
    if (eb) {
        esp_wifi_internal_free_rx_buffer(eb);
    } else if (buffer) {
        free(buffer);
    }
}

extern int32_t tinygo_wifi_rx_sta(void *buffer, uint16_t len, void *eb) __attribute__((weak));
extern int32_t tinygo_wifi_rx_ap(void *buffer, uint16_t len, void *eb) __attribute__((weak));

static esp_err_t rx_sta_trampoline(void *buffer, uint16_t len, void *eb)
{
    if (tinygo_wifi_rx_sta) {
        return (esp_err_t)tinygo_wifi_rx_sta(buffer, len, eb);
    }
    tinygo_wifi_free_rx(buffer, eb);
    return ESP_OK;
}

static esp_err_t rx_ap_trampoline(void *buffer, uint16_t len, void *eb)
{
    if (tinygo_wifi_rx_ap) {
        return (esp_err_t)tinygo_wifi_rx_ap(buffer, len, eb);
    }
    tinygo_wifi_free_rx(buffer, eb);
    return ESP_OK;
}

esp_err_t tinygo_wifi_reg_rxcb(wifi_interface_t ifx, int enable)
{
    wifi_rxcb_t cb = NULL;
    if (enable) {
        cb = ifx == WIFI_IF_STA ? rx_sta_trampoline : rx_ap_trampoline;
    }
    return esp_wifi_internal_reg_rxcb(ifx, cb);
}

extern void tinygo_wifi_promiscuous_rx(void *payload, uint16_t len, int32_t type) __attribute__((weak));

static void promiscuous_trampoline(void *buf, wifi_promiscuous_pkt_type_t type)
{
    wifi_promiscuous_pkt_t *pkt = buf;
    uint16_t len = pkt->rx_ctrl.sig_mode ? pkt->rx_ctrl.HT_length : pkt->rx_ctrl.legacy_length;
    if (len > 112) {
        len = 112;
    }
    if (tinygo_wifi_promiscuous_rx) {
        tinygo_wifi_promiscuous_rx(pkt->payload, len, (int32_t)type);
    }
}

esp_err_t tinygo_wifi_set_promiscuous_rx_enabled(int enable)
{
    return esp_wifi_set_promiscuous_rx_cb(enable ? promiscuous_trampoline : NULL);
}

static int log_format(char *out, size_t cap, const char *fmt, va_list ap)
{
    size_t pos = 0;
#define PUT(c) do { if (pos + 1 < cap) out[pos] = (char)(c); pos++; } while (0)
    while (*fmt && pos + 1 < cap) {
        if (*fmt != '%') {
            PUT(*fmt++);
            continue;
        }
        fmt++;
        bool zero_pad = false;
        if (*fmt == '0') {
            zero_pad = true;
            fmt++;
        }
        int width = 0;
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt++ - '0');
        }
        bool is_long = false;
        while (*fmt == 'l') {
            is_long = true;
            fmt++;
        }
        char tmp[32];
        int len = 0;
        if (*fmt == '%') {
            PUT('%');
            fmt++;
            continue;
        }
        if (*fmt == 'c') {
            PUT(va_arg(ap, int));
            fmt++;
            continue;
        }
        if (*fmt == 's') {
            const char *s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            while (*s) PUT(*s++);
            fmt++;
            continue;
        }
        uint32_t value;
        const char *digits = "0123456789abcdef";
        if (*fmt == 'x' || *fmt == 'X') {
            value = va_arg(ap, uint32_t);
            do {
                tmp[len++] = digits[value & 15];
                value >>= 4;
            } while (value);
            fmt++;
        } else if (*fmt == 'p') {
            value = va_arg(ap, uintptr_t);
            tmp[len++] = 'x';
            tmp[len++] = '0';
            do {
                tmp[len++] = digits[value & 15];
                value >>= 4;
            } while (value);
            fmt++;
        } else if (*fmt == 'd' || *fmt == 'i') {
            int32_t sv = is_long ? (int32_t)va_arg(ap, long) : va_arg(ap, int);
            bool neg = sv < 0;
            value = neg ? (uint32_t)-sv : (uint32_t)sv;
            do {
                tmp[len++] = digits[value % 10];
                value /= 10;
            } while (value);
            if (neg) PUT('-');
            fmt++;
        } else if (*fmt == 'u') {
            value = is_long ? (uint32_t)va_arg(ap, unsigned long) : va_arg(ap, unsigned);
            do {
                tmp[len++] = digits[value % 10];
                value /= 10;
            } while (value);
            fmt++;
        } else {
            PUT('%');
            if (*fmt) PUT(*fmt++);
            continue;
        }
        if (*fmt == 'u' && width == 0) {
        }
        while (len > 0 && width > len) {
            PUT(zero_pad ? '0' : ' ');
            width--;
        }
        while (len > 0) {
            PUT(tmp[--len]);
        }
    }
    out[pos < cap ? pos : cap ? cap - 1 : 0] = '\0';
#undef PUT
    return pos;
}

static void log_vprintf(const char *fmt, va_list ap)
{
    char buf[192];
    int len = log_format(buf, sizeof(buf), fmt, ap);
    if (len >= (int)sizeof(buf)) len = sizeof(buf) - 1;
    tinygo_wifi_write(buf, len);
}

int ets_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char buf[192];
    int len = log_format(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (len >= (int)sizeof(buf)) len = sizeof(buf) - 1;
    tinygo_wifi_write(buf, len);
    return len;
}

void esp_log_write(int level, const char *tag, const char *format, ...)
{
    if (level == WIFI_LOG_ERROR) {
        (void)tag;
        va_list ap;
        va_start(ap, format);
        log_vprintf(format, ap);
        va_end(ap);
        tinygo_wifi_write("\n", 1);
    }
}

uint32_t esp_log_early_timestamp(void)
{
    return (uint32_t)(tinygo_wifi_time_us() / 1000);
}

// System helpers.

uint32_t g_esp_ticks_per_us DRAM_DATA = 80;

uint32_t reg_read(uint32_t addr)
{
    return *(volatile uint32_t *)addr;
}

void uart_tx_flush(void)
{
}

void pp_soft_wdt_stop(void)
{
}

void pp_soft_wdt_restart(void)
{
}

void spi_flash_read(size_t src_addr, void *dest, size_t size)
{
    if (src_addr < 0x100000) {
        memcpy(dest, (const void *)(0x40200000U + src_addr), size);
    } else {
        memset(dest, 0xff, size);
    }
}

uint32_t esp_random(void)
{
    return *(volatile uint32_t *)0x3ff20e44;
}

static uint8_t esp_crc8(const uint8_t *data, uint32_t len)
{
    uint8_t crc = 0;
    for (uint32_t i = 0; i < len; i++) {
        uint8_t value = crc ^ data[i];
        for (int bit = 0; bit < 8; bit++) {
            value = (value & 1) ? ((value >> 1) ^ 0x8c) : (value >> 1);
        }
        crc = value;
    }
    return crc;
}

static void get_efuse_mac(uint8_t mac[6])
{
    uint32_t efuse[4];
    efuse[0] = *(volatile uint32_t *)0x3ff00050;
    efuse[1] = *(volatile uint32_t *)0x3ff00054;
    efuse[2] = *(volatile uint32_t *)0x3ff00058;
    efuse[3] = *(volatile uint32_t *)0x3ff0005c;

    mac[3] = efuse[1] >> 8;
    mac[4] = efuse[1];
    mac[5] = efuse[0] >> 24;

    uint8_t use_default = 1;
    if (efuse[2] & (1U << 12)) {
        uint8_t tmp_mac[4];
        mac[0] = efuse[3] >> 16;
        mac[1] = efuse[3] >> 8;
        mac[2] = efuse[3];
        tmp_mac[0] = mac[2];
        tmp_mac[1] = mac[1];
        tmp_mac[2] = mac[0];
        use_default = (uint8_t)(efuse[2] >> 24) != esp_crc8(tmp_mac, 3);
        uint8_t version = (efuse[1] >> 24) & 0xf;
        if (!use_default && (version == 1 || version == 2)) {
            tmp_mac[0] = mac[5];
            tmp_mac[1] = mac[4];
            tmp_mac[2] = mac[3];
            tmp_mac[3] = efuse[1] >> 16;
            use_default = (uint8_t)(efuse[0] >> 16) != esp_crc8(tmp_mac, 4);
        }
    }
    if (use_default) {
        mac[0] = 0x18;
        mac[1] = 0xfe;
        mac[2] = 0x34;
    }
}

esp_err_t esp_read_mac(uint8_t *mac, esp_mac_type_t type)
{
    if (!mac) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t base[6];
    get_efuse_mac(base);
    memcpy(mac, base, 6);
    if (type == ESP_MAC_WIFI_SOFTAP) {
        mac[0] |= 0x02;
    }
    return ESP_OK;
}

void esp_reset_reason_set_hint(esp_reset_reason_t hint)
{
    (void)hint;
}

void esp_sleep_lock(void)
{
}

void esp_sleep_unlock(void)
{
}

struct esp_timer {
    os_timer_t os_timer;
    esp_timer_cb_t callback;
    void *arg;
};

static void esp_timer_trampoline(void *arg)
{
    esp_timer_handle_t timer = arg;
    if (timer->callback) {
        timer->callback(timer->arg);
    }
}

esp_err_t esp_timer_create(const esp_timer_create_args_t *create_args, esp_timer_handle_t *out_handle)
{
    if (!create_args || !out_handle) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_timer_handle_t timer = calloc(1, sizeof(*timer));
    if (!timer) {
        return ESP_ERR_NO_MEM;
    }
    timer->callback = create_args->callback;
    timer->arg = create_args->arg;
    memset(&timer->os_timer, 0, sizeof(timer->os_timer));
    ets_timer_setfn(&timer->os_timer, esp_timer_trampoline, timer);
    *out_handle = timer;
    return ESP_OK;
}

esp_err_t esp_timer_start_once(esp_timer_handle_t timer, uint64_t timeout_us)
{
    if (!timer) {
        return ESP_ERR_INVALID_ARG;
    }
    uint32_t ms = (uint32_t)((timeout_us + 999) / 1000);
    if (ms == 0) {
        ms = 1;
    }
    ets_timer_disarm(&timer->os_timer);
    ets_timer_arm(&timer->os_timer, ms, false);
    return ESP_OK;
}

esp_err_t esp_timer_stop(esp_timer_handle_t timer)
{
    if (!timer) {
        return ESP_ERR_INVALID_ARG;
    }
    ets_timer_disarm(&timer->os_timer);
    return ESP_OK;
}

esp_err_t esp_timer_delete(esp_timer_handle_t timer)
{
    if (!timer) {
        return ESP_ERR_INVALID_ARG;
    }
    ets_timer_disarm(&timer->os_timer);
    ets_timer_done(&timer->os_timer);
    free(timer);
    return ESP_OK;
}

int64_t esp_timer_get_time(void)
{
    return tinygo_wifi_time_us();
}

void os_update_cpu_frequency(uint32_t ticks_per_us)
{
    if (ticks_per_us >= 20 && ticks_per_us <= 200) {
        g_esp_ticks_per_us = ticks_per_us;
    } else if (*(volatile uint32_t *)0x3ff00014 & 1) {
        g_esp_ticks_per_us = 160;
    } else {
        g_esp_ticks_per_us = 80;
    }
}

void ets_update_cpu_frequency(uint32_t ticks_per_us)
{
    os_update_cpu_frequency(ticks_per_us);
}

esp_err_t esp_now_deinit(void)
{
    return ESP_OK;
}

int os_get_time(struct os_time *t)
{
    if (!t) {
        return -1;
    }
    int64_t us = tinygo_wifi_time_us();
    t->sec = us / 1000000;
    t->usec = us % 1000000;
    return 0;
}

void __assert_no_args(void)
{
    tinygo_wifi_write("assert\n", 7);
    while (true) {
    }
}

int os_get_random(unsigned char *buf, size_t len)
{
    size_t pos = 0;
    while (pos < len) {
        uint32_t r = esp_random();
        for (int i = 0; i < 4 && pos < len; i++) {
            buf[pos++] = (uint8_t)(r >> (8 * i));
        }
    }
    return 0;
}

// Event queue.

#define EVENT_SLOTS 16
#define EVENT_SIZE 48
_Static_assert(sizeof(system_event_t) == EVENT_SIZE, "system_event_t size mismatch");
static uint8_t event_data[EVENT_SLOTS][EVENT_SIZE];
static volatile uint32_t event_head;
static volatile uint32_t event_tail;
static volatile uint32_t event_count;

esp_err_t esp_event_send(system_event_t *event)
{
    if (!event) {
        return ESP_ERR_INVALID_ARG;
    }
    vPortETSIntrLock();
    if (event_count < EVENT_SLOTS) {
        uint32_t idx = event_tail;
        memset(event_data[idx], 0, EVENT_SIZE);
        memcpy(event_data[idx], event, EVENT_SIZE);
        event_tail = (event_tail + 1) % EVENT_SLOTS;
        event_count++;
    }
    vPortETSIntrUnlock();
    return ESP_OK;
}

int tinygo_wifi_event_pop(void *out, size_t cap)
{
    int result = -1;
    vPortETSIntrLock();
    if (event_count > 0) {
        uint32_t idx = event_head;
        size_t n = cap < EVENT_SIZE ? cap : EVENT_SIZE;
        memcpy(out, event_data[idx], n);
        event_head = (event_head + 1) % EVENT_SLOTS;
        event_count--;
        result = EVENT_SIZE;
    }
    vPortETSIntrUnlock();
    return result;
}

uint32_t tinygo_wifi_event_pending(void)
{
    return event_count;
}



int tinygo_wifi_wait_event(uint32_t want_id, uint32_t timeout_ms)
{
    int64_t deadline = tinygo_wifi_time_us() + (int64_t)timeout_ms * 1000;
    while (true) {
        vPortETSIntrLock();
        uint32_t head = event_head;
        uint32_t count = event_count;
        bool found = false;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t idx = (head + i) % EVENT_SLOTS;
            uint32_t id;
            memcpy(&id, event_data[idx], sizeof(id));
            if (id == want_id) {
                found = true;
                break;
            }
        }
        vPortETSIntrUnlock();
        if (found) {
            return 0;
        }
        if (tinygo_wifi_time_us() >= deadline) {
            return -1;
        }
        tinygo_wifi_delay_ms(10);
    }
}

// PHY calibration and initialization.

static const uint8_t phy_init_params[128] = {
    0x05, 0x00, 0x04, 0x02, 0x05, 0x05, 0x05, 0x02,
    0x05, 0x00, 0x04, 0x05, 0x05, 0x04, 0x05, 0x05,
    0x04, 0xfe, 0xfd, 0xff, 0xf0, 0xf0, 0xf0, 0xe0,
    0xe0, 0xe0, 0xe1, 0x0a, 0xff, 0xff, 0xf8, 0x00,
    0xf8, 0xf8, 0x50, 0x4e, 0x4a, 0x44, 0x40, 0x38,
    0x00, 0x00, 0x01, 0x01, 0x02, 0x03, 0x04, 0x05,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xe1, 0x0a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x01, 0x93, 0x43, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x21, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static uint8_t rf_cal_data[128];
static uint32_t rx_gain_dc_table_mem[125];

static uint8_t phy_check_calibration_data(uint8_t *data)
{
    uint32_t *words = (uint32_t *)data;
    uint32_t chip_l = ((*(volatile uint32_t *)0x3ff00058 & 0xf000U) << 16) |
                      (*(volatile uint32_t *)0x3ff00054 & 0x0fffffffU);
    uint32_t chip_h = (*(volatile uint32_t *)0x3ff00050 & 0xff000000U) |
                      (*(volatile uint32_t *)0x3ff0005c & 0x00ffffffU);
    words[24] = chip_l;
    words[25] = chip_h;
    uint32_t checksum = 0;
    for (int i = 0; i < 26; i++) {
        checksum += words[i];
    }
    return words[26] != ~checksum;
}

void esp_phy_load_cal_and_init(phy_rf_module_t module)
{
    (void)module;
    uint8_t local_init_data[256];
    memcpy(local_init_data, phy_init_params, sizeof(phy_init_params));
    rtc_init();
    rtc_init_clk(local_init_data);
    memcpy(local_init_data + sizeof(phy_init_params), rf_cal_data, sizeof(rf_cal_data));
    phy_rx_gain_dc_table = rx_gain_dc_table_mem;
    uint8_t cal_fail = phy_check_calibration_data(rf_cal_data) ||
                       phy_check_data_table(rx_gain_dc_table_mem, 125, 1);
    if (!cal_fail) {
        phy_set_powerup_option(1);
        write_data_to_rtc(rf_cal_data);
    } else {
        phy_set_powerup_option(3);
    }
    uart_tx_flush();

    phy_afterwake_set_rfoption(1);
    register_chipv6_phy(local_init_data);
    phy_disable_agc();
    get_data_from_rtc(rf_cal_data);
    phy_rx_gain_dc_table = rx_gain_dc_table_mem;
}

uint16_t esp_wifi_get_vdd33(void)
{
    uint16_t ret = phy_get_vdd33();
    if (ret != 0xffff) {
        ret = (uint16_t)(ret * 12 / 11);
    }
    return ret;
}

void esp_wifi_set_max_tx_power_via_vdd33(uint16_t vdd33)
{
    extern void phy_vdd33_set_tpw(uint16_t vdd33);
    phy_vdd33_set_tpw(vdd33);
}

// Wi-Fi wrapper functions from the SDK.

const size_t _g_esp_wifi_ppt_task_stk_size __attribute__((used)) = 5120;
const bool _g_esp_wifi_connect_open_router_when_pwd_is_set __attribute__((used)) = true;

static void wifi_set_debug_log(void)
{
    esp_wifi_internal_set_log_level(WIFI_LOG_ERROR);
}

esp_err_t esp_wifi_deinit(void)
{
    esp_supplicant_deinit();
    esp_err_t err = esp_wifi_deinit_internal();
    if (err == ESP_OK) {
        wifi_inited = false;
        poll_enabled = false;
    }
    return err;
}

esp_err_t esp_wifi_init(const wifi_init_config_t *config)
{
    static bool timer_inited;
    if (!timer_inited) {
        ets_timer_init();
        timer_inited = true;
    }
    mac_init();
    esp_wifi_set_rx_pbuf_mem_type(WIFI_RX_PBUF_DRAM);
    esp_err_t result = esp_wifi_init_internal(config);
    if (result == ESP_OK) {
        wifi_set_debug_log();
        result = esp_supplicant_init();
        if (result != ESP_OK) {
            esp_wifi_deinit_internal();
            return result;
        }
        wifi_inited = true;
        poll_enabled = true;
    }
    return result;
}

size_t __attribute__((weak)) esp_wifi_scan_get_ap_num_max(void)
{
    return 99;
}

bool __attribute__((weak)) esp_wifi_try_rate_from_high(void)
{
    int8_t rssi = esp_wifi_get_ap_rssi();
    wifi_mode_t mode;
    esp_wifi_get_mode(&mode);
    return rssi < -26 && mode == WIFI_MODE_STA;
}
