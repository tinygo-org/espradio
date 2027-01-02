//go:build (esp32c3 || esp32c3_qemu_target || esp32c6 || esp32c5 || esp32s3 || esp32) && !scheduler.cores

package espradio

func pinCore0() {}

func unpinCore0() {}

func onCore0Direct() bool { return true }

func onCore0(fn func()) { fn() }
