# espradio

[![PkgGoDev](https://pkg.go.dev/badge/pkg.go.dev/tinygo.org/x/espradio)](https://pkg.go.dev/tinygo.org/x/espradio) [![Build](https://github.com/tinygo-org/espradio/actions/workflows/build.yml/badge.svg)](https://github.com/tinygo-org/espradio/actions/workflows/build.yml)

[TinyGo](https://tinygo.org/) package for wireless communication on [Espressif](https://www.espressif.com/) ESP32xx microcontrollers.

![wifi logo](./images/wifi.svg)

Currently supports WiFi on the following processors:

- [`esp32`](https://www.espressif.com/en/products/socs/esp32) dual-core XTensa LX6 MCU. 
- [`esp32c3`](https://www.espressif.com/en/products/socs/esp32-c3) single-core 32-bit RISC-V MCU
- [`esp32s3`](https://www.espressif.com/en/products/socs/esp32-s3) dual-core XTensa LX7 MCU. 
- [`esp32c6`](https://www.espressif.com/en/products/socs/esp32-c6) single-core 32-bit RISC-V MCU with WiFi 6
- [`esp32c5`](https://www.espressif.com/en/products/socs/esp32-c5) single-core 32-bit RISC-V MCU with dual band 2.4 GHz and 5 GHz WiFi 6

![bluetooth logo](./images/bluetooth.svg)

Bluetooth Low Energy is also supported on the `esp32`, `esp32c3`, `esp32s3`, `esp32c6` and `esp32c5`.

See the TinyGo [`bluetooth`](https://github.com/tinygo-org/bluetooth) package for more information.

![thread logo](./images/thread.svg) ![zigbee logo](./images/zigbee.svg)

IEEE 802.15.4 networking, such as Thread or Zigbee, are supported on the `esp32c6` and `esp32c5` processors.

See the TinyGo [`wireless`](https://github.com/tinygo-org/wireless) package for more information.

## Features

- WiFi station (STA) and soft-AP modes
- WiFi scanning
- ESP-NOW peer-to-peer messaging, no access point or TCP/IP needed
- IEEE 802.15.4 raw frame send and receive on the `esp32c6` and `esp32c5`, the radio layer for Zigbee and Thread
- Go stdlib `net` support using the TinyGo `netdev`/`netlink` interface
- Pure-Go TCP/IP stack with DHCP, DNS, and NTP (uses [`lneto`](https://github.com/soypat/lneto))
- TCP and UDP Berkeley sockets API
- Raw Ethernet frame send/receive
- MQTT client support (uses [`natiu-mqtt`](https://github.com/soypat/natiu-mqtt))
- QEMU target for running unit tests without hardware
- Heapless HTTP/1.1 server that allocates nothing per request (uses [`httphi`](https://github.com/soypat/lneto/tree/main/http/httphi)). See the [http-hello](./examples/README.md#http-hello) and [webserver](./examples/README.md#webserver) examples.
- `net/http` availability for compatibility with other projects. We strongly recommend using `httphi` instead of `net/http` for long running programs. See [examples README](./examples/README.md#http-stdlib).
- TLS 1.3 encryption with post-quantum hybrid X25519MLKEM768 key exchange
- AES, AES-GCM and SHA hardware acceleration

## Getting started with HTTP `hello` example
We can start a basic HTTP webserver on the [Seeed Studio XIAO-ESP32C3](https://www.seeedstudio.com/Seeed-XIAO-ESP32C3-p-5431.html) using espradio along with the lightweight [`httphi`](https://github.com/soypat/lneto/tree/main/http/httphi) library using the code below. See [the example for all the code](./examples/http-hello/main.go):

```go
func main() {
	link := &link.Esplink{}
	netdev.UseNetdev(link)

	println("Connecting to WiFi", ssid+"...")
	failIfErr("connect", link.NetConnect(&nl.ConnectParams{
		Ssid:       ssid,
		Passphrase: password,
	}))
	println("Connected to WiFi")

	var http httphi.MuxSlice

	// Routes are described here
	http.Handle("/", func(exch *httphi.Exchange) {
		exch.RespondString(httphi.StatusOK, "application/json", `{"message":"hello"}`)
	})

	var router httphi.Router
	cfg := httphi.DefaultRouterConfig(4, 2048, http.MaxPathValues())
	failIfErr("configuring Router", router.Configure(&http, cfg))
	defer router.Shutdown() // Despawns goroutines.

	// Get IP address
	addr, err := link.Addr()
	failIfErr("Esplink.Addr()", err)
	println("Hosting webserver on http://", addr.String(), ":", port)

	// Start web server (blocks indefinitely)
	err = link.ListenAndServe(&router, port)
	failIfErr("Esplink.ListenAndServe", err)

	// `select {}` prevents the program from terminating
	select {}
}
```

Upload your program to the ESP32 using TinyGo as follows. You'll need to change the command below for the next steps:
- Set your wifi SSID and password
- Set the correct `target` depending on your Xiao Model! TinyGo cannot distinguish from a S3 or C3:
	- `-target xiao-esp32c3` for C3
	- `-target xiao-esp32s3` for S3

```
$ tinygo flash -target xiao-esp32x3 -ldflags="-X main.ssid=yourssid -X main.password=yourpassword" -size short -monitor ./examples/http-hello
   code    data     bss |   flash     ram
 860073   33552  345392 |  893625  378944
Connecting to /dev/ttyACM0...
Connected.      
Detected chip: ESP32-S3
...
```
If all went well and your ESP32 connected to the router you should see it print out your ESP32's address like this.

```
Hosting webserver on http://192.168.1.241:80
```

You can now test it by using `curl` or directly accessing the ESP32 via browser at the printed address! 


```sh
$ curl -w "\n" http://192.168.1.241/
{"message":"hello"}
```

## How it works

`espradio` uses the binary blobs provided by Espressif and calls them directly using TinyGo's built-in CGo support. This allows them to be fast and utilize the well-tested existing binaries for low level radio communication.

On top of that `espradio` then uses the [`lneto`](https://github.com/soypat/lneto) package, a pure Go layer 2 networking stack.

See the [architecture diagram](#architecture) for more details.


## [Examples](./examples)
The [`examples`](./examples) directory contains examples and a README that describes each one with examples of expected output.


## Architecture

```mermaid
flowchart TD
    A["User Application"]
    B["espradio/netlink"]
    C["lneto Netstack"]
    D["espradio NetDev"]
    E["CGo Bridge"]
    F["Espressif Binary Blobs"]
    G["ESP32 Radio Hardware"]

    A --Go net/http, httphi or lneto API--> B --Esplink netdev interface--> C --lneto TCP/IP + DHCP/DNS/NTP--> D --NetDev send/recv--> E --radio.c / lib.c / isr.c--> F --WiFi + PHY libs--> G
```

- **User Application** - your code, using Go `net/http`, the heapless `httphi` router, or the `lneto` API directly.
- **espradio/netlink** - implements the TinyGo `netdev`/`netlink` interface so the Go stdlib `net` package works.
- **lneto Netstack** - the [`lneto`](https://github.com/soypat/lneto) pure-Go TCP/IP stack with DHCP, DNS, and NTP support. `espradio.RunStack` runs it over the NetDev with a lneto `netdev.Runner`.
- **espradio NetDev** - L2 Ethernet device that sends/receives raw frames to and from the radio.
- **CGo Bridge** - C shim code that translates between Go and the Espressif binary libraries.
- **Espressif Binary Blobs** - pre-compiled WiFi and PHY libraries provided by Espressif.
- **ESP32 Radio Hardware** - the on-chip 2.4 GHz radio peripheral.


## Updating `esp-wifi`

This package uses files from the [`esp-wifi-sys`](https://github.com/esp-rs/esp-wifi-sys) repository, which is a git submodule in `esp-wifi`. The needed files are copied into the `blobs` directory.

To update them to the latest version, run `make update`. This sets up and updates the submodule, copies the needed files, and patches the ESP32 and ESP32-S3 blobs for the LLD linker. The update may break existing functionality and need changes to TinyGo linker files or other code.

## Code size

The lneto `noslog` build tag removes lneto logging. Without it, the slog default handler links in `encoding/json`, about 300 kB of flash, even when no logger is set.

```sh
tinygo flash -target=xiao-esp32c3 -tags=noslog ./examples/mqtt
```

## Debugging

- `netlinkdebug`: enables printing of netlink actions (webserver example)
- `pcapdebug`: enables logging of all packets sent and received by `espradio.NetDev`
```sh
tinygo flash -target=xiao-esp32c3 -tags=netlinkdebug,pcapdebug ./examples/webserver
```

## Additional Notes

The `esp32c6` and `esp32c5` need a TinyGo version with WiFi support for these chips in their linker scripts and runtimes.

On the [XIAO-ESP32C6](https://wiki.seeedstudio.com/xiao_esp32c6_getting_started/) set GPIO3 low to turn on the RF switch. Set GPIO14 high to use an external antenna on the U.FL connector, or low for the built-in antenna.

On the `esp32` the Bluetooth controller needs 64 KB of RAM at a fixed address. TinyGo keeps this memory free only for a program that uses Bluetooth, thus a WiFi program has the full heap.

The `esp32c3` does not have enough RAM for Bluetooth and the TCP/IP stack with the default buffers. Use smaller buffers, and set them before you connect to WiFi and start Bluetooth.

```go
link := netlink.Esplink{
	Config: espradio.Config{RxRingSize: 4},
	TCP:    netlink.TCPConfig{PoolSize: 2, TxBufSize: 2048},
}
espradio.SetBLEArenaPoolSize(24 * 1024)
```

With these settings, a listener can hold 2 TCP connections at once.
