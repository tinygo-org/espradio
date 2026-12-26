//go:build esp8266

package esp8266

import (
	"sync"
	"sync/atomic"

	"github.com/soypat/lneto/x/netdev"
)

var _ netdev.Netlink[STAConfig] = (*Link)(nil)

// Link manages the station connection with the same API as espradio.Link.
// The libraries do not reconnect by themselves, so after the link drops Link
// reconnects as many times as the LinkNotify callback asks.
type Link struct {
	mu     sync.Mutex
	nd     *NetDev
	notify netdev.NotifyCallback[STAConfig]
	down   bool

	// Set while Link itself connects, so the events of that attempt are not reported.
	connecting atomic.Bool
	// One pending wake for the reconnect goroutine. Events only signal it,
	// since connecting from an event of the libraries can deadlock them.
	wake chan struct{}
}

// LinkConnect connects to the access point in cfg and blocks until it succeeds or fails.
func (l *Link) LinkConnect(cfg STAConfig) error {
	l.mu.Lock()
	l.down = false
	l.mu.Unlock()
	if err := l.connect(cfg); err != nil {
		return err
	}
	l.mu.Lock()
	defer l.mu.Unlock()
	if l.nd == nil {
		nd, err := StartNetDev()
		if err != nil {
			return err
		}
		l.nd = nd
	}
	return nil
}

// LinkDisconnect disconnects from the access point and stops any reconnect.
func (l *Link) LinkDisconnect() {
	l.mu.Lock()
	l.down = true
	l.mu.Unlock()
	Disconnect()
}

// LinkNotify sets the callback run after the link goes up or down outside LinkConnect.
// The callback runs on a goroutine of Link and may block.
func (l *Link) LinkNotify(cb netdev.NotifyCallback[STAConfig]) {
	l.mu.Lock()
	l.notify = cb
	if l.wake == nil {
		l.wake = make(chan struct{}, 1)
		go l.run()
	}
	l.mu.Unlock()
	SetLinkNotify(l.onLink)
}

// NetDev returns the Ethernet device, or nil before the first successful LinkConnect.
func (l *Link) NetDev() *NetDev {
	l.mu.Lock()
	defer l.mu.Unlock()
	return l.nd
}

func (l *Link) connect(cfg STAConfig) error {
	l.connecting.Store(true)
	defer l.connecting.Store(false)
	return Connect(cfg)
}

// onLink runs on a task of the libraries.
func (l *Link) onLink(bool) {
	if l.connecting.Load() {
		return
	}
	select {
	case l.wake <- struct{}{}:
	default:
	}
}

func (l *Link) run() {
	for range l.wake {
		connected := Connected()
		l.mu.Lock()
		cb, down := l.notify, l.down
		l.mu.Unlock()
		if cb == nil {
			continue
		}
		retries, params := cb(connected)
		if connected || down {
			continue
		}
		for i := 0; i < retries && !l.isDown(); i++ {
			if l.connect(params) == nil {
				cb(true)
				break
			}
		}
	}
}

func (l *Link) isDown() bool {
	l.mu.Lock()
	defer l.mu.Unlock()
	return l.down
}
