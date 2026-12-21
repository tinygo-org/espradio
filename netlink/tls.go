//go:build !esp8266

package netlink

import (
	"context"
	"errors"
	"io"
	"net"
	"sync"
	"time"

	"github.com/soypat/lcrypto/x25519"
	"github.com/soypat/lcrypto/x25519mlkem768"
	"github.com/soypat/lneto/crypto/tlsauto"
	"github.com/soypat/lneto/tcp"
)

var errTLSNoBuffered = errors.New("TLS needs a buffered TCP conn")

// tlsTransport is a TCP conn of the stack that tlsauto reads records from in place.
type tlsTransport interface {
	net.Conn
	tlsauto.Transport
	LnetoConn() tcp.ConnHandle
}

// tlsDialer implements xnet.TLSDialer with one tlsauto.Conn.
// Records are decrypted in place in the TCP receive buffer.
type tlsDialer struct {
	n       *Esplink
	cfg     *tlsauto.Config
	res     tlsauto.ConnResources
	h       tlsauto.HandlerClient
	c       tlsauto.Conn
	sendBuf []byte

	mu   sync.Mutex
	open bool
}

// UseTLS makes crypto/tls.Dial and https requests on n use tlsauto with cfg and res, which fail without it.
// SendServerName and ExpectName are set to the dialed host. One TLS connection can be open at a time.
// With no res.KeyExchanges it offers X25519MLKEM768 and then X25519. P256 is deprecated and not offered.
func UseTLS(n *Esplink, cfg *tlsauto.Config, res tlsauto.ConnResources) {
	if len(res.KeyExchanges) == 0 {
		res.KeyExchanges = DefaultKeyExchanges()
	}
	n.tls.n = n
	n.tls.cfg = cfg
	n.tls.res = res
}

// DefaultKeyExchanges returns the post-quantum hybrid X25519MLKEM768 of draft-ietf-tls-ecdhe-mlkem,
// then X25519 for servers without it.
func DefaultKeyExchanges() []tlsauto.KeyExchange {
	return []tlsauto.KeyExchange{{
		ID:             x25519mlkem768.GroupID,
		ClientShareLen: x25519mlkem768.ClientShareSize,
		ServerShareLen: x25519mlkem768.ServerShareSize,
		SharedLen:      x25519mlkem768.SharedSize,
		Exchanger:      new(x25519mlkem768.Exchanger),
	}, {
		ID:             x25519.GroupID,
		ClientShareLen: x25519.ShareSize,
		ServerShareLen: x25519.ShareSize,
		SharedLen:      x25519.SharedSize,
		Exchanger:      new(x25519.Exchanger),
	}}
}

// DialTLS runs a client handshake over conn as host.
func (d *tlsDialer) DialTLS(ctx context.Context, conn net.Conn, host string) (net.Conn, error) {
	if d.cfg == nil {
		return nil, errNoTLSConfig
	}
	d.mu.Lock()
	busy := d.open
	d.open = true
	d.mu.Unlock()
	if busy {
		return nil, errTLSBusy
	}
	tr, ok := conn.(tlsTransport)
	if !ok {
		d.release()
		return nil, errTLSNoBuffered
	}
	d.n.lastDial = tr.LnetoConn()
	start := time.Now()
	err := d.handshake(ctx, tr, host)
	if debug {
		println("TLS handshake with", host, tr.RemoteAddr().String(), "took", time.Since(start).String())
	}
	if err != nil {
		if debug {
			println("TLS failed:", err.Error())
		}
		d.c.Reset()
		d.release()
		return nil, err
	}
	return &tlsConn{d: d, tr: tr}, nil
}

func (d *tlsDialer) handshake(ctx context.Context, tr tlsTransport, host string) error {
	cfg := *d.cfg
	cfg.ExpectName, cfg.SendServerName = host, host
	if host == "" {
		cfg.ExpectName = tr.LnetoConn().RemoteAddrPort().Addr().String()
	}
	var deadline time.Time
	if d.n.TLSHandshakeTimeout > 0 {
		deadline = time.Now().Add(d.n.TLSHandshakeTimeout)
	}
	if dl, ok := ctx.Deadline(); ok && (deadline.IsZero() || dl.Before(deadline)) {
		deadline = dl
	}
	d.c.Reset()
	if err := d.h.Configure(&cfg, d.res); err != nil {
		return err
	}
	if need := d.h.MinSendBuffer(); cap(d.sendBuf) < need {
		d.sendBuf = make([]byte, need)
	}
	if err := d.c.Configure(&d.h, d.sendBuf[:cap(d.sendBuf)], nil); err != nil {
		return err
	}
	tr.SetDeadline(deadline)
	if err := d.c.Open(tr); err != nil {
		return err
	}
	if err := d.c.Handshake(); err != nil {
		return err
	}
	return d.c.SetDeadline(time.Time{})
}

func (d *tlsDialer) release() {
	d.mu.Lock()
	d.open = false
	d.mu.Unlock()
}

// tlsConn is the net.Conn of an open tlsDialer.
type tlsConn struct {
	d      *tlsDialer
	tr     tlsTransport
	closed bool
}

func (c *tlsConn) Read(b []byte) (int, error) {
	if c.closed {
		return 0, net.ErrClosed
	}
	n, err := c.d.c.Read(b)
	return n, c.result(err)
}

func (c *tlsConn) Write(b []byte) (int, error) {
	if c.closed {
		return 0, net.ErrClosed
	}
	n, err := c.d.c.Write(b)
	return n, c.result(err)
}

// result releases the connection when err is not nil or io.EOF. A failed
// connection cannot be used again, and net/http does not always close it.
func (c *tlsConn) result(err error) error {
	if err != nil && err != io.EOF {
		if debug {
			println("TLS failed:", err.Error())
		}
		c.Close()
	}
	return err
}

func (c *tlsConn) Close() error {
	if c.closed {
		return nil
	}
	c.closed = true
	err := c.d.c.Close()
	c.d.c.Reset()
	c.d.release()
	return err
}

func (c *tlsConn) LocalAddr() net.Addr                { return c.tr.LocalAddr() }
func (c *tlsConn) RemoteAddr() net.Addr               { return c.tr.RemoteAddr() }
func (c *tlsConn) SetDeadline(t time.Time) error      { return c.d.c.SetDeadline(t) }
func (c *tlsConn) SetReadDeadline(t time.Time) error  { return c.d.c.SetReadDeadline(t) }
func (c *tlsConn) SetWriteDeadline(t time.Time) error { return c.d.c.SetWriteDeadline(t) }
