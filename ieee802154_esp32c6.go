//go:build esp32c6

package espradio

/*
#include <stdint.h>
void espradio_ieee802154_phy_init(void);
void espradio_ieee802154_route_interrupt(void);
void espradio_ieee802154_txrx_pti(int active);
void espradio_ieee802154_coex_break_notify(void);
*/
import "C"

import (
	"device/esp"
	"runtime"
	"runtime/interrupt"
	"runtime/volatile"
	"sync"
	"time"
	"unsafe"

	"tinygo.org/x/espradio/esp32c6"
)

// The driver is a port of esp-hal esp-radio/src/ieee802154/raw.rs and hal.rs,
// which follow ESP-IDF components/ieee802154/driver/esp_ieee802154_dev.c.

// Must match ZB_CPU_INT in ieee802154_esp32c6.c.
const ieee802154CPUInterrupt = 29

const (
	zbEvTxDone     = 1 << 0
	zbEvRxDone     = 1 << 1
	zbEvAckTxDone  = 1 << 2
	zbEvAckRxDone  = 1 << 3
	zbEvRxAbort    = 1 << 4
	zbEvTxAbort    = 1 << 5
	zbEvEdDone     = 1 << 6
	zbEvTimer0     = 1 << 8
	zbEvTimer1     = 1 << 9
	zbEvTxSfdDone  = 1 << 11
	zbEvRxSfdDone  = 1 << 12
	zbEvMask       = 0x1fff
	zbRxAbortAll   = 0x03ffffff
	zbAckTimeoutUs = 200_000
)

const (
	zbCmdTxStart     = 0x41
	zbCmdRxStart     = 0x42
	zbCmdCcaTxStart  = 0x43
	zbCmdEdStart     = 0x44
	zbCmdStop        = 0x45
	zbCmdTimer0Start = 0x4c
	zbCmdTimer0Stop  = 0x4d
)

// Abort reason codes from the RX_STATUS and TX_STATUS registers.
const (
	zbRxStop          = 1
	zbRxTxAckTimeout  = 16
	zbRxTxAckStop     = 17
	zbRxTxAckCoex     = 18
	zbRxEnhackSecErr  = 19
	zbRxEdAbort       = 24
	zbRxEdStop        = 25
	zbRxEdCoexReject  = 26
	zbTxRxAckStop     = 1
	zbTxRxAckTimeout  = 16
	zbTxStop          = 17
	zbTxCoexBreak     = 18
	zbTxSecurityError = 19
	zbTxCcaFailed     = 24
	zbTxCcaBusy       = 25
)

const (
	zbStIdle = iota
	zbStRx
	zbStTx
	zbStTxAck
	zbStRxAck
	zbStEd
)

const (
	zbTxIdle = iota
	zbTxBusy
	zbTxDone
	zbTxNoAck
	zbTxChannelBusy
	zbTxFailed
)

const (
	zbFrameAR       = 0x20
	zbFramePending  = 0x10
	zbFrameVersion  = 0x30
	zbFrameVersion1 = 0x10
)

const ieee802154RxSlots = 8

// The DMA needs word aligned buffers with the length byte first.
type ieee802154Buf struct {
	_ [0]uint32
	b [1 + IEEE802154MaxPSDU]byte
}

func (b *ieee802154Buf) addr() uint32 {
	return uint32(uintptr(unsafe.Pointer(&b.b[0])))
}

var (
	zbRx       [ieee802154RxSlots]ieee802154Buf
	zbRxChan   [ieee802154RxSlots]uint8
	zbRxHead   uint32 // written by the ISR
	zbRxTail   uint32 // written by Go
	zbRxTarget int32  // ring slot the DMA writes into, or -1 for zbScratch
	zbRxStaged bool
	zbAck      ieee802154Buf
	zbScratch  ieee802154Buf
	zbTx       ieee802154Buf

	zbState      uint8
	zbPendingTx  bool
	zbPendingCCA bool
	zbTxStatus   uint32
	zbAckPending bool
	zbEdStatus   uint32
	zbEdResult   int8

	zbCfg     IEEE802154Config
	zbEnabled bool
	zbOpMu    sync.Mutex
)

