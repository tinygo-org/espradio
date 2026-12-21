//go:build esp8266

// OS functions the ESP8266 WiFi libraries call. The SDK implements them on
// FreeRTOS in esp_wifi_os_adapter.c and freertos/port/esp8266/port.c.

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp8266_wifi.h"

// Implemented in Go, see esp8266.go.
void esp8266_task_create(void *func, void *param);
void esp8266_yield(void);
void esp8266_sleep_ms(uint32_t ms);
uint64_t esp8266_time_us(void);
uint32_t esp8266_random(void);
void esp8266_event(uint32_t id, uint8_t reason);


// Nesting depth of the NMI handler in targets/esp8266-interrupts.S of TinyGo.
extern volatile uint32_t esp8266_nmi_depth;

// Tasks.

void *__wifi_task_create(void *task_func, const char *name, uint32_t stack_depth, void *param, uint32_t prio) {
    esp8266_task_create(task_func, param);
    return task_func;
}

void __wifi_task_delete(void *task) {}

// Goroutines are not preempted, so a woken task runs at the next yield.
void __wifi_task_yield_from_isr(void) {}

void __wifi_task_delay(uint32_t tick) {
    esp8266_sleep_ms(tick * ESP8266_TICK_MS);
}

uint32_t __wifi_task_get_max_priority(void) {
    return 15;
}

uint32_t __wifi_task_ms_to_ticks(uint32_t ms) {
    return ms / ESP8266_TICK_MS;
}

void __wifi_task_suspend_all(void) {}
void __wifi_task_resume_all(void) {}

void esp8266_run_task(void *func, void *param) {
    ((void (*)(void *))func)(param);
}

// Queues. They are used from interrupts too, so a short critical section
// guards them instead of a mutex.

typedef struct {
    uint32_t len;
    uint32_t item_size;
    uint32_t head;
    uint32_t count;
    uint8_t data[];
} queue_t;

void *__wifi_queue_create(uint32_t queue_len, uint32_t item_size) {
    queue_t *q = calloc(1, sizeof(queue_t) + queue_len * item_size);
    if (q) {
        q->len = queue_len;
        q->item_size = item_size;
    }
    return q;
}

void __wifi_queue_delete(void *queue) {
    free(queue);
}

static bool queue_put(queue_t *q, const void *item, uint32_t pos) {
    uint32_t ps = irq_disable();
    bool ok = true;
    if (pos == OSI_QUEUE_SEND_OVERWRITE && q->count == q->len) {
        memcpy(&q->data[((q->head + q->count - 1) % q->len) * q->item_size], item, q->item_size);
    } else if (q->count == q->len) {
        ok = false;
    } else if (pos == OSI_QUEUE_SEND_FRONT) {
        q->head = (q->head + q->len - 1) % q->len;
        memcpy(&q->data[q->head * q->item_size], item, q->item_size);
        q->count++;
    } else {
        memcpy(&q->data[((q->head + q->count) % q->len) * q->item_size], item, q->item_size);
        q->count++;
    }
    irq_restore(ps);
    return ok;
}

static bool queue_get(queue_t *q, void *item) {
    uint32_t ps = irq_disable();
    bool ok = q->count != 0;
    if (ok) {
        memcpy(item, &q->data[q->head * q->item_size], q->item_size);
        q->head = (q->head + 1) % q->len;
        q->count--;
    }
    irq_restore(ps);
    return ok;
}

// wait_until reports whether a wait of block_time_tick ticks that started at
// start is still running.
static bool wait_more(uint64_t start, uint32_t block_time_tick) {
    if (block_time_tick == 0) {
        return false;
    }
    if (block_time_tick != OSI_FUNCS_TIME_BLOCKING &&
        esp8266_time_us() - start >= (uint64_t)block_time_tick * ESP8266_TICK_MS * 1000) {
        return false;
    }
    esp8266_yield();
    return true;
}

int __wifi_queue_send(void *queue, void *item, uint32_t block_time_tick, uint32_t pos) {
    uint64_t start = esp8266_time_us();
    do {
        if (queue_put(queue, item, pos)) {
            return true;
        }
    } while (wait_more(start, block_time_tick));
    return false;
}

int __wifi_queue_send_from_isr(void *queue, void *item, int *hptw) {
    if (hptw) {
        *hptw = 0;
    }
    return queue_put(queue, item, OSI_QUEUE_SEND_BACK);
}

int __wifi_queue_recv(void *queue, void *item, uint32_t block_time_tick) {
    uint64_t start = esp8266_time_us();
    do {
        if (queue_get(queue, item)) {
            return true;
        }
    } while (wait_more(start, block_time_tick));
    return false;
}

uint32_t __wifi_queue_msg_num(void *queue) {
    return ((queue_t *)queue)->count;
}

