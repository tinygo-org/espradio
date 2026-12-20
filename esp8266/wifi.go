//go:build esp8266 && espradio

// Package esp8266 exposes the ESP8266 Wi-Fi driver on top of the Espressif blobs.
package esp8266

/*
// Closed Wi-Fi blobs are from ESP8266_RTOS_SDK commit
// 858c7c2eb9004691f2c736c64a23715f6ea900c4. See blobs/README.md.
#cgo CFLAGS: -fno-short-enums
#cgo CFLAGS: -D__ets__
#cgo CFLAGS: -DESP_PLATFORM
#cgo CFLAGS: -DESP_SUPPLICANT
#cgo CFLAGS: -DIEEE8021X_EAPOL
#cgo CFLAGS: -DCONFIG_IDF_TARGET_ESP8266
#cgo CFLAGS: -DCONFIG_SHA256
#cgo CFLAGS: -DCONFIG_IEEE80211W
#cgo CFLAGS: -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable
#cgo CFLAGS: -Iblobs/include
#cgo CFLAGS: -Iblobs/wpa_supplicant/src
#cgo CFLAGS: -Iblobs/wpa_supplicant/include
#cgo CFLAGS: -Iblobs/wpa_supplicant/include/esp_supplicant
#cgo CFLAGS: -Iblobs/wpa_supplicant/port/include
#cgo LDFLAGS: -Lblobs/libs -lnet80211 -lpp -lphy -lcore -lrtc -lnet80211 -lpp -lphy -lcore -lrtc -lnet80211 -lpp -lphy -lcore -lrtc
#include "tinygo_wifi_shim.h"
*/
import "C"

import (
	"encoding/binary"
	"strconv"
	"unsafe"

	_ "tinygo.org/x/espradio/esp8266/blobs/wpa_supplicant/src/ap"
	_ "tinygo.org/x/espradio/esp8266/blobs/wpa_supplicant/src/common"
	_ "tinygo.org/x/espradio/esp8266/blobs/wpa_supplicant/src/crypto"
	_ "tinygo.org/x/espradio/esp8266/blobs/wpa_supplicant/src/esp_supplicant"
	_ "tinygo.org/x/espradio/esp8266/blobs/wpa_supplicant/src/rsn_supp"
	_ "tinygo.org/x/espradio/esp8266/blobs/wpa_supplicant/src/utils"
)

type Error int32

func (e Error) Error() string {
	return "wifi error " + strconv.Itoa(int(e))
}

const (
	OK                  = Error(C.ESP_OK)
	ErrFail             = Error(C.ESP_FAIL)
	ErrNoMem            = Error(C.ESP_ERR_NO_MEM)
	ErrInvalidArg       = Error(C.ESP_ERR_INVALID_ARG)
	ErrInvalidState     = Error(C.ESP_ERR_INVALID_STATE)
	ErrNotFound         = Error(C.ESP_ERR_NOT_FOUND)
	ErrNotSupported     = Error(C.ESP_ERR_NOT_SUPPORTED)
	ErrWifiNotInit      = Error(C.ESP_ERR_WIFI_NOT_INIT)
	ErrWifiNotStarted   = Error(C.ESP_ERR_WIFI_NOT_STARTED)
	ErrWifiNotStopped   = Error(C.ESP_ERR_WIFI_NOT_STOPPED)
	ErrWifiMode         = Error(C.ESP_ERR_WIFI_MODE)
	ErrWifiState        = Error(C.ESP_ERR_WIFI_STATE)
	ErrWifiConn         = Error(C.ESP_ERR_WIFI_CONN)
	ErrWifiSsid         = Error(C.ESP_ERR_WIFI_SSID)
	ErrWifiPassword     = Error(C.ESP_ERR_WIFI_PASSWORD)
	ErrWifiTimeout      = Error(C.ESP_ERR_WIFI_TIMEOUT)
	ErrWifiNotConnected = Error(C.ESP_ERR_WIFI_NOT_CONNECT)
)

func errFrom(code C.esp_err_t) error {
	if code == C.ESP_OK {
		return nil
	}
	return Error(code)
}

func intErr(code C.int) error {
	if code == 0 {
		return nil
	}
	return Error(code)
}

type Mode int32

const (
	ModeNull Mode = iota
	ModeStation
	ModeSoftAP
	ModeStationSoftAP
)

type Interface int32

const (
	InterfaceStation Interface = iota
	InterfaceSoftAP
)

type AuthMode int32

const (
	AuthOpen AuthMode = iota
	AuthWEP
	AuthWPA
	AuthWPA2
	AuthWPAWPA2
	AuthWPA2Enterprise
	AuthWPA3
	AuthWPA2WPA3
)

type StationConfig struct {
	SSID     string
	Password string
	BSSID    [6]byte
	UseBSSID bool
	Channel  uint8
}

