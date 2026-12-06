package espradio

import (
	"errors"
	"sync"
	"time"
)

const (
	// IEEE802154MaxPSDU is the largest PHY payload, IEEE 802.15.4-2020 section 11.3.
	IEEE802154MaxPSDU = 127
	// IEEE802154FCSLength is the length of the frame check sequence the radio adds.
	IEEE802154FCSLength = 2
	// IEEE802154MaxFrame is the largest frame Transmit takes, without the FCS.
	IEEE802154MaxFrame = IEEE802154MaxPSDU - IEEE802154FCSLength
)

var (
	ErrIEEE802154Unsupported = errors.New("espradio: IEEE 802.15.4 is not supported on this chip")
	ErrIEEE802154NotEnabled  = errors.New("espradio: IEEE 802.15.4 is not enabled")
	ErrIEEE802154Channel     = errors.New("espradio: IEEE 802.15.4 channel must be 11 to 26")
	ErrIEEE802154FrameSize   = errors.New("espradio: IEEE 802.15.4 frame too long")
	ErrIEEE802154NoAck       = errors.New("espradio: IEEE 802.15.4 no ACK")
	ErrIEEE802154ChannelBusy = errors.New("espradio: IEEE 802.15.4 channel busy")
	ErrIEEE802154TxFailed    = errors.New("espradio: IEEE 802.15.4 transmit failed")
	ErrIEEE802154Timeout     = errors.New("espradio: IEEE 802.15.4 timeout")
)

// IEEE802154Config sets up the IEEE 802.15.4 radio.
type IEEE802154Config struct {
	// Channel is 11 to 26 in the 2.4 GHz band. Zero means 11.
	Channel uint8
	PANID   uint16
	// ShortAddr is the 16 bit short address. 0xffff means none.
	ShortAddr uint16
	// ExtAddr is the 64 bit extended address. Zero means the one from IEEE802154ExtAddr.
	ExtAddr uint64
	// TxPower in dBm, from -15 to 20.
	TxPower int8
	// CCAThreshold in dBm. Zero means -60.
	CCAThreshold int8
	// Promiscuous turns off address filtering and auto ACK.
	Promiscuous bool
	// Coordinator makes the radio accept frames with no destination address.
	Coordinator bool
}

// IEEE802154 is the IEEE 802.15.4 radio.
type IEEE802154 struct{}

// IEEE802154RxInfo describes a received frame.
type IEEE802154RxInfo struct {
	// Length of the frame without the FCS.
	Length  int
	RSSI    int8
	LQI     uint8
	Channel uint8
}

var ieee802154Radio IEEE802154

// A closure that captures cfg and err would put them on the heap.
var (
	ieee802154EnableMu  sync.Mutex
	ieee802154EnableCfg IEEE802154Config
	ieee802154EnableErr error
)

func ieee802154EnableOnCore0() {
	ieee802154EnableErr = ieee802154Enable(&ieee802154EnableCfg)
}

// EnableIEEE802154 turns on the IEEE 802.15.4 radio and starts receiving.
// It can not run at the same time as WiFi.
func EnableIEEE802154(cfg IEEE802154Config) (r *IEEE802154, err error) {
	if cfg.Channel == 0 {
		cfg.Channel = 11
	}
	if cfg.Channel < 11 || cfg.Channel > 26 {
		return nil, ErrIEEE802154Channel
	}
	if cfg.CCAThreshold == 0 {
		cfg.CCAThreshold = -60
	}
	if cfg.ExtAddr == 0 {
		cfg.ExtAddr = IEEE802154ExtAddr()
	}
	ieee802154EnableMu.Lock()
	ieee802154EnableCfg = cfg
	onCore0(ieee802154EnableOnCore0)
	err = ieee802154EnableErr
	ieee802154EnableMu.Unlock()
	if err != nil {
		return nil, err
	}
	return &ieee802154Radio, nil
}

// IEEE802154ExtAddr returns the EUI-64 made from the factory MAC address, as
// ESP-IDF esp_read_mac does for ESP_MAC_IEEE802154.
func IEEE802154ExtAddr() uint64 {
	mac := ieee802154BaseMAC()
	return uint64(mac[0])<<56 | uint64(mac[1])<<48 | uint64(mac[2])<<40 |
		0xfffe<<24 | uint64(mac[3])<<16 | uint64(mac[4])<<8 | uint64(mac[5])
}

// Transmit sends one frame without its FCS, which the radio adds. When the
// frame asks for an ACK it waits for one. With cca it first checks that the
// channel is clear.
func (r *IEEE802154) Transmit(frame []byte, cca bool) error {
	if len(frame) > IEEE802154MaxFrame {
		return ErrIEEE802154FrameSize
	}
	return ieee802154Transmit(frame, cca)
}

// AckFramePending reports the frame pending bit of the ACK for the last
// frame sent.
func (r *IEEE802154) AckFramePending() bool {
	return ieee802154AckFramePending()
}

// Receive waits for a frame and copies it into buf without the FCS. A zero
// timeout waits forever. A frame longer than buf is cut short.
func (r *IEEE802154) Receive(buf []byte, timeout time.Duration) (IEEE802154RxInfo, error) {
	return ieee802154Receive(buf, timeout)
}

// Buffered returns how many received frames are waiting.
func (r *IEEE802154) Buffered() int {
	return ieee802154Buffered()
}

// SetChannel changes the channel, 11 to 26.
func (r *IEEE802154) SetChannel(ch uint8) error {
	if ch < 11 || ch > 26 {
		return ErrIEEE802154Channel
	}
	c := ieee802154Config()
	c.Channel = ch
	ieee802154SetConfig(c)
	return nil
}

// Channel returns the current channel.
func (r *IEEE802154) Channel() uint8 {
	return ieee802154Channel()
}

// SetPANID sets the PAN ID that address filtering accepts.
func (r *IEEE802154) SetPANID(id uint16) {
	c := ieee802154Config()
	c.PANID = id
	ieee802154SetConfig(c)
}

// SetShortAddr sets the 16 bit short address. 0xffff means none.
func (r *IEEE802154) SetShortAddr(addr uint16) {
	c := ieee802154Config()
	c.ShortAddr = addr
	ieee802154SetConfig(c)
}

// SetExtAddr sets the 64 bit extended address.
func (r *IEEE802154) SetExtAddr(addr uint64) {
	c := ieee802154Config()
	c.ExtAddr = addr
	ieee802154SetConfig(c)
}

// SetPromiscuous turns address filtering and auto ACK off when on is true.
func (r *IEEE802154) SetPromiscuous(on bool) {
	c := ieee802154Config()
	c.Promiscuous = on
	ieee802154SetConfig(c)
}

// SetCoordinator makes the radio accept frames with no destination address
// when on is true.
func (r *IEEE802154) SetCoordinator(on bool) {
	c := ieee802154Config()
	c.Coordinator = on
	ieee802154SetConfig(c)
}

// SetTxPower sets the transmit power in dBm, from -15 to 20.
func (r *IEEE802154) SetTxPower(dbm int8) {
	c := ieee802154Config()
	c.TxPower = dbm
	ieee802154SetConfig(c)
}

// EnergyDetect measures the energy on the current channel for d and returns
// the peak in dBm.
func (r *IEEE802154) EnergyDetect(d time.Duration) (int8, error) {
	return ieee802154EnergyDetect(d)
}
