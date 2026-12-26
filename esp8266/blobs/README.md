# ESP8266 Wi-Fi blobs

Closed Wi-Fi libraries and selected WPA supplicant sources are taken from
ESP8266_RTOS_SDK commit `858c7c2eb9004691f2c736c64a23715f6ea900c4`.

Upstream repository: https://github.com/espressif/ESP8266_RTOS_SDK

Closed archives in `libs/` are unmodified copies of
`components/esp8266/lib/lib*.a`. WPA sources in `wpa_supplicant/` are selected
unmodified files from `components/wpa_supplicant` at the same commit.
`include/tinygo_wifi_shim.h` and the compatibility headers in `include/` are
TinyGo-specific.

Fetch the upstream source for comparison:

```sh
git clone https://github.com/espressif/ESP8266_RTOS_SDK.git
git -C ESP8266_RTOS_SDK checkout 858c7c2eb9004691f2c736c64a23715f6ea900c4
```

Verify archive checksums with `sha256sum libs/*.a`:

```text
3d9a594e444b534a30c1af19adaa8ec1156709d5d8a4d7925b8f0ad1f061a558  libcore.a
318e5e4693a981665cb6084e50b8e874ed54e96573ccf2ff9770f3a1b499f6b4  libnet80211.a
118d70b0f397287e51ff114e897142dccacfb42b6e6e220ff2157fe94a1d6191  libphy.a
7b11d9bc196863192f825a8aa2dc600df22f67e3be113c361e1e3eed0b560941  libpp.a
a1f002eb58e50d6be9035d19d49d49ded260f7619f4d20a17068864f72a42ffc  librtc.a
```

Upstream `VERSION`:

```text
gwen:
    core:       231e0e2
    net80211:   9ad2f23
    pp:         25e5ef2
    espnow:     231e0e2

    smartconfig:  3.0.0/af78f443
    phy:          1166.0
```
