//go:build esp8266 && espradio

package esp_supplicant

/*
#cgo CFLAGS: -fno-short-enums
#cgo CFLAGS: -D__ets__
#cgo CFLAGS: -DESP_PLATFORM
#cgo CFLAGS: -DESP_SUPPLICANT
#cgo CFLAGS: -DIEEE8021X_EAPOL
#cgo CFLAGS: -DCONFIG_IDF_TARGET_ESP8266
#cgo CFLAGS: -DCONFIG_SHA256
#cgo CFLAGS: -DCONFIG_IEEE80211W
#cgo CFLAGS: -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable
#cgo CFLAGS: -I..
#cgo CFLAGS: -I../../include
#cgo CFLAGS: -I../../include/esp_supplicant
#cgo CFLAGS: -I../../port/include
#cgo CFLAGS: -I../../../include
*/
import "C"
