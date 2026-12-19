package main

import (
	"context"
	"net"
	"net/netip"
	"runtime"
	"strconv"
	"syscall"
	"time"

	"github.com/soypat/lneto"
	"github.com/soypat/lneto/dhcp/dhcpv4"
	"github.com/soypat/lneto/http/httphi"
	"github.com/soypat/lneto/ipv4"
	"github.com/soypat/lneto/tcp"
	"github.com/soypat/lneto/tcp/rto"
	"github.com/soypat/lneto/x/netdev"
	"github.com/soypat/lneto/x/xnet"
	esp8266 "tinygo.org/x/espradio/esp8266"
)

// ESP8266 Wi-Fi HTTP PoC status server.
//
// Build variables, set with -ldflags="-X main.Name=value ...":
//
//	WiFiMode:        sta or ap.
//	WiFiSSID:        network SSID for STA mode or soft-AP SSID for AP mode.
//	WiFiPass:        WPA2 password; empty selects an open soft AP.
//	WiFiChannel:     optional station/AP channel 1..13; empty scans for STA.
//	StaticIP:        static IPv4 address; empty uses DHCP in STA mode.
//	DHCPTimeout:     DHCP request timeout duration in STA mode.
//	HTTPMode:        server (status server) or client.
//	HTTPTarget:      target host:port when HTTPMode=client.
//	HTTPPath:        request path when HTTPMode=client.
//	TCPPoolSize:     number of pooled TCP connections.
//	TCPQueueSize:    TCP TX packet queue length per connection.
//	TCPTxBufSize:    TCP transmit buffer size per connection in bytes.
//	TCPRxBufSize:    TCP receive buffer size per connection in bytes.
//	TCPEstablishedTO: timeout to establish accepted TCP connection.
//	TCPClosingTO:    timeout to close TCP connection before abort.
//
// Build with -tags=esp8266_frames to log the first frames over UART.
var (
	WiFiMode    = "sta"
	WiFiSSID    = ""
	WiFiPass    = ""
	WiFiChannel = ""
	StaticIP    = ""
	DHCPTimeout = "30s"
	HTTPMode    = "server"
	HTTPTarget  = "192.168.4.2:8080"
	HTTPPath    = "/"

	TCPPoolSize      = "2"
	TCPQueueSize     = "16"
	TCPTxBufSize     = "1600"
	TCPRxBufSize     = "1600"
	TCPEstablishedTO = "3s"
	TCPClosingTO     = "1s"
)

const listenPort = 80

const frameRingSlots = 3

type frameDev struct {
	ifx        esp8266.Interface
	handler    func([]byte)
	q          [frameRingSlots][1518]byte
	lens       [frameRingSlots]uint16
	head, tail uint32
}

func (d *frameDev) rx(frame []byte) {
	statRXPackets++
	statRXBytes += uint64(len(frame))
	debugFrameRX(frame)
	if len(frame) > len(d.q[0]) {
		frame = frame[:len(d.q[0])]
	}
	if d.tail-d.head >= uint32(len(d.q)) {
		println("RX ring full")
		return
	}
	idx := d.tail % uint32(len(d.q))
	d.lens[idx] = uint16(len(frame))
	copy(d.q[idx][:], frame)
	d.tail++
}
func (d *frameDev) SendOffsetEthFrame(f []byte) error {
	statTXPackets++
	statTXBytes += uint64(len(f))
	debugFrameTX(f)
	err := esp8266.SendRaw(d.ifx, f)
	if err != nil {
		println("TX err", err.Error())
	}
	return err
}
func (d *frameDev) SetEthRecvHandler(h func([]byte)) { d.handler = h }
func (d *frameDev) EthPoll(buf []byte) (int, int, error) {
	if d.tail == d.head {
		return 0, 0, nil
	}
	idx := d.head % uint32(len(d.q))
	n := int(d.lens[idx])
	d.head++
	if d.handler != nil {
		d.handler(d.q[idx][:n])
		return 0, 0, nil
	}
	if len(buf) < n {
		return 0, 0, nil
	}
	copy(buf, d.q[idx][:n])
	return 0, n, nil
}
func (d *frameDev) pollFrame() []byte {
	if d.tail == d.head {
		return nil
	}
	idx := d.head % uint32(len(d.q))
	n := int(d.lens[idx])
	d.head++
	return d.q[idx][:n]
}
func (d *frameDev) HardwareAddr6() ([6]byte, error)   { return esp8266.GetMAC(d.ifx) }
func (d *frameDev) MaxFrameSizeAndOffset() (int, int) { return 1518, 0 }