func ieee802154Enable(cfg *IEEE802154Config) error {
	mask := interrupt.Disable()
	if zbEnabled {
		zbCfg = *cfg
		zbRestartRx()
		interrupt.Restore(mask)
		return nil
	}
	interrupt.Restore(mask)

	if err := initHardware(); err != nil {
		return err
	}
	if arenaPool == nil {
		arenaPool = makeArenaPool(arenaPoolSize)
		C.espradio_arena_init((*C.uint8_t)(unsafe.Pointer(&arenaPool[0])), C.size_t(len(arenaPool)))
	}
	if !schedStarted {
		startSchedTicker()
	}

	esp32c6.EnableIEEE802154Clocks()
	C.espradio_ieee802154_phy_init()

	zbCfg = *cfg
	zbRxTarget = -1
	zbPibUpdate()
	r := esp.IEEE802154
	r.EVENT_EN.Set(zbEvMask &^ (zbEvTimer0 | zbEvTimer1))
	r.TX_ABORT_INTERRUPT_CONTROL.SetBits(zbAbortBit(zbTxRxAckTimeout) | zbAbortBit(zbTxCoexBreak) |
		zbAbortBit(zbTxSecurityError) | zbAbortBit(zbTxCcaFailed) | zbAbortBit(zbTxCcaBusy))
	zbRestoreRxAbort()
	r.SetED_SCAN_CFG_ED_SAMPLE_MODE(1)
	r.SetRXON_DELAY(50)

	interrupt.New(ieee802154CPUInterrupt, zbISR).Enable()
	C.espradio_ieee802154_route_interrupt()

	mask = interrupt.Disable()
	zbEnabled = true
	zbState = zbStIdle
	zbStopCurrent()
	zbEnableRx()
	interrupt.Restore(mask)
	return nil
}

// ieee802154BaseMAC reads the factory MAC as espradio_hal_read_mac_go does.
func ieee802154BaseMAC() [6]byte {
	w0 := esp.EFUSE.GetRD_MAC_SPI_SYS_0()
	w1 := esp.EFUSE.GetRD_MAC_SPI_SYS_1_MAC_1()
	return [6]byte{byte(w1 >> 8), byte(w1), byte(w0 >> 24), byte(w0 >> 16), byte(w0 >> 8), byte(w0)}
}

func ieee802154Transmit(frame []byte, cca bool) error {
	if !zbEnabled {
		return ErrIEEE802154NotEnabled
	}
	zbOpMu.Lock()
	defer zbOpMu.Unlock()

	mask := interrupt.Disable()
	zbTx.b[0] = byte(len(frame) + IEEE802154FCSLength)
	copy(zbTx.b[1:], frame)
	volatile.StoreUint32(&zbTxStatus, zbTxBusy)
	// Do not cut off a frame being received or an ACK being sent.
	if zbState == zbStTxAck || (zbState == zbStRx && zbRxInProgress()) {
		zbPendingTx = true
		zbPendingCCA = cca
		esp.IEEE802154.RX_ABORT_INTR_CTRL.SetBits(zbRxAbortAll)
	} else {
		zbPendingTx = false
		zbTransmitInternal(cca)
	}
	interrupt.Restore(mask)

	deadline := time.Now().Add(zbAckTimeoutUs*time.Microsecond + 100*time.Millisecond)
	for {
		switch volatile.LoadUint32(&zbTxStatus) {
		case zbTxDone:
			return nil
		case zbTxNoAck:
			return ErrIEEE802154NoAck
		case zbTxChannelBusy:
			return ErrIEEE802154ChannelBusy
		case zbTxFailed:
			return ErrIEEE802154TxFailed
		}
		if time.Now().After(deadline) {
			mask := interrupt.Disable()
			zbPendingTx = false
			zbStopCurrent()
			zbNextOp()
			interrupt.Restore(mask)
			return ErrIEEE802154Timeout
		}
		runtime.Gosched()
	}
}

