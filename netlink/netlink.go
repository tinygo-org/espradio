package netlink

import (
	"context"
	"net"
	"net/netip"
	"strings"
	"time"

	"github.com/soypat/lneto"
	"github.com/soypat/lneto/dhcp/dhcpv4"
	"github.com/soypat/lneto/dns"
	"github.com/soypat/lneto/tcp"
	"github.com/soypat/lneto/tcp/rto"
	"github.com/soypat/lneto/x/xnet"

	nl "tinygo.org/x/drivers/netlink"
	"tinygo.org/x/espradio"
)

const defaultHostname = "tinygo-espradio"

const pollTime = 5 * time.Millisecond

const dhcpTimeout = 10 * time.Second

var pollBackoff = lneto.BackoffStrategy(func(_ uint) time.Duration {
	return pollTime
})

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

// TCPConfig sizes the TCP connections of the stack.
type TCPConfig struct {
	// PoolSize is the number of connections a listener can hold at once.
	PoolSize uint16
	// QueueSize is the number of sent but unacknowledged segments per connection.
	QueueSize int
	// TxBufSize and RxBufSize are the send and receive buffers of every
	// connection, dialed or accepted, in bytes.
	TxBufSize int
	RxBufSize int
}

// apply returns def with the nonzero fields of c.
func (c TCPConfig) apply(def xnet.TCPPoolConfig) xnet.TCPPoolConfig {
	if c.PoolSize > 0 {
		def.PoolSize = c.PoolSize
	}
	if c.QueueSize > 0 {
		def.QueueSize = c.QueueSize
	}
	if c.TxBufSize > 0 {
		def.TxBufSize = c.TxBufSize
	}
	if c.RxBufSize > 0 {
		def.RxBufSize = c.RxBufSize
	}
	return def
}

func (n *Esplink) rstack() xnet.StackRetrying {
	return n.ns.StackAsync().StackRetrying(pollBackoff)
}

// NetConnect device to network
func (n *Esplink) NetConnect(params *nl.ConnectParams) error {
	if len(params.Ssid) == 0 {
		return nl.ErrMissingSSID
	}

	if debug {
		println("Esplink NetConnect: ssid:", params.Ssid)
	}

	if n.started && espradio.Connected() && n.params != nil &&
		n.params.Ssid == params.Ssid && n.params.Passphrase == params.Passphrase {
		// Still associated, for example after a DHCP timeout. Connect would time out.
		return n.setupDHCP()
	}

	n.link.Config = n.Config

	n.link.LinkNotify(n.onLink)
	err := n.link.LinkConnect(espradio.STAConfig{
		SSID:     params.Ssid,
		Password: params.Passphrase,
	})
	if err != nil {
		if debug {
			println("connect failed:", err)
		}
		return err
	}
	p := *params
	n.params = &p
	if n.started {
		// Reconnect keeps the running stack and only renews the lease.
		return n.setupDHCP()
	}

	if len(params.Hostname) == 0 {
		params.Hostname = defaultHostname
	}
	err = n.startStack(n.link.NetDev(), xnet.StackConfig{
		Hostname:          params.Hostname,
		MaxActiveUDPPorts: 2,
		MaxActiveTCPPorts: 1,
		PassivePeers:      64,
	}, n.TCP.apply(defaultPool(4, 1024)))
	if err != nil {
		if debug {
			println("stack failed:", err)
		}
		return err
	}
	return n.setupDHCP()
}

// defaultPool returns the TCP pool defaults with size conns of rxBufSize receive buffer.
func defaultPool(size uint16, rxBufSize int) xnet.TCPPoolConfig {
	return xnet.TCPPoolConfig{
		PoolSize:           size,
		QueueSize:          4,
		TxBufSize:          4096,
		RxBufSize:          rxBufSize,
		EstablishedTimeout: 2 * time.Second,
		ClosingTimeout:     2 * time.Second,
		NewBackoff:         func() lneto.BackoffStrategy { return pollBackoff },
		NewPolicy:          newRTOTimer,
	}
}

// newRTOTimer returns a retransmission timer so a lost segment is sent again, RFC 6298.
// Without a policy lneto only retransmits after 3 duplicate ACKs.
func newRTOTimer() tcp.Policy {
	var t rto.Timer
	t.Configure(func() int64 { return time.Now().UnixNano() })
	return &t
}