type nl struct{}

func (nl) LinkConnect(struct{}) error                 { return nil }
func (nl) LinkDisconnect()                            {}
func (nl) LinkNotify(netdev.NotifyCallback[struct{}]) {}

var (
	dev           frameDev
	stack         xnet.Netstack
	iface         netdev.Interface[struct{}]
	cfg           xnet.NetstackConfig
	exch          httphi.Exchange
	connHandleVar tcp.ConnHandle
	listenAddrStr string
	exRaw         [640]byte
	mux           httphi.MuxSlice
	rxIngressBufs [1][]byte
	txWorkBuf     [1518]byte
	txWorkBufs    [1][]byte
	httpResp      [512]byte
	httpReqBuf    [256]byte
	txWorkSizes   [1]int
	dhcpServer    dhcpv4.Server
	stackAddr     netip.Addr
	statusPage    [1024]byte
	appStart      time.Time
	statRXPackets uint64
	statRXBytes   uint64
	statTXPackets uint64
	statTXBytes   uint64
	softAPConfig  dhcpv4.ServerConfig
	softAPPrefix  ipv4.Prefix
	runtimeStats  runtime.MemStats
)

func newRTOTimer() tcp.Policy {
	var t rto.Timer
	t.Configure(func() int64 { return time.Now().UnixNano() })
	return &t
}

func backoff(uint) time.Duration {
	for {
		if _, ok := esp8266.PollEvent(); !ok {
			break
		}
	}
	time.Sleep(5 * time.Millisecond)
	return lneto.BackoffFlagNop
}

func rxWorker() {
	for {
		frame := dev.pollFrame()
		if frame != nil {
			rxIngressBufs[0] = frame
			if err := stack.IngressPackets(rxIngressBufs[:], 0); err != nil {
				if err != lneto.ErrPacketDrop {
					println("ingress err", err.Error())
				}
			}
			continue
		}
		time.Sleep(5 * time.Millisecond)
	}
}
func txWorker() {
	for {
		txWorkBufs[0] = txWorkBuf[:]
		txWorkSizes[0] = 0
		if err := stack.EgressPackets(txWorkBufs[:], txWorkSizes[:], 0); err != nil {
			println("egress err", err.Error())
		}
		if n := txWorkSizes[0]; n > 0 {
			txWorkBufs[0] = txWorkBuf[:n]
			if err := dev.SendOffsetEthFrame(txWorkBuf[:n]); err != nil {
				println("tx worker err", err.Error())
			}
			continue
		}
		time.Sleep(5 * time.Millisecond)
	}
}

func fail(msg string) {
	for {
		println("stopped:", msg)
		time.Sleep(time.Second)
	}
}

func main() {
	println("esp8266 wifi status server starting")
	appStart = time.Now()
	netif := setupWiFi()
	addr := setupStack(netif)
	if netif == esp8266.InterfaceSoftAP {
		go configureSoftAPIfNeeded()
	}
	serveHTTP(addr)
}