func ieee802154AckFramePending() bool {
	return zbAckPending
}

func ieee802154Receive(buf []byte, timeout time.Duration) (IEEE802154RxInfo, error) {
	if !zbEnabled {
		return IEEE802154RxInfo{}, ErrIEEE802154NotEnabled
	}
	start := time.Now()
	for {
		tail := zbRxTail
		if tail != volatile.LoadUint32(&zbRxHead) {
			b := &zbRx[tail].b
			l := int(b[0])
			info := IEEE802154RxInfo{Channel: zbRxChan[tail]}
			if l >= IEEE802154FCSLength && l <= IEEE802154MaxPSDU {
				// The radio stores the RSSI in place of the first FCS byte.
				info.Length = l - IEEE802154FCSLength
				info.RSSI = int8(b[l-1])
				info.LQI = zbRSSIToLQI(info.RSSI)
				copy(buf, b[1:1+info.Length])
			}
			volatile.StoreUint32(&zbRxTail, (tail+1)%ieee802154RxSlots)
			if info.Length > 0 {
				return info, nil
			}
			continue
		}
		if timeout > 0 && time.Since(start) >= timeout {
			return IEEE802154RxInfo{}, ErrIEEE802154Timeout
		}
		runtime.Gosched()
	}
}

func ieee802154Buffered() int {
	head := volatile.LoadUint32(&zbRxHead)
	return int((head + ieee802154RxSlots - zbRxTail) % ieee802154RxSlots)
}

func ieee802154Config() IEEE802154Config {
	return zbCfg
}

func ieee802154SetConfig(c IEEE802154Config) {
	mask := interrupt.Disable()
	zbCfg = c
	if zbEnabled {
		zbRestartRx()
	}
	interrupt.Restore(mask)
}

func ieee802154Channel() uint8 {
	return zbCfg.Channel
}

func ieee802154EnergyDetect(d time.Duration) (int8, error) {
	if !zbEnabled {
		return 0, ErrIEEE802154NotEnabled
	}
	zbOpMu.Lock()
	defer zbOpMu.Unlock()

	// The duration counts symbol periods of 16 us, IEEE 802.15.4-2020 section 12.2.
	symbols := uint32(d / (16 * time.Microsecond))
	if symbols == 0 {
		symbols = 1
	}
	mask := interrupt.Disable()
	zbStopCurrent()
	volatile.StoreUint32(&zbEdStatus, zbTxBusy)
	esp.IEEE802154.SetED_SCAN_DURATION(symbols)
	zbSetCmd(zbCmdEdStart)
	zbState = zbStEd
	interrupt.Restore(mask)

	deadline := time.Now().Add(d + 50*time.Millisecond)
	for {
		switch volatile.LoadUint32(&zbEdStatus) {
		case zbTxDone:
			return zbEdResult, nil
		case zbTxFailed:
			return 0, ErrIEEE802154ChannelBusy
		}
		if time.Now().After(deadline) {
			mask := interrupt.Disable()
			zbStopCurrent()
			zbNextOp()
			interrupt.Restore(mask)
			return 0, ErrIEEE802154Timeout
		}
		runtime.Gosched()
	}
}

// The functions below run in the ISR or with interrupts disabled.

func zbISR(interrupt.Interrupt) {
	r := esp.IEEE802154
	ev := zbEvents()
	rxReason := r.GetRX_STATUS_RX_ABORT_STATUS()
	txReason := r.GetTX_STATUS_TX_ABORT_STATUS()
	zbClearEvents(ev)

	next := false
	if ev&zbEvRxAbort != 0 && zbRxAbortRxPhase(rxReason) {
		next = true
	}
	if ev&zbEvTxDone != 0 && zbTxDoneEvent() {
		next = true
	}
	if ev&zbEvRxDone != 0 && zbRxDoneEvent() {
		next = true
	}
	if ev&zbEvAckTxDone != 0 {
		zbCommitStaged()
		next = true
	}
	if ev&zbEvAckRxDone != 0 {
		zbTimer0Stop()
		zbCaptureAck()
		zbTxFinish(zbTxDone)
		next = true
	}
	if ev&zbEvRxAbort != 0 && zbRxAbortTxAckPhase(rxReason) {
		next = true
	}
	if ev&zbEvTxAbort != 0 && zbTxAbortEvent(txReason) {
		next = true
	}
	if ev&zbEvTimer0 != 0 {
		zbTimer0Stop()
		zbTxFinish(zbTxNoAck)
		next = true
	}
	if ev&zbEvEdDone != 0 && zbState == zbStEd {
		zbEdResult = int8(r.GetED_SCAN_CFG_ED_RSS())
		volatile.StoreUint32(&zbEdStatus, zbTxDone)
		next = true
	}
	if next {
		zbNextOp()
	}
}