// Critical sections. Level 3 masks every interrupt except the NMI.

static uint32_t critical_nest;
static uint32_t critical_ps;

// Inside the NMI these do nothing, as in port.c of the SDK. Otherwise the
// NMI could change critical_ps between the steps of vPortExitCritical.

void vPortEnterCritical(void) {
    if (esp8266_nmi_depth) {
        return;
    }
    uint32_t ps = irq_disable();
    if (critical_nest++ == 0) {
        critical_ps = ps;
    }
}

void vPortExitCritical(void) {
    if (esp8266_nmi_depth) {
        return;
    }
    uint32_t ps = critical_ps;
    if (--critical_nest == 0) {
        irq_restore(ps);
    }
}

// The WiFi NMI is masked through NMI_INT_ENABLE_REG and INT_ENA_WDEV, as
// vPortETSIntrLock in freertos/port/esp8266/port.c of ESP8266_RTOS_SDK does.
#define NMI_INT_ENABLE_REG  (*(volatile uint32_t *)0x3ff00000)
#define INT_ENA_WDEV        (*(volatile uint32_t *)0x3ff20c18)
#define WDEV_TSF0_REACH_INT (1u << 27)

extern uint32_t WDEV_INTEREST_EVENT;

void vPortETSIntrLock(void) {
    if (esp8266_nmi_depth) {
        return;
    }
    uint32_t nmi = NMI_INT_ENABLE_REG;
    vPortEnterCritical();
    NMI_INT_ENABLE_REG = 0;
    do {
        INT_ENA_WDEV = WDEV_TSF0_REACH_INT;
    } while (INT_ENA_WDEV != WDEV_TSF0_REACH_INT);
    NMI_INT_ENABLE_REG = nmi;
}

void vPortETSIntrUnlock(void) {
    if (esp8266_nmi_depth) {
        return;
    }
    uint32_t nmi = NMI_INT_ENABLE_REG;
    NMI_INT_ENABLE_REG = 0;
    INT_ENA_WDEV = WDEV_INTEREST_EVENT;
    NMI_INT_ENABLE_REG = nmi;
    vPortExitCritical();
}

// Interrupts. Go registers handlers for the lines the libraries use and calls
// esp8266_isr, see esp8266.go.

typedef void (*xt_isr_t)(void *arg);

static struct {
    xt_isr_t handler;
    void *arg;
} isr_table[16];

void _xt_isr_attach(uint8_t i, xt_isr_t func, void *arg) {
    isr_table[i].handler = func;
    isr_table[i].arg = arg;
}

void esp8266_isr(uint32_t i) {
    if (isr_table[i].handler) {
        isr_table[i].handler(isr_table[i].arg);
    }
}

void _xt_isr_unmask(uint32_t mask) {
    uint32_t ps = irq_disable();
    uint32_t en;
    __asm__ volatile("rsr %0, intenable" : "=r"(en));
    en |= mask;
    __asm__ volatile("wsr %0, intenable\n rsync" : : "r"(en) : "memory");
    irq_restore(ps);
}

void _xt_isr_mask(uint32_t mask) {
    uint32_t ps = irq_disable();
    uint32_t en;
    __asm__ volatile("rsr %0, intenable" : "=r"(en));
    en &= ~mask;
    __asm__ volatile("wsr %0, intenable\n rsync" : : "r"(en) : "memory");
    irq_restore(ps);
}

// PendSV(2) asks for MacIsrSigPostDefHdl through the soft interrupt, see
// PendSV in freertos/port/esp8266/port.c of ESP8266_RTOS_SDK.
#define ETS_SOFT_INUM 7

void PendSV(int req) {
    uint32_t bit = 1 << ETS_SOFT_INUM;
    __asm__ volatile("wsr %0, intset" : : "r"(bit) : "memory");
}

void esp8266_soft_isr(void) {
    MacIsrSigPostDefHdl();
}

// The WiFi MAC interrupt is the NMI. A nonzero result re-arms it.

__attribute__((section(".iram.text.tinygo_nmi_handler")))
uint32_t tinygo_nmi_handler(void) {
    wDev_ProcessFiq();
    return 1;
}

// Heap.

void *_heap_caps_malloc(size_t size, uint32_t caps, const char *file, size_t line) {
    return malloc(size);
}

void *_heap_caps_zalloc(size_t size, uint32_t caps, const char *file, size_t line) {
    return calloc(1, size);
}

void _heap_caps_free(void *ptr, const char *file, size_t line) {
    free(ptr);
}

size_t heap_caps_get_dram_free_size(void) {
    return 32 * 1024;
}

uint32_t esp_get_free_heap_size(void) {
    return 32 * 1024;
}

