// This example receives every IEEE 802.15.4 frame on one channel and prints it.
// It runs on the ESP32-C6 and ESP32-C5.
//
// tinygo flash -target xiao-esp32c6 -monitor -ldflags="-X main.channel=15" ./examples/ieee802154-sniff
package main

import (
	"strconv"
	"time"

	"tinygo.org/x/espradio"
)

var channel = "11"

func main() {
	time.Sleep(time.Second)

	ch, err := strconv.Atoi(channel)
	if err != nil {
		println("bad channel:", channel)
		return
	}

	println("enabling IEEE 802.15.4 on channel", ch)
	radio, err := espradio.EnableIEEE802154(espradio.IEEE802154Config{
		Channel:     uint8(ch),
		Promiscuous: true,
	})
	if err != nil {
		println("could not enable radio:", err.Error())
		return
	}

	var buf [espradio.IEEE802154MaxPSDU]byte
	for {
		info, err := radio.Receive(buf[:], 0)
		if err != nil {
			println("receive:", err.Error())
			continue
		}
		n := info.Length
		if n > len(buf) {
			n = len(buf)
		}
		print("ch ", info.Channel, " rssi ", info.RSSI, " lqi ", info.LQI, " len ", info.Length, " ")
		printHex(buf[:n])
	}
}

func printHex(b []byte) {
	const digits = "0123456789abcdef"
	var line [2 * espradio.IEEE802154MaxPSDU]byte
	for i, c := range b {
		line[2*i] = digits[c>>4]
		line[2*i+1] = digits[c&0xf]
	}
	println(string(line[:2*len(b)]))
}
