//go:build !esp32c6 && !esp32c5

package espradio

import "time"

func ieee802154Enable(cfg *IEEE802154Config) error { return ErrIEEE802154Unsupported }

func ieee802154BaseMAC() [6]byte { return [6]byte{} }

func ieee802154Transmit(frame []byte, cca bool) error { return ErrIEEE802154Unsupported }

func ieee802154AckFramePending() bool { return false }

func ieee802154Receive(buf []byte, timeout time.Duration) (IEEE802154RxInfo, error) {
	return IEEE802154RxInfo{}, ErrIEEE802154Unsupported
}

func ieee802154Buffered() int { return 0 }

func ieee802154Config() IEEE802154Config { return IEEE802154Config{} }

func ieee802154SetConfig(c IEEE802154Config) {}

func ieee802154Channel() uint8 { return 0 }

func ieee802154EnergyDetect(d time.Duration) (int8, error) {
	return 0, ErrIEEE802154Unsupported
}