// Time, randomness and power.

uint32_t g_esp_ticks_per_us = 80;

int64_t esp_timer_get_time(void) {
    return esp8266_time_us();
}

uint32_t esp_random(void) {
    return esp8266_random();
}

int os_get_random(unsigned char *buf, size_t len) {
    for (size_t i = 0; i < len; i++) {
        buf[i] = esp8266_random();
    }
    return 0;
}

void os_update_cpu_frequency(uint32_t mhz) {}
void esp_sleep_lock(void) {}
void esp_sleep_unlock(void) {}
void pp_soft_wdt_stop(void) {}
void pp_soft_wdt_restart(void) {}
void esp_reset_reason_set_hint(int hint) {}

// Logs and events.

int esp_log_write(int level, const char *tag, const char *format, ...) {
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    return 0;
}

uint32_t esp_log_early_timestamp(void) {
    return esp8266_time_us() / 1000;
}

esp_err_t esp_event_send(system_event_t *event) {
    uint8_t reason = 0;
    if (event->event_id == SYSTEM_EVENT_STA_DISCONNECTED) {
        reason = event->event_info[STA_DISCONNECTED_REASON];
    }
    esp8266_event(event->event_id, reason);
    return ESP_OK;
}

// Hardware helpers the libraries expect from the SDK.

#define UART_STATUS(i)  (*(volatile uint32_t *)(0x6000001c + (i) * 0xf00))
#define UART_TXFIFO_CNT 0xff0000

void uart_tx_flush(uint8_t uart) {
    while (UART_STATUS(uart) & UART_TXFIFO_CNT) {
    }
}

uint32_t reg_read(uint32_t addr) {
    return *(volatile uint32_t *)addr;
}

// Cache_Read_Enable_2 in spi_flash/src/spi_flash_raw.c of ESP8266_RTOS_SDK.
#define PERIPHS_SPI_FLASH_CTRL (*(volatile uint32_t *)0x60000208)
#define CACHE_FLASH_CTRL_REG   (*(volatile uint32_t *)0x3ff0000c)
#define SPI_ENABLE_AHB         (1u << 17)
#define CACHE_READ_EN_BIT      (1u << 8)

__attribute__((section(".iram.text.Cache_Read_Enable_New")))
void Cache_Read_Enable_New(void) {
    PERIPHS_SPI_FLASH_CTRL |= SPI_ENABLE_AHB;
    CACHE_FLASH_CTRL_REG |= CACHE_READ_EN_BIT;
}

// Only system_get_flash_size_map reads flash, and nothing on the scan path
// calls it.
int spi_flash_read(size_t src, void *dst, size_t size) {
    return -1;
}

// Settings that come from Kconfig in the SDK.

bool _g_esp_wifi_connect_open_router_when_pwd_is_set = true;
uint32_t _g_esp_wifi_ppt_task_stk_size = 2048;

size_t esp_wifi_scan_get_ap_num_max(void) {
    return 16;
}

bool esp_wifi_try_rate_from_high(void) {
    return false;
}

esp_err_t esp_now_deinit(void) {
    return ESP_OK;
}

// NVS is not used, the libraries fall back to defaults.
#define ESP_ERR_NVS_NOT_FOUND 0x1102

esp_err_t nvs_open(const char *name, int mode, uint32_t *handle) {
    return ESP_ERR_NVS_NOT_FOUND;
}
void nvs_close(uint32_t handle) {}
esp_err_t nvs_commit(uint32_t handle) { return ESP_ERR_NVS_NOT_FOUND; }
esp_err_t nvs_get_blob(uint32_t h, const char *k, void *v, size_t *l) { return ESP_ERR_NVS_NOT_FOUND; }
esp_err_t nvs_set_blob(uint32_t h, const char *k, const void *v, size_t l) { return ESP_ERR_NVS_NOT_FOUND; }
esp_err_t nvs_get_i8(uint32_t h, const char *k, int8_t *v) { return ESP_ERR_NVS_NOT_FOUND; }
esp_err_t nvs_set_i8(uint32_t h, const char *k, int8_t v) { return ESP_ERR_NVS_NOT_FOUND; }
esp_err_t nvs_get_u8(uint32_t h, const char *k, uint8_t *v) { return ESP_ERR_NVS_NOT_FOUND; }
esp_err_t nvs_set_u8(uint32_t h, const char *k, uint8_t v) { return ESP_ERR_NVS_NOT_FOUND; }
esp_err_t nvs_get_u16(uint32_t h, const char *k, uint16_t *v) { return ESP_ERR_NVS_NOT_FOUND; }
esp_err_t nvs_set_u16(uint32_t h, const char *k, uint16_t v) { return ESP_ERR_NVS_NOT_FOUND; }