func zbTxDoneEvent() bool {
	zbEventEnd()
	if zbState != zbStTx {
		return false
	}
	if zbTx.b[1]&zbFrameAR != 0 && zbRxAutoAck() {
		zbState = zbStRxAck
		esp.IEEE802154.EVENT_EN.SetBits(zbEvTimer0)
		esp.IEEE802154.TIME[0].THRESHOLD.Set(zbAckTimeoutUs)
		zbSetCmd(zbCmdTimer0Start)
		return false
	}
	zbTxFinish(zbTxDone)
	return true
}

func zbRxDoneEvent() bool {
	zbEventEnd()
	b := zbRxBuf()
	if b[1]&zbFrameAR != 0 && b[2]&zbFrameVersion <= zbFrameVersion1 &&
		esp.IEEE802154.CTRL_CFG.HasBits(esp.IEEE802154_CTRL_CFG_HW_AUTO_ACK_TX_EN) {
		// Hold the frame back until its ACK is sent, as in esp-hal.
		esp.IEEE802154.SetACK_FRAME_PENDING_EN(1)
		zbCommitStaged()
		zbRxStaged = true
		zbState = zbStTxAck
		return false
	}
	zbCommitRx()
	return true
}

func zbRxAbortRxPhase(reason uint32) bool {
	zbEventEnd()
	switch reason {
	case zbRxStop, zbRxTxAckStop, zbRxEdStop, zbRxTxAckTimeout, zbRxTxAckCoex, zbRxEnhackSecErr:
		return false
	case zbRxEdAbort, zbRxEdCoexReject:
		volatile.StoreUint32(&zbEdStatus, zbTxFailed)
		return true
	}
	return true
}

func zbRxAbortTxAckPhase(reason uint32) bool {
	zbEventEnd()
	switch reason {
	case zbRxTxAckTimeout, zbRxTxAckCoex, zbRxEnhackSecErr:
		zbCommitStaged()
		return true
	}
	return false
}

func zbTxAbortEvent(reason uint32) bool {
	zbEventEnd()
	switch reason {
	case zbTxRxAckStop, zbTxStop:
		return false
	case zbTxRxAckTimeout:
		zbTimer0Stop()
		zbTxFinish(zbTxNoAck)
	case zbTxCoexBreak:
		C.espradio_ieee802154_coex_break_notify()
		zbTxFinish(zbTxFailed)
	case zbTxSecurityError:
		zbTxFinish(zbTxFailed)
	case zbTxCcaFailed, zbTxCcaBusy:
		zbTxFinish(zbTxChannelBusy)
	default:
		if reason >= 2 && reason <= 9 {
			// A broken or missing ACK.
			zbTxFinish(zbTxNoAck)
			return true
		}
		return false
	}
	return true
}

func zbNextOp() {
	zbState = zbStIdle
	if zbPendingTx {
		zbPendingTx = false
		zbRestoreRxAbort()
		zbTransmitInternal(zbPendingCCA)
		return
	}
	zbEnableRx()
}

func zbTransmitInternal(cca bool) {
	zbStopCurrent()
	zbPibUpdate()
	zbAckPending = false
	esp.IEEE802154.SetTXDMA_ADDR(zbTx.addr())
	if zbTx.b[1]&zbFrameAR != 0 {
		esp.IEEE802154.SetRXDMA_ADDR(zbAck.addr())
	}
	C.espradio_ieee802154_txrx_pti(1)
	if cca {
		zbSetCmd(zbCmdCcaTxStart)
	} else {
		zbSetCmd(zbCmdTxStart)
	}
	zbState = zbStTx
}

