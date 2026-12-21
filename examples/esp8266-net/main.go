//go:build esp8266

// This example uses the net package of Go on an ESP8266. It joins the
// network through netlink, then fetches a page with net.Dial every 10
// seconds and prints the status line and the heap in use.
//
//	tinygo flash -target nodemcu -ldflags="-X main.ssid=YourSSID -X main.password=YourPassword" ./examples/esp8266-net
package main

import (
	"bufio"
	"net"
	"runtime"
	"time"

	"tinygo.org/x/drivers/netdev"
	nl "tinygo.org/x/drivers/netlink"
	"tinygo.org/x/espradio/netlink"
)

var (
	ssid     string
	password string
	host     = "httpbin.org"
)

func main() {
	time.Sleep(time.Second)
	var link netlink.Esplink
	netdev.UseNetdev(&link)
	link.NetNotify(func(e nl.Event) { println("network event", int(e)) })
	println("connecting to", ssid)
	for {
		err := link.NetConnect(&nl.ConnectParams{Ssid: ssid, Passphrase: password})
		if err == nil {
			break
		}
		println("connect:", err.Error())
	}
	addr, _ := link.Addr()
	println("got IP", addr.String())

	for i := 1; ; i++ {
		get(i)
		var m runtime.MemStats
		runtime.ReadMemStats(&m)
		println("heap in use", m.HeapInuse, "free", m.HeapIdle)
		time.Sleep(10 * time.Second)
	}
}

func get(i int) {
	conn, err := net.Dial("tcp", host+":80")
	if err != nil {
		println(i, "dial:", err.Error())
		return
	}
	defer conn.Close()
	conn.SetDeadline(time.Now().Add(10 * time.Second))
	_, err = conn.Write([]byte("GET /get HTTP/1.1\r\nHost: " + host + "\r\nConnection: close\r\n\r\n"))
	if err != nil {
		println(i, "write:", err.Error())
		return
	}
	status, err := bufio.NewReaderSize(conn, 128).ReadString('\n')
	if err != nil {
		println(i, "read:", err.Error())
		return
	}
	println(i, status[:len(status)-2])
}