//go:noinline
func setupWiFi() esp8266.Interface {
	if err := esp8266.Init(); err != nil {
		fail(err.Error())
	}
	mode := WiFiMode
	if mode == "" {
		mode = "sta"
	}
	println("mode", mode)
	var netif esp8266.Interface
	switch mode {
	case "sta":
		if err := esp8266.SetMode(esp8266.ModeStation); err != nil {
			fail(err.Error())
		}
		sta := esp8266.StationConfig{SSID: WiFiSSID, Password: WiFiPass}
		if WiFiChannel != "" {
			channel, err := strconv.Atoi(WiFiChannel)
			if err != nil || channel < 1 || channel > 13 {
				fail("invalid WiFiChannel")
			}
			sta.Channel = uint8(channel)
		}
		if err := esp8266.SetStationConfig(sta); err != nil {
			fail(err.Error())
		}
		netif = esp8266.InterfaceStation
	case "ap":
		if err := esp8266.SetMode(esp8266.ModeSoftAP); err != nil {
			fail(err.Error())
		}
		channel := 6
		if WiFiChannel != "" {
			var err error
			channel, err = strconv.Atoi(WiFiChannel)
			if err != nil || channel < 1 || channel > 13 {
				fail("invalid WiFiChannel")
			}
		}
		auth := esp8266.AuthOpen
		if WiFiPass != "" {
			auth = esp8266.AuthWPA2
		}
		if err := esp8266.SetAPConfig(esp8266.APConfig{
			SSID: WiFiSSID, Password: WiFiPass, Channel: uint8(channel),
			AuthMode: auth, MaxConnection: 4,
		}); err != nil {
			fail(err.Error())
		}
		netif = esp8266.InterfaceSoftAP
	default:
		fail("unknown WiFiMode")
	}
	dev.ifx = netif
	if err := esp8266.Start(); err != nil {
		fail(err.Error())
	}
	if err := esp8266.SetRawReceiver(netif, dev.rx); err != nil {
		fail(err.Error())
	}
	if mode == "sta" {
		println("connecting to", WiFiSSID)
		connected := false
		lastFailed := false
		for attempt := 0; attempt < 100 && !connected; attempt++ {
			println("connect attempt", attempt)
			if attempt > 0 && !lastFailed {
				esp8266.Disconnect()
				time.Sleep(500 * time.Millisecond)
			}
			for {
				if _, ok := esp8266.PollEvent(); !ok {
					break
				}
			}
			lastFailed = false
			if err := esp8266.Connect(); err != nil {
				println("connect err", err.Error())
			}
			deadline := time.Now().Add(15 * time.Second)
			for time.Now().Before(deadline) && !connected && !lastFailed {
				for {
					ev, ok := esp8266.PollEvent()
					if !ok {
						break
					}
					if len(ev.Raw) > 43 {
						println("event", int32(ev.ID), "reason", int32(ev.Raw[43]))
					} else {
						println("event", int32(ev.ID))
					}
					if ev.ID == esp8266.EventStationConnected {
						connected = true
					} else if ev.ID == esp8266.EventStationDisconnected {
						lastFailed = true
					}
				}
				if connected || lastFailed {
					break
				}
				time.Sleep(20 * time.Millisecond)
			}
			if !connected {
				time.Sleep(50 * time.Millisecond)
			}
		}
		if !connected {
			fail("connect timeout")
		}
		println("connected")
		if err := esp8266.SetRawReceiver(netif, dev.rx); err != nil {
			fail("raw receiver: " + err.Error())
		}
	}
	if mode == "ap" {
		println("softap started on channel", WiFiChannel)
	}
	return netif
}

