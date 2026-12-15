//go:build esp32c5

package hwcrypto

import "device/esp"

var enabled bool

// enable turns on the AES and SHA clocks. The DS, HMAC and ECDSA resets also hold
// AES and SHA in reset, ESP-IDF components/hal/esp32c5/include/hal/aes_ll.h and sha_ll.h.
func enable() {
	if enabled {
		return
	}
	esp.PCR.AES_CONF.SetBits(esp.PCR_AES_CONF_AES_CLK_EN)
	esp.PCR.SHA_CONF.SetBits(esp.PCR_SHA_CONF_SHA_CLK_EN)
	esp.PCR.DS_CONF.ClearBits(esp.PCR_DS_CONF_DS_RST_EN)
	esp.PCR.HMAC_CONF.ClearBits(esp.PCR_HMAC_CONF_HMAC_RST_EN)
	esp.PCR.ECDSA_CONF.ClearBits(esp.PCR_ECDSA_CONF_ECDSA_RST_EN)
	esp.PCR.AES_CONF.ClearBits(esp.PCR_AES_CONF_AES_RST_EN)
	esp.PCR.SHA_CONF.ClearBits(esp.PCR_SHA_CONF_SHA_RST_EN)
	enabled = true
}
