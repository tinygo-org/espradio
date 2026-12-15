//go:build esp32c3 || esp32s3 || esp32c6 || esp32c5

package hwcrypto

import (
	"device/esp"
	"runtime/volatile"
	"unsafe"
)

// Register offsets from ESP-IDF components/soc/esp32c3/include/soc/hwcrypto_reg.h,
// the same on the ESP32-S3, ESP32-C6 and ESP32-C5.
var (
	aesKey  = (*[8]volatile.Register32)(unsafe.Add(unsafe.Pointer(esp.AES), 0x00))
	aesIn   = (*[4]volatile.Register32)(unsafe.Add(unsafe.Pointer(esp.AES), 0x20))
	aesOut  = (*[4]volatile.Register32)(unsafe.Add(unsafe.Pointer(esp.AES), 0x30))
	aesMode = &esp.AES.MODE
)

func (a *hwAES) begin() {
	lock()
	enable()
	esp.AES.DMA_ENABLE.Set(0)
	aesMode.Set(a.mode)
	for i := 0; i < a.n; i++ {
		aesKey[i].Set(a.key[i])
	}
}

func (a *hwAES) encrypt(dst, src *[16]byte) {
	for i := range 4 {
		aesIn[i].Set(le32(src[i*4:]))
	}
	esp.AES.TRIGGER.Set(1)
	for esp.AES.STATE.Get() != 0 {
	}
	for i := range 4 {
		putLE32(dst[i*4:], aesOut[i].Get())
	}
}