func zbEnableRx() {
	zbPibUpdate()
	head := volatile.LoadUint32(&zbRxHead)
	if (head+1)%ieee802154RxSlots == volatile.LoadUint32(&zbRxTail) {
		zbRxTarget = -1
		esp.IEEE802154.SetRXDMA_ADDR(zbScratch.addr())
	} else {
		zbRxTarget = int32(head)
		esp.IEEE802154.SetRXDMA_ADDR(zbRx[head].addr())
	}
	C.espradio_ieee802154_txrx_pti(1)
	zbSetCmd(zbCmdRxStart)
	zbState = zbStRx
}

// zbRestartRx applies a new config while listening.
func zbRestartRx() {
	if zbState == zbStRx {
		zbStopCurrent()
		zbEnableRx()
	}
}

func zbStopCurrent() {
	zbEventEnd()
	switch zbState {
	case zbStIdle:
		zbSetCmd(zbCmdStop)
	case zbStRx:
		zbSetCmd(zbCmdStop)
		if zbEvents()&zbEvRxDone != 0 {
			zbCommitRx()
		}
		zbClearEvents(zbEvRxDone | zbEvRxAbort | zbEvRxSfdDone)
	case zbStTxAck:
		zbSetCmd(zbCmdStop)
		zbCommitStaged()
		zbClearEvents(zbEvAckTxDone | zbEvRxAbort | zbEvTxSfdDone)
	case zbStTx:
		zbSetCmd(zbCmdStop)
		if zbEvents()&zbEvTxDone != 0 && (zbTx.b[1]&zbFrameAR == 0 || !zbRxAutoAck()) {
			zbTxFinish(zbTxDone)
		} else {
			zbTxFinish(zbTxFailed)
		}
		zbClearEvents(zbEvTxDone | zbEvTxAbort | zbEvTxSfdDone)
	case zbStRxAck:
		zbSetCmd(zbCmdStop)
		zbTimer0Stop()
		if zbEvents()&zbEvAckRxDone != 0 {
			zbCaptureAck()
			zbTxFinish(zbTxDone)
		} else {
			zbTxFinish(zbTxNoAck)
		}
		zbClearEvents(zbEvAckRxDone | zbEvRxSfdDone | zbEvTxAbort)
	case zbStEd:
		zbSetCmd(zbCmdStop)
		zbClearEvents(zbEvEdDone | zbEvRxAbort)
	}
}

func zbRxBuf() *[1 + IEEE802154MaxPSDU]byte {
	if zbRxTarget < 0 {
		return &zbScratch.b
	}
	return &zbRx[zbRxTarget].b
}

func zbCommitRx() {
	if zbRxTarget < 0 {
		return
	}
	zbRxChan[zbRxTarget] = zbCurrentChannel()
	volatile.StoreUint32(&zbRxHead, (uint32(zbRxTarget)+1)%ieee802154RxSlots)
	zbRxTarget = -1
	kickSched()
}

func zbCommitStaged() {
	if zbRxStaged {
		zbRxStaged = false
		zbCommitRx()
	}
}

func zbCaptureAck() {
	zbAckPending = zbAck.b[1]&zbFramePending != 0
}

func zbTxFinish(status uint32) {
	if volatile.LoadUint32(&zbTxStatus) == zbTxBusy {
		volatile.StoreUint32(&zbTxStatus, status)
		kickSched()
	}
}

func zbRestoreRxAbort() {
	r := esp.IEEE802154
	r.RX_ABORT_INTR_CTRL.ClearBits(zbRxAbortAll)
	r.RX_ABORT_INTR_CTRL.SetBits(zbAbortBit(zbRxTxAckTimeout) | zbAbortBit(zbRxTxAckCoex))
	zbClearEvents(zbEvRxAbort)
}