// startStack configures the lneto stack on nd and starts running it.
func (n *Esplink) startStack(nd *espradio.NetDev, cfg xnet.StackConfig, pool xnet.TCPPoolConfig) error {
	hw, err := nd.HardwareAddr6()
	if err != nil {
		return err
	}
	cfg.HardwareAddress = hw
	cfg.MTU = 1500
	cfg.RandSeed = time.Now().UnixNano() | 1
	nscfg := xnet.NetstackConfig{
		StackConfig:   cfg,
		BackoffStack:  pollBackoff,
		TCPPoolConfig: pool,
	}
	if n.tls.cfg != nil {
		nscfg.TLSDialer = &n.tls
		nscfg.TLSPoolConfig = n.TLS.apply(defaultPool(1, 18<<10))
	}
	err = n.ns.Reset(nscfg)
	if err != nil {
		return err
	}
	n.closingTimeout = pool.ClosingTimeout
	n.tls.n = n
	n.berkeley = *xnet.NewBerkeleyStack(n.socket, n.ns.DialTLS)
	n.started = true
	go func() {
		err := espradio.RunStack(context.Background(), nd, &n.ns)
		if debug {
			println("RunStack exited:", err.Error())
		}
	}()
	if debug {
		println("Esplink: stack started")
	}
	return nil
}

func (n *Esplink) setupDHCP() error {
	ctx, cancel := context.WithTimeout(context.Background(), dhcpTimeout)
	defer cancel()
	_, _, _, err := n.ns.EnableDHCP(ctx, true, netip.Addr{})
	if err != nil {
		if debug {
			println("DHCP failed:", err)
		}
		return err
	}

	if n.notifyCb != nil {
		n.notifyCb(nl.EventNetUp)
	}
	return nil
}

func (n *Esplink) onLink(connected bool) (int, espradio.STAConfig) {
	if !connected && n.notifyCb != nil {
		n.notifyCb(nl.EventNetDown)
	}
	return 0, espradio.STAConfig{}
}

// StackGo returns the underlying [xnet.StackGo] which can be used to
// create [net.Conn] and [net.Listener] sockets for TCP and UDP.
func (n *Esplink) StackGo() *xnet.StackGo { return n.ns.StackGo() }

// StackAsync returns the underlying lneto stack for asynchronous use.
// This stack is a low-level abstraction and is wrapped by [xnet.StackGo].
func (n *Esplink) StackAsync() *xnet.StackAsync { return n.ns.StackAsync() }

// NetDisconnect device from network
func (n *Esplink) NetDisconnect() {
	n.params = nil
	n.link.LinkDisconnect()
}

// NetNotify to register callback for network events
func (n *Esplink) NetNotify(cb func(nl.Event)) {
	n.notifyCb = cb
}

// GetHardwareAddr returns device MAC address
func (n *Esplink) GetHardwareAddr() (net.HardwareAddr, error) {
	if debug {
		println("GetHardwareAddr")
	}
	hw := n.ns.HardwareAddr()
	return hw[:], nil
}

// GetHostByName returns the IP address of either a hostname or IPv4
// address in standard dot notation
func (n *Esplink) GetHostByName(name string) (netip.Addr, error) {
	if debug {
		println("GetHostByName:", name)
	}
	if len(name) == 0 {
		if debug {
			println("GetHostByName: empty name")
		}
		return netip.Addr{}, errEmptyHostname
	}
	if addr, literal, err := parseIPLiteral(name); literal {
		return addr, err
	}
	var host dns.Name
	if err := host.Parse(name); err != nil {
		return netip.Addr{}, err
	}
	// Lookups fail when the reply has more addresses than fit, so leave room.
	var addrs [8]netip.Addr
	naddr, err := n.rstack().DoLookupIP(addrs[:], host, 5*time.Second, 3)
	if naddr == 0 {
		if err == nil {
			err = errNoAddress
		}
		if debug {
			println("DNS lookup failed:", err.Error())
		}
		return netip.Addr{}, err
	}
	return addrs[0], nil
}

// NTP gets the clock offset from the NTP server host.
// Pass the offset to runtime.AdjustTimeOffset to set the clock.
func (n *Esplink) NTP(host string, timeout time.Duration, retries int) (time.Duration, error) {
	addr, err := n.GetHostByName(host)
	if err != nil {
		return 0, err
	}
	return n.rstack().DoNTP(addr, timeout, retries)
}

// parseIPLiteral parses name as an IP address. It reports literal true when name
// is an address, or only digits and dots, so that names like 9gag.com go to DNS.
func parseIPLiteral(name string) (addr netip.Addr, literal bool, err error) {
	addr, err = netip.ParseAddr(name)
	if err == nil {
		return addr, true, nil
	}
	if strings.Trim(name, "0123456789.") == "" {
		return netip.Addr{}, true, err
	}
	return netip.Addr{}, false, nil
}

