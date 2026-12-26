# ESP8266 Wi-Fi HTTP example

This example runs a small HTTP status server over the closed ESP8266 Wi-Fi stack.
It uses lneto for ARP, IPv4, ICMP echo, TCP and HTTP handling. The page is plain
HTML without JavaScript, reports Wi-Fi/runtime counters and links `/zeros`.
`/zeros` streams exactly 15360 zero bytes in small chunks.

Debug frame, runtime heap and error logging can be enabled separately with
`-tags=esp8266_frames`. It prints the first frames and runtime/error messages
over UART and is intended only for low-rate debugging because serial output adds
significant latency. Without this tag only normal lifecycle output and fatal
failures are printed.

## Target requirements

The `esp8266-wifi` target must provide:

- build tags `esp8266_wifi` and `espradio`;
- mapped-flash linker script and boot/NMI/exception files;
- `binary-format: "esp8266-wifi"`;
- `opt: "s"`;
- `flash-mode: "dio"`.

`flash-mode` is read by TinyGo and passed to `espflasher`. Mapped-flash images on
this target require DIO flash mode. Without this setting `espflasher` selects
DOUT for ESP8266 and the flashed image does not boot.

Example target entry:

```json
{
    "inherits": ["esp8266"],
    "build-tags": ["esp8266_wifi", "espradio"],
    "opt": "s",
    "flash-mode": "dio",
    "default-stack-size": 4096
}
```

## Build and flash

Use `-ldflags` with `-X main.Name=value` to configure the application. Replace
all placeholders with values for your network:

```sh
tinygo flash -target=esp8266-wifi \
    -ldflags="-X main.WiFiMode=sta -X main.WiFiSSID=<ssid> -X main.WiFiPass=<password>" \
    ./examples/esp8266-wifi
```

With empty `StaticIP`, station mode obtains its address with DHCP. To use a static
address set `StaticIP=<address>`. Soft-AP mode requires `StaticIP` and runs the lneto DHCP server for that subnet.

## Build variables

| Variable | Default | Meaning |
| --- | --- | --- |
| `WiFiMode` | `sta` | `sta` for station mode or `ap` for soft AP mode. |
| `WiFiSSID` | empty | Station SSID or soft-AP SSID. Must be set. |
| `WiFiPass` | empty | WPA2 password. Empty selects an open soft AP. |
| `WiFiChannel` | empty | Optional station/AP channel `1..13`. Empty scans for station mode. |
| `StaticIP` | empty | Static IPv4 address. Empty uses DHCP in station mode. |
| `DHCPTimeout` | `30s` | DHCP request timeout duration. |
| `HTTPMode` | `server` | `server` runs the status server. `client` repeatedly requests `HTTPTarget` with `HTTPPath`. |
| `HTTPTarget` | `192.168.4.2:8080` | Target host and port for HTTP client mode. |
| `HTTPPath` | `/` | Request path for HTTP client mode. |
| `TCPPoolSize` | `2` | Number of pooled TCP connections. |
| `TCPQueueSize` | `16` | TCP transmit packet queue length per connection. |
| `TCPTxBufSize` | `1600` | TCP transmit buffer size per connection in bytes. |
| `TCPRxBufSize` | `1600` | TCP receive buffer size per connection in bytes. |
| `TCPEstablishedTO` | `3s` | Timeout to establish an accepted connection. |
| `TCPClosingTO` | `1s` | Timeout for connection close before aborting. |

The normal `tinygo flash -target=esp8266-wifi` command configures `DIO`
automatically through the target `flash-mode` setting.

## Test matrix

Builds are flashed with `tinygo flash -target=esp8266-wifi` using `WiFiChannel`
empty unless required by the network.

| Transport / addressing | HTTP server | HTTP client |
| --- | --- | --- |
| Soft AP, host via DHCP | pass (`/`, `/zeros`) | pass |
| Station via host AP DHCP | pass (`/`, `/zeros`) | pass |
| Soft AP, host static IP | pass (`/`, `/zeros`) | pass |
| Station via host AP static IP | pass (`/`, `/zeros`) | pass |
| Station via external router DHCP | pass on retry (`/`, `/zeros`) | pass on retry |

External router tests are marked flaky in this setup: association sometimes
requires retries and a DHCP attempt can time out before reassociation.
