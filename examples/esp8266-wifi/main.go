package main

import (
	"fmt"
	"time"

	esp8266 "tinygo.org/x/espradio/esp8266"
)

func check(name string, err error) bool {
	if err != nil {
		println(name, "failed:", err.Error())
		return false
	}
	return true
}

func main() {
	println("esp8266 wifi poc start")
	if !check("init", esp8266.Init()) {
		return
	}
	defer esp8266.Deinit()
	println("init ok")

	if !check("mode sta", esp8266.SetMode(esp8266.ModeStation)) {
		return
	}
	if !check("start sta", esp8266.Start()) {
		return
	}
	if mac, err := esp8266.GetMAC(esp8266.InterfaceStation); check("get mac", err) {
		fmt.Printf("sta mac %02x:%02x:%02x:%02x:%02x:%02x\n",
			mac[0], mac[1], mac[2], mac[3], mac[4], mac[5])
	}

	aps, err := esp8266.Scan()
	if check("scan", err) {
		println("scan result count:", len(aps))
		for i, ap := range aps {
			if i >= 8 {
				break
			}
			println("ap:", ap.SSID, "rssi:", int32(ap.RSSI), "channel:", uint32(ap.Channel))
		}
	}

	esp8266.Stop()
	if !check("mode ap", esp8266.SetMode(esp8266.ModeSoftAP)) {
		return
	}
	if !check("ap config", esp8266.SetAPConfig(esp8266.APConfig{
		SSID:          "tinygo-test",
		Password:      "12345678",
		Channel:       1,
		AuthMode:      esp8266.AuthWPA2,
		MaxConnection: 4,
	})) {
		return
	}
	if !check("start ap", esp8266.Start()) {
		return
	}
	println("softap started")
	for i := 0; i < 20; i++ {
		time.Sleep(100 * time.Millisecond)
		for {
			ev, ok := esp8266.PollEvent()
			if !ok {
				break
			}
			println("event:", int32(ev.ID))
		}
	}
	esp8266.Stop()
	println("esp8266 wifi poc done")
}
