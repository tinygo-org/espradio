#ifndef TINYGO_ROM_ETS_SYS_H
#define TINYGO_ROM_ETS_SYS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <assert.h>

typedef void os_timer_func_t(void *timer_arg);
typedef struct _os_timer_t {
    struct _os_timer_t *timer_next;
    void *timer_handle;
    uint32_t timer_expire;
    uint32_t timer_period;
    os_timer_func_t *timer_func;
    bool timer_repeat_flag;
    void *timer_arg;
} os_timer_t;

#define ETSTimer os_timer_t
#define ETSTimerFunc os_timer_func_t
void os_timer_setfn(os_timer_t *ptimer, os_timer_func_t *pfunction, void *parg);
void os_timer_arm(os_timer_t *ptimer, uint32_t msec, bool repeat_flag);
void os_timer_disarm(os_timer_t *ptimer);
void ets_timer_done(os_timer_t *ptimer);
void ets_delay_us(uint32_t us);
void os_delay_us(uint32_t us);
#define ets_timer_disarm os_timer_disarm
#define ets_timer_setfn os_timer_setfn
#define ets_timer_arm os_timer_arm
#define ets_delay_us os_delay_us
#endif