type APConfig struct {
	SSID          string
	Password      string
	Channel       uint8
	AuthMode      AuthMode
	Hidden        bool
	MaxConnection uint8
}

type ScanResult struct {
	SSID     string
	BSSID    [6]byte
	Channel  uint8
	RSSI     int8
	AuthMode AuthMode
	Pairwise int32
	Group    int32
	Antenna  int32
}

type EventID int32

const (
	EventWifiReady             EventID = C.SYSTEM_EVENT_WIFI_READY
	EventScanDone              EventID = C.SYSTEM_EVENT_SCAN_DONE
	EventStationStart          EventID = C.SYSTEM_EVENT_STA_START
	EventStationStop           EventID = C.SYSTEM_EVENT_STA_STOP
	EventStationConnected      EventID = C.SYSTEM_EVENT_STA_CONNECTED
	EventStationDisconnected   EventID = C.SYSTEM_EVENT_STA_DISCONNECTED
	EventStationAuthModeChange EventID = C.SYSTEM_EVENT_STA_AUTHMODE_CHANGE
	EventStationGotIP          EventID = C.SYSTEM_EVENT_STA_GOT_IP
	EventStationLostIP         EventID = C.SYSTEM_EVENT_STA_LOST_IP
	EventAPStart               EventID = C.SYSTEM_EVENT_AP_START
	EventAPStop                EventID = C.SYSTEM_EVENT_AP_STOP
	EventAPStationConnected    EventID = C.SYSTEM_EVENT_AP_STACONNECTED
	EventAPStationDisconnected EventID = C.SYSTEM_EVENT_AP_STADISCONNECTED
	EventAPProbeRequest        EventID = C.SYSTEM_EVENT_AP_PROBEREQRECVED
)

// Event carries a system event ID and its raw system_event_info_t payload.
type Event struct {
	ID  EventID
	Raw []byte
}

func Init() error {
	var config C.wifi_init_config_t
	C.tinygo_wifi_default_init_config(&config)
	return errFrom(C.esp_wifi_init(&config))
}

func Deinit() error {
	return errFrom(C.esp_wifi_deinit())
}

func SetMode(mode Mode) error {
	return errFrom(C.esp_wifi_set_mode(C.wifi_mode_t(mode)))
}

func Start() error {
	return errFrom(C.esp_wifi_start())
}

// PowerSaveMode selects the Wi-Fi modem sleep mode.
type PowerSaveMode int32

const (
	PowerSaveNone     PowerSaveMode = C.WIFI_PS_NONE
	PowerSaveMinModem PowerSaveMode = C.WIFI_PS_MIN_MODEM
	PowerSaveMaxModem PowerSaveMode = C.WIFI_PS_MAX_MODEM
)

// SetPowerSave configures the Wi-Fi modem sleep mode.
func SetPowerSave(mode PowerSaveMode) error {
	return errFrom(C.esp_wifi_set_ps(C.wifi_ps_type_t(mode)))
}

func Stop() error {
	return errFrom(C.esp_wifi_stop())
}

func Restart() {
	C.esp_restart()
}

func SetStationConfig(config StationConfig) error {
	if len(config.SSID) > 32 {
		return ErrWifiSsid
	}
	if len(config.Password) > 64 {
		return ErrWifiPassword
	}
	var ssid [33]byte
	var password [65]byte
	copy(ssid[:], config.SSID)
	copy(password[:], config.Password)
	var bssid *C.uint8_t
	if config.UseBSSID {
		bssid = (*C.uint8_t)(unsafe.Pointer(&config.BSSID[0]))
	}
	return errFrom(C.tinygo_wifi_set_sta_config(
		(*C.char)(unsafe.Pointer(&ssid[0])), C.uint32_t(len(config.SSID)),
		(*C.char)(unsafe.Pointer(&password[0])), bssid, C.uint8_t(config.Channel)))
}

func SetAPConfig(config APConfig) error {
	if len(config.SSID) > 32 {
		return ErrWifiSsid
	}
	if len(config.Password) > 64 {
		return ErrWifiPassword
	}
	var ssid [33]byte
	var password [65]byte
	copy(ssid[:], config.SSID)
	copy(password[:], config.Password)
	var hidden C.uint8_t
	if config.Hidden {
		hidden = 1
	}
	return errFrom(C.tinygo_wifi_set_ap_config(
		(*C.char)(unsafe.Pointer(&ssid[0])), C.uint32_t(len(config.SSID)),
		(*C.char)(unsafe.Pointer(&password[0])),
		C.uint8_t(config.Channel), C.uint8_t(config.AuthMode),
		hidden, C.uint8_t(config.MaxConnection)))
}

func Connect() error {
	return errFrom(C.esp_wifi_connect())
}

func Disconnect() error {
	return errFrom(C.esp_wifi_disconnect())
}

