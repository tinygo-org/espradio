//go:build esp32c3 || esp32c3_qemu_target || esp32c6 || esp32c5 || esp32s3 || esp32

package espradio

import "time"

var isrKick chan struct{}

var schedTicker *time.Ticker

func initKick() {
	isrKick = make(chan struct{}, 1)
	schedTicker = time.NewTicker(schedTickerMs * time.Millisecond)
}

func kickSched() {
	select {
	case isrKick <- struct{}{}:
	default:
	}
}

// waitSchedKick waits for a kick or for one scheduler tick.
func waitSchedKick() {
	select {
	case <-schedTicker.C:
	case <-isrKick:
	}
}
