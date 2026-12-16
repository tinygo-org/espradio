//go:build esp32c3 || esp32s3 || esp32c6 || esp32c5

package hwcrypto

import "device/esp"

func (a *hwAES) begin() {
	lock()
	enable()
	esp.AES.DMA_ENABLE.Set(0)
	esp.AES.MODE.Set(a.mode)
	for i := 0; i < a.n; i++ {
		esp.AES.KEY[i].Set(a.key[i])
	}
}

func (a *hwAES) encrypt(dst, src *[16]byte) {
	for i := range 4 {
		esp.AES.TEXT_IN[i].Set(le32(src[i*4:]))
	}
	esp.AES.TRIGGER.Set(1)
	for esp.AES.STATE.Get() != 0 {
	}
	for i := range 4 {
		putLE32(dst[i*4:], esp.AES.TEXT_OUT[i].Get())
	}
}
