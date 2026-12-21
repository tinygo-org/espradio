//go:build !esp8266

package netlink

import (
	"context"
	"time"

	"github.com/soypat/lneto/dhcp/dhcpv4"
	"github.com/soypat/lneto/tcp"
	"github.com/soypat/lneto/x/xnet"

	nl "tinygo.org/x/drivers/netlink"
	"tinygo.org/x/espradio"
)

// Stack and TCP pool defaults of the ESP32 chips.
const (
	passivePeers     = 64
	poolSize         = 4
	defaultTxBufSize = 4096
	defaultRxBufSize = 1024
)

// Esplink implements the Netlinker interface for the ESP32 WiFi interface, using the espradio package and an lneto Netstack.
type Esplink struct {
	params   *nl.ConnectParams
	notifyCb func(nl.Event)

	ns       xnet.Netstack
	dhcpSrv  dhcpv4.Server
	berkeley xnet.StackBerkeley
	started  bool
	link     espradio.Link

	closingTimeout time.Duration
	lastDial       tcp.ConnHandle
	dialed         map[int]tcp.ConnHandle

	// Config configures the radio and its driver.
	Config espradio.Config

	// TCP overrides the TCP buffer and pool sizes. Zero fields keep the defaults.
	TCP TCPConfig

	// TLS overrides the sizes of the TCP pool of TLS sockets, used after UseTLS.
	// RxBufSize must hold a whole TLS record, RFC 8446 5.1.
	TLS TCPConfig

	// TLSHandshakeTimeout bounds the TLS handshake. Zero means no timeout.
	TLSHandshakeTimeout time.Duration

	tls tlsDialer
}

func (n *Esplink) linkConnect(ssid, password string) error {
	n.link.Config = n.Config
	n.link.LinkNotify(n.onLink)
	return n.link.LinkConnect(espradio.STAConfig{SSID: ssid, Password: password})
}

func (n *Esplink) onLink(connected bool) (int, espradio.STAConfig) {
	if !connected && n.notifyCb != nil {
		n.notifyCb(nl.EventNetDown)
	}
	return 0, espradio.STAConfig{}
}

type netDev = espradio.NetDev

func runStack(nd *netDev, ns *xnet.Netstack) error {
	return espradio.RunStack(context.Background(), nd, ns)
}

func (n *Esplink) configureTLS(cfg *xnet.NetstackConfig) {
	n.tls.n = n
	if n.tls.cfg != nil {
		cfg.TLSDialer = &n.tls
		cfg.TLSPoolConfig = n.TLS.apply(defaultPool(1, 18<<10))
	}
}