//go:noinline
func setupStack(netif esp8266.Interface) netip.Addr {
	hw, err := esp8266.GetMAC(netif)
	if err != nil {
		fail(err.Error())
	}
	var addr netip.Addr
	var addr4 [4]byte
	if StaticIP != "" {
		addr = netip.MustParseAddr(StaticIP)
		addr4 = addr.As4()
	}

	cfg.StackConfig.Hostname = "esp8266-go"
	cfg.StackConfig.RandSeed = time.Now().UnixNano() | 1
	cfg.StackConfig.HardwareAddress = hw
	cfg.StackConfig.StaticAddress4 = addr4
	cfg.StackConfig.MTU = 1500
	cfg.StackConfig.MaxActiveTCPPorts = 1
	cfg.StackConfig.MaxActiveUDPPorts = 1
	cfg.StackConfig.PassivePeers = 2
	cfg.StackConfig.ICMPQueueLimit = 4
	if netif == esp8266.InterfaceSoftAP {
		cfg.StackConfig.AcceptIPv4Broadcast = true
	}
	cfg.BackoffStack = backoff
	poolSize, err := strconv.Atoi(TCPPoolSize)
	if err != nil || poolSize <= 0 || poolSize > 65535 {
		fail("invalid TCPPoolSize")
	}
	queueSize, err := strconv.Atoi(TCPQueueSize)
	if err != nil || queueSize <= 0 {
		fail("invalid TCPQueueSize")
	}
	txBufSize, err := strconv.Atoi(TCPTxBufSize)
	if err != nil || txBufSize <= 0 {
		fail("invalid TCPTxBufSize")
	}
	rxBufSize, err := strconv.Atoi(TCPRxBufSize)
	if err != nil || rxBufSize <= 0 {
		fail("invalid TCPRxBufSize")
	}
	establishedTO, err := time.ParseDuration(TCPEstablishedTO)
	if err != nil || establishedTO <= 0 {
		fail("invalid TCPEstablishedTO")
	}
	closingTO, err := time.ParseDuration(TCPClosingTO)
	if err != nil || closingTO <= 0 {
		fail("invalid TCPClosingTO")
	}
	cfg.TCPPoolConfig.PoolSize = uint16(poolSize)
	cfg.TCPPoolConfig.QueueSize = queueSize
	cfg.TCPPoolConfig.TxBufSize = txBufSize
	cfg.TCPPoolConfig.RxBufSize = rxBufSize
	cfg.TCPPoolConfig.NewBackoff = func() lneto.BackoffStrategy { return backoff }
	cfg.TCPPoolConfig.NewPolicy = newRTOTimer
	cfg.TCPPoolConfig.EstablishedTimeout = establishedTO
	cfg.TCPPoolConfig.ClosingTimeout = closingTO
	if err := stack.Reset(cfg); err != nil {
		fail(err.Error())
	}
	if err := stack.EnableICMP(true); err != nil {
		fail("enable icmp: " + err.Error())
	}
	if err := iface.Init(nl{}, &dev, netdev.InterfaceConfig{}); err != nil {
		fail(err.Error())
	}
	go rxWorker()
	go txWorker()

	if StaticIP != "" {
		stack.StackAsync().SetSubnet4(addr4, 24)
		println("static address", addr.String())
	} else {
		dhcpTO, err := time.ParseDuration(DHCPTimeout)
		if err != nil || dhcpTO <= 0 {
			fail("invalid DHCPTimeout")
		}
		logRuntimeState("before DHCP")
		ctx, cancel := context.WithTimeout(context.Background(), dhcpTO)
		var gw netip.Addr
		var bits int
		addr, gw, bits, err = stack.EnableDHCP(ctx, true, netip.Addr{})
		cancel()
		if err != nil {
			fail("dhcp: " + err.Error())
		}
		println("DHCP", addr.String(), gw.String(), bits)
		logRuntimeState("after DHCP")
	}

	stackAddr = addr
	return addr
}

