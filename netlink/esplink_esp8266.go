//go:build esp8266

package netlink

import (
	"context"
	"time"

	"github.com/soypat/lneto/tcp"
	"github.com/soypat/lneto/x/xnet"

	nl "tinygo.org/x/drivers/netlink"
	"tinygo.org/x/espradio/esp8266"
)

// The ESP8266 has about 10 KB of heap left with the WiFi libraries running,
// so the defaults hold 2 connections of 1 KB buffers each way.
const (
	passivePeers     = 8
	poolSize         = 2
	defaultTxBufSize = 1024
	defaultRxBufSize = 1024
)

// Esplink implements the Netlinker interface for the ESP8266 WiFi interface,
// using the esp8266 package and an lneto Netstack. TLS and access point mode
// are not supported.
type Esplink struct {
	params   *nl.ConnectParams
	notifyCb func(nl.Event)

	ns       xnet.Netstack
	berkeley xnet.StackBerkeley
	started  bool
	link     esp8266.Link

	closingTimeout time.Duration
	lastDial       tcp.ConnHandle
	dialed         map[int]tcp.ConnHandle

	// TCP overrides the TCP buffer and pool sizes. Zero fields keep the defaults.
	TCP TCPConfig
}

func (n *Esplink) linkConnect(ssid, password string) error {
	n.link.LinkNotify(n.onLink)
	return n.link.LinkConnect(esp8266.STAConfig{SSID: ssid, Password: password})
}

func (n *Esplink) onLink(connected bool) (int, esp8266.STAConfig) {
	if !connected && n.notifyCb != nil {
		n.notifyCb(nl.EventNetDown)
	}
	return 0, esp8266.STAConfig{}
}

type netDev = esp8266.NetDev

func runStack(nd *netDev, ns *xnet.Netstack) error {
	return esp8266.RunStack(context.Background(), nd, ns)
}

func (n *Esplink) configureTLS(*xnet.NetstackConfig) {}
