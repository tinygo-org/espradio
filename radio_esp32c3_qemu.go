//go:build esp32c3_qemu_target

package espradio

/*
#cgo CFLAGS: -Iblobs/include
#cgo CFLAGS: -Iblobs/include/esp32c3
#cgo CFLAGS: -Iblobs/include/local
#cgo CFLAGS: -DCONFIG_SOC_WIFI_NAN_SUPPORT=0
#cgo CFLAGS: -DESPRADIO_PHY_PATCH_ROMFUNCS=0

#include <stddef.h>
#include <stdint.h>
void espradio_arena_add(uint8_t *base, size_t cap);
void *espradio_arena_alloc(size_t size);
void espradio_arena_free(void *p);
*/
import "C"

import (
	"errors"
	"runtime/interrupt"
	"unsafe"
)

// ticksPerSecond matches the real ESP32-C3 value used to convert timer ticks.
const ticksPerSecond = 16_000_000

// wifiCPUInterrupt is the CPU interrupt number for WiFi MAC (matches real C3).
const wifiCPUInterrupt = 1

// arenaPoolSize matches the real C3 value.
const arenaPoolSize = 32 * 1024

// arenaExtraSize is what each radio after the first adds to the arena.
const arenaExtraSize = 0

// rxRingSize matches the real C3 value.
const rxRingSize = 8

// initHardware is a no-op for QEMU: no modem power / clock hardware present.
func initHardware() error { return nil }

// wifiISRHandler is a no-op for QEMU: no real WiFi interrupts.
func wifiISRHandler(interrupt.Interrupt) {}

// enableWiFiISR is a no-op for QEMU: no PLIC or interrupt matrix to program.
func enableWiFiISR() {}

// QEMU has no BT controller.
func bleInit() error { return errors.New("espradio: BLE not supported on QEMU") }

func (t VHCITransport) write(buf []byte) (int, error) { return 0, nil }

// Test files cannot use cgo, so the arena tests call these.

func arenaAddForTest(b []byte) {
	C.espradio_arena_add((*C.uint8_t)(unsafe.Pointer(&b[0])), C.size_t(len(b)))
}

func arenaAllocForTest(size int) unsafe.Pointer { return C.espradio_arena_alloc(C.size_t(size)) }

func arenaFreeForTest(p unsafe.Pointer) { C.espradio_arena_free(p) }