// Addr returns IP address assigned to the interface, either by
// DHCP or statically
func (n *Esplink) Addr() (netip.Addr, error) {
	if debug {
		println("Addr")
	}
	addr4 := n.ns.IPAddr4()
	addr, ok := netip.AddrFromSlice(addr4[:])
	if !ok {
		return netip.Addr{}, errInvalidIPAddress
	}
	return addr, nil
}

// Berkely Sockets-like interface, Go-ified.  See man page for socket(2), etc.
func (n *Esplink) Socket(domain int, stype int, protocol int) (int, error) {
	if debug {
		println("Socket:", domain, stype, protocol)
	}

	return n.berkeley.Socket(domain, stype, protocol)
}

// Bind binds a socket to an IP address and port.
func (n *Esplink) Bind(sockfd int, ip netip.AddrPort) error {
	if debug {
		println("Bind: sockfd", sockfd, "ip", ip.String())
	}

	return n.berkeley.Bind(sockfd, ip)
}

// Connect connects a socket to a remote host and port.
func (n *Esplink) Connect(sockfd int, host string, ip netip.AddrPort) error {
	if debug {
		println("Connect: sockfd", sockfd, "host", host, "ip", ip.String())
	}

	n.lastDial = tcp.ConnHandle{}
	err := n.berkeley.Connect(sockfd, host, ip)
	dial := n.lastDial
	n.lastDial = tcp.ConnHandle{}
	if err != nil {
		if dial.Conn() != nil {
			awaitClosed(dial, n.closingTimeout)
		}
		return err
	}
	if dial.Conn() != nil {
		if n.dialed == nil {
			n.dialed = make(map[int]tcp.ConnHandle)
		}
		n.dialed[sockfd] = dial
	}
	return nil
}

// socket wraps the StackGo socket call to keep the tcp.ConnHandle of a dial.
func (n *Esplink) socket(ctx context.Context, network string, family, sotype int, laddr, raddr net.Addr) (any, error) {
	c, err := n.ns.StackGo().Socket(ctx, network, family, sotype, laddr, raddr)
	if lc, ok := c.(interface{ LnetoConn() tcp.ConnHandle }); ok {
		n.lastDial = lc.LnetoConn()
	}
	return c, err
}

// Listen marks a socket as listening for incoming connections.
func (n *Esplink) Listen(sockfd int, backlog int) error {
	if debug {
		println("Listen: sockfd", sockfd, "backlog", backlog)
	}

	return n.berkeley.Listen(sockfd, backlog)
}

// Accept accepts a new incoming connection on a listening socket, returning a new socket and the remote address.
func (n *Esplink) Accept(sockfd int) (int, netip.AddrPort, error) {
	if debug {
		println("Accept: sockfd", sockfd)
	}

	return n.berkeley.Accept(sockfd)
}

// Send sends data on a connected socket.
func (n *Esplink) Send(sockfd int, buf []byte, flags int, deadline time.Time) (int, error) {
	if debug {
		println("Send: sockfd", sockfd, "len", len(buf), "flags", flags, "deadline", deadline.String())
	}

	return n.berkeley.Send(sockfd, buf, flags, deadline)
}

// Recv receives data from a connected socket.
func (n *Esplink) Recv(sockfd int, buf []byte, flags int, deadline time.Time) (int, error) {
	if debug {
		println("Recv: sockfd", sockfd, "len", len(buf), "flags", flags, "deadline", deadline.String())
	}

	return n.berkeley.Recv(sockfd, buf, flags, deadline)
}

// Close closes a socket.
func (n *Esplink) Close(sockfd int) error {
	if debug {
		println("Close: sockfd", sockfd)
	}

	conn, ok := n.dialed[sockfd]
	delete(n.dialed, sockfd)
	err := n.berkeley.Close(sockfd)
	if ok {
		awaitClosed(conn, n.closingTimeout)
	}
	return err
}

// awaitClosed waits for the close handshake of conn and aborts it after timeout.
// A dialed lneto conn has no close timeout and holds its port until it closes.
func awaitClosed(conn tcp.ConnHandle, timeout time.Duration) {
	deadline := time.Now().Add(timeout)
	for !conn.State().IsClosed() {
		if time.Now().After(deadline) {
			if conn.IsValid() {
				conn.Conn().Abort()
			}
			return
		}
		time.Sleep(pollTime)
	}
}

// SetSockOpt sets a socket option.
func (n *Esplink) SetSockOpt(sockfd int, level int, opt int, value interface{}) error {
	if debug {
		println("SetSockOpt: sockfd", sockfd, "level", level, "opt", opt, "value", value)
	}

	return n.berkeley.SetSockOpt(sockfd, level, opt, value)
}