func GetMAC(ifx Interface) ([6]byte, error) {
	var mac [6]C.uint8_t
	var result [6]byte
	err := errFrom(C.esp_wifi_get_mac(C.wifi_interface_t(ifx), &mac[0]))
	for i := range result {
		result[i] = byte(mac[i])
	}
	return result, err
}

func Scan() ([]ScanResult, error) {
	count := int(C.tinygo_wifi_scan_blocking())
	if count < 0 {
		return nil, Error(-count)
	}
	if count == 0 {
		return nil, nil
	}
	if count > 99 {
		count = 99
	}
	records := make([]C.wifi_ap_record_t, count)
	num := C.uint16_t(count)
	if err := errFrom(C.esp_wifi_scan_get_ap_records(&num, &records[0])); err != nil {
		return nil, err
	}
	result := make([]ScanResult, int(num))
	for i := range result {
		r := &records[i]
		n := len(r.ssid)
		for j, b := range r.ssid {
			if b == 0 {
				n = j
				break
			}
		}
		result[i] = ScanResult{
			SSID:     string(r.ssid[:n]),
			Channel:  uint8(r.primary),
			RSSI:     int8(r.rssi),
			AuthMode: AuthMode(r.authmode),
			Pairwise: int32(r.pairwise_cipher),
			Group:    int32(r.group_cipher),
			Antenna:  int32(r.ant),
		}
		for j := range result[i].BSSID {
			result[i].BSSID[j] = byte(r.bssid[j])
		}
	}
	return result, nil
}

func PollEvent() (Event, bool) {
	var raw [48]byte
	n := int(C.tinygo_wifi_event_pop(unsafe.Pointer(&raw[0]), C.size_t(len(raw))))
	if n < 4 {
		return Event{}, false
	}
	data := append([]byte(nil), raw[:n]...)
	return Event{
		ID:  EventID(int32(binary.LittleEndian.Uint32(data[:4]))),
		Raw: data,
	}, true
}

type RawHandler func(frame []byte)

var (
	rxStationHandler RawHandler
	rxAPHandler      RawHandler
)

// SetRawReceiver installs a handler for received Ethernet frames on ifx.
func SetRawReceiver(ifx Interface, handler RawHandler) error {
	if ifx == InterfaceStation {
		rxStationHandler = handler
	} else {
		rxAPHandler = handler
	}
	var enable C.int
	if handler != nil {
		enable = 1
	}
	return errFrom(C.tinygo_wifi_reg_rxcb(C.wifi_interface_t(ifx), enable))
}

// SendRaw transmits an Ethernet frame on ifx.
func SendRaw(ifx Interface, frame []byte) error {
	if len(frame) == 0 {
		return ErrInvalidArg
	}
	err := intErr(C.tinygo_wifi_tx_raw(C.int32_t(ifx),
		unsafe.Pointer(&frame[0]), C.uint16_t(len(frame))))
	if err == nil {
		C.tinygo_wifi_tx_wait()
	}
	return err
}

func deliverRX(buffer unsafe.Pointer, length uint16, eb unsafe.Pointer, handler RawHandler) {
	if handler != nil && buffer != nil && length != 0 {
		frame := unsafe.Slice((*byte)(buffer), int(length))
		handler(frame)
	}
	C.tinygo_wifi_free_rx(buffer, eb)
}

//export tinygo_wifi_rx_sta
func tinygo_wifi_rx_sta(buffer unsafe.Pointer, length uint16, eb unsafe.Pointer) int32 {
	deliverRX(buffer, length, eb, rxStationHandler)
	return int32(C.ESP_OK)
}

//export tinygo_wifi_rx_ap
func tinygo_wifi_rx_ap(buffer unsafe.Pointer, length uint16, eb unsafe.Pointer) int32 {
	deliverRX(buffer, length, eb, rxAPHandler)
	return int32(C.ESP_OK)
}

func SetPromiscuous(enabled bool) error {
	var value C.int
	if enabled {
		value = 1
	}
	return errFrom(C.tinygo_wifi_set_promiscuous_enabled(value))
}

func Promiscuous() (bool, error) {
	var value C.int
	err := errFrom(C.tinygo_wifi_get_promiscuous_enabled(&value))
	return value != 0, err
}

type PromiscuousHandler func(payload []byte, packetType int32)

var promiscuousHandler PromiscuousHandler

func SetPromiscuousReceiver(handler PromiscuousHandler) error {
	promiscuousHandler = handler
	var enable C.int
	if handler != nil {
		enable = 1
	}
	return errFrom(C.tinygo_wifi_set_promiscuous_rx_enabled(enable))
}

//export tinygo_wifi_promiscuous_rx
func tinygo_wifi_promiscuous_rx(payload unsafe.Pointer, length uint16, packetType int32) {
	handler := promiscuousHandler
	if handler != nil && payload != nil && length != 0 {
		frame := make([]byte, int(length))
		copy(frame, unsafe.Slice((*byte)(payload), int(length)))
		handler(frame, packetType)
	}
}
