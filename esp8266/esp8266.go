//go:build esp8266

// Package esp8266 drives the WiFi radio of the ESP8266 with the libraries of
// ESP8266_RTOS_SDK in blobs/libs/esp8266.
package esp8266

/*
#cgo LDFLAGS: -L../blobs/libs/esp8266 -lnet80211 -lpp -lphy -lcore -lrtc -lclk -lhal
#include "esp8266_wifi.h"

void esp8266_run_task(void *func, void *param);
void esp8266_isr(uint32_t i);
void esp8266_soft_isr(void);
*/
import "C"

import (
	"errors"
	"runtime"
	"runtime/interrupt"
	"runtime/volatile"
	"time"
	"unsafe"
)

// AccessPoint is one result of Scan.
type AccessPoint struct {
	SSID     string
	BSSID    [6]byte
	Channel  uint8
	RSSI     int8
	AuthMode uint8
}

var (
	bootTime = time.Now()
	scanDone volatile.Register8
	started  bool
)

// Init brings up the clocks, the PHY and the WiFi driver in station mode.
func Init() error {
	if started {
		return nil
	}
	// The soft interrupt runs the work the WiFi NMI defers, and line 10 is the
	// FRC2 timer of ets_timer in libcore. Without Enable the handler is dropped.
	interrupt.New(7, func(interrupt.Interrupt) { C.esp8266_soft_isr() }).Enable()
	interrupt.New(10, func(interrupt.Interrupt) { C.esp8266_isr(10) }).Enable()
	if err := C.esp8266_wifi_init(); err != 0 {
		return wifiError("init", int32(err))
	}
	started = true
	return nil
}

// Scan searches all channels and returns the access points it found.
func Scan() ([]AccessPoint, error) {
	if err := Init(); err != nil {
		return nil, err
	}
	scanDone.Set(0)
	if err := C.esp8266_wifi_scan(); err != 0 {
		return nil, wifiError("scan", int32(err))
	}
	deadline := time.Now().Add(10 * time.Second)
	for scanDone.Get() == 0 {
		if time.Now().After(deadline) {
			return nil, errors.New("espradio: scan timed out")
		}
		time.Sleep(10 * time.Millisecond)
	}
	var n C.uint16_t
	C.esp_wifi_scan_get_ap_num(&n)
	if n == 0 {
		return nil, nil
	}
	records := make([]C.wifi_ap_record_t, n)
	if err := C.esp_wifi_scan_get_ap_records(&n, &records[0]); err != 0 {
		return nil, wifiError("scan records", int32(err))
	}
	aps := make([]AccessPoint, n)
	for i := range aps {
		r := &records[i]
		ssid := C.GoBytes(unsafe.Pointer(&r.ssid[0]), 32)
		for j, b := range ssid {
			if b == 0 {
				ssid = ssid[:j]
				break
			}
		}
		aps[i] = AccessPoint{
			SSID:     string(ssid),
			Channel:  uint8(r.primary),
			RSSI:     int8(r.rssi),
			AuthMode: uint8(r.authmode),
		}
		copy(aps[i].BSSID[:], C.GoBytes(unsafe.Pointer(&r.bssid[0]), 6))
	}
	return aps, nil
}

type wifiErr struct {
	op   string
	code int32
}

func (e *wifiErr) Error() string {
	return "espradio: " + e.op + " failed with code " + itoa(e.code)
}

func wifiError(op string, code int32) error {
	return &wifiErr{op, code}
}

func itoa(n int32) string {
	if n == 0 {
		return "0"
	}
	neg := n < 0
	if neg {
		n = -n
	}
	var b [12]byte
	i := len(b)
	for n > 0 {
		i--
		b[i] = byte('0' + n%10)
		n /= 10
	}
	if neg {
		i--
		b[i] = '-'
	}
	return string(b[i:])
}

//export esp8266_task_create
func esp8266_task_create(fn, param unsafe.Pointer) {
	// A plain go statement on the C call passes the wrong arguments.
	go func() {
		C.esp8266_run_task(fn, param)
	}()
}

//export esp8266_yield
func esp8266_yield() {
	runtime.Gosched()
}

//export esp8266_sleep_ms
func esp8266_sleep_ms(ms uint32) {
	time.Sleep(time.Duration(ms) * time.Millisecond)
}

//export esp8266_time_us
func esp8266_time_us() uint64 {
	return uint64(time.Since(bootTime).Microseconds())
}

// The hardware random number register, see RANDOM_REG in the ESP8266 SDK.
var rngReg = (*volatile.Register32)(unsafe.Pointer(uintptr(0x3ff20e44)))

//export esp8266_random
func esp8266_random() uint32 {
	return rngReg.Get()
}

//export esp8266_event
func esp8266_event(id uint32) {
	if id == C.SYSTEM_EVENT_SCAN_DONE {
		scanDone.Set(1)
	}
}
