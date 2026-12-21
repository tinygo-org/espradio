//go:build esp8266

// This example keeps an ESP8266 online on its own. It joins the network with
// esp8266.Link, gets an address by DHCP, sets the clock by NTP and sends a
// reading by HTTP POST every 30 seconds. It reconnects after the link drops and
// resets through the watchdog if it hangs.
//
//	tinygo flash -target nodemcu -ldflags="-X main.ssid=YourSSID -X main.password=YourPassword -X main.host=example.com -X main.path=/ingest" ./examples/esp8266-http
package main

import (
	"context"
	"math"
	"net/netip"
	"runtime"
	"strconv"
	"sync/atomic"
	"time"

	"github.com/soypat/lneto"
	"github.com/soypat/lneto/dns"
	"github.com/soypat/lneto/tcp"
	"github.com/soypat/lneto/x/xnet"
	"machine/watchdog"
	"tinygo.org/x/espradio/esp8266"
)

var (
	ssid     string
	password string
	host     = "httpbin.org"
	path     = "/post"
)

const (
	postEvery = 30 * time.Second
	ntpEvery  = time.Hour
	heapEvery = 10 * time.Minute
)

var (
	link     esp8266.Link
	stack    xnet.Netstack
	linkBack atomic.Bool
	conn     tcp.Conn
	clock    time.Duration // NTP offset added to time.Now.
)

func main() {
	time.Sleep(time.Second)
	watchdog.Configure(watchdog.Config{TimeoutMillis: 25000})
	watchdog.Start()

	cfg := esp8266.STAConfig{SSID: ssid, Password: password}
	link.LinkNotify(func(connected bool) (int, esp8266.STAConfig) {
		println("link up:", connected)
		if connected {
			linkBack.Store(true)
		}
		return math.MaxInt32, cfg
	})
	println("connecting to", ssid)
	for {
		err := link.LinkConnect(cfg)
		watchdog.Update()
		if err == nil {
			break
		}
		println("connect:", err.Error())
	}
	nd := link.NetDev()
	hw, _ := nd.HardwareAddr6()
	err := stack.Reset(xnet.NetstackConfig{
		StackConfig: xnet.StackConfig{
			Hostname:          "tinygo-esp8266",
			RandSeed:          time.Now().UnixNano() | 1,
			HardwareAddress:   hw,
			MTU:               1500,
			MaxActiveUDPPorts: 2,
			MaxActiveTCPPorts: 1,
		},
		BackoffStack: backoff,
		TCPPoolConfig: xnet.TCPPoolConfig{
			NewBackoff: func() lneto.BackoffStrategy { return backoff },
		},
	})
	if err != nil {
		stop("stack: " + err.Error())
	}
	go func() {
		stop("stack stopped: " + esp8266.RunStack(context.Background(), nd, &stack).Error())
	}()
	err = conn.Configure(tcp.ConnConfig{
		RxBuf:             make([]byte, 1024),
		TxBuf:             make([]byte, 512),
		TxPacketQueueSize: 4,
		RWBackoff:         backoff,
	})
	if err != nil {
		stop("tcp: " + err.Error())
	}

	var addr netip.Addr
	var lastNTP, lastHeap time.Time
	for seq := 1; ; seq++ {
		start := time.Now()
		watchdog.Update()
		if !esp8266.Connected() {
			println("waiting for the link")
			time.Sleep(time.Second)
			continue
		}
		// After the link comes back the old address may be gone, and the
		// stack drops it itself when the lease ends.
		if linkBack.Swap(false) || stack.IPAddr4() == ([4]byte{}) {
			addr = dhcp(addr)
			watchdog.Update()
			if !addr.IsValid() {
				continue
			}
		}
		if lastNTP.IsZero() || time.Since(lastNTP) > ntpEvery {
			if syncClock() {
				lastNTP = time.Now()
			}
			watchdog.Update()
		}
		if lastHeap.IsZero() || time.Since(lastHeap) > heapEvery {
			printHeap()
			lastHeap = time.Now()
		}
		post(seq)
		// The watchdog times out after at most 26 s, less than postEvery.
		for time.Since(start) < postEvery {
			watchdog.Update()
			time.Sleep(time.Second)
		}
	}
}

func dhcp(prev netip.Addr) netip.Addr {
	ctx, cancel := context.WithTimeout(context.Background(), 15*time.Second)
	defer cancel()
	addr, gw, _, err := stack.EnableDHCP(ctx, true, prev)
	if err != nil {
		println("DHCP:", err.Error())
		return netip.Addr{}
	}
	println("got IP", addr.String(), "gateway", gw.String())
	return addr
}

func syncClock() bool {
	rstack := stack.StackAsync().StackRetrying(backoff)
	var addrs [4]netip.Addr
	n, err := rstack.DoLookupIP(addrs[:], dns.MustNewName("pool.ntp.org"), 5*time.Second, 2)
	if err != nil || n == 0 {
		println("NTP lookup:", errString(err))
		return false
	}
	offset, err := rstack.DoNTP(addrs[0], 5*time.Second, 2)
	if err != nil {
		println("NTP:", err.Error())
		return false
	}
	clock = offset
	println("clock set:", now().UTC().Format(time.RFC3339))
	return true
}

func post(seq int) {
	rstack := stack.StackAsync().StackRetrying(backoff)
	var addrs [4]netip.Addr
	n, err := rstack.DoLookupIP(addrs[:], dns.MustNewName(host), 5*time.Second, 2)
	if err != nil || n == 0 {
		println(seq, "lookup of", host+":", errString(err))
		return
	}
	watchdog.Update()
	port := uint16(49152 + seq%16384)
	err = rstack.DoDialTCP(context.Background(), &conn, port, netip.AddrPortFrom(addrs[0], 80), 5*time.Second, 2)
	if err != nil {
		println(seq, "dial:", err.Error())
		return
	}
	watchdog.Update()
	body := `{"seq":` + strconv.Itoa(seq) +
		`,"time":` + strconv.FormatInt(now().Unix(), 10) +
		`,"rssi":` + strconv.Itoa(int(esp8266.RSSI())) + `}`
	req := "POST " + path + " HTTP/1.1\r\nHost: " + host +
		"\r\nContent-Type: application/json\r\nContent-Length: " + strconv.Itoa(len(body)) +
		"\r\nConnection: close\r\n\r\n" + body
	conn.SetDeadline(time.Now().Add(10 * time.Second))
	conn.Write([]byte(req))
	conn.Flush()
	var buf [128]byte
	var status string
	for {
		n, err := conn.Read(buf[:])
		if status == "" && n >= 12 {
			status = string(buf[9:12])
		}
		if err != nil {
			break
		}
	}
	conn.Close()
	for i := 0; conn.State() != tcp.StateClosed && i < 200; i++ {
		time.Sleep(10 * time.Millisecond)
	}
	conn.Abort()
	println(seq, "POST", status, "rssi", esp8266.RSSI())
}

func errString(err error) string {
	if err == nil {
		return "no addresses"
	}
	return err.Error()
}

func printHeap() {
	var m runtime.MemStats
	runtime.ReadMemStats(&m)
	println("heap in use", m.HeapInuse, "free", m.HeapIdle, "uptime", int(time.Since(start0).Minutes()), "min")
}

var start0 = time.Now()

func now() time.Time { return time.Now().Add(clock) }

func backoff(uint) time.Duration { return 5 * time.Millisecond }

func stop(msg string) {
	// The watchdog resets the board.
	for {
		println("stopped:", msg)
		time.Sleep(2 * time.Second)
	}
}
