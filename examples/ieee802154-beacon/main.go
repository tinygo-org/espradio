// This example sends a beacon request on each IEEE 802.15.4 channel and prints
// the beacons that come back. It runs on the ESP32-C6 and ESP32-C5.
//
// tinygo flash -target xiao-esp32c6 -monitor ./examples/ieee802154-beacon
package main

import (
	"time"

	"tinygo.org/x/espradio"
)

func main() {
	time.Sleep(time.Second)

	radio, err := espradio.EnableIEEE802154(espradio.IEEE802154Config{
		PANID:       0xffff,
		ShortAddr:   0xffff,
		Promiscuous: true,
	})
	if err != nil {
		println("could not enable radio:", err.Error())
		return
	}
	print("extended address ")
	printHex64(espradio.IEEE802154ExtAddr())
	println()

	var seq uint8
	var buf [espradio.IEEE802154MaxPSDU]byte
	for {
		for ch := uint8(11); ch <= 26; ch++ {
			if err := radio.SetChannel(ch); err != nil {
				println("set channel:", err.Error())
				return
			}

			// MAC command frame to the broadcast PAN and address with no source
			// address, IEEE 802.15.4-2020 section 7.5.8.
			seq++
			req := []byte{0x03, 0x08, seq, 0xff, 0xff, 0xff, 0xff, 0x07}
			if err := radio.Transmit(req, true); err != nil {
				println("ch", ch, "transmit:", err.Error())
				continue
			}

			deadline := time.Now().Add(250 * time.Millisecond)
			for {
				left := time.Until(deadline)
				if left <= 0 {
					break
				}
				info, err := radio.Receive(buf[:], left)
				if err != nil {
					break
				}
				if info.Length <= len(buf) {
					printBeacon(ch, info, buf[:info.Length])
				}
			}
		}
		println("scan done")
		time.Sleep(5 * time.Second)
	}
}

// printBeacon decodes a beacon frame, IEEE 802.15.4-2020 section 7.3.1.
func printBeacon(ch uint8, info espradio.IEEE802154RxInfo, f []byte) {
	if len(f) < 3 || f[0]&0x07 != 0 {
		return
	}
	srcMode := f[1] >> 6
	i := 3
	if len(f) < i+2 {
		return
	}
	pan := uint16(f[i]) | uint16(f[i+1])<<8
	i += 2

	print("beacon ch ", ch, " rssi ", info.RSSI, " pan 0x")
	printHex16(pan)
	switch srcMode {
	case 2:
		if len(f) < i+2 {
			return
		}
		print(" short 0x")
		printHex16(uint16(f[i]) | uint16(f[i+1])<<8)
		i += 2
	case 3:
		if len(f) < i+8 {
			return
		}
		var a uint64
		for j := 7; j >= 0; j-- {
			a = a<<8 | uint64(f[i+j])
		}
		print(" ext 0x")
		printHex64(a)
		i += 8
	}

	// Superframe spec, GTS spec and pending address spec.
	if len(f) < i+4 {
		println()
		return
	}
	permitJoin := f[i+1]&0x80 != 0
	i += 2
	gts := int(f[i] & 0x07)
	i++
	if gts > 0 {
		i += 1 + 3*gts
	}
	if len(f) <= i {
		println()
		return
	}
	pend := f[i]
	i += 1 + 2*int(pend&0x07) + 8*int((pend>>4)&0x07)
	print(" permit join ", permitJoin)

	// Zigbee beacon payload, Zigbee spec 05-3474 section 3.6.7.
	if len(f) > i+2 && f[i] == 0 {
		print(" zigbee stack profile ", f[i+1]&0x0f, " router capacity ", f[i+2]&0x04 != 0,
			" end device capacity ", f[i+2]&0x80 != 0)
	}
	println()
}

func printHex16(v uint16) {
	printHex64Width(uint64(v), 4)
}

func printHex64(v uint64) {
	printHex64Width(v, 16)
}

func printHex64Width(v uint64, width int) {
	const digits = "0123456789abcdef"
	var b [16]byte
	for i := width - 1; i >= 0; i-- {
		b[i] = digits[v&0xf]
		v >>= 4
	}
	print(string(b[:width]))
}