//go:noinline
func serveHTTP(addr netip.Addr) {
	if HTTPMode == "client" {
		runHTTPClient(addr)
		return
	} else if HTTPMode != "" && HTTPMode != "server" {
		fail("unknown HTTPMode")
	}
	mux.Handle("GET /", func(ex *httphi.Exchange) {
		println("GET /")
		if err := ex.Respond(httphi.StatusOK, "text/html; charset=utf-8", buildStatusPage()); err != nil {
			println("respond err", err.Error())
		}
	})
	mux.Handle("GET /favicon.ico", func(ex *httphi.Exchange) {
		ex.Respond(httphi.StatusNoContent, "", nil)
	})
	mux.Handle("GET /zeros", handleZeroStream)
	exch.Configure(httphi.ExchangeConfig{
		RawBuf:                exRaw[:],
		RequestBufferLim:      512,
		NumHeaderKVCap:        16,
		NoRequestBufferGrowth: true,
	})

	sg := stack.StackGo()
	laddr := netip.AddrPortFrom(addr, listenPort)
	cAny, err := sg.SocketNetip(context.Background(), "tcp", syscall.AF_INET, 1, laddr, netip.AddrPort{})
	if err != nil {
		fail(err.Error())
	}
	ll := cAny.(interface{ LnetoListener() *tcp.Listener }).LnetoListener()
	listenAddrStr = laddr.String()
	println("listening on http://" + listenAddrStr + "/")
	for {
		connHandle, err := ll.TryAccept()
		if err != nil {
			if err != lneto.ErrExhausted {
				println("accept err", err.Error())
			}
			time.Sleep(5 * time.Millisecond)
			continue
		}
		println("accepted connection")
		connHandle.SetDeadline(time.Now().Add(8 * time.Second))
		connHandleVar = connHandle
		if exch.Acquire(&connHandleVar) {
			if err := httphi.Handle(&exch, &mux, nil); err != nil {
				println("http err", err.Error())
			}
			logRuntimeState("after HTTP response")
			exch.Release()
		} else {
			connHandle.Close()
		}
		println("response done")
	}
}

//go:noinline
func runHTTPClient(local netip.Addr) {
	target := netip.MustParseAddrPort(HTTPTarget)
	println("http client target", target.String())
	for {
		sg := stack.StackGo()
		ctx, cancel := context.WithTimeout(context.Background(), 15*time.Second)
		cAny, err := sg.SocketNetip(ctx, "tcp", syscall.AF_INET, 1,
			netip.AddrPortFrom(local, 0), target)
		cancel()
		if err != nil {
			println("http dial err", err.Error())
			time.Sleep(time.Second)
			continue
		}
		conn := cAny.(net.Conn)
		req := append(httpReqBuf[:0], "GET "...)
		req = append(req, HTTPPath...)
		req = append(req, " HTTP/1.1\r\nHost: "...)
		req = append(req, target.String()...)
		req = append(req, "\r\nConnection: close\r\n\r\n"...)
		if _, err := conn.Write(req); err != nil {
			println("http write err", err.Error())
			conn.Close()
			time.Sleep(time.Second)
			continue
		}
		total := 0
		for {
			n, err := conn.Read(httpResp[:])
			total += n
			if err != nil {
				break
			}
		}
		println("http client response bytes", total)
		conn.Close()
		time.Sleep(2 * time.Second)
	}
}

//go:noinline
func configureSoftAPDHCP(addr netip.Addr) {
	a4 := addr.As4()
	softAPConfig.ServerAddr = a4
	softAPConfig.Gateway = a4
	softAPPrefix = ipv4.PrefixFrom(a4, 24)
	softAPConfig.Subnet = softAPPrefix
	softAPConfig.MaxClients = 8
	if err := dhcpServer.Configure(softAPConfig); err != nil {
		fail("dhcp server configure: " + err.Error())
	}
	if err := stack.StackAsync().RegisterUDP4(&dhcpServer, [4]byte{}, dhcpv4.DefaultClientPort); err != nil {
		fail("dhcp server register: " + err.Error())
	}
	println("softap dhcp config", addr.String())
}

//go:noinline
func configureSoftAPIfNeeded() {
	if dev.ifx != esp8266.InterfaceSoftAP {
		return
	}
	if StaticIP == "" {
		fail("SoftAP requires StaticIP")
	}
	configureSoftAPDHCP(stackAddr)
}

