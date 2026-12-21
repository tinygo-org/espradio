# esp8266

WiFi station driver for the ESP8266, built on the WiFi libraries of
[ESP8266_RTOS_SDK](https://github.com/espressif/ESP8266_RTOS_SDK) in
`blobs/libs/esp8266`. Part of
[tinygo-org/tinygo#1427](https://github.com/tinygo-org/tinygo/issues/1427).

It scans, joins open and WPA2-PSK networks, and provides a `NetDev` with the
same API as `espradio.NetDev`, so the lneto examples run on both chips.
WPA3, WPA2-Enterprise, WPS, access point mode and power saving are not
supported.

Give the password at build time:

```
tinygo flash -target nodemcu -ldflags="-X main.ssid=YourSSID -X main.password=YourPassword" ./yourprogram
```

## Limitations

Not supported:

- WPA3, WPA2-Enterprise, WPS, access point mode and power saving.
- Protected management frames (802.11w). The software CCMP and BIP routines
  the libraries call for them are stubs, so a network that requires PMF fails.

Known limits:

- WPA1 with TKIP and the group key handshake of WPA1 are written but only
  WPA2 with CCMP was tested on a board.
- Up to 7 received frames wait for `EthPoll`. More are dropped and counted.
- Up to 31 sent frames wait to be freed after the libraries report them sent. More
  are leaked and counted.
- The libraries ask for a stack size and priority per task. Both are ignored:
  each task is a goroutine with the default stack, and goroutines are not
  preempted.
- `Connect` waits up to 20 s and retries failed attempts inside that time.
- `esp_get_free_heap_size` reports a fixed 32 KB to the libraries.

Not tested yet: joining an open network with this code, a wrong password,
`Disconnect`, the link dropping and coming back, and ping.

Open risks from bringing up the libraries, not seen in 10 minute runs:

- `libpp` runs from flash, not IRAM as in the SDK. A crash with the cache off
  in the WiFi NMI would need its path moved to IRAM.
- The TinyGo heap keeps its free list inside freed blocks, so it tolerates less
  use after `free` than the heap of the SDK.
- A hang after the third scan was seen once and not reproduced.

## Staying connected

The libraries do not reconnect after the link drops. `Link` has the API of
`espradio.Link`: after a drop it calls the `LinkNotify` callback and
reconnects as many times as the callback returns. The reconnect runs on one
goroutine of `Link`, not on the task of the libraries that reports the drop.

The address may have changed while the link was down, so run `EnableDHCP`
again when the callback reports the link up. `examples/esp8266-http` does
this, renews its lease, and feeds the watchdog of `machine/watchdog`.

## Goroutine stack size

The `esp8266` target of TinyGo uses 4096 byte goroutine stacks. It used 2048.

Measured on the board with a program shaped like `examples/connect-and-dhcp`:

| Goroutine | Use |
|---|---|
| Starting the libraries (`Init`) | 1120 bytes |
| `ppT` task of the libraries, during the WPA2 handshake | 1270 to 1520 bytes |
| `RunStack`, lneto up to a send, then the send path of the libraries | 690 + 640 bytes |
| `main.main` of the program alone | 1440 bytes |

The driver fits in 2048 bytes. `Init`, `Scan` and `Connect` call the libraries
on a new goroutine, so their 1120 bytes do not add to the frame of the caller.
The main goroutine of a program using the lneto stack does not fit: with 2048
bytes only 608 were left below `main.main`, and `EnableDHCP` went past them.

That overflow is silent. The main goroutine stack is the first heap block,
right after `.bss`, where the libraries keep their state. The canary at the
bottom of the stack was skipped over, and the board crashed later in the WiFi
NMI with a bad pointer.

So the stack size was raised only after the driver side was fixed, as the last
option. It costs 2 KB of heap for each goroutine. A program that knows its
goroutines are small can still build with `-stack-size=2KB`.

## DHCP

Some routers ignore the first DISCOVER or REQUEST, and some resolve the offered
address with ARP before a unicast reply, which a client without an address does
not answer. The DHCP client of lneto needs both of these, see RFC 2131 section
4.1:

- the BROADCAST flag in DISCOVER and REQUEST
- retransmission when no reply comes

Both are in the `dhcp-broadcast-flag` branch of lneto, to be sent upstream.
Renewing the lease at T1 and T2 (RFC 2131 section 4.4.5) is in the
`dhcp-renew` branch, which builds on it. Without it the lease is never
extended.
