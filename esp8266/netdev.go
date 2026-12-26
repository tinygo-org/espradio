//go:build esp8266

package esp8266

/*
#include "esp8266_wifi.h"
*/
import "C"

import (
	"context"
	"errors"
	"net/netip"
	"time"
	"unsafe"

	"github.com/soypat/lneto"
	"github.com/soypat/lneto/x/netdev"
	"github.com/soypat/lneto/x/xnet"
)

var _ netdev.DevEthernet = (*NetDev)(nil)

// MaxFrameSize is the largest Ethernet frame NetDev handles, including the header.
const MaxFrameSize = 1518

// NetDev provides raw Ethernet frame I/O over the station interface, with the
// same API as espradio.NetDev.
type NetDev struct {
	rxHandler func(rxEthframe []byte)
	rxBuf     [MaxFrameSize]byte
}

var netDevInstance NetDev

// StartNetDev registers the station receive callback.
func StartNetDev() (*NetDev, error) {
	if err := Init(); err != nil {
		return nil, err
	}
	if err := C.esp8266_netif_start(); err != 0 {
		return nil, wifiError("netdev", int32(err))
	}
	netDevInstance = NetDev{}
	return &netDevInstance, nil
}

// SendOffsetEthFrame sends a raw Ethernet frame, with the header and without the CRC.
func (nd *NetDev) SendOffsetEthFrame(frame []byte) error {
	if len(frame) == 0 {
		return nil
	}
	if len(frame) > MaxFrameSize {
		return errors.New("espradio: frame too large")
	}
	if err := C.esp8266_netif_tx(unsafe.Pointer(&frame[0]), C.uint16_t(len(frame))); err != 0 {
		return wifiError("send", int32(err))
	}
	return nil
}

// SetEthRecvHandler sets the callback that EthPoll calls for each received frame.
// It only runs inside EthPoll, so it is quiescent once this returns.
func (nd *NetDev) SetEthRecvHandler(handler func(rxEthframe []byte)) {
	nd.rxHandler = handler
}

// EthPoll pops one received frame following [netdev.DevEthernet].
func (nd *NetDev) EthPoll(buf []byte) (ethFrameOff, ethernetBytes int, err error) {
	if nd.rxHandler != nil {
		buf = nd.rxBuf[:]
	} else if len(buf) == 0 {
		return 0, 0, nil
	}
	n := int(C.esp8266_netif_rx_pop(unsafe.Pointer(&buf[0]), C.uint16_t(len(buf))))
	if n == 0 {
		return 0, 0, nil
	}
	if nd.rxHandler != nil {
		nd.rxHandler(buf[:n])
		return 0, 0, nil
	}
	return 0, n, nil
}

// HardwareAddr6 returns the MAC address of the station interface.
func (nd *NetDev) HardwareAddr6() (mac [6]byte, _ error) {
	C.esp8266_read_mac((*C.uint8_t)(unsafe.Pointer(&mac[0])))
	return mac, nil
}

// MaxFrameSizeAndOffset returns the maximum frame size and the frame offset, always 0.
func (nd *NetDev) MaxFrameSizeAndOffset() (maxFrameSize, frameOff int) {
	return MaxFrameSize, 0
}

// RunStack runs stack over nd with a lneto netdev Runner until ctx is done.
// Start it on its own goroutine before using the stack. Same as espradio.RunStack.
func RunStack(ctx context.Context, nd *NetDev, stack *xnet.Netstack) error {
	var iface netdev.Interface[STAConfig]
	if err := iface.Init(noLink{}, nd, netdev.InterfaceConfig{}); err != nil {
		return err
	}
	var runner netdev.Runner[STAConfig]
	err := runner.Configure(netdev.RunnerConfig[STAConfig]{
		Buffers: iface.RunnerBuffers(2),
		Backoff: pollBackoff,
		Flags:   netdev.RunnerInterfacePoll,
	})
	if err != nil {
		return err
	}
	return runner.Run(ctx, &iface, packets{stack})
}

func pollBackoff(uint) time.Duration { return 5 * time.Millisecond }

// packets gives the Runner only the packet methods of a Netstack. Putting the
// Netstack itself in an interface links in its whole socket layer.
type packets struct{ ns *xnet.Netstack }

func (p packets) EgressPackets(bufs [][]byte, sizes []int, offset int) error {
	return p.ns.EgressPackets(bufs, sizes, offset)
}

func (p packets) IngressPackets(bufs [][]byte, offset int) error {
	return p.ns.IngressPackets(bufs, offset)
}

func (packets) EnableICMP(bool) error { return lneto.ErrUnsupported }

func (packets) EnableDHCP(context.Context, bool, netip.Addr) (netip.Addr, netip.Addr, int, error) {
	return netip.Addr{}, netip.Addr{}, 0, lneto.ErrUnsupported
}

func (packets) Socket(context.Context, string, int, int, netip.AddrPort, netip.AddrPort) (any, error) {
	return nil, lneto.ErrUnsupported
}

// noLink satisfies netdev.Interface, which requires a Netlink the Runner never uses.
type noLink struct{}

func (noLink) LinkConnect(STAConfig) error                 { return nil }
func (noLink) LinkDisconnect()                             {}
func (noLink) LinkNotify(netdev.NotifyCallback[STAConfig]) {}
