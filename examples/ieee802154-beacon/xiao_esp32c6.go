//go:build xiao_esp32c6

package main

import "machine"

// The XIAO-ESP32C6 RF switch turns on with GPIO3 low, GPIO14 low selects the
// built-in antenna. See the Seeed Studio XIAO ESP32C6 wiki.
func init() {
	for _, p := range []machine.Pin{machine.GPIO3, machine.GPIO14} {
		p.Configure(machine.PinConfig{Mode: machine.PinOutput})
		p.Low()
	}
}
