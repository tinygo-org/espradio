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

// STAConfig names the network Connect joins. An empty Password means an open network.
type STAConfig struct {
	SSID     string
	Password string
}

var (
	bootTime = time.Now()
	scanDone volatile.Register8
	started  bool

	// Written by esp8266_event, which runs on a task of the libraries.
	linkUp       volatile.Register8
	linkEvent    volatile.Register8
	linkReason   volatile.Register8
	linkNotifyCb func(connected bool)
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
	if err := onDriverStack(func() C.int { return C.esp8266_wifi_init() }); err != 0 {
		return wifiError("init", int32(err))
	}
	started = true
	return nil
}

// onDriverStack runs fn on a new goroutine and waits for it. The libraries need
// about 1.1 KB of stack to start, too much on top of a large caller frame.
func onDriverStack(fn func() C.int) C.int {
	done := make(chan C.int, 1)
	go func() { done <- fn() }()
	return <-done
}

// Scan searches all channels and returns the access points it found.
func Scan() ([]AccessPoint, error) {
	if err := Init(); err != nil {
		return nil, err
	}
	scanDone.Set(0)
	if err := onDriverStack(func() C.int { return C.esp8266_wifi_scan() }); err != 0 {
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

// Connect joins the network and waits until the association finishes.
func Connect(cfg STAConfig) error {
	if err := Init(); err != nil {
		return err
	}
	ssid, password := []byte(cfg.SSID), []byte(cfg.Password)
	if len(ssid) == 0 || len(ssid) > 32 {
		return errors.New("espradio: SSID must have 1 to 32 bytes")
	}
	// IEEE 802.11 Annex M.4 takes a passphrase of 8 to 63 characters or a
	// PSK of 64 hex digits.
	if n := len(password); n != 0 && (n < 8 || n > 64) {
		return errors.New("espradio: password must have 8 to 64 characters")
	}
	var pw *C.uint8_t
	if len(password) > 0 {
		pw = (*C.uint8_t)(&password[0])
	}
	if Connected() {
		// The libraries send no event for a connect while connected.
		linkEvent.Set(0)
		C.esp_wifi_disconnect()
		for i := 0; i < 200 && linkEvent.Get() != C.SYSTEM_EVENT_STA_DISCONNECTED; i++ {
			time.Sleep(10 * time.Millisecond)
		}
	}
	linkEvent.Set(0)
	err := onDriverStack(func() C.int {
		return C.esp8266_wifi_connect((*C.uint8_t)(&ssid[0]), C.size_t(len(ssid)), pw, C.size_t(len(password)))
	})
	if err != 0 {
		return wifiError("connect", int32(err))
	}
	// An access point that still holds a session from before a reset may
	// ignore the first attempts, so failed attempts are retried until the
	// deadline, like the event handlers of ESP-IDF examples do.
	deadline := time.Now().Add(20 * time.Second)
	var lastErr error = errors.New("espradio: connect timed out")
	for {
		switch linkEvent.Get() {
		case C.SYSTEM_EVENT_STA_CONNECTED:
			return nil
		case C.SYSTEM_EVENT_STA_DISCONNECTED:
			// After a failed handshake the next attempt ends with the
			// generic CONNECTION_FAIL, which would hide the real reason.
			reason := linkReason.Get()
			if _, ok := lastErr.(*DisconnectError); !ok || reason != reasonConnectionFail {
				lastErr = &DisconnectError{Reason: reason}
			}
			linkEvent.Set(0)
			if time.Now().Add(time.Second).Before(deadline) {
				time.Sleep(500 * time.Millisecond)
				C.esp_wifi_connect()
			}
		}
		if time.Now().After(deadline) {
			C.esp_wifi_disconnect()
			return lastErr
		}
		time.Sleep(10 * time.Millisecond)
	}
}

// Disconnect leaves the network.
func Disconnect() error {
	if err := C.esp_wifi_disconnect(); err != 0 {
		return wifiError("disconnect", int32(err))
	}
	return nil
}

// Connected reports whether the station is associated with an access point.
func Connected() bool {
	return linkUp.Get() != 0
}

// RSSI returns the signal strength of the access point in dBm, or 0 when not connected.
func RSSI() int8 {
	if !Connected() {
		return 0
	}
	return int8(C.esp_wifi_get_ap_rssi())
}

// SetLinkNotify sets a function called with the link state each time it changes.
// It runs on a task of the WiFi libraries, so it must return quickly.
func SetLinkNotify(cb func(connected bool)) {
	linkNotifyCb = cb
}

// DisconnectError is the reason code the libraries gave for a failed or lost
// connection, wifi_err_reason_t of the SDK.
type DisconnectError struct {
	Reason uint8
}

func (e *DisconnectError) Error() string {
	switch e.Reason {
	case 2, 202:
		return "espradio: authentication failed"
	case 15, 204:
		return "espradio: handshake timed out, check the password"
	case 201:
		return "espradio: access point not found"
	}
	return "espradio: disconnected with reason " + itoa(int32(e.Reason))
}

// WIFI_REASON_CONNECTION_FAIL of wifi_err_reason_t.
const reasonConnectionFail = 205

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
func esp8266_event(id uint32, reason uint8) {
	switch id {
	case C.SYSTEM_EVENT_SCAN_DONE:
		scanDone.Set(1)
	case C.SYSTEM_EVENT_STA_CONNECTED:
		linkUp.Set(1)
		linkEvent.Set(uint8(id))
		if linkNotifyCb != nil {
			linkNotifyCb(true)
		}
	case C.SYSTEM_EVENT_STA_DISCONNECTED:
		wasUp := linkUp.Get() != 0
		linkUp.Set(0)
		linkReason.Set(reason)
		linkEvent.Set(uint8(id))
		if wasUp && linkNotifyCb != nil {
			linkNotifyCb(false)
		}
	}
}