func appendUint(b []byte, v uint64) []byte {
	var tmp [20]byte
	i := len(tmp)
	for {
		i--
		tmp[i] = byte('0' + v%10)
		v /= 10
		if v == 0 {
			break
		}
	}
	return append(b, tmp[i:]...)
}

//go:noinline
func appendKV(b []byte, k string, v string) []byte {
	b = append(b, "<tr><td>"...)
	b = append(b, k...)
	b = append(b, "</td><td>"...)
	b = append(b, v...)
	return append(b, "</td></tr>"...)
}

//go:noinline
func appendKVUint(b []byte, k string, v uint64) []byte {
	b = append(b, "<tr><td>"...)
	b = append(b, k...)
	b = append(b, "</td><td>"...)
	b = appendUint(b, v)
	return append(b, "</td></tr>"...)
}

//go:noinline
func appendRuntimeStats(b []byte) []byte {
	runtime.ReadMemStats(&runtimeStats)
	b = appendKVUint(b, "alloc", runtimeStats.Alloc)
	b = appendKVUint(b, "total alloc", runtimeStats.TotalAlloc)
	b = appendKVUint(b, "sys", runtimeStats.Sys)
	b = appendKVUint(b, "heap objects", runtimeStats.HeapObjects)
	b = appendKVUint(b, "mallocs", runtimeStats.Mallocs)
	b = appendKVUint(b, "frees", runtimeStats.Frees)
	b = appendKVUint(b, "num gc", uint64(runtimeStats.NumGC))
	b = appendKVUint(b, "goroutines", uint64(runtime.NumGoroutine()))
	return b
}

//go:noinline
func logRuntimeState(tag string) {
	runtime.ReadMemStats(&runtimeStats)
	println(tag, "alloc", uint32(runtimeStats.Alloc), "total", uint32(runtimeStats.TotalAlloc),
		"sys", uint32(runtimeStats.Sys), "heapObj", uint32(runtimeStats.HeapObjects),
		"mallocs", uint32(runtimeStats.Mallocs), "frees", uint32(runtimeStats.Frees),
		"numGC", uint32(runtimeStats.NumGC), "goroutines", uint32(runtime.NumGoroutine()))
}

//go:noinline
func buildStatusPage() []byte {
	b := append(statusPage[:0], "<!doctype html><html><head></head><body><h1>ESP8266 status</h1><table>"...)
	b = appendKV(b, "Wi-Fi mode", WiFiMode)
	b = appendKV(b, "SSID", WiFiSSID)
	b = appendKV(b, "HTTP address", listenAddrStr)
	ipMode := "dhcp"
	if StaticIP != "" {
		ipMode = "static"
	}
	b = appendKV(b, "IP mode", ipMode)
	b = appendKVUint(b, "uptime ms", uint64(time.Since(appStart)/time.Millisecond))
	b = appendKVUint(b, "RX packets", statRXPackets)
	b = appendKVUint(b, "RX bytes", statRXBytes)
	b = appendKVUint(b, "TX packets", statTXPackets)
	b = appendKVUint(b, "TX bytes", statTXBytes)
	b = appendRuntimeStats(b)
	return append(b, "</table><p><a href=/zeros>zeros.bin</a></p></body></html>"...)
}

const zeroStreamSize = 15 * 1024

var zeroBlock [64]byte

func handleZeroStream(ex *httphi.Exchange) {
	ex.StageHeader("Content-Type", "application/octet-stream")
	ex.StageHeaderInt("Content-Length", int64(zeroStreamSize))
	ex.StageStatus(httphi.StatusOK)
	for remain := zeroStreamSize; remain > 0; {
		n := len(zeroBlock)
		if remain < n {
			n = remain
		}
		ex.WriteBody(zeroBlock[:n])
		remain -= n
	}
}