func zbPibUpdate() {
	r := esp.IEEE802154
	c := &zbCfg
	r.SetCHANNEL_HOP(uint32(c.Channel-11)*5 + 3)
	r.SetTX_POWER(zbTxPowerIndex(c.TxPower))

	// Use interface 0 only. MAC_INF0_ENABLE is bit 28 in the ESP-IDF
	// soc/esp32c6/include/soc/ieee802154_struct.h conf register.
	r.CTRL_CFG.ClearBits(0xf << 28)
	r.CTRL_CFG.SetBits(1 << 28)
	inf := &r.INF[0]
	inf.SHORT_ADDR.Set(uint32(c.ShortAddr))
	inf.PAN_ID.Set(uint32(c.PANID))
	inf.EXTEND_ADDR0.Set(uint32(c.ExtAddr))
	inf.EXTEND_ADDR1.Set(uint32(c.ExtAddr >> 32))

	// CCA mode 1 is energy detect only, as in esp-hal pib.rs.
	r.SetED_SCAN_CFG_CCA_MODE(1)
	r.SetED_SCAN_CFG_CCA_ED_THRESHOLD(uint32(uint8(c.CCAThreshold)))

	r.SetCTRL_CFG_HW_AUTO_ACK_TX_EN(zbBit(!c.Promiscuous))
	r.SetCTRL_CFG_HW_AUTO_ACK_RX_EN(1)
	r.SetCTRL_CFG_HW_ENHANCE_ACK_TX_EN(0)
	r.SetCTRL_CFG_PAN_COORDINATOR(zbBit(c.Coordinator))
	r.SetCTRL_CFG_PROMISCUOUS_MODE(zbBit(c.Promiscuous))
	r.SetCTRL_CFG_AUTOPEND_ENHANCE(0)
}

// zbTxPowerIndex follows ESP-IDF v5.3 esp_ieee802154_pib.c
// ieee802154_txpower_convert with the limits from hal/esp32c6/ieee802154_ll.h.
func zbTxPowerIndex(dbm int8) uint32 {
	const max, min, minIndex = 20, -15, 3
	switch {
	case dbm >= max:
		return 15
	case dbm <= min:
		return minIndex
	}
	return uint32((dbm-min)/3 + minIndex)
}

// zbRSSIToLQI follows esp-hal esp-radio/src/ieee802154/mod.rs rssi_to_lqi.
func zbRSSIToLQI(rssi int8) uint8 {
	switch {
	case rssi < -80:
		return 0
	case rssi > -30:
		return 0xff
	}
	return uint8((uint32(int32(rssi)+80) * 255) / 50)
}

func zbCurrentChannel() uint8 {
	return uint8((esp.IEEE802154.GetCHANNEL_HOP()-3)/5 + 11)
}

func zbRxInProgress() bool {
	return esp.IEEE802154.GetRX_STATUS_RX_STATE() > 1
}

func zbRxAutoAck() bool {
	return esp.IEEE802154.CTRL_CFG.HasBits(esp.IEEE802154_CTRL_CFG_HW_AUTO_ACK_RX_EN)
}

func zbEventEnd() {
	esp.IEEE802154.SetSEC_CTRL_SEC_EN(0)
	zbSetCmd(zbCmdTimer0Stop)
}

func zbTimer0Stop() {
	zbSetCmd(zbCmdTimer0Stop)
	esp.IEEE802154.EVENT_EN.ClearBits(zbEvTimer0)
}

func zbSetCmd(cmd uint32) {
	esp.IEEE802154.SetCOMMAND_OPCODE(cmd)
}

func zbEvents() uint32 {
	return esp.IEEE802154.EVENT_STATUS.Get() & zbEvMask
}

func zbClearEvents(ev uint32) {
	r := esp.IEEE802154
	r.EVENT_STATUS.Set(r.EVENT_STATUS.Get() & ev)
}

func zbAbortBit(reason uint32) uint32 {
	return 1 << (reason - 1)
}

func zbBit(b bool) uint32 {
	if b {
		return 1
	}
	return 0
}
