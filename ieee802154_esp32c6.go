//go:build esp32c6

package espradio

import (
	"device/esp"

	"tinygo.org/x/espradio/esp32c6"
)

func ieee802154EnableClocks() {
	esp32c6.EnableIEEE802154Clocks()
}

// ieee802154BaseMAC reads the factory MAC as espradio_hal_read_mac_go does.
func ieee802154BaseMAC() [6]byte {
	w0 := esp.EFUSE.GetRD_MAC_SPI_SYS_0()
	w1 := esp.EFUSE.GetRD_MAC_SPI_SYS_1_MAC_1()
	return [6]byte{byte(w1 >> 8), byte(w1), byte(w0 >> 24), byte(w0 >> 16), byte(w0 >> 8), byte(w0)}
}
