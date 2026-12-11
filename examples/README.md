
## Examples

### sniff

Puts the radio in monitor mode and counts the 802.11 frames seen on each channel from 1 to 11, then prints a per channel total.

```
$ tinygo flash -target esp32-mini32 -size short -monitor ./examples/sniff
   code    data     bss |   flash     ram
 506308    8560   25536 |  514868   34096
...
ch 1 frames 55
ch 2 frames 33
ch 3 frames 17
...
```

### inject

Sends a raw 802.11 beacon for SSID `tinygo` from the board's own MAC on channel 1 using `SendRawFrame`, then prints both the queue result and the hardware tx done counts.

```
$ tinygo flash -target esp32-mini32 -size short -monitor ./examples/inject
   code    data     bss |   flash     ram
 508460    8560   25544 |  517020   34104
...
beaconing SSID tinygo on channel 1
queued: 201 refused: 0 hw sent: 200 hw failed: 0
```

### mqtt

Uses the MQTT machine to machine protocol to publish and subscribe to messages with the `broker.hivemq.com` test server. Uses the Go stdlib and the [`natiu-mqtt`](https://github.com/soypat/natiu-mqtt) package with the `netlink` interface.

```
$ tinygo flash -target xiao-esp32s3 -ldflags="-X main.ssid=yourssid -X main.password=yourpassword" -size short -monitor ./examples/mqtt/
   code    data     bss |   flash     ram
 672497   22956  284464 |  695453  307420
...
Connecting to WiFi...
Connected to WiFi.
ClientId: tinygo-client-WYVKRWBJRP
Connecting to MQTT broker at broker.hivemq.com:1883
TCP connected to 3.122.68.120:1883
Sending MQTT CONNECT...
MQTT CONNECT succeeded
Subscribed to topic cpu/usage
Message Random value: 34 received on topic cpu/usage
Message Random value: 8 received on topic cpu/usage
Message Random value: 32 received on topic cpu/usage
...
```

### apwebserver

Brings the device up as a WiFi access point with its own DHCP server and serves
the same page as [webserver](#webserver). Clients get an address automatically;
browse to `http://192.168.4.1` once connected.

```
$ tinygo flash -target xiao-esp32c3 -ldflags="-X main.ssid=YourSSID -X main.password=YourPassword" -size short -monitor ./examples/apwebserver
   code    data     bss |   flash     ram
 695624   22700   90436 |  718324  113136
...
Starting AP...
Hosting webserver on http://192.168.4.1:80
```

### http-hello

Minimal `httphi` webserver answering `{"message":"hello"}` on `/`. This is the
[getting started](../README.md#getting-started-with-http-hello-example) example.

```
tinygo flash -target xiao-esp32s3 -ldflags="-X main.ssid=yourssid -X main.password=yourpassword" -size short -monitor ./examples/http-hello
```

### webserver

![webserver image](../images/webserver.png)

Serves an embedded page with `httphi`, driving the on-board LED and a counter
over `fetch()` from the browser. Shows routing several paths on a
`httphi.MuxSlice`, and reading a POSTed form with `httpraw.Form`:

```
$ tinygo flash -target xiao-esp32c3 -ldflags="-X main.ssid=yourssid -X main.password=yourpassword" -size short -monitor ./examples/webserver/
   code    data     bss |   flash     ram
 695130   22692   90460 |  717822  113152
...
Connecting to WiFi...
Hosting webserver on http://192.168.1.46:80
```

### ap

Shows how to set up a WiFi access point with a DHCP server using the low-level lneto interface.

```
$ tinygo flash -target xiao-esp32c3 -ldflags="-X main.ssid=tinygoap -X main.password=YourPasswordHere" -monitor ./examples/ap
   code    data     bss |   flash     ram
 582004   21988  257010 |  603992  278998
...
ap: enabling radio...
ap: starting AP...
ap: starting L2 netdev (AP)...
ap: creating lneto stack...
ap: configuring DHCP server...
ap: AP is running on 192.168.4.1 - connect to tinygoap
ap: rx_cb= 0 rx_drop= 0
ap: rx_cb= 0 rx_drop= 0
ap: rx_cb= 0 rx_drop= 0
...
```

### connect-and-dhcp

Connects to a Wi-Fi network and gets an IP address with DHCP using the low-level lneto interface.

```
$ tinygo flash -target xiao-esp32s3 -ldflags="-X main.ssid=yourssid -X main.password=YourPasswordHere" -monitor ./examples/connect-and-dhcp
   code    data     bss |   flash     ram
 574233   22304  259184 |  596537  281488
...
initializing radio...
starting radio...
connecting to rems ...
connected to rems !
starting L2 netdev...
creating lneto stack...
starting DHCP...
got IP: 192.168.1.241
gateway: 192.168.1.1
DNS: 192.168.1.1
done!
alive
alive
...
```

### netdev

Connects with `espradio.Link` and runs an lneto stack using the lneto `x/netdev` Interface and Runner. It reconnects when the access point drops the link.

```
$ tinygo flash -target xiao-esp32c3 -ldflags="-X main.ssid=yourssid -X main.password=YourPasswordHere" -monitor ./examples/netdev
```

### scan

Scans for WiFi access points.

```
$ tinygo flash -target xiao-esp32c3 -monitor ./examples/scan
...
scanning WiFi...
AP: rems RSSI -59
AP: rems RSSI -78

scanning WiFi...
AP: rems RSSI -59
AP: rems RSSI -79
```

### espnow

Sends and receives ESP-NOW packets, the connectionless Espressif protocol that
talks peer to peer without an access point or any TCP/IP stack. Set
`peerAddress` to the other device's ESP-NOW address, which each device prints on
boot, then flash both.

```
tinygo flash -target xiao-esp32c3 -monitor ./examples/espnow
```

### http-stdlib
Use the standard library net/http package for hosting an HTTP/1.1 server.

| ⚠️ User note |
|---|
| The net/http package was not designed for use on embedded systems. Every connection allocates 10kB on the Go heap. This means the garbage collector will run every 40 requests (in the best of cases). TinyGo's GC does not handle memory fragmentation well and your entire program will likely crash after a while. Prefer using the `httphi` library shown in the other examples. |

```
tinygo flash -target xiao-esp32c3 -ldflags="-X main.ssid=yourssid -X main.password=yourpassword" -size short -monitor ./examples/http-stdlib
```

### http-get

Fetches a URL with `http.Get()`. This uses the net/http package which has allocation issues. Refer to warning above.
```
tinygo flash -target xiao-esp32c3 -ldflags="-X main.ssid=yourssid -X main.password=yourpassword" -size short -monitor ./examples/http-get
```

### https-get

Sends a GET request to `https://tinygo.org/` with `crypto/tls.Dial` and prints the status line. `netlink.UseTLS` gives the link a [tlsauto](https://github.com/soypat/lneto/tree/main/crypto/tlsauto) client that checks the server against the embedded ISRG Root X2 and GTS Root R4 certificates. It offers the post-quantum hybrid X25519MLKEM768 key exchange and falls back to X25519. P256 is deprecated and not offered. Set `-X main.host=...` for another host. The clock is set with NTP first because certificate dates are checked.

`http.Get` over TLS also works but needs a 12 KB or larger goroutine stack, and the ESP32-C3 runs out of heap with that and WiFi running.
```
tinygo flash -target xiao-esp32c3 -ldflags="-X main.ssid=yourssid -X main.password=yourpassword" -size short -monitor ./examples/https-get
```


### http-no-allocs

Connects to a WiFi access point, calls NTP to obtain the current date/time, then serves a tiny web application with `httphi` on the low-level lneto interface. Allocates nothing per request.

```
$ tinygo flash -target xiao-esp32c3 -ldflags="-X main.ssid=yourssid -X main.password=YourPasswordHere" -monitor ./examples/http-no-allocs/
...
got IP: 192.168.1.46
resolving ntp host: pool.ntp.org
NTP success: 2026-03-21 08:51:31.136908291 +0000 UTC m=+3.079340401
listening on http://192.168.1.46:80
...
```

### http-no-allocs-static

Minimal HTTP server using `httphi` that serves a static embedded webpage on the low-level lneto interface. Allocates nothing per request.

```
$ tinygo flash -target xiao-esp32c3 -ldflags="-X main.ssid=yourssid -X main.password=YourPasswordHere" -monitor ./examples/http-no-allocs-static/
...
listening on http://192.168.1.46:80
incoming connection: 192.168.1.223 from port 53636
incoming connection: 192.168.1.223 from port 53640
Got webpage request!
```

### ntp

Connects with `Esplink` and sets the clock with NTP once per minute.

```
$ tinygo flash -target xiao-esp32c3 -ldflags="-X main.ssid=yourssid -X main.password=YourPasswordHere" -monitor ./examples/ntp
...
connecting to rems ...
connected. time is 1970-01-01 00:00:03.919666325 +0000 UTC m=+3.919666326
NTP offset 497796h45m9.440981188s time is 2026-10-15 12:45:13.714873438 +0000 UTC m=+4.273892251
NTP offset 10.988838ms time is 2026-10-15 12:46:13.833408001 +0000 UTC m=+64.381437976
NTP offset 29.531963ms time is 2026-10-15 12:47:14.287554964 +0000 UTC m=+124.806052976
...
```

### ntp-power-save

Synchronizes the clock with NTP once per minute and stops Wi-Fi between syncs. Reuses the same network device and stack across stop/start cycles. On an M5Stack with the original ESP32, stopping Wi-Fi reduced system current by about 50 mA in one test.

```
$ tinygo flash -target xiao-esp32c3 -ldflags="-X main.ssid=yourssid -X main.password=YourPasswordHere" -monitor ./examples/ntp-power-save
...
initializing radio...
starting radio...
starting L2 netdev...
creating lneto stack...
--- sync cycle 1 ---
connecting to rems ...
connected to rems !
starting DHCP...
got IP: 192.168.1.241
resolving ntp host: pool.ntp.org
NTP success: 2026-08-31 12:34:56.789 +0000 UTC
stopping radio...
radio stopped.
radio is down; sleeping 1m0s until next sync
starting radio...
--- sync cycle 2 ---
...
```

### bench-low-level

Measures the driver with no TCP/IP stack in between. It connects to an access point with a static IP, polls the raw `NetDev` and answers ARP and ping in place, then prints timing, heap and arena figures every 5 seconds. See [its README](./bench-low-level/README.md) for how to run it and read the output.

```
tinygo flash -target xiao-esp32c3 -ldflags="-X main.ssid=yourssid -X main.password=yourpassword -X main.ip=192.168.1.99" -monitor ./examples/bench-low-level
```

### ieee802154-sniff

Receives every IEEE 802.15.4 frame on one channel and prints it in hex. Set `channel` to 11 through 26. This works on the ESP32-C6 and ESP32-C5.

```
tinygo flash -target xiao-esp32c6 -ldflags="-X main.channel=15" -monitor ./examples/ieee802154-sniff
```

### ieee802154-beacon

Sends an IEEE 802.15.4 beacon request on each channel and prints the beacons that come back, for example from a Zigbee coordinator. This works on the ESP32-C6 and ESP32-C5.

```
tinygo flash -target xiao-esp32c6 -monitor ./examples/ieee802154-beacon
```
